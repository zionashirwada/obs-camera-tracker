#include "check.hpp"
#include "simulation.hpp"

static std::vector<World> rigs()
{
	std::vector<World> all;
	for (const double gain : {0.0005, 0.002, 0.004, 0.008})
		for (const double delay : {0.1, 0.22, 0.4})
			for (const double frame : {0.033, 0.1, 0.2}) {
				World world;
				world.panGain = gain;
				world.tiltGain = gain * 1.8;
				world.delay = delay;
				world.frameEvery = frame;
				world.thinking = frame > 0.15 ? 0.15 : 0.02;
				all.push_back(world);
			}
	return all;
}

static double middleError(const World &world)
{
	double sum = 0;
	for (const double error : world.errors)
		sum += error * error;
	return std::sqrt(sum / world.errors.size());
}

static void bringsThePersonBackAndStaysStill()
{
	for (World world : rigs()) {
		const double away = 0.35 / world.panGain;
		world.personPan = [=](double) { return away; };
		world.run(3);
		CHECK(std::abs(world.errorNow()) < 0.13);
		world.settleCounters();
		world.run(8);
		CHECK(world.starts <= 1 && world.turns <= 1);
		CHECK(std::abs(world.errorNow()) < 0.12);
	}
}

static void followsSomeoneWalking()
{
	for (World world : rigs()) {
		const double pace = 0.15 / world.panGain;
		world.personPan = [=](double time) { return pace * std::clamp(time - 6, 0.0, 6.0); };
		world.run(3);
		world.settleCounters();
		world.run(4);
		CHECK(middleError(world) < 0.22 && world.worst < 0.35);
		world.run(2);
		world.settleCounters();
		world.run(6);
		CHECK(world.starts <= 1 && std::abs(world.errorNow()) < 0.13);
	}
}

static void ignoresSwaying()
{
	for (World world : rigs()) {
		const double sway = 0.05 / world.panGain;
		world.personPan = [=](double time) { return sway * std::sin(time * 2.5); };
		world.run(15);
		CHECK(world.starts == 0);
	}
}

static void handlesBothDirections()
{
	for (World world : rigs()) {
		const double pan = -0.3 / world.panGain, tilt = 0.25 / world.tiltGain;
		world.personPan = [=](double) { return pan; };
		world.personTilt = [=](double) { return tilt; };
		world.run(5);
		CHECK(std::abs(world.errorNow()) < 0.13);
		CHECK(std::abs(world.tiltGain * (tilt - world.path.back().second)) < 0.13);
	}
}

static void survivesAZoom()
{
	for (const double ratio : {0.25, 0.5, 2.0, 3.0}) {
		World world;
		world.zoom = [=](double time) { return time < 15 ? 1 : ratio; };
		world.personPan = [&world](double time) { return 0.18 / world.panGain * std::sin(time * 0.5); };
		world.run(9.5);
		world.settleCounters();
		world.run(20);
		CHECK(world.worst < 0.5);
		CHECK(world.turns < 20);
	}
}

static void worksWithoutAVisibleBackground()
{
	for (const double gain : {0.001, 0.002, 0.004}) {
		for (const double delay : {0.15, 0.22, 0.32}) {
			World world;
			world.panGain = gain;
			world.delay = delay;
			world.background = false;
			world.personPan = [=](double) { return 0.35 / gain; };
			world.run(6);
			world.settleCounters();
			world.run(6);
			CHECK(world.starts <= 1 && std::abs(world.errorNow()) < 0.13);
		}
	}
}

static void noticesAReversedMotor()
{
	World world;
	world.panBackwards = true;
	world.personPan = [&world](double) { return 0.2 / world.panGain; };
	double reaction = 0;
	while (!world.steering.panReversed() && reaction < 3) {
		world.run(0.05);
		reaction += 0.05;
	}
	CHECK(world.steering.panReversed());
	CHECK(std::abs(world.errorNow()) < 0.45);

	World right;
	right.personPan = [&right](double time) { return 0.3 / right.panGain * std::sin(time); };
	for (int i = 0; i < 400; i++) {
		right.run(0.05);
		CHECK(!right.steering.panReversed() && !right.steering.tiltReversed());
	}
}

static void learnsFromPicturesThatComeLate()
{
	const Position turned = [](double time) { return Motion{100 * std::min(time, 1.0), 0}; };
	Steering confused, late;
	for (int picture = 0; picture < 16; picture++) {
		confused.learn({picture < 8 ? 0.008f : -0.006f, 0, true, false}, picture * 0.03, picture * 0.03 + 0.03, turned);
		CHECK(!confused.panReversed());
	}
	for (int picture = 0; picture < 80; picture++) {
		late.learn({picture < 47 ? -0.006f : 0, 0, true, false}, picture * 0.03, picture * 0.03 + 0.03, turned);
		CHECK(late.lens().pan > 0.0018);
	}
	CHECK(std::abs(late.lens().pan / 0.002 - 1) < 0.05 && std::abs(late.lens().delay - 0.42) < 0.03);

	const Position longer = [](double time) { return Motion{100 * std::clamp(time - 1, 0.0, 3.0), 0}; };
	const auto shown = [&](int picture) { return longer(picture * 0.45 - (picture % 3 == 2 ? 0.55 : 0.22)).pan; };
	Steering uneven;
	for (int picture = 0; picture < 13; picture++) {
		uneven.learn({static_cast<float>((shown(picture) - shown(picture + 1)) * 0.002), 0, true, false}, picture * 0.45,
			     picture * 0.45 + 0.45, longer);
		CHECK(uneven.lens().pan > 0.0018);
	}
	CHECK(std::abs(uneven.lens().pan / 0.002 - 1) < 0.1);
}

static void stopsWhenThePersonIsLost()
{
	World world;
	world.personPan = [&world](double time) { return time < 8 ? 0.2 / world.panGain * (time - 5) : 1e6; };
	world.run(3);
	CHECK(world.believed.rate().moving());
	world.run(0.5);
	CHECK(!world.believed.rate().moving());

	World far;
	far.panGain = 0.0008;
	far.personPan = [](double time) { return time < 5.6 ? 0.45 / 0.0008 : 1e6; };
	far.run(0.7);
	CHECK(far.believed.rate().moving());
	far.run(0.4);
	CHECK(!far.believed.rate().moving());
}

static void learnsThePictureDelay()
{
	for (const double delay : {0.08, 0.35, 0.55}) {
		World world;
		world.delay = delay;
		world.personPan = [&world](double time) { return 0.3 / world.panGain * std::sin(time); };
		world.run(15);
		CHECK(std::abs(world.steering.lens().delay - delay) < 0.05);
	}
}

static void smoothSketchMovesBothTogether()
{
	World world;
	world.framing.sketch = Sketch::Smooth;
	world.personPan = [](double) { return 0.0; };
	Steering steering;
	steering.configure(world.framing);
	Travel travel;
	const Position position = [&](double at) { return travel.at(at); };
	bool together = false;
	for (double time = 5; time < 9; time += 0.033) {
		const Motion at = travel.at(time - 0.22);
		steering.aim(time, 0.5 + 0.002 * (150 - at.pan), 0.4 - 0.0036 * (60 - at.tilt), position);
		const Motion motion = Rig::achievable(Sketch::Smooth, steering.decide(time, position).pan,
						      steering.decide(time, position).tilt, 9);
		together = together || (motion.pan != 0 && motion.tilt != 0);
		travel.change(motion, time);
	}
	CHECK(together);
	CHECK(std::abs(travel.at(9).pan - 150) * 0.002 < 0.12 && std::abs(travel.at(9).tilt - 60) * 0.0036 < 0.12);
}

static void calibrates()
{
	for (const double gain : {0.0005, 0.002, 0.008}) {
		for (const double delay : {0.1, 0.25, 0.45}) {
			for (const bool backwards : {false, true}) {
				Travel rig;
				const Position position = [&](double at) { return rig.at(at); };
				Calibration calibration(5);
				std::mt19937 random(3);
				std::normal_distribution<float> jitter(0, 0.0006f);
				double before = 5, time = 5;
				for (; time < 60 && calibration.state() == Calibration::State::Running; time += 0.066) {
					rig.change(calibration.decide(time), time);
					const Motion from = rig.at(before - delay), to = rig.at(time - delay);
					const double way = backwards ? -1 : 1;
					calibration.observe({static_cast<float>(-way * (to.pan - from.pan) * gain) + jitter(random),
							     static_cast<float>((to.tilt - from.tilt) * gain * 1.8) + jitter(random), true, false},
							    before, time);
					calibration.advance(time, position);
					before = time;
				}
				CHECK(calibration.state() == Calibration::State::Done && time < 30);
				CHECK(std::abs(calibration.lens().pan / gain - 1) < 0.06);
				CHECK(std::abs(calibration.lens().tilt / gain / 1.8 - 1) < 0.06);
				CHECK(std::abs(calibration.lens().delay - delay) < 0.03);
				CHECK(calibration.panReversed() == backwards && !calibration.tiltReversed());
				CHECK(std::abs(rig.at(time).pan) < 25 && std::abs(rig.at(time).tilt) < 25);
			}
		}
	}

	Travel rig;
	const Position position = [&](double at) { return rig.at(at); };
	Calibration unplugged(5), dark(5);
	for (double time = 5; time < 40; time += 0.066) {
		rig.change(unplugged.decide(time), time);
		unplugged.observe({0, 0, true, false}, time - 0.066, time);
		unplugged.advance(time, position);
		dark.observe({}, time - 0.066, time);
		dark.advance(time, position);
	}
	CHECK(unplugged.state() == Calibration::State::NoMovement);
	CHECK(dark.state() == Calibration::State::NoDetail);
}

int main()
{
	bringsThePersonBackAndStaysStill();
	followsSomeoneWalking();
	ignoresSwaying();
	handlesBothDirections();
	survivesAZoom();
	worksWithoutAVisibleBackground();
	noticesAReversedMotor();
	learnsFromPicturesThatComeLate();
	stopsWhenThePersonIsLost();
	learnsThePictureDelay();
	smoothSketchMovesBothTogether();
	calibrates();
	std::puts("steering ok");
}
