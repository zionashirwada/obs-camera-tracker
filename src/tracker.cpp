#include "tracker.hpp"

#include <cmath>

namespace {

constexpr float sure = 0.4f;
constexpr size_t gallerySize = 12;
constexpr double unseen = 0.2;

float distance(const Box &a, const Box &b)
{
	const float width = (a.width() + b.width()) / 2, height = (a.height() + b.height()) / 2;
	return std::hypot((a.centreX() - b.centreX()) / width, (a.centreY() - b.centreY()) / height);
}

float blend(float from, float to, float amount)
{
	return from + (to - from) * amount;
}

Box blend(const Box &from, const Box &to, float place, float size)
{
	const float x = blend(from.centreX(), to.centreX(), place), y = blend(from.centreY(), to.centreY(), place);
	const float width = blend(from.width(), to.width(), size) / 2, height = blend(from.height(), to.height(), size) / 2;
	return {x - width, y - height, x + width, y + height};
}

Box settled(const Box &head, const Box &seen, const Shift &guessed)
{
	const float length = guessed.x * guessed.x + guessed.y * guessed.y;
	if (length == 0)
		return head;
	const float back = ((head.centreX() - seen.centreX()) * guessed.x + (head.centreY() - seen.centreY()) * guessed.y) / length;
	const float share = std::clamp(back, 0.f, 1.f);
	return head.moved(-share * guessed.x, -share * guessed.y);
}

float prominence(const Track &track)
{
	const float height = track.head.height();
	const float middle = 1 - std::abs(track.head.centreX() - 0.5f);
	const float upright = !track.body ? 0.3f : std::min(1.f, track.body->height() / (height * 2.5f));
	const float standing = track.head.bottom > 0.9f ? 0.2f : 1;
	return std::sqrt(height) * middle * upright * standing * (track.face ? 1.f : 0.3f);
}

}

const Track *Tracker::target() const
{
	return const_cast<Tracker *>(this)->find(targetId);
}

Track *Tracker::find(int id)
{
	const auto found = std::find_if(tracks.begin(), tracks.end(), [&](const Track &track) { return track.id == id; });
	return found == tracks.end() ? nullptr : &*found;
}

void Tracker::update(double time, const std::vector<Person> &found, const Shift &shift, bool choose, const Reader &read)
{
	if (shift.cut) {
		tracks.clear();
		lose(time);
	}
	predict(time, shift);
	match(time, found, shift.measured ? Shift{} : shift);
	if (targetId && !target())
		lose(time);
	confirm(time, read);
	const Track *known = target();
	if (known ? time - known->seen > unseen : looking)
		search(time, read);
	if (!targetId && choose && !chosen && (!looking || gallery.empty() || time - lost > patience))
		pick(time);
	last = time;
}

void Tracker::predict(double time, const Shift &shift)
{
	const float elapsed = static_cast<float>(std::clamp(time - last, 0.0, 0.5));
	for (Track &track : tracks) {
		const float x = shift.x + track.speedX * elapsed, y = shift.y + track.speedY * elapsed;
		track.head = track.head.moved(x, y);
		if (track.body)
			track.body = track.body->moved(x, y);
	}
}

void Tracker::match(double time, const std::vector<Person> &found, const Shift &guessed)
{
	struct Pair {
		size_t track, person;
		Box head;
		float score;
	};
	std::vector<Pair> pairs;
	for (size_t t = 0; t < tracks.size(); t++)
		for (size_t p = 0; p < found.size(); p++) {
			const Track &track = tracks[t];
			const Person &person = found[p];
			const float size = person.head.height() / track.head.height();
			if (size < 0.55f || size > 1.8f)
				continue;
			const float reach = std::min(3.f, 0.7f + 5 * static_cast<float>(time - track.seen));
			const bool lost = distance(track.head, person.head) > reach;
			const Box head = lost ? settled(track.head, person.head, guessed) : track.head;
			const float away = distance(head, person.head);
			const float over = head.overlap(person.head);
			if (away > reach || (person.score < sure && over < 0.3f))
				continue;
			const float bodies = track.body && person.body ? track.body->overlap(*person.body) : 0;
			pairs.push_back({t, p, head, 1 - away / reach + over / 2 + bodies / 2 + person.score / 4});
		}
	std::sort(pairs.begin(), pairs.end(), [](const Pair &a, const Pair &b) { return a.score > b.score; });

	std::vector<bool> taken(found.size());
	for (const Pair &pair : pairs) {
		Track &track = tracks[pair.track];
		if (track.seen == time || taken[pair.person])
			continue;
		const Person &person = found[pair.person];
		taken[pair.person] = true;
		track.head = pair.head;
		const float elapsed = static_cast<float>(std::max(0.02, time - track.seen));
		const float pull = std::min(1.f, 6 * elapsed);
		track.speedX = std::clamp(track.speedX + pull * (person.head.centreX() - track.head.centreX()) / elapsed, -2.f, 2.f);
		track.speedY = std::clamp(track.speedY + pull * (person.head.centreY() - track.head.centreY()) / elapsed, -2.f, 2.f);
		track.head = blend(track.head, person.head, 0.7f, 0.35f);
		track.sighting = person.head;
		track.face = person.face;
		track.body = person.body;
		track.seen = time;
		track.sightings++;
	}

	std::erase_if(tracks, [&](const Track &track) {
		return time - track.seen > (track.sightings < 3 ? 0.3 : memory) || track.head.right < 0 || track.head.left > 1;
	});

	for (size_t p = 0; p < found.size(); p++) {
		const Person &person = found[p];
		if (taken[p] || person.score < sure || std::any_of(tracks.begin(), tracks.end(), [&](const Track &track) {
			    return track.seen == time && track.head.overlap(person.head) > 0.4f;
		    }))
			continue;
		Track track;
		track.id = nextId++;
		track.head = track.sighting = person.head;
		track.face = person.face;
		track.body = person.body;
		track.seen = time;
		track.sightings = 1;
		tracks.push_back(track);
	}

	for (Track &track : tracks)
		track.crowded = std::any_of(tracks.begin(), tracks.end(), [&](const Track &other) {
			return other.id != track.id && distance(track.head, other.head) < 1.5f;
		});
}

void Tracker::lose(double time)
{
	if (!targetId)
		return;
	targetId = 0;
	looking = true;
	lost = time;
	strangers = 0;
	for (Track &track : tracks)
		track.matches = 0;
}

float Tracker::likeness(const Identity &identity) const
{
	float best = -1;
	for (const Identity &known : gallery)
		best = std::max(best, similarity(known, identity));
	return best;
}

void Tracker::learn(const Identity &identity, float alike)
{
	if (gallery.size() < gallerySize && alike < 0.8f)
		gallery.push_back(identity);
}

void Tracker::confirm(double time, const Reader &read)
{
	Track *track = find(targetId);
	if (!track || track->seen != time || !track->face)
		return;
	const bool doubtful = track->crowded || strangers || gallery.empty();
	if (time - track->checked < (doubtful ? 0.12 : 0.5))
		return;
	track->checked = time;
	const auto identity = read(track->sighting);
	if (!identity)
		return;
	const float alike = likeness(*identity);
	if (gallery.empty() || alike >= same) {
		strangers = 0;
		if (!track->crowded)
			learn(*identity, alike);
	} else if (alike < different && ++strangers >= 2) {
		lose(time);
	}
}

void Tracker::search(double time, const Reader &read)
{
	if (gallery.empty())
		return;
	int budget = 2;
	for (Track &track : tracks) {
		if (track.seen != time || !track.face || time - track.checked < 0.2 || !budget--)
			continue;
		track.checked = time;
		const auto identity = read(track.sighting);
		if (!identity)
			continue;
		const float alike = likeness(*identity);
		track.matches = alike >= same ? track.matches + 1 : 0;
		if (track.matches >= 2 || alike >= same + 0.15f) {
			targetId = track.id;
			looking = false;
			strangers = 0;
			return;
		}
	}
}

void Tracker::pick(double time)
{
	const Track *best = nullptr;
	for (const Track &track : tracks)
		if (track.seen == time && track.sightings >= 3 && (!best || prominence(track) > prominence(*best)))
			best = &track;
	if (best)
		take(best->id);
}

void Tracker::take(int id)
{
	targetId = id;
	number++;
	looking = false;
	strangers = 0;
	gallery.clear();
	if (Track *track = find(id))
		track->checked = -1;
}

int Tracker::nearest(const std::vector<Track> &people, float x, float y)
{
	int best = 0;
	float closest = 0;
	double latest = 0;
	for (const Track &track : people)
		latest = std::max(latest, track.seen);
	for (const Track &track : people) {
		const Box &head = track.head;
		const Box around{head.left - head.width() / 2, head.top - head.height() / 2, head.right + head.width() / 2,
			       head.bottom + head.height() / 2};
		if (!around.contains(x, y) && !(track.body && track.body->contains(x, y)))
			continue;
		const float gone = static_cast<float>(latest - track.seen);
		const float away = std::hypot((x - head.centreX()) / head.width(), (y - head.centreY()) / head.height()) + 10 * gone;
		if (!best || away < closest) {
			best = track.id;
			closest = away;
		}
	}
	return best;
}

bool Tracker::lock(int id)
{
	if (!find(id))
		return false;
	if (id != targetId)
		take(id);
	chosen = true;
	return true;
}

void Tracker::unlock()
{
	chosen = false;
	looking = false;
}
