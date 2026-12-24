#pragma once

#include "../src/steering.hpp"
#include "sketch.hpp"

#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <vector>

struct World {
	double panGain = 0.002;
	double tiltGain = 0.0036;
	double delay = 0.22;
	double frameEvery = 0.066;
	double thinking = 0.03;
	bool panBackwards = false;
	bool background = true;
	Framing framing;
	std::function<double(double)> personPan = [](double) { return 0.0; };
	std::function<double(double)> personTilt = [](double) { return 0.0; };
	std::function<double(double)> zoom = [](double) { return 1.0; };

	Steering steering;
	Travel believed;
	SketchEmulator rig;
	double time = 5;
	std::vector<std::pair<double, double>> path;
	std::vector<double> errors, rates;
	double worst = 0;
	int starts = 0;
	int turns = 0;

	Position position()
	{
		return [this](double at) { return believed.at(at); };
	}

	std::pair<double, double> pointing(double at) const
	{
		const size_t index = static_cast<size_t>(std::clamp((at - 5) / tick, 0.0, path.size() - 1.0));
		return path[index];
	}

	double errorNow() const
	{
		return panGain * zoom(time) * (personPan(time) - path.back().first);
	}

	void command(const Motion &motion)
	{
		const RigConfig config{"", framing.sketch, panBackwards, false};
		const Motion real = Rig::achievable(framing.sketch, motion.pan, motion.tilt, framing.topSpeed);
		const double before = believed.rate().pan, after = real.pan;
		starts += before == 0 && after != 0;
		turns += before * after < 0 || (after != 0 && lastWay * after < 0);
		if (after != 0)
			lastWay = after;
		const bool changed = !(real == believed.rate());
		believed.change(real, time);
		if (changed || time - sent >= Rig::resend) {
			for (const char byte : Rig::encode(config, real))
				rig.receive(byte, time + 0.004);
			sent = time;
		}
	}

	void run(double seconds)
	{
		if (path.empty())
			steering.configure(framing);
		for (const double end = time + seconds; time < end; time += tick) {
			rig.advance(time);
			path.push_back({rig.pan, rig.tilt});
			if (time >= nextFrame) {
				frames.push_back(time);
				nextFrame += frameEvery;
			}
			if (!frames.empty() && time >= frames.front() + thinking) {
				look(frames.front());
				frames.erase(frames.begin());
			}
			if (time >= nextDecision) {
				command(steering.decide(time, position()));
				nextDecision += 0.033;
			}
			errors.push_back(errorNow());
			worst = std::max(worst, std::abs(errors.back()));
		}
	}

	void settleCounters()
	{
		starts = turns = 0;
		worst = 0;
		errors.clear();
	}

private:
	static constexpr double tick = 0.005;

	void look(double taken)
	{
		const double shown = taken - delay;
		const auto [pan, tilt] = pointing(shown);
		const double wide = zoom(shown);
		const double x = 0.5 + panGain * wide * (personPan(shown) - pan) + jitter(random);
		const double y = framing.headHeight - tiltGain * wide * (personTilt(shown) - tilt) + jitter(random);
		if (lastTaken > 0 && background) {
			const auto [oldPan, oldTilt] = pointing(lastTaken - delay);
			const Shift shift{static_cast<float>(-(pan - oldPan) * panGain * wide + jitter(random) / 5),
					  static_cast<float>((tilt - oldTilt) * tiltGain * wide + jitter(random) / 5), true, false};
			steering.learn(shift, lastTaken, taken, position());
		}
		lastTaken = taken;
		if (x > 0 && x < 1 && y > 0 && y < 1)
			steering.aim(taken, x, y, position());
		else
			steering.release();
	}

	std::mt19937 random{7};
	std::normal_distribution<double> jitter{0, 0.0025};
	std::vector<double> frames;
	double nextFrame = 5;
	double nextDecision = 5;
	double lastTaken = 0;
	double sent = 0;
	double lastWay = 0;
};
