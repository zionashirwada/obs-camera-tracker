#pragma once

#include "rig.hpp"
#include "shift.hpp"

#include <deque>
#include <functional>

struct Lens {
	double pan = 0.002;
	double tilt = 0.0036;
	double delay = 0.22;

	bool operator==(const Lens &) const = default;
};

struct Framing {
	Sketch sketch = Sketch::Original;
	bool pan = true;
	bool tilt = true;
	int topSpeed = 8;
	double freedom = 0.12;
	double headHeight = 0.4;

	bool operator==(const Framing &) const = default;
};

using Position = std::function<Motion(double time)>;

class Response {
public:
	struct Fit {
		Lens lens;
		double panSeen = 0;
		double tiltSeen = 0;
		double error = 0;
	};

	void add(const Shift &shift, double before, double after);
	void clear() { samples.clear(); }
	size_t size() const { return samples.size(); }
	Fit fit(const Position &position, const Lens &belief, double certainty) const;

private:
	struct Sample {
		double before, after, pan, tilt;
	};
	std::deque<Sample> samples;
};

class Steering {
public:
	void configure(const Framing &framing);
	void setLens(const Lens &lens);
	const Lens &lens() const { return optics; }

	void start();
	void aim(double time, double x, double y, const Position &position);
	void release();
	void learn(const Shift &shift, double before, double after, const Position &position);
	Motion decide(double now, const Position &position);
	Shift expected(double before, double after, const Position &position) const;
	bool panReversed() const { return backwardsPan > 4; }
	bool tiltReversed() const { return backwardsTilt > 4; }

private:
	struct Axis {
		double place = 0;
		double speed = 0;
		double seen = -1;
		bool moving = false;

		void sight(double time, double bearing);
		void rescale(double position, double ratio);
		double urgency(double now, double position, double freedom);
		double rate(double now, double position) const;
		double ahead(double now) const;
	};

	Framing framing;
	Lens optics;
	Response response;
	Axis pan, tilt;
	Motion last;
	double lastTime = 0;
	double axisSince = 0;
	double unsteady = -10;
	double moved = 0;
	double measured = 0;
	double rhythm = 0;
	int backwardsPan = 0;
	int backwardsTilt = 0;
	bool onPan = true;
};

class Calibration {
public:
	enum class State { Running, Done, NoDetail, NoMovement };

	explicit Calibration(double start) : legStart(start), start(start) {}

	Motion decide(double now) const;
	void observe(const Shift &shift, double before, double after);
	void advance(double now, const Position &position);
	State state() const { return progress; }
	const Lens &lens() const { return result; }
	bool panReversed() const { return reversed[0]; }
	bool tiltReversed() const { return reversed[1]; }

private:
	double duration() const { return size < 2 ? 0.25 : 0.5; }

	static constexpr double shortestPause = 0.9;
	State progress = State::Running;
	Lens result;
	Response response;
	bool reversed[2]{};
	double delays[2]{};
	int missing = 0;
	int repeats = 0;
	int axis = 0;
	int size = 0;
	int direction = 1;
	double pause = shortestPause;
	double legStart;
	double start;
};
