#include "steering.hpp"

#include <algorithm>
#include <cmath>

namespace {

constexpr double pull = 2.2;
constexpr double longestGuess = 0.5;
constexpr double dwell = 0.16;
constexpr double quickestStart = 1.2;
constexpr double quickestStop = 4;
constexpr double carefulSpeed = 0.2;
constexpr double mostPerPicture = 0.2;
constexpr double noise = 0.001;
constexpr double leastGain = 0.0001;
constexpr double mostGain = 0.05;
constexpr double sameSize = 0.15;
constexpr double latest = 0.5;
constexpr double longestLeash = 0.15;
constexpr double leastReaction = 0.0125;
constexpr double blindTrust = 40;
constexpr float stirring = 0.0005f;
constexpr double slowest = Rig::speeds[0];

double toward(double from, double to, double up, double down)
{
	const bool slowing = std::abs(to) < std::abs(from) || from * to < 0;
	const double most = slowing ? down : up;
	return std::clamp(to, from - most, from + most);
}

bool unmoved(float due, float moved)
{
	return std::abs(due) > 0.004f && std::abs(moved) < std::abs(due) / 20;
}

double believable(double belief, double seen, double steps, double unproven)
{
	if (seen >= belief || steps <= unproven)
		return std::max(seen, belief);
	return std::min(belief, seen * steps / (steps - unproven));
}

}

void Response::add(const Shift &shift, double before, double after)
{
	samples.push_back({before, after, -shift.x, shift.y});
	if (samples.size() > 150)
		samples.pop_front();
}

void Response::forget(double before)
{
	while (!samples.empty() && samples.front().after < before)
		samples.pop_front();
}

Response::Fit Response::fit(const Position &position, const Lens &belief, double certainty) const
{
	Fit best{belief, 0, 0, 1e300, {}};
	const double panBase = std::pow(certainty / belief.pan, 2), tiltBase = std::pow(certainty / belief.tilt, 2);
	for (double delay = 0.04; delay < 0.7; delay += 0.01) {
		double panSteps = panBase, panBoth = panBase * belief.pan;
		double tiltSteps = tiltBase, tiltBoth = tiltBase * belief.tilt;
		double moves = panBoth * belief.pan + tiltBoth * belief.tilt;
		double panSeen = 0, tiltSeen = 0, seen = 0;
		Motion steps;
		for (auto sample = samples.rbegin(); sample != samples.rend() && seen < 1.2; ++sample) {
			const Motion from = position(sample->before - delay), to = position(sample->after - delay);
			const double panned = to.pan - from.pan, tilted = to.tilt - from.tilt;
			const double weight = std::exp(-seen / 0.4);
			panSteps += weight * panned * panned;
			panBoth += weight * panned * sample->pan;
			tiltSteps += weight * tilted * tilted;
			tiltBoth += weight * tilted * sample->tilt;
			moves += weight * (sample->pan * sample->pan + sample->tilt * sample->tilt);
			panSeen += std::abs(sample->pan);
			tiltSeen += std::abs(sample->tilt);
			seen += std::abs(sample->pan) + std::abs(sample->tilt);
			steps.pan += std::abs(panned);
			steps.tilt += std::abs(tilted);
		}
		const double panGain = panSteps > 0 ? panBoth / panSteps : 0, tiltGain = tiltSteps > 0 ? tiltBoth / tiltSteps : 0;
		const double surprise = std::pow((delay - belief.delay) / 0.08, 2) * noise * noise;
		const double error = moves - panGain * panBoth - tiltGain * tiltBoth;
		if (error + surprise < best.error)
			best = {{panGain, tiltGain, delay}, panSeen, tiltSeen, error + surprise, steps};
	}
	return best;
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

void Steering::Axis::rescale(double position, double ratio)
{
	place = position + (place - position) * ratio;
}

double Steering::Axis::urgency(double now, double position, double freedom)
{
	const double away = std::abs(ahead(now) - position) / freedom;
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

void Steering::Evidence::weigh(bool backwards, float moved, float foreseen)
{
	if (!backwards) {
		*this = {};
	} else if (moved * foreseen < 0 && std::abs(foreseen) > stirring) {
		pictures++;
		widths += std::abs(moved);
	}
}

void Steering::Leash::weigh(float due, float moved, bool blind)
{
	told += blind ? due / blindTrust : due;
	shown += blind ? 0 : moved;
	if (std::abs(shown) > leastReaction)
		*this = {};
}

bool Steering::Leash::taut() const
{
	return std::abs(told) > longestLeash;
}

void Steering::configure(const Framing &next)
{
	framing = next;
}

void Steering::setLens(const Lens &next)
{
	learned = optics = next;
	response.clear();
	start();
}

void Steering::start()
{
	release();
	moved = measured = 0;
	againstPan = againstTilt = {};
	holding = false;
	trust();
	last = {};
}

void Steering::measure(double time, double headHeight, const Position &position)
{
	head = head > 0 ? head + (headHeight - head) * (1 - std::exp((headSeen - time) / 0.3)) : headHeight;
	headSeen = time;
	if (learned.head == 0)
		learned.head = head;
	Lens next = learned;
	const double zoomed = std::max(1.0, head / learned.head);
	next.pan *= zoomed;
	next.tilt *= zoomed;
	if (std::abs(std::log(next.pan / optics.pan)) > sameSize)
		adopt(next, time, position);
}

void Steering::adopt(const Lens &next, double time, const Position &position)
{
	const Lens old = optics;
	optics = next;
	optics.pan = std::clamp(next.pan, leastGain, mostGain);
	optics.tilt = std::clamp(next.tilt, leastGain, mostGain);
	const Motion here = position(time - optics.delay);
	pan.rescale(here.pan, old.pan / optics.pan);
	tilt.rescale(here.tilt, old.tilt / optics.tilt);
}

void Steering::aim(double time, double x, double y, const Position &position)
{
	const Motion then = position(time - optics.delay);
	pan.sight(time, then.pan + (x - 0.5) / optics.pan);
	tilt.sight(time, then.tilt + (framing.headHeight - y) / optics.tilt);
	if (blind && std::abs(x - 0.5) < framing.freedom)
		panLeash = {};
	if (blind && std::abs(y - framing.headHeight) < framing.freedom)
		tiltLeash = {};
}

void Steering::changePerson()
{
	learned = optics;
	learned.head = 0;
}

void Steering::release()
{
	head = 0;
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
	rhythm = after - before;
	blind = !shift.measured;
	const Shift due = expected(before, after, position);
	panLeash.weigh(due.x, shift.x, blind);
	tiltLeash.weigh(due.y, shift.y, blind);
	if (blind || panLeash.taut() || tiltLeash.taut())
		return;
	const bool still = position(before - 0.7) == position(after);
	if (still) {
		if (std::abs(shift.x) + std::abs(shift.y) > 0.006f)
			unsteady = after;
		return;
	}
	if (after - unsteady < 1)
		return;
	if (unmoved(due.x, shift.x) || unmoved(due.y, shift.y))
		return;
	response.add(shift, before, after);
	response.forget(after - 6);
	const Response::Fit found = response.fit(position, optics, 0.01);
	const bool seePan = found.panSeen > 0.02, seeTilt = found.tiltSeen > 0.02;
	measured = std::max(found.panSeen, found.tiltSeen);
	againstPan.weigh(seePan && found.lens.pan < 0, shift.x, due.x);
	againstTilt.weigh(seeTilt && found.lens.tilt < 0, shift.y, due.y);
	if (!seePan && !seeTilt)
		return;
	const Motion told = position(after - found.lens.delay), proven = position(after - found.lens.delay - latest);
	Lens next = optics;
	if (seePan && found.lens.pan > 0)
		next.pan = believable(optics.pan, found.lens.pan, found.steps.pan, std::abs(told.pan - proven.pan));
	if (seeTilt && found.lens.tilt > 0)
		next.tilt = believable(optics.tilt, found.lens.tilt, found.steps.tilt, std::abs(told.tilt - proven.tilt));
	next.delay += 0.3 * (found.lens.delay - optics.delay);
	adopt(next, after, position);
	learned = optics;
	learned.head = head;
}

Motion Steering::decide(double now, const Position &position)
{
	const double elapsed = std::clamp(now - lastTime, 0.0, 0.1);
	lastTime = now;
	const Motion here = position(now);
	holding = false;
	const auto urgency = [&](Axis &axis, const Leash &leash, int way, bool follow, double at, double gain) {
		const double need = follow && axis.seen >= 0 ? axis.urgency(now, at, framing.freedom / gain) : 0;
		if (need == 0 || !leash.taut() || leash.told * way * axis.rate(now, at) < 0)
			return need;
		holding = true;
		return 0.0;
	};
	const double panNeed = urgency(pan, panLeash, -1, framing.pan, here.pan, optics.pan);
	const double tiltNeed = urgency(tilt, tiltLeash, 1, framing.tilt, here.tilt, optics.tilt);

	moved += here == position(now - elapsed) ? 0 : elapsed;
	const bool careful = measured < 0.02 && moved < 1;
	const double top = Rig::speeds[std::clamp(framing.topSpeed, 1, 9) - 1];
	const auto rate = [&](const Axis &axis, double need, double at, double gain) {
		if (need <= 0)
			return 0.0;
		const double widths = std::min(careful ? carefulSpeed : 1e9, mostPerPicture / std::max(rhythm, 0.01));
		const double most = std::max(slowest, std::min(top, widths / gain));
		const double ideal = std::clamp(axis.rate(now, at), -most, most);
		return std::abs(ideal) < slowest ? std::copysign(slowest, axis.ahead(now) - at) : ideal;
	};
	Motion want{rate(pan, panNeed, here.pan, optics.pan), rate(tilt, tiltNeed, here.tilt, optics.tilt)};

	if (framing.sketch == Sketch::Original) {
		const double mine = onPan ? panNeed : tiltNeed, other = onPan ? tiltNeed : panNeed;
		if (other > 0 && (mine == 0 || (now - axisSince > dwell && other > mine * 1.25))) {
			onPan = !onPan;
			axisSince = now;
		}
		(onPan ? want.tilt : want.pan) = 0;
	}

	const auto ease = [&](double from, double to, double gain) {
		if (std::abs(from) < slowest && to != 0)
			from = std::copysign(slowest, to);
		return toward(from, to, elapsed * quickestStart / gain, elapsed * quickestStop / gain);
	};
	last = {ease(last.pan, want.pan, optics.pan), ease(last.tilt, want.tilt, optics.tilt)};
	if (framing.sketch == Sketch::Original)
		(onPan ? last.tilt : last.pan) = 0;
	const auto usable = [](double value) { return std::abs(value) < slowest * 0.8 ? 0 : value; };
	return {usable(last.pan), usable(last.tilt)};
}

double Calibration::rate() const
{
	static constexpr int speeds[] = {2, 4, 6, 7};
	return Rig::speeds[speeds[size]];
}

Motion Calibration::decide(double now) const
{
	if (progress != State::Running || legStart < 0 || now - legStart > duration())
		return {};
	return axis == 0 ? Motion{direction * rate(), 0} : Motion{0, direction * rate()};
}

void Calibration::observe(const Shift &shift, double before, double after)
{
	pause = std::max(shortestPause, 0.2 + 1.7 * (after - before));
	if (before < start)
		return;
	if (shift.measured)
		response.add(shift, before, after);
	else
		missing++;
}

void Calibration::advance(double now, const Position &position)
{
	if (progress != State::Running)
		return;
	if (legStart < 0) {
		if (pause > 0)
			legStart = now;
		else if (now - start > longestWait)
			progress = State::NoDetail;
		return;
	}
	if (now - legStart < duration() + pause)
		return;
	legStart = now;
	direction = -direction;
	if (direction < 0)
		return;

	if (missing > static_cast<int>(response.size())) {
		progress = State::NoDetail;
		return;
	}
	const Response::Fit found = response.fit(position, result, 0);
	const double seen = axis == 0 ? found.panSeen : found.tiltSeen;
	const double told = axis == 0 ? found.steps.pan : found.steps.tilt;
	response.clear();
	missing = 0;
	if (told < 0.9 * duration() * rate()) {
		if (++repeats > 3)
			progress = State::NoMovement;
		return;
	}
	if (seen < 0.08) {
		if (++size > 3)
			progress = State::NoMovement;
		return;
	}
	const double gain = axis == 0 ? found.lens.pan : found.lens.tilt;
	(axis == 0 ? result.pan : result.tilt) = std::abs(gain);
	reversed[axis] = gain < 0;
	delays[axis] = found.lens.delay;
	size = 0;
	if (++axis == 2) {
		result.delay = (delays[0] + delays[1]) / 2;
		progress = State::Done;
	}
}
