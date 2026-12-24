#include "../src/tracker.hpp"
#include "check.hpp"

#include <map>

struct Actor {
	int name;
	float x, y = 0.4f;
	float size = 0.12f;
	bool facing = true;
	float score = 0.9f;
};

class Stage {
public:
	Tracker tracker;
	std::vector<Actor> actors;
	double time = 0;
	bool choose = false;
	int reads = 0;

	static Box head(const Actor &a) { return {a.x - a.size / 4, a.y - a.size / 2, a.x + a.size / 4, a.y + a.size / 2}; }

	static Identity identity(int name)
	{
		Identity result{};
		result[name] = 1;
		return result;
	}

	void step(Shift shift = {}, double elapsed = 0.066)
	{
		time += elapsed;
		std::vector<Person> seen;
		for (const Actor &a : actors) {
			const Box h = head(a);
			Person person{h, a.score, {}, Box{h.left - 0.05f, h.top, h.right + 0.05f, 1}};
			if (a.facing)
				person.face = h;
			seen.push_back(person);
		}
		tracker.update(time, seen, shift, choose, [&](const Box &box) -> std::optional<Identity> {
			reads++;
			for (const Actor &a : actors)
				if (head(a).overlap(box) > 0.9f)
					return identity(a.name);
			return {};
		});
	}

	void run(double seconds)
	{
		for (const double end = time + seconds; time < end;)
			step();
	}

	bool lock(float x, float y) { return tracker.lock(Tracker::nearest(tracker.people(), x, y)); }

	int followed() const
	{
		const Track *target = tracker.target();
		if (!target || target->seen != time)
			return 0;
		for (const Actor &a : actors)
			if (head(a).overlap(target->sighting) > 0.9f)
				return a.name;
		return -1;
	}
};

static void followsTheClickedPerson()
{
	Stage s;
	s.actors = {{1, 0.3f}, {2, 0.7f}};
	s.run(0.3);
	CHECK(s.followed() == 0);
	CHECK(!s.lock(0.5f, 0.1f));
	CHECK(s.lock(0.7f, 0.8f));
	for (int i = 0; i < 60; i++) {
		s.actors[1].x -= 0.004f;
		s.step();
		CHECK(s.followed() == 2);
	}
	s.tracker.unlock();
	s.run(0.2);
	CHECK(s.followed() == 2 && !s.tracker.locked());
}

static void clickChoosesSomeoneWhoIsStillThere()
{
	Stage s;
	s.actors = {{1, 0.5f}};
	s.run(0.5);
	s.actors = {{2, 0.5f}};
	s.actors[0].size = 0.3f;
	s.run(0.2);
	CHECK(s.lock(0.5f, 0.4f));
	s.step();
	CHECK(s.followed() == 2);
}

static void keepsPeopleWhenTheirShiftIsOnlyGuessed()
{
	for (const float guess : {1.f, 2.f, 4.f}) {
		Stage s;
		s.actors = {{1, 0.45f}, {2, 0.8f}};
		for (Actor &actor : s.actors) {
			actor.size = 0.05f;
			actor.facing = false;
		}
		s.run(0.5);
		CHECK(s.lock(0.8f, 0.4f));
		const int id = s.tracker.target()->id;
		for (int i = 0; i < 26; i++) {
			const float shift = i < 20 ? -0.02f : 0;
			for (Actor &actor : s.actors)
				actor.x += shift;
			s.step({guess * shift, 0, false, false});
			CHECK(s.followed() == 2 && s.tracker.target()->id == id);
		}
	}
}

static void measuresWalkingWhenTheShiftIsOnlyGuessed()
{
	Stage s;
	s.actors = {{1, 0.5f}};
	s.run(0.5);
	CHECK(s.lock(0.5f, 0.4f));
	for (int i = 0; i < 30; i++)
		s.step({-0.01f, 0, false, false}, 0.05);
	CHECK(std::abs(s.tracker.target()->speedX - 0.2f) < 0.02f);
}

static void keepsTheRightPersonWhenTwoCross()
{
	for (const float speed : {0.004f, 0.01f, 0.02f, 0.03f}) {
		Stage s;
		s.actors = {{1, 0.2f}, {2, 0.8f}};
		s.run(0.5);
		CHECK(s.lock(0.2f, 0.4f));
		s.run(0.5);
		while (s.actors[0].x < 0.8f) {
			s.actors[0].x += speed;
			s.actors[1].x -= speed;
			const bool hidden = std::abs(s.actors[0].x - s.actors[1].x) < 0.04f;
			s.actors[0].score = hidden ? 0.05f : 0.9f;
			s.actors[0].facing = !hidden;
			s.step();
		}
		s.run(1);
		CHECK(s.followed() == 1);
	}
}

static void neverSwapsToSomeoneElse()
{
	Stage s;
	s.actors = {{1, 0.5f}};
	s.run(0.5);
	CHECK(s.lock(0.5f, 0.4f));
	s.run(1);
	const int person = s.tracker.person();
	s.actors = {{2, 0.52f}};
	double wrong = 0;
	for (int i = 0; i < 200; i++) {
		s.step();
		wrong += s.followed() == 2 ? 0.066 : 0;
	}
	CHECK(wrong < 0.5);
	CHECK(s.tracker.searching() && s.followed() == 0);

	s.actors.push_back({1, 0.15f});
	s.run(1);
	CHECK(s.followed() == 1 && !s.tracker.searching());
	CHECK(s.tracker.person() == person);
	CHECK(s.lock(0.52f, 0.4f));
	CHECK(s.tracker.person() != person);
}

static void waitsForTheFaceAfterACut()
{
	Stage s;
	s.actors = {{1, 0.5f}};
	s.run(0.5);
	CHECK(s.lock(0.5f, 0.4f));
	s.run(1);

	s.actors = {{3, 0.5f}};
	s.step({0, 0, false, true});
	for (int i = 0; i < 100; i++) {
		CHECK(s.followed() == 0);
		s.step();
	}
	s.actors = {{1, 0.5f, 0.4f, 0.12f, false}};
	s.step({0, 0, false, true});
	for (int i = 0; i < 30; i++) {
		CHECK(s.followed() == 0);
		s.step();
	}
	s.actors[0].facing = true;
	s.run(0.6);
	CHECK(s.followed() == 1);
}

static void recognisesSomeoneWhoJumpsInThePicture()
{
	Stage s;
	s.actors = {{1, 0.3f}, {2, 0.8f}};
	s.run(0.5);
	CHECK(s.lock(0.3f, 0.4f));
	s.run(1);
	s.actors[0].x = 0.55f;
	s.run(0.5);
	CHECK(s.followed() == 1);
}

static void survivesShortGapsAndTurningAround()
{
	Stage s;
	s.actors = {{1, 0.4f}, {2, 0.8f}};
	s.run(0.5);
	CHECK(s.lock(0.4f, 0.4f));
	s.run(1);
	s.actors[0].facing = false;
	s.run(20);
	CHECK(s.followed() == 1);
	const Actor away = s.actors[0];
	s.actors.erase(s.actors.begin());
	s.run(1);
	CHECK(s.followed() == 0 && !s.tracker.searching());
	s.actors.push_back(away);
	s.run(0.2);
	CHECK(s.followed() == 1);
}

static void holdsWhenLockedFromBehindAndLost()
{
	Stage s;
	s.actors = {{1, 0.4f, 0.4f, 0.12f, false}};
	s.run(0.5);
	CHECK(s.lock(0.4f, 0.4f));
	s.run(1);
	CHECK(s.followed() == 1 && !s.tracker.recognisable());
	s.actors.clear();
	s.run(3);
	s.actors = {{2, 0.4f}};
	s.run(10);
	CHECK(s.followed() == 0 && s.tracker.searching());
}

static void choosesAgainAtOnceWhenNoFaceIsKnown()
{
	Stage s;
	s.choose = true;
	s.actors = {{1, 0.5f}, {2, 0.8f}};
	s.actors[0].facing = s.actors[1].facing = false;
	s.run(0.5);
	CHECK(s.followed() == 1);
	s.actors.erase(s.actors.begin());
	s.run(2);
	CHECK(s.followed() == 2);
}

static void picksTheSpeakerAndNotTheAudience()
{
	Stage s;
	s.choose = true;
	s.actors = {{1, 0.455f, 0.26f, 0.13f}, {2, 0.58f, 0.93f, 0.2f, false}, {3, 0.1f, 0.9f, 0.3f, false}};
	s.run(0.5);
	CHECK(s.followed() == 1 && !s.tracker.locked());
	s.actors.erase(s.actors.begin());
	s.actors.push_back({4, 0.6f, 0.3f, 0.13f});
	s.run(1);
	CHECK(s.followed() == 0);
	s.run(5);
	CHECK(s.followed() == 4);
}

static void followsWhileTheCameraPans()
{
	Stage s;
	s.actors = {{1, 0.2f}, {2, 0.35f}, {3, 0.5f}, {4, 0.65f}};
	s.run(0.5);
	CHECK(s.lock(0.35f, 0.4f));
	for (int i = 0; i < 12; i++) {
		const float move = i < 6 ? 0.07f : -0.07f;
		for (Actor &a : s.actors)
			a.x += move;
		s.step({move, 0, true, false});
		CHECK(s.followed() == 2);
	}
	CHECK(s.reads < 40);
}

int main()
{
	followsTheClickedPerson();
	clickChoosesSomeoneWhoIsStillThere();
	keepsPeopleWhenTheirShiftIsOnlyGuessed();
	measuresWalkingWhenTheShiftIsOnlyGuessed();
	keepsTheRightPersonWhenTwoCross();
	neverSwapsToSomeoneElse();
	waitsForTheFaceAfterACut();
	recognisesSomeoneWhoJumpsInThePicture();
	survivesShortGapsAndTurningAround();
	holdsWhenLockedFromBehindAndLost();
	picksTheSpeakerAndNotTheAudience();
	choosesAgainAtOnceWhenNoFaceIsKnown();
	followsWhileTheCameraPans();
	std::puts("tracker ok");
}
