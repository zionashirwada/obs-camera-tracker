#pragma once

#include "steering.hpp"
#include "tracker.hpp"

#include <functional>
#include <mutex>
#include <optional>
#include <vector>

struct Eyes {
	std::function<std::vector<Person>(const Frame &)> people;
	std::function<std::optional<Identity>(const Frame &, const Box &)> identity;
};

enum class Mark { Person, Choice, Followed };

struct Marked {
	Box head;
	Mark kind;
};

enum class Note { None, PanReversed, TiltReversed, Calibrated, NoDetail, NoMovement };

struct Following {
	bool tracking = false;
	bool picking = false;
	bool calibrating = false;
	bool locked = false;
	bool visible = false;
	bool searching = false;
	bool recognisable = false;
	bool stuck = false;
	Note note = Note::None;

	bool active() const { return tracking || picking || calibrating || locked; }
};

struct Learned {
	Lens lens;
	bool flipPan = false;
	bool flipTilt = false;
};

class Follower {
public:
	void configure(const Framing &framing);
	void setLens(const Lens &lens);
	Lens lens() const;

	void start();
	void pause();
	void stop();
	void setPicking(bool on);
	bool pick(float x, float y);
	void unlock();
	void calibrate(double time);
	std::optional<Learned> calibrated();

	bool look(const Frame &frame, const Eyes &eyes, const Travel &travel);
	std::optional<Motion> steer(double time, const Travel &travel);
	std::vector<Marked> marks(double time, const Travel &travel) const;
	Following state() const;

private:
	struct Glance {
		double time = -1;
		Gray picture;
		std::vector<Box> crowd;
		bool live = false;
	};
	struct Shown {
		double time = -1;
		std::vector<Track> people;
		int target = 0;
		int person = 0;
	};

	void wake();
	void finish();

	Tracker tracker;
	Glance before;
	Gray stuckOn;

	mutable std::mutex mutex;
	Following now;
	Shown shown;
	Steering steering;
	std::optional<Calibration> calibration;
	std::optional<Learned> learned;
	double patience = 1;
	int wanted = 0;
	bool loosen = false;
	bool fresh = true;
	bool driving = false;
};
