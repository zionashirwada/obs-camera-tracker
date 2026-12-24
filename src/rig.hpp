#pragma once

#include "serial.hpp"

#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>

double now();

enum class Sketch { Original, Smooth };
enum class Link { NoPort, Missing, Ready };

struct Motion {
	double pan = 0;
	double tilt = 0;

	bool moving() const { return pan != 0 || tilt != 0; }
	bool operator==(const Motion &) const = default;
};

struct RigConfig {
	std::string port;
	Sketch sketch = Sketch::Original;
	bool invertPan = false;
	bool invertTilt = false;

	bool operator==(const RigConfig &) const = default;
};

class Travel {
public:
	void change(const Motion &rate, double time);
	Motion at(double time) const;
	const Motion &rate() const { return legs.back().rate; }

private:
	struct Leg {
		double start;
		Motion position;
		Motion rate;

		Motion at(double time) const;
	};
	std::deque<Leg> legs{{0, {}, {}}};
};

class Rig {
public:
	static constexpr std::array<double, 9> speeds = {1e6 / 20000, 1e6 / 15000, 1e6 / 10000, 1e6 / 7000, 1e6 / 5000,
							 1e6 / 3500,  1e6 / 2200,  1e6 / 1400,  1e6 / 800};
	static constexpr double resend = 0.08;
	static constexpr double abandoned = 0.5;

	Rig();
	Rig(const Rig &) = delete;
	Rig &operator=(const Rig &) = delete;
	~Rig();

	void configure(const RigConfig &config);
	Motion drive(double pan, double tilt, int topSpeed = 9);
	void stop();
	Link link() const;
	Motion motion() const;
	Motion positionAt(double time) const;

	static Motion achievable(Sketch sketch, double pan, double tilt, int topSpeed);
	static std::string encode(const RigConfig &config, const Motion &motion);

private:
	void run();
	void change(const Motion &motion, double time);

	mutable std::mutex mutex;
	std::condition_variable wake;
	RigConfig config;
	Travel travel;
	double refreshed = 0;
	int stopsLeft = 0;
	bool pending = false;
	bool reopen = false;
	bool quitting = false;
	Link state = Link::NoPort;
	std::thread thread;
};
