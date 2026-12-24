#include "rig.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

double now()
{
	using namespace std::chrono;
	return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static int speedIndex(double rate, int topSpeed)
{
	int best = 0;
	const int last = std::clamp(topSpeed, 1, 9) - 1;
	for (int i = 1; i <= last; i++) {
		if (std::abs(std::log(Rig::speeds[i] / rate)) < std::abs(std::log(Rig::speeds[best] / rate)))
			best = i;
	}
	return best;
}

Motion Travel::Leg::at(double time) const
{
	const double elapsed = std::max(0.0, time - start);
	return {position.pan + rate.pan * elapsed, position.tilt + rate.tilt * elapsed};
}

void Travel::change(const Motion &rate, double time)
{
	const Leg &last = legs.back();
	if (last.rate == rate)
		return;
	legs.push_back({time, last.at(time), rate});
	while (legs.size() > 2 && legs[1].start < time - 10)
		legs.pop_front();
}

Motion Travel::at(double time) const
{
	const auto leg = std::find_if(legs.rbegin(), legs.rend(), [&](const Leg &l) { return l.start <= time; });
	return leg == legs.rend() ? legs.front().position : leg->at(time);
}

Motion Rig::achievable(Sketch sketch, double pan, double tilt, int topSpeed)
{
	const double top = speeds[std::clamp(topSpeed, 1, 9) - 1];
	if (sketch == Sketch::Smooth)
		return {std::round(std::clamp(pan, -top, top)), std::round(std::clamp(tilt, -top, top))};
	if (pan == 0 && tilt == 0)
		return {};
	const bool usePan = std::abs(pan) >= std::abs(tilt);
	const double wanted = usePan ? pan : tilt;
	const double rate = std::copysign(speeds[speedIndex(std::abs(wanted), topSpeed)], wanted);
	return usePan ? Motion{rate, 0} : Motion{0, rate};
}

std::string Rig::encode(const RigConfig &config, const Motion &motion)
{
	const double pan = config.invertPan ? -motion.pan : motion.pan;
	const double tilt = config.invertTilt ? -motion.tilt : motion.tilt;

	if (config.sketch == Sketch::Smooth) {
		const int p = std::clamp(static_cast<int>(std::lround(pan)), -2047, 2047) + 2048;
		const int t = std::clamp(static_cast<int>(std::lround(tilt)), -2047, 2047) + 2048;
		const int parts[4] = {p >> 6, p & 63, t >> 6, t & 63};
		std::string frame(1, static_cast<char>(0xC1));
		int sum = 1;
		for (int part : parts) {
			frame += static_cast<char>(0x80 | part);
			sum = sum * 3 + part;
		}
		return frame + static_cast<char>(0x80 | (sum & 63));
	}

	if (!motion.moving())
		return "S";
	const double rate = pan != 0 ? pan : tilt;
	const char direction = pan != 0 ? (pan > 0 ? 'R' : 'L') : (tilt > 0 ? 'U' : 'D');
	return {static_cast<char>('1' + speedIndex(std::abs(rate), 9)), direction};
}

Rig::Rig() : thread([this] { run(); }) {}

Rig::~Rig()
{
	{
		std::lock_guard lock(mutex);
		quitting = true;
	}
	wake.notify_one();
	thread.join();
}

void Rig::configure(const RigConfig &next)
{
	std::lock_guard lock(mutex);
	if (next == config)
		return;
	reopen = reopen || next.port != config.port;
	change({}, now());
	config = next;
	wake.notify_one();
}

Motion Rig::drive(double pan, double tilt, int topSpeed)
{
	std::lock_guard lock(mutex);
	const Motion motion = achievable(config.sketch, pan, tilt, topSpeed);
	refreshed = now();
	change(motion, refreshed);
	return motion;
}

void Rig::stop()
{
	drive(0, 0);
}

Link Rig::link() const
{
	std::lock_guard lock(mutex);
	return state;
}

Motion Rig::motion() const
{
	std::lock_guard lock(mutex);
	return travel.rate();
}

Motion Rig::positionAt(double time) const
{
	std::lock_guard lock(mutex);
	return travel.at(time);
}

void Rig::change(const Motion &motion, double time)
{
	if (travel.rate() == motion)
		return;
	if (!motion.moving())
		stopsLeft = 3;
	travel.change(motion, time);
	pending = true;
	wake.notify_one();
}

void Rig::run()
{
	Serial serial;
	double nextAttempt = 0;
	std::unique_lock lock(mutex);

	while (!quitting) {
		if (reopen) {
			reopen = false;
			nextAttempt = 0;
			lock.unlock();
			serial.write("S");
			serial.close();
			lock.lock();
			state = config.port.empty() ? Link::NoPort : Link::Missing;
		}

		if (!serial.isOpen() && !config.port.empty() && now() >= nextAttempt) {
			const std::string port = config.port;
			lock.unlock();
			const bool opened = serial.open(port, 9600);
			lock.lock();
			nextAttempt = now() + 1;
			state = opened ? Link::Ready : Link::Missing;
			stopsLeft = 3;
			if (reopen)
				continue;
		}

		if (travel.rate().moving() && now() - refreshed > abandoned)
			change({}, now());

		const Motion motion = travel.rate();
		pending = false;
		if (serial.isOpen()) {
			const std::string bytes = encode(config, motion);
			lock.unlock();
			const bool sent = serial.write(bytes);
			lock.lock();
			if (!sent) {
				serial.close();
				state = Link::Missing;
			}
		}

		double pause = 0.5;
		if (motion.moving()) {
			pause = resend;
		} else if (stopsLeft > 0) {
			stopsLeft--;
			pause = 0.03;
		}
		wake.wait_for(lock, std::chrono::duration<double>(pause),
			      [&] { return pending || reopen || quitting; });
	}
	lock.unlock();
	serial.write(encode(config, {}));
}
