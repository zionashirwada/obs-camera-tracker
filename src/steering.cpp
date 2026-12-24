#include "steering.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr double pull = 2.2;
constexpr double longestGuess = 0.5;
constexpr double dwell = 0.16;

double limited(double from, double to, double most)
{
	return std::clamp(to, from - most, from + most);
}

}

double Steering::Axis::ahead(double now) const
{
	return place + speed * std::clamp(now - seen, 0.0, longestGuess);
}

void Steering::Axis::sight(double time, double bearing)
{
	if (seen < 0 || time - seen > 1) {
		place = bearing;
		speed = 0;
		seen = time;
		return;
	}
	const double elapsed = std::max(0.01, time - seen);
	const double trust = 1 - std::exp(-elapsed / 0.12);
	const double surprise = bearing - (place + speed * elapsed);
	place += speed * elapsed + trust * surprise;
	speed += trust * trust / (2 - trust) * surprise / elapsed;
	seen = time;
}

double Steering::Axis::urgency(double now, double position, double freedom)
{
	const double error = ahead(now) - position;
	const double away = std::abs(error) / freedom;
	const bool walking = std::abs(speed) * 0.8 > freedom;
	if (!moving)
		moving = away > 1;
	else if (away < 0.3 && !walking)
		moving = false;
	return moving ? std::max(away, 0.1) : 0;
}

double Steering::Axis::rate(double now, double position) const
{
	return speed + pull * (ahead(now) - position);
}

void Steering::Axis::learn(double &gain, double moved, double steps)
{
	const double prior = 0.05 / gain;
	if (evidence == 0) {
		evidence = prior * prior;
		agreement = gain * evidence;
	}
	const double keep = std::exp(-std::abs(steps * gain) / 0.4);
	evidence = evidence * keep + steps * steps;
	agreement = agreement * keep + moved * steps;
	travelled = std::min(1.0, travelled + std::abs(steps * gain));
	const double estimate = agreement / evidence;
	if (estimate > 0)
		gain = std::clamp(estimate, 0.0002, 0.05);
}

bool Steering::Axis::reversed() const
{
	return travelled > 0.05 && agreement < 0;
}

void Steering::configure(const Framing &next)
{
	framing = next;
}

void Steering::setLens(const Lens &next)
{
	optics = next;
	pan = {};
	tilt = {};
}

void Steering::aim(double time, double x, double y, const Position &position)
{
	const Motion then = position(time - optics.delay);
	pan.sight(time, then.pan + (x - 0.5) / optics.pan);
	tilt.sight(time, then.tilt + (framing.headHeight - y) / optics.tilt);
}

void Steering::release()
{
	for (Axis *axis : {&pan, &tilt}) {
		axis->seen = -1;
		axis->moving = false;
	}
}

Shift Steering::expected(double before, double after, const Position &position) const
{
	const Motion from = position(before - optics.delay), to = position(after - optics.delay);
	return {static_cast<float>(-(to.pan - from.pan) * optics.pan), static_cast<float>((to.tilt - from.tilt) * optics.tilt),
		false, false};
}

void Steering::learn(const Shift &shift, double before, double after, const Position &position)
{
	if (!shift.measured)
		return;
	const Motion from = position(before - optics.delay), to = position(after - optics.delay);
	const Motion early = position(before - optics.delay - 0.1), late = position(after - optics.delay + 0.1);
	const double panned = to.pan - from.pan, tilted = to.tilt - from.tilt;
	const bool still = early == late;
	if (still && std::abs(shift.x) + std::abs(shift.y) > 0.006f)
		unsteady = after;
	if (after - unsteady < 1)
		return;
	const double wide = after - before;
	const auto steady = [&](double first, double a, double b, double end) {
		const double middle = (b - a) / wide;
		return std::abs(middle) > 1 && std::abs((a - first) / 0.1 - middle) < std::abs(middle) * 0.4 &&
		       std::abs((end - b) / 0.1 - middle) < std::abs(middle) * 0.4;
	};
	if (steady(early.pan, from.pan, to.pan, late.pan))
		pan.learn(optics.pan, -shift.x, panned);
	if (steady(early.tilt, from.tilt, to.tilt, late.tilt))
		tilt.learn(optics.tilt, shift.y, tilted);
}

Motion Steering::decide(double now, const Position &position)
{
	const double elapsed = std::clamp(now - lastTime, 0.0, 0.1);
	lastTime = now;
	const Motion here = position(now);
	const double top = Rig::speeds[std::clamp(framing.topSpeed, 1, 9) - 1];
	const auto urgency = [&](Axis &axis, bool follow, double at, double gain) {
		return follow && axis.seen >= 0 ? axis.urgency(now, at, framing.freedom / gain) : 0;
	};
	const double panNeed = urgency(pan, framing.pan, here.pan, optics.pan);
	const double tiltNeed = urgency(tilt, framing.tilt, here.tilt, optics.tilt);
	Motion want{panNeed > 0 ? std::clamp(pan.rate(now, here.pan), -top, top) : 0,
		    tiltNeed > 0 ? std::clamp(tilt.rate(now, here.tilt), -top, top) : 0};

	if (framing.sketch == Sketch::Original) {
		const double mine = onPan ? panNeed : tiltNeed, other = onPan ? tiltNeed : panNeed;
		if (other > 0 && (mine == 0 || (now - axisSince > dwell && other > mine * 1.25))) {
			onPan = !onPan;
			axisSince = now;
		}
		(onPan ? want.tilt : want.pan) = 0;
	}

	const double gentle = 2500 * elapsed;
	last = {limited(last.pan, want.pan, gentle), limited(last.tilt, want.tilt, gentle)};
	if (framing.sketch == Sketch::Original)
		(onPan ? last.tilt : last.pan) = 0;
	const auto usable = [](double rate) { return std::abs(rate) < Rig::speeds[0] * 0.6 ? 0 : rate; };
	return {usable(last.pan), usable(last.tilt)};
}

double Calibration::duration() const
{
	return size < 2 ? 0.25 : 0.5;
}

Motion Calibration::decide(double now)
{
	static constexpr int speeds[] = {2, 4, 6, 7};
	if (progress != State::Running || now - legStart > duration())
		return {};
	const double rate = direction * Rig::speeds[speeds[size]];
	return axis == 0 ? Motion{rate, 0} : Motion{0, rate};
}

void Calibration::observe(const Shift &shift, double before, double after)
{
	if (before < start)
		return;
	if (shift.measured)
		samples.push_back({before, after, axis == 0 ? -shift.x : shift.y});
	else
		missing++;
}

Calibration::Fit Calibration::fit(const Position &position) const
{
	Fit best{0, 0, 1e9};
	for (double delay = 0; delay < 0.8; delay += 0.01) {
		double both = 0, steps = 0, moves = 0;
		for (const Sample &sample : samples) {
			const Motion from = position(sample.before - delay), to = position(sample.after - delay);
			const double travelled = axis == 0 ? to.pan - from.pan : to.tilt - from.tilt;
			both += sample.moved * travelled;
			steps += travelled * travelled;
			moves += sample.moved * sample.moved;
		}
		if (steps == 0 || moves == 0)
			continue;
		const double gain = both / steps;
		const double error = (moves - gain * both) / moves;
		if (error < best.error)
			best = {gain, delay, error};
	}
	return best;
}

void Calibration::finishLeg(double now, const Position &position)
{
	if (progress != State::Running || now - legStart < duration() + settle)
		return;
	if (missing > static_cast<int>(samples.size())) {
		progress = State::NoDetail;
		return;
	}
	legStart = now;
	if (direction > 0) {
		direction = -1;
		return;
	}
	direction = 1;

	double moved = 0;
	for (const Sample &sample : samples)
		moved += std::abs(sample.moved);
	const Fit found = fit(position);
	const bool clear = moved > 0.05 && found.error < 0.35;
	samples.clear();
	missing = 0;
	if (!clear) {
		if (++size > 3)
			progress = State::NoMovement;
		return;
	}
	(axis == 0 ? result.pan : result.tilt) = std::abs(found.gain);
	reversed[axis] = found.gain < 0;
	delays[axis] = found.delay;
	size = 0;
	if (++axis == 2) {
		result.delay = (delays[0] + delays[1]) / 2;
		progress = State::Done;
	}
}
