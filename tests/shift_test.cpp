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

static Gray room(unsigned number, double left, double top)
{
	std::mt19937 random(number);
	std::uniform_real_distribution<double> phase(0, 6.28), pitch(0.02, 0.46);
	std::normal_distribution<double> noise(0, 1.5);
	double waves[9][4];
	for (auto &wave : waves)
		for (int i = 0; i < 4; i++)
			wave[i] = i < 2 ? phase(random) : pitch(random);
	Gray gray{160, 90, std::vector<float>(160 * 90)};
	for (int y = 0; y < 90; y++)
		for (int x = 0; x < 160; x++) {
			double value = 90 + noise(random);
			for (const auto &wave : waves)
				value += 9 * std::sin((x + left) * wave[2] + wave[0]) * std::cos((y + top) * wave[3] + wave[1]);
			gray.pixels[static_cast<size_t>(y) * 160 + x] = static_cast<float>(value);
		}
	return gray;
}

static Gray view(double left, double top, float gain = 1, double person = -100, unsigned seed = 1, float grain = 1.5f)
{
	std::mt19937 random(seed);
	std::normal_distribution<float> noise(0, grain);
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

static Gray plainWall(double person, unsigned seed)
{
	Gray gray = view(0, 0, 1, person, seed, 0.3f);
	for (int i = 0; i < 160 * 90; i++)
		if (std::abs(i % 160 - person) >= 22 || i / 160 <= 20)
			gray.pixels[i] = 40;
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
		const Shift dark = measureShift(view(0, 0, 0.35f, 75, seed, 0.3f), view(9, 0, 0.35f, 80, seed + 100, 0.3f), person);
		CHECK(dark.measured && std::abs(dark.x * 160 + 9) < 0.2);

		CHECK(!measureShift(plainWall(4, seed), plainWall(7, seed + 100), {}).measured);
		const std::vector<Box> tight = {{63 / 160.f, 26 / 90.f, 97 / 160.f, 1}};
		CHECK(!measureShift(plainWall(80, seed), plainWall(80, seed + 100), tight).measured);
	}

	std::mt19937 random(9);
	std::uniform_real_distribution<double> across(-45, 45), down(-20, 20);
	for (unsigned number = 1; number <= 120; number++) {
		const double x = across(random), y = down(random);
		const Gray here = room(number, 0, 0);
		const Shift moved = measureShift(here, room(number, x, y), {});
		CHECK(!moved.cut && (!moved.measured || std::abs(moved.x * 160 + x) < 0.5));
		CHECK(measureShift(here, room(number + 1000, 0, 0), {}).cut);
		const std::vector<Box> closeUp = {{0, 0, 1, 1}};
		const Shift filled = measureShift(here, room(number, x / 9, y / 9), closeUp);
		CHECK(!filled.cut && !filled.measured);
		CHECK(measureShift(here, room(number + 1000, 0, 0), closeUp).cut);
	}
	CHECK(!measureShift(Gray{160, 90, std::vector<float>(160 * 90, 4)}, Gray{160, 90, std::vector<float>(160 * 90, 4)}, {})
		       .measured);
	std::puts("shift ok");
}
