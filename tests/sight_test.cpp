#include "../src/rig.hpp"
#include "../src/sight.hpp"
#include "check.hpp"

#include <QImage>

static Frame load(const QString &path, bool mirrored)
{
	const QImage image = QImage(path).convertToFormat(QImage::Format_ARGB32).mirrored(mirrored, false);
	CHECK(!image.isNull());
	return {image.width(), image.height(), 0, {image.constBits(), image.constBits() + image.sizeInBytes()}};
}

static const Person &nearest(const std::vector<Person> &people, float x)
{
	CHECK(!people.empty());
	return *std::min_element(people.begin(), people.end(), [&](const Person &a, const Person &b) {
		return std::abs(a.head.centreX() - x) < std::abs(b.head.centreX() - x);
	});
}

static size_t certain(const std::vector<Person> &people)
{
	return std::count_if(people.begin(), people.end(), [](const Person &person) { return person.score > 0.6f; });
}

int main(int count, char **names)
{
	CHECK(count == 3);
	const Frame pair = load(names[2], false), mirrored = load(names[2], true);
	std::string said;
	const auto log = [&](const std::string &text) { std::puts((said = text).c_str()); };
	const Box left{0.157f, 0.149f, 0.356f, 0.581f}, right{0.639f, 0.113f, 0.847f, 0.551f};
	const int chin = pair.height * 3 / 5;
	const Frame headless{pair.width, pair.height - chin, 0, {pair.pixel(0, chin), pair.bgra.data() + pair.bgra.size()}};

#ifdef _WIN32
	const std::vector<Device> devices = {Device::Processor, Device::SoftwareCard};
#else
	const std::vector<Device> devices = {Device::Processor};
#endif
	for (const Device device : devices) {
		Sight sight(names[1], log, device);
		const std::vector<Person> found = sight.people(pair);
		CHECK(sight.device() == device);
		CHECK(certain(found) == 2);
		CHECK(nearest(found, 0.25f).head.overlap(left) > 0.93f);
		CHECK(nearest(found, 0.75f).head.overlap(right) > 0.93f);

		const std::vector<Person> bodies = sight.people(headless);
		CHECK(certain(bodies) == 0 && std::any_of(bodies.begin(), bodies.end(), [](const Person &p) { return p.score == 0; }));

		const double started = now();
		sight.people(pair);
		std::printf("%s: %.0f ms\n", device == Device::Processor ? "processor" : "software card", (now() - started) * 1000);
		CHECK(sight.device() == Device::Processor);
		CHECK(device == Device::Processor || said.find("too slow") != std::string::npos);

		const auto one = sight.identity(pair, left), other = sight.identity(pair, right);
		const std::vector<Person> flipped = sight.people(mirrored);
		const auto again = sight.identity(mirrored, nearest(flipped, 0.75f).head);
		CHECK(one && other && again);
		std::printf("same person %.2f, different person %.2f\n", similarity(*one, *again), similarity(*one, *other));
		CHECK(similarity(*one, *again) > 0.55f);
		CHECK(similarity(*one, *other) < 0.35f);
	}
	std::puts("sight ok");
}
