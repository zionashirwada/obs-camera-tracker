#include "../src/follower.hpp"
#include "check.hpp"
#include "sketch.hpp"

#include <cmath>
#include <map>
#include <optional>
#include <random>

struct Actor {
	int name;
	std::function<double(double)> x;
	std::function<double(double)> y = [](double) { return 0.0; };
	double from = 0;
	double until = 1e9;
	double size = 1;

	bool there(double time) const { return time >= from && time < until; }
};

class Studio {
public:
	Follower follower;
	std::vector<Actor> actors;
	Framing framing;
	double panGain = 0.002;
	double tiltGain = 0.0036;
	double delay = 0.2;
	double frameEvery = 0.066;
	double thinking = 0.03;
	bool panBackwards = false;
	double furthest = 1e9;
	bool pictures = true;
	bool plugged = true;
	int scenery = 0;
	bool plain = false;
	std::function<double(double)> zoom = [](double) { return 1.0; };
	std::function<double(double)> shows = [](double at) { return at; };
	std::optional<std::pair<double, double>> otherCamera;
	double time = 5;
	int commands = 0;

	Studio() { follower.configure(framing); }

	void run(double seconds)
	{
		for (const double end = time + seconds; time < end; time += 0.005) {
			rig.advance(time);
			rig.pan = std::min(rig.pan, furthest);
			history.push_back({rig.pan, rig.tilt});
			if (pictures && time >= nextFrame) {
				waiting.push_back(render());
				nextFrame = time + frameEvery;
			}
			if (!waiting.empty() && time >= waiting.front().time + thinking) {
				if (follower.state().active())
					follower.look(waiting.front(), eyes, believed);
				waiting.erase(waiting.begin());
			}
			if (time >= nextDecision) {
				if (const auto motion = follower.steer(time, believed))
					command(*motion);
				nextDecision = time + 0.033;
			}
		}
	}

	double offCentre(int name) const
	{
		const Actor &actor = *std::find_if(actors.begin(), actors.end(), [&](const Actor &a) { return a.name == name; });
		return (actor.x(time) - rig.pan * panGain) * zoom(time);
	}

	bool still(double seconds)
	{
		const double pan = rig.pan, tilt = rig.tilt;
		run(seconds);
		return pan == rig.pan && tilt == rig.tilt;
	}

	std::pair<float, float> screen(int name) const
	{
		const Actor &actor = *std::find_if(actors.begin(), actors.end(), [&](const Actor &a) { return a.name == name; });
		const Box head = place(actor, time);
		return {head.centreX(), head.centreY()};
	}

	SketchEmulator rig;
	Travel believed;

private:
	static constexpr int width = 320;
	static constexpr int height = 180;

	std::pair<double, double> pointing(double at) const
	{
		if (otherCamera)
			return *otherCamera;
		const size_t index = static_cast<size_t>(std::clamp((at - 5) / 0.005, 0.0, history.size() - 1.0));
		return {history[index].first * panGain, -history[index].second * tiltGain};
	}

	Box place(const Actor &actor, double taken) const
	{
		const double at = shows(taken) - delay;
		const auto [pan, tilt] = pointing(at);
		const double wide = zoom(at);
		const double x = 0.5 + wide * (actor.x(at) - pan), y = 0.5 + wide * (actor.y(at) - 0.1 - tilt);
		const double across = 0.03 * wide * actor.size, down = 0.07 * wide * actor.size;
		return {static_cast<float>(x - across), static_cast<float>(y - down), static_cast<float>(x + across),
			static_cast<float>(y + down)};
	}

	static const std::vector<float> &wall(int scenery)
	{
		static std::map<int, std::vector<float>> walls;
		std::vector<float> &wall = walls[scenery];
		if (wall.empty()) {
			wall.assign(wallWidth * wallHeight, 90);
			std::mt19937 random(40 + scenery);
			for (int size = 6; size < 90; size = size * 3 / 2) {
				std::uniform_int_distribution<int> across(-size, wallWidth), down(-size, wallHeight);
				std::normal_distribution<float> tone(0, 14);
				for (int i = 0; i < 160000 / (size * size); i++) {
					const int left = across(random), top = down(random);
					const float add = tone(random);
					for (int y = std::max(0, top); y < std::min(wallHeight, top + size); y++)
						for (int x = std::max(0, left); x < std::min(wallWidth, left + size); x++)
							wall[static_cast<size_t>(y) * wallWidth + x] += add;
				}
			}
		}
		return wall;
	}

	Frame render()
	{
		Frame frame{width, height, time, std::vector<uint8_t>(width * height * 4)};
		const double at = shows(time) - delay;
		const auto [pan, tilt] = pointing(at);
		const double wide = zoom(at);
		const double left = wallWidth / 2.0 + (pan - 0.5 / wide) * width, top = wallHeight / 2.0 + (tilt - 0.5 / wide) * height;
		const std::vector<float> &from = wall(otherCamera ? 2 : scenery);
		std::vector<Box> bodies;
		for (const Actor &actor : actors)
			if (actor.there(at) && !scenery) {
				const Box head = place(actor, time);
				bodies.push_back(head);
				bodies.push_back({head.left - 0.05f, head.bottom, head.right + 0.05f, 1});
			}
		std::uniform_real_distribution<float> grain(-3, 3);
		std::mt19937 noise(static_cast<unsigned>(at * 10000));
		for (int y = 0; y < height; y++)
			for (int x = 0; x < width; x++) {
				const double wx = std::clamp(left + x / wide, 0.0, wallWidth - 2.0), wy = std::clamp(top + y / wide, 0.0, wallHeight - 2.0);
				const int ix = static_cast<int>(wx), iy = static_cast<int>(wy);
				const float right = static_cast<float>(wx - ix), low = static_cast<float>(wy - iy);
				const float *corner = &from[static_cast<size_t>(iy) * wallWidth + ix];
				float value = (corner[0] * (1 - right) + corner[1] * right) * (1 - low) +
					      (corner[wallWidth] * (1 - right) + corner[wallWidth + 1] * right) * low;
				if (plain)
					value = 90;
				for (const Box &body : bodies)
					if (body.contains((x + 0.5f) / width, (y + 0.5f) / height))
						value = 200;
				const auto level = static_cast<uint8_t>(std::clamp(value + grain(noise), 0.f, 255.f));
				uint8_t *to = &frame.bgra[(static_cast<size_t>(y) * width + x) * 4];
				to[0] = to[1] = to[2] = level;
				to[3] = 255;
			}
		return frame;
	}

	void command(const Motion &motion)
	{
		commands++;
		if (!plugged)
			return;
		const RigConfig config{"", framing.sketch, panBackwards, false};
		const Motion real = Rig::achievable(framing.sketch, motion.pan, motion.tilt, 9);
		if (!(real == believed.rate()) || time - sent >= Rig::resend) {
			for (const char byte : Rig::encode(config, real))
				rig.receive(byte, time + 0.004);
			sent = time;
		}
		believed.change(real, time);
	}

	static constexpr int wallWidth = 1600;
	static constexpr int wallHeight = 700;

	const Eyes eyes{[this](const Frame &frame) {
				std::vector<Person> found;
				std::normal_distribution<float> jitter(0, 0.002f);
				for (const Actor &actor : actors) {
					const Box head = place(actor, frame.time).moved(jitter(random), jitter(random));
					const Box body = {head.left - 0.05f, head.top, head.right + 0.05f, 1};
					if (!actor.there(shows(frame.time) - delay) || scenery)
						continue;
					if (Box{0, 0, 1, 1}.contains(head.centreX(), head.centreY()))
						found.push_back({head, 0.9f, head, body});
					else if (body.shared({0, 0, 1, 1}) > 0.02f)
						found.push_back({{}, 0, {}, body});
				}
				return found;
			},
			[this](const Frame &frame, const Box &box) -> std::optional<Identity> {
				for (const Actor &actor : actors)
					if (place(actor, frame.time).overlap(box) > 0.6f) {
						Identity identity{};
						identity[actor.name] = 1;
						return identity;
					}
				return {};
			}};

	std::vector<std::pair<double, double>> history;
	std::vector<Frame> waiting;
	std::mt19937 random{3};
	double nextFrame = 5;
	double nextDecision = 5;
	double sent = 0;
};

static Actor standing(int name, double x)
{
	return {name, [x](double) { return x; }};
}

static void bringsThePersonToTheMiddle()
{
	for (const double gain : {0.001, 0.002, 0.005}) {
		Studio s;
		s.panGain = gain;
		s.tiltGain = gain * 1.8;
		s.actors = {standing(1, 0.32)};
		s.run(1);
		CHECK(s.commands == 0 && !s.follower.state().active());
		s.follower.start();
		s.run(6);
		CHECK(std::abs(s.offCentre(1)) < 0.12);
		CHECK(s.still(2));
		CHECK(s.follower.state().visible);
		CHECK(std::abs(s.follower.lens().pan / gain - 1) < 0.1);
	}
}

static void keepsUpWithSomeoneWalking()
{
	Studio s;
	s.actors = {{1, [](double time) { return 0.9 * std::sin((time - 5) * 0.35); }}};
	s.follower.start();
	double worst = 0, boxError = 0;
	int boxes = 0;
	for (int i = 0; i < 280; i++) {
		s.run(0.071);
		worst = std::max(worst, std::abs(s.offCentre(1)));
		for (const Marked &mark : s.follower.marks(s.time, s.believed)) {
			boxError += std::abs(mark.head.centreX() - s.screen(1).first);
			boxes++;
		}
	}
	CHECK(worst < 0.3);
	CHECK(boxes > 260);
	CHECK(boxError / boxes < 0.004);
}

static void keepsUpWhenTheVideoStutters()
{
	Studio s;
	s.shows = [](double time) { return time - std::max(0.0, std::fmod(time - 5, 1.3) - 0.8); };
	s.actors = {{1, [](double time) { return 0.6 * std::sin((time - 5) * 0.4); }}};
	s.follower.start();
	s.run(1);
	for (int i = 0; i < 600; i++) {
		s.run(0.05);
		CHECK(s.follower.state().visible && !s.follower.state().stuck);
		CHECK(std::abs(s.offCentre(1)) < 0.25);
	}
	CHECK(std::abs(s.follower.lens().pan / s.panGain - 1) < 0.15);
}

static void startsGentlyWhenTheArduinoComesLater()
{
	Studio s;
	s.plugged = false;
	s.actors = {standing(1, 0.35)};
	s.follower.start();
	s.run(6);
	for (int i = 0; i < 30; i++) {
		s.run(0.07);
		const auto marks = s.follower.marks(s.time, s.believed);
		CHECK(marks.size() == 1 && std::abs(marks[0].head.centreX() - s.screen(1).first) < 0.01);
	}
	CHECK(!s.follower.state().stuck);
	s.plugged = true;
	s.run(0.5);
	CHECK(s.rig.pan > 0 && s.rig.pan * s.panGain < 0.13);
	s.run(6);
	CHECK(std::abs(s.offCentre(1)) < 0.12);
}

static void followsWhoeverIsClicked()
{
	Studio s;
	s.actors = {standing(1, -0.05), standing(2, 0.3)};
	s.follower.setPicking(true);
	s.run(0.6);
	CHECK(s.commands == 0);
	auto marks = s.follower.marks(s.time, s.believed);
	CHECK(marks.size() == 2 && marks[0].kind == Mark::Choice && marks[1].kind == Mark::Choice);
	CHECK(!s.follower.pick(0.05f, 0.1f) && s.follower.state().picking);

	const auto [x, y] = s.screen(2);
	CHECK(s.follower.pick(x, y));
	CHECK(s.follower.state().tracking && s.follower.state().locked && !s.follower.state().picking);
	s.run(5);
	CHECK(std::abs(s.offCentre(2)) < 0.12);
	marks = s.follower.marks(s.time, s.believed);
	const auto followed = std::find_if(marks.begin(), marks.end(), [](const Marked &m) { return m.kind == Mark::Followed; });
	CHECK(followed != marks.end() && std::abs(followed->head.centreX() - s.screen(2).first) < 0.02);
	CHECK(std::count_if(marks.begin(), marks.end(), [](const Marked &m) { return m.kind == Mark::Followed; }) == 1);
}

static void waitsForTheLockedPerson()
{
	Studio s;
	s.actors = {standing(1, -0.1), standing(2, 0.25)};
	s.follower.setPicking(true);
	s.run(0.5);
	const auto [x, y] = s.screen(1);
	CHECK(s.follower.pick(x, y));
	s.run(3);

	s.actors[0].until = s.time;
	s.run(2.5);
	CHECK(s.still(6));
	CHECK(s.follower.state().searching && s.follower.state().locked && !s.follower.state().visible);

	s.actors[0].from = s.time;
	s.actors[0].until = 1e9;
	s.actors[0].x = [](double) { return -0.4; };
	s.run(5);
	CHECK(s.follower.state().visible && std::abs(s.offCentre(1)) < 0.12);
}

static void staysCalmWhenTheLensIsZoomedInFrontOfAPlainWall()
{
	Studio s;
	s.plain = true;
	s.delay = 0.35;
	double lens = 1, place = 0.1;
	s.zoom = [&](double) { return lens; };
	s.actors = {{1, [&](double) { return place; }}, standing(2, 0.04)};
	s.actors[1].size = 0.35;
	const auto glide = [&](double &value, double to) {
		const double from = value;
		for (int step = 1; step <= 40; step++) {
			value = from + (to - from) * step / 40;
			s.run(0.05);
		}
	};
	const auto settles = [&](int name) {
		s.run(4);
		return std::abs(s.offCentre(name)) < 0.15 && s.still(2);
	};
	s.follower.start();
	CHECK(settles(1));
	glide(s.actors[0].size, 0.25);
	place = 0.4;
	CHECK(settles(1));
	glide(s.actors[0].size, 1);
	glide(lens, 3);
	glide(place, 0.15);
	CHECK(settles(1));
	const auto [x, y] = s.screen(2);
	CHECK(s.follower.pick(x, y));
	CHECK(settles(2));
	CHECK(std::abs(s.follower.lens().pan / (s.panGain * lens) - 1) < 0.4);
}

static void copesWithASlowComputer()
{
	Studio s;
	s.thinking = 0.55;
	s.frameEvery = 0.85;
	s.actors = {{1, [](double time) { return 0.25 + 0.06 * std::max(0.0, time - 12); }}};
	s.follower.start();
	s.run(10);
	CHECK(std::abs(s.offCentre(1)) < 0.13);
	int without = 0;
	for (int i = 0; i < 100; i++) {
		s.run(0.13);
		without += s.follower.marks(s.time, s.believed).empty();
		CHECK(std::abs(s.offCentre(1)) < 0.3);
	}
	CHECK(without == 0);
	s.pictures = false;
	s.run(4);
	CHECK(s.still(3));
}

static void goesOnlyWhereThePersonWasLastSeen()
{
	for (const double walk : {0.0, 0.25}) {
		Studio s;
		s.actors = {{1, [walk](double time) { return 0.3 + walk * (time - 5); }}};
		s.follower.start();
		s.run(walk > 0 ? 3 : 0.8);
		CHECK(s.believed.rate().moving());
		const double last = s.actors[0].x(s.time);
		s.actors[0].until = s.time;
		s.run(4);
		CHECK(std::abs(last - s.rig.pan * s.panGain) < 0.12 + walk / 2);
		CHECK(s.still(2));
	}
}

static void holdsStillWhenThePictureIsSwitched()
{
	Studio s;
	s.actors = {{1, [](double time) { return 0.1 + 0.22 * (time - 5); }}};
	s.follower.start();
	s.run(3);
	CHECK(s.believed.rate().moving());
	s.scenery = 1;
	s.run(0.4);
	CHECK(s.still(3));
	CHECK(!s.follower.state().visible);
}

static void turnsOnlyALittleWhenAnotherCameraIsShown()
{
	for (const bool plain : {false, true}) {
		Studio s;
		s.actors = {standing(1, 0.2)};
		s.follower.start();
		s.run(6);
		const double learned = s.follower.lens().pan, from = s.rig.pan;
		s.plain = plain;
		s.otherCamera = {{-0.1, 0}};
		s.run(40);
		CHECK(s.follower.state().tracking && s.follower.state().stuck);
		CHECK(std::abs(s.rig.pan - from) * s.panGain < (plain ? 8 : 0.45));
		CHECK(s.still(5));
		CHECK(std::abs(s.follower.lens().pan / learned - 1) < 0.05);

		s.plain = false;
		s.otherCamera = {};
		s.actors = {standing(1, s.rig.pan * s.panGain + 0.3)};
		s.run(6);
		CHECK(!s.follower.state().stuck && s.follower.state().visible && std::abs(s.offCentre(1)) < 0.12);
	}
}

static void goesBackFromTheEndOfItsTravel()
{
	Studio s;
	s.furthest = 60;
	double place = 0.3;
	s.actors = {{1, [&](double) { return place; }}};
	s.follower.start();
	s.run(12);
	CHECK(s.rig.pan == s.furthest && s.follower.state().stuck);
	CHECK(s.follower.state().tracking && std::abs(s.follower.lens().pan / s.panGain - 1) < 0.2);
	for (; place > -0.1; place -= 0.01)
		s.run(0.05);
	s.run(6);
	CHECK(!s.follower.state().stuck && std::abs(s.offCentre(1)) < 0.12);
}

static void followsLongWalksInFrontOfAPlainWall()
{
	for (const auto &[speed, widths] : {std::pair(0.3, 9.0), std::pair(0.6, 5.0)}) {
		Studio s;
		s.plain = true;
		const auto walked = [speed = speed](double time) { return time < 2 ? speed * time * time / 4 : speed * (time - 1); };
		s.actors = {{1, [&, widths = widths](double time) { return 0.3 + std::min(widths, walked(std::max(0.0, time - 10))); }}};
		s.follower.start();
		s.run(5);
		while (s.actors[0].x(s.time) < widths + 0.3) {
			s.run(0.1);
			CHECK(!s.follower.state().stuck && std::abs(s.offCentre(1)) < 0.3);
		}
	}
}

static void stopsWhenPicturesStop()
{
	Studio s;
	s.actors = {{1, [](double time) { return 0.22 * (time - 5); }}};
	s.follower.start();
	s.run(4);
	CHECK(s.believed.rate().moving());
	s.pictures = false;
	s.run(1.5);
	CHECK(s.still(3));
}

static void stopAndPauseGiveUpTheCamera()
{
	Studio s;
	s.actors = {{1, [](double time) { return 0.22 * (time - 5); }}};
	s.follower.setPicking(true);
	s.run(0.5);
	const auto [x, y] = s.screen(1);
	CHECK(s.follower.pick(x, y));
	s.run(3);
	CHECK(s.believed.rate().moving());

	s.follower.pause();
	const int before = s.commands;
	s.run(1);
	CHECK(s.commands == before);
	CHECK(s.follower.state().locked && !s.follower.state().tracking && s.follower.state().visible);
	s.follower.start();
	s.run(1);
	CHECK(s.commands > before && s.follower.state().locked);

	s.follower.setPicking(true);
	s.follower.stop();
	CHECK(!s.follower.state().active());
	const int after = s.commands;
	s.run(1);
	CHECK(s.commands == after && !s.follower.state().active());
	CHECK(s.follower.marks(s.time, s.believed).empty());
}

static void unlockingKeepsFollowingTheSamePerson()
{
	Studio s;
	s.actors = {standing(1, 0.0), standing(2, 0.3)};
	s.follower.setPicking(true);
	s.run(0.5);
	const auto [x, y] = s.screen(2);
	CHECK(s.follower.pick(x, y));
	s.run(4);
	s.follower.unlock();
	s.run(2);
	CHECK(!s.follower.state().locked && s.follower.state().tracking && std::abs(s.offCentre(2)) < 0.12);
	s.actors[1].until = s.time;
	s.run(8);
	CHECK(std::abs(s.offCentre(1)) < 0.12);
}

static void refusesAMotorThatTurnsTheWrongWay()
{
	Studio s;
	s.panBackwards = true;
	s.actors = {standing(1, 0.3)};
	s.follower.start();
	s.run(4);
	CHECK(s.follower.state().note == Note::PanReversed && !s.follower.state().tracking);
	CHECK(s.still(1));
	CHECK(std::abs(s.rig.pan * s.panGain) < 0.25);
}

static void calibratesFromThePicture()
{
	for (const double gain : {0.001, 0.003}) {
		Studio s;
		s.panGain = gain;
		s.tiltGain = gain * 1.8;
		s.panBackwards = gain > 0.002;
		s.actors = {standing(1, 0.1)};
		s.follower.calibrate(s.time);
		CHECK(!s.follower.calibrated());
		s.run(16);
		CHECK(!s.follower.state().active() && s.follower.state().note == Note::Calibrated);
		const auto learned = s.follower.calibrated();
		CHECK(learned && learned->flipPan == s.panBackwards && !learned->flipTilt);
		CHECK(std::abs(learned->lens.pan / gain - 1) < 0.06 && std::abs(learned->lens.tilt / s.tiltGain - 1) < 0.06);
		CHECK(std::abs(learned->lens.delay - s.delay) < 0.05);
		CHECK(!s.follower.calibrated());
		CHECK(std::abs(s.rig.pan * gain) < 0.05 && std::abs(s.rig.tilt * s.tiltGain) < 0.05);
	}

	for (const double look : {1.2, 2.2, 3.0})
		for (const double wait : {0.3, 0.7, 1.0, 1.4}) {
			Studio slow;
			slow.thinking = look;
			slow.frameEvery = look * 1.5;
			slow.run(wait);
			slow.follower.calibrate(slow.time);
			slow.run(look * 35);
			const auto learned = slow.follower.calibrated();
			CHECK(learned && std::abs(learned->lens.pan / slow.panGain - 1) < 0.06);
			CHECK(std::abs(learned->lens.tilt / slow.tiltGain - 1) < 0.06);
		}

	Studio zoomed;
	zoomed.panGain = 0.03;
	zoomed.thinking = 1.2;
	zoomed.frameEvery = 1.8;
	zoomed.follower.calibrate(zoomed.time);
	while (zoomed.follower.state().calibrating && zoomed.time < 100) {
		zoomed.run(0.1);
		CHECK(std::abs(zoomed.rig.pan) < 40);
	}
	CHECK(zoomed.follower.state().note == Note::NoMovement);

	Studio blind;
	blind.pictures = false;
	blind.follower.calibrate(blind.time);
	for (int second = 0; second < 65; second++)
		CHECK(blind.still(1));
	CHECK(blind.follower.state().note == Note::NoDetail && !blind.follower.calibrated());

	Studio loading;
	loading.pictures = false;
	loading.follower.calibrate(loading.time);
	loading.run(30);
	loading.pictures = true;
	loading.run(16);
	CHECK(loading.follower.state().note == Note::Calibrated && loading.follower.calibrated());

	Studio unplugged;
	unplugged.panGain = unplugged.tiltGain = 0;
	unplugged.follower.calibrate(unplugged.time);
	unplugged.run(16);
	CHECK(unplugged.follower.state().note == Note::NoMovement && !unplugged.follower.calibrated());
}

int main()
{
	bringsThePersonToTheMiddle();
	keepsUpWithSomeoneWalking();
	keepsUpWhenTheVideoStutters();
	startsGentlyWhenTheArduinoComesLater();
	followsWhoeverIsClicked();
	waitsForTheLockedPerson();
	staysCalmWhenTheLensIsZoomedInFrontOfAPlainWall();
	copesWithASlowComputer();
	goesOnlyWhereThePersonWasLastSeen();
	holdsStillWhenThePictureIsSwitched();
	turnsOnlyALittleWhenAnotherCameraIsShown();
	goesBackFromTheEndOfItsTravel();
	followsLongWalksInFrontOfAPlainWall();
	stopsWhenPicturesStop();
	stopAndPauseGiveUpTheCamera();
	unlockingKeepsFollowingTheSamePerson();
	refusesAMotorThatTurnsTheWrongWay();
	calibratesFromThePicture();
	std::puts("follower ok");
}
