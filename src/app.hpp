#pragma once

#include "rig.hpp"

#include <string>
#include <vector>

struct Settings {
	std::string port;
	bool smooth = false;
	bool invertPan = false;
	bool invertTilt = false;
	bool followPan = true;
	bool followTilt = true;
	int padSpeed = 4;
	int topSpeed = 8;
	int deadzone = 12;
	int headHeight = 40;

	bool operator==(const Settings &) const = default;
};

struct Choice {
	std::string id;
	std::string name;
};

enum class Tone { Idle, Good, Busy, Bad };

struct Status {
	std::string text;
	Tone tone = Tone::Idle;
	bool tracking = false;
	bool picking = false;
	bool locked = false;
	bool calibrating = false;
	bool pickable = true;
};

class App {
public:
	virtual ~App() = default;

	virtual Settings settings() const = 0;
	virtual void apply(const Settings &settings) = 0;

	virtual std::string camera() const = 0;
	virtual void setCamera(const std::string &id) = 0;
	virtual std::vector<Choice> cameras() const = 0;

	virtual void startTracking() = 0;
	virtual void stopTracking() = 0;
	virtual void setPicking(bool picking) = 0;
	virtual void unlock() = 0;
	virtual void calibrate() = 0;
	virtual void press(int pan, int tilt, bool down) = 0;
	virtual void tick() = 0;
	virtual Status status() const = 0;
	virtual std::string detector() const = 0;
};
