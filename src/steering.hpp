#pragma once

#include "rig.hpp"
#include "shift.hpp"

#include <deque>
#include <functional>

struct Lens {
	double pan = 0.002;
	double tilt = 0.0036;
	double delay = 0.22;
	double head = 0;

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
		Motion steps;
	};

	void add(const Shift &shift, double before, double after);
	void forget(double before);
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
	const Lens &lens() const { return learned; }

	void start();
	void measure(double time, double headHeight, const Position &position);
	void aim(double time, double x, double y, const Position &position);
	void release();
	void changePerson();
	void learn(const Shift &shift, double before, double after, const Position &position);
	Motion decide(double now, const Position &position);
	Shift expected(double before, double after, const Position &position) const;
	bool panReversed() const { return againstPan.convincing(); }
	bool tiltReversed() const { return againstTilt.convincing(); }
	bool stuck() const { return holding; }
	void trust() { panLeash = tiltLeash = {}; }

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
	struct Evidence {
		int pictures = 0;
		double widths = 0;

		void weigh(bool backwards, float moved, float foreseen);
		bool convincing() const { return pictures > 2 && widths > 0.06; }
	};
	struct Leash {
		double told = 0;
		double shown = 0;

		void weigh(float due, float moved, bool blind);
		bool taut() const;
	};

	void adopt(const Lens &next, double time, const Position &position);

	Framing framing;
	Lens learned;
	Lens optics;
	Response response;
	Axis pan, tilt;
	double head = 0;
	double headSeen = 0;
	Motion last;
	double lastTime = 0;
	double axisSince = 0;
	double unsteady = -10;
	double moved = 0;
	double measured = 0;
	double rhythm = 0;
	Evidence againstPan, againstTilt;
	Leash panLeash, tiltLeash;
	bool blind = false;
	bool holding = false;
	bool onPan = true;
};

class Calibration {
public:
	enum class State { Running, Done, NoDetail, NoMovement };

	explicit Calibration(double start) : start(start) {}

	Motion decide(double now) const;
	void observe(const Shift &shift, double before, double after);
	void advance(double now, const Position &position);
	State state() const { return progress; }
	const Lens &lens() const { return result; }
	bool panReversed() const { return reversed[0]; }
	bool tiltReversed() const { return reversed[1]; }

private:
	double duration() const { return size < 2 ? 0.25 : 0.5; }
	double rate() const;

	static constexpr double shortestPause = 0.9;
	static constexpr double longestWait = 60;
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
	double pause = 0;
	double legStart = -1;
	double start;
};
