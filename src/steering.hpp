#pragma once

#include "rig.hpp"
#include "shift.hpp"

#include <functional>
#include <string>
#include <vector>

struct Lens {
	double pan = 0.003;
	double tilt = 0.005;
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
};

using Position = std::function<Motion(double time)>;

class Steering {
public:
	void configure(const Framing &framing);
	void setLens(const Lens &lens);
	const Lens &lens() const { return optics; }

	void aim(double time, double x, double y, const Position &position);
	void release();
	void learn(const Shift &shift, double before, double after, const Position &position);
	Motion decide(double now, const Position &position);
	Shift expected(double before, double after, const Position &position) const;
	bool panReversed() const { return pan.reversed(); }
	bool tiltReversed() const { return tilt.reversed(); }

private:
	struct Axis {
		double place = 0;
		double speed = 0;
		double seen = -1;
		bool moving = false;
		double agreement = 0;
		double evidence = 0;
		double travelled = 0;

		void sight(double time, double bearing);
		double urgency(double now, double position, double freedom);
		double rate(double now, double position) const;
		void learn(double &gain, double moved, double steps);
		bool reversed() const;
		double ahead(double now) const;
	};

	Framing framing;
	Lens optics;
	Axis pan, tilt;
	Motion last;
	double lastTime = 0;
	double axisSince = 0;
	double unsteady = -10;
	bool onPan = true;
};

class Calibration {
public:
	enum class State { Running, Done, NoDetail, NoMovement };

	explicit Calibration(double start) : legStart(start), start(start) {}

	Motion decide(double now);
	void observe(const Shift &shift, double before, double after);
	void finishLeg(double now, const Position &position);
	State state() const { return progress; }
	const Lens &lens() const { return result; }
	bool panReversed() const { return reversed[0]; }
	bool tiltReversed() const { return reversed[1]; }

private:
	struct Sample {
		double before, after, moved;
	};
	struct Fit {
		double gain, delay, error;
	};

	double duration() const;
	Fit fit(const Position &position) const;

	static constexpr double settle = 0.9;
	State progress = State::Running;
	Lens result;
	bool reversed[2]{};
	std::vector<Sample> samples;
	int missing = 0;
	int axis = 0;
	int size = 0;
	int direction = 1;
	double legStart;
	double start;
	double delays[2]{};
};
