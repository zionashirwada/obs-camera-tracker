#include "sight.hpp"
#include "rig.hpp"

#include <stdexcept>

static constexpr float certain = 0.6f;
static constexpr float alike = 0.6f;

static bool covers(const std::vector<Person> &found, const std::vector<Person> &expected)
{
	return std::all_of(expected.begin(), expected.end(), [&](const Person &person) {
		return person.score < certain || std::any_of(found.begin(), found.end(), [&](const Person &other) {
			       return other.head.overlap(person.head) > alike;
		       });
	});
}

static bool anyCertain(const std::vector<Person> &people)
{
	return std::any_of(people.begin(), people.end(), [](const Person &person) { return person.score >= certain; });
}

std::vector<Person> Sight::people(const Frame &frame)
{
	if (!vision)
		open();
	if (used != Device::Processor) {
		try {
			const double started = now();
			std::vector<Person> found = vision->people(frame);
			check(frame, found, now() - started);
			return found;
		} catch (const std::exception &problem) {
			useProcessor(problem.what());
		}
	}
	return vision->people(frame);
}

void Sight::open()
{
	if (used == Device::Processor) {
		vision = std::make_unique<Vision>(folder, Device::Processor);
		return;
	}
	judge = std::make_unique<Vision>(folder, Device::Processor);
	try {
		vision = std::make_unique<Vision>(folder, used);
	} catch (const std::exception &problem) {
		useProcessor(problem.what());
	}
}

void Sight::useProcessor(const std::string &reason)
{
	log("using the processor instead of the graphics card: " + reason);
	used = Device::Processor;
	vision = judge ? std::move(judge) : std::make_unique<Vision>(folder, Device::Processor);
}

void Sight::check(const Frame &frame, const std::vector<Person> &found, double took)
{
	if (!judge || now() < nextCheck)
		return;
	const double started = now();
	const std::vector<Person> expected = judge->people(frame);
	const double processorTook = now() - started;
	nextCheck = now() + 1;
	if (agreed) {
		if (took > 2 * processorTook)
			throw std::runtime_error("it is too slow");
		judge.reset();
		return;
	}
	if (!anyCertain(found) && !anyCertain(expected))
		return;
	if (!covers(found, expected) || !covers(expected, found))
		throw std::runtime_error("it does not find the same people");
	agreed = true;
	log("the graphics card finds the same people as the processor");
}
