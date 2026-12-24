#include "follower.hpp"

#include <utility>

namespace {

constexpr int glanceWidth = 160;
constexpr int glanceHeight = 90;
constexpr double shortestPatience = 1;
constexpr double longestPatience = 3;
constexpr double slowestCalibration = 5;
constexpr double longestGuess = 0.25;
constexpr double unseen = 0.3;
constexpr double longestStall = 1;

Position along(const Travel &travel)
{
	return [&travel](double time) { return travel.at(time); };
}

}

void Follower::configure(const Framing &framing)
{
	std::lock_guard lock(mutex);
	steering.configure(framing);
}

void Follower::setLens(const Lens &lens)
{
	std::lock_guard lock(mutex);
	steering.setLens(lens);
}

Lens Follower::lens() const
{
	std::lock_guard lock(mutex);
	return steering.lens();
}

Following Follower::state() const
{
	std::lock_guard lock(mutex);
	return now;
}

void Follower::wake()
{
	if (!now.active()) {
		fresh = true;
		shown = {};
	}
	now.note = Note::None;
}

void Follower::start()
{
	std::lock_guard lock(mutex);
	wake();
	calibration.reset();
	now.calibrating = false;
	if (!now.tracking)
		steering.start();
	now.tracking = true;
}

void Follower::pause()
{
	std::lock_guard lock(mutex);
	calibration.reset();
	now.tracking = now.calibrating = now.stuck = driving = false;
	now.note = Note::None;
}

void Follower::stop()
{
	std::lock_guard lock(mutex);
	calibration.reset();
	now = {};
	shown = {};
	wanted = 0;
	fresh = true;
	driving = false;
}

void Follower::setPicking(bool on)
{
	std::lock_guard lock(mutex);
	if (on)
		wake();
	now.picking = on;
}

bool Follower::pick(float x, float y)
{
	std::lock_guard lock(mutex);
	const int id = Tracker::nearest(shown.people, x, y);
	if (!id)
		return false;
	wanted = id;
	loosen = false;
	calibration.reset();
	if (!now.tracking)
		steering.start();
	now.picking = now.calibrating = false;
	now.tracking = now.locked = true;
	now.note = Note::None;
	return true;
}

void Follower::unlock()
{
	std::lock_guard lock(mutex);
	wanted = 0;
	loosen = true;
	now.picking = now.locked = false;
}

void Follower::calibrate(double time)
{
	std::lock_guard lock(mutex);
	wake();
	calibration.emplace(time);
	now.tracking = now.picking = false;
	now.calibrating = true;
}

std::optional<Learned> Follower::calibrated()
{
	std::lock_guard lock(mutex);
	return std::exchange(learned, {});
}

void Follower::finish()
{
	switch (calibration->state()) {
	case Calibration::State::Done:
		learned = {calibration->lens(), calibration->panReversed(), calibration->tiltReversed()};
		steering.setLens(calibration->lens());
		now.note = Note::Calibrated;
		break;
	case Calibration::State::NoDetail:
		now.note = Note::NoDetail;
		break;
	default:
		now.note = Note::NoMovement;
	}
	calibration.reset();
	now.calibrating = false;
}

bool Follower::look(const Frame &frame, const Eyes &eyes, const Travel &travel)
{
	const Position position = along(travel);
	Glance glance{frame.time, luma(frame, glanceWidth, glanceHeight), {}, false};
	glance.live = before.time > 0 && glance.picture.pixels != before.picture.pixels;
	if (before.live && !glance.live && frame.time - before.time < longestStall) {
		std::lock_guard lock(mutex);
		if (!fresh)
			return false;
	}
	std::vector<Person> found = eyes.people(frame);
	for (const Person &person : found) {
		glance.crowd.push_back(person.head);
		if (person.body)
			glance.crowd.push_back(*person.body);
	}
	std::erase_if(found, [](const Person &person) { return person.score == 0; });

	bool choose, stuck, calibrating;
	{
		std::lock_guard lock(mutex);
		if (std::exchange(fresh, false)) {
			tracker = {};
			before = {};
		}
		if (std::exchange(loosen, false))
			tracker.unlock();
		if (const int id = std::exchange(wanted, 0); id && !tracker.lock(id)) {
			now.tracking = false;
			now.picking = true;
		}
		choose = now.tracking;
		stuck = now.stuck;
		calibrating = now.calibrating;
	}

	Shift shift;
	const double gap = frame.time - before.time;
	const bool steady = before.time > 0 && gap < (calibrating ? slowestCalibration : longestPatience);
	if (steady) {
		std::vector<Box> crowd = before.crowd;
		crowd.insert(crowd.end(), glance.crowd.begin(), glance.crowd.end());
		shift = measureShift(before.picture, glance.picture, crowd);
		if (!shift.measured && !shift.cut) {
			std::lock_guard lock(mutex);
			shift = steering.expected(before.time, frame.time, position);
		}
	}
	tracker.update(frame.time, found, shift, choose, [&](const Box &head) { return eyes.identity(frame, head); });
	const bool elsewhere = stuck && !stuckOn.pixels.empty() && measureShift(stuckOn, glance.picture, glance.crowd).cut;
	if (!stuck || elsewhere)
		stuckOn = {};
	else if (stuckOn.pixels.empty())
		stuckOn = glance.picture;

	std::lock_guard lock(mutex);
	if (fresh || !now.active())
		return true;
	if (elsewhere)
		steering.trust();
	patience = std::clamp(steady ? 3 * gap : 0, shortestPatience, longestPatience);
	if (steady && calibration)
		calibration->observe(shift, before.time, frame.time);
	else if (steady)
		steering.learn(shift, before.time, frame.time, position);

	const Track *target = tracker.target();
	const int id = target ? target->id : 0;
	const bool visible = target && target->seen == frame.time;
	if (id != shown.target)
		steering.release();
	if (id && shown.target && tracker.person() != shown.person)
		steering.changePerson();
	if (visible && target->sighting.top > 0.01f && target->sighting.bottom < 0.99f)
		steering.measure(frame.time, target->sighting.height(), position);
	if (now.tracking && visible)
		steering.aim(frame.time, target->sighting.centreX(), target->sighting.centreY(), position);
	if (now.tracking && (steering.panReversed() || steering.tiltReversed())) {
		now.note = steering.panReversed() ? Note::PanReversed : Note::TiltReversed;
		now.tracking = false;
	}

	now.locked = wanted || (tracker.locked() && !loosen);
	now.visible = visible;
	now.searching = tracker.searching();
	now.recognisable = tracker.recognisable();
	shown = {frame.time, tracker.people(), id, tracker.person()};
	before = std::move(glance);
	return true;
}

std::optional<Motion> Follower::steer(double time, const Travel &travel)
{
	const Position position = along(travel);
	std::lock_guard lock(mutex);
	if (calibration) {
		calibration->advance(time, position);
		if (calibration->state() == Calibration::State::Running) {
			driving = true;
			return calibration->decide(time);
		}
		finish();
	}
	if (now.tracking) {
		if (time - shown.time > patience)
			steering.release();
		driving = true;
		const Motion motion = steering.decide(time, position);
		now.stuck = steering.stuck();
		return motion;
	}
	return std::exchange(driving, false) ? std::optional<Motion>(Motion{}) : std::nullopt;
}

std::vector<Marked> Follower::marks(double time, const Travel &travel) const
{
	std::lock_guard lock(mutex);
	std::vector<Marked> result;
	if (!now.active() || time - shown.time > patience)
		return result;
	const double ahead = std::clamp(time - shown.time, 0.0, longestGuess);
	const Shift shift = steering.expected(shown.time, shown.time + ahead, along(travel));
	const float seconds = static_cast<float>(ahead);
	for (const Track &track : shown.people) {
		if (track.sightings < 2 || shown.time - track.seen > unseen)
			continue;
		const bool target = track.id == (wanted ? wanted : shown.target);
		const Mark kind = target && now.tracking ? Mark::Followed : target || now.picking ? Mark::Choice : Mark::Person;
		result.push_back({track.head.moved(shift.x + track.speedX * seconds, shift.y + track.speedY * seconds), kind});
	}
	return result;
}
