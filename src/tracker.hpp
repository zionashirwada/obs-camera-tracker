#pragma once

#include "shift.hpp"
#include "vision.hpp"

#include <functional>
#include <optional>
#include <vector>

struct Track {
	int id = 0;
	Box head;
	Box sighting;
	std::optional<Box> face;
	std::optional<Box> body;
	float speedX = 0;
	float speedY = 0;
	double seen = 0;
	double checked = -1;
	int sightings = 0;
	int matches = 0;
	bool crowded = false;
};

class Tracker {
public:
	using Reader = std::function<std::optional<Identity>(const Box &head)>;

	static constexpr float same = 0.45f;
	static constexpr float different = 0.35f;
	static constexpr double memory = 1.5;
	static constexpr double patience = 3;

	void update(double time, const std::vector<Person> &found, const Shift &shift, bool choose, const Reader &read);
	bool lock(int id);
	void unlock();

	static int nearest(const std::vector<Track> &people, float x, float y);
	const std::vector<Track> &people() const { return tracks; }
	const Track *target() const;
	bool locked() const { return chosen; }
	bool searching() const { return !targetId && looking; }
	bool recognisable() const { return !gallery.empty(); }
	int person() const { return number; }

private:
	void predict(double time, const Shift &shift);
	void match(double time, const std::vector<Person> &found, const Shift &guessed);
	void lose(double time);
	void confirm(double time, const Reader &read);
	void search(double time, const Reader &read);
	void pick(double time);
	void take(int id);
	Track *find(int id);
	float likeness(const Identity &identity) const;
	void learn(const Identity &identity, float alike);

	std::vector<Track> tracks;
	std::vector<Identity> gallery;
	double last = 0;
	double lost = 0;
	int nextId = 1;
	int targetId = 0;
	int number = 0;
	int strangers = 0;
	bool chosen = false;
	bool looking = false;
};
