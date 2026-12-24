#include "../src/shift.hpp"
#include "check.hpp"

#include <cmath>
#include <random>

static float stage(double x, double y)
{
	double value = 60;
	for (int i = 1; i <= 9; i++)
		value += 9 * std::sin(x * 0.045 * i + i * i) * std::cos(y * 0.06 * i + 2.3 * i);
	return static_cast<float>(value);
}

static Gray view(double left, double top, float gain = 1, double person = -100, unsigned seed = 1)
{
	std::mt19937 random(seed);
	std::normal_distribution<float> noise(0, 1.5f);
	Gray gray{160, 90, std::vector<float>(160 * 90)};
	for (int y = 0; y < 90; y++)
		for (int x = 0; x < 160; x++) {
			const bool body = std::abs(x - person) < 22 && y > 20;
			gray.pixels[static_cast<size_t>(y) * 160 + x] =
				static_cast<float>(body ? 150 + 60 * std::sin((x - person) * 0.5 + y * 0.4)
							: stage(x + left, y + top)) *
					gain +
				noise(random);
		}
	return gray;
}

int main()
{
	const Gray still = view(0, 0);
	for (const double move : {0.0, 0.3, 1.0, -2.6, 7.4, -18.2, 31.0}) {
		const Shift shift = measureShift(still, view(move, move / 4, 1, -100, 2), {});
		CHECK(shift.measured && !shift.cut);
		CHECK(std::abs(shift.x * 160 + move) < 0.15);
		CHECK(std::abs(shift.y * 90 + move / 4) < 0.15);
	}

	const Shift dimmed = measureShift(still, view(4, 0, 0.6f, -100, 3), {});
	CHECK(dimmed.measured && std::abs(dimmed.x * 160 + 4) < 0.3);

	const std::vector<Box> person = {{0.3f, 0.2f, 0.65f, 1}};
	for (unsigned seed = 10; seed < 40; seed++) {
		const Shift walking = measureShift(view(0, 0, 1, 75, seed), view(3, 0, 1, 84, seed + 100), person);
		CHECK(walking.measured && std::abs(walking.x * 160 + 3) < 0.2);
	}

	CHECK(measureShift(still, view(900, 400, 1, -100, 5), {}).cut);
	CHECK(!measureShift(Gray{160, 90, std::vector<float>(160 * 90, 4)}, Gray{160, 90, std::vector<float>(160 * 90, 4)}, {})
		       .measured);
	std::puts("shift ok");
}
