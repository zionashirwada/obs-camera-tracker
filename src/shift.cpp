#include "shift.hpp"

#include <cmath>
#include <optional>

namespace {

constexpr int patch = 12;
constexpr int coarse = 4;
constexpr int block = 5;
constexpr int margin = 2;
constexpr int widerThanAPerson = 40;
constexpr float sameSpot = 0.6f;
constexpr float leastDetail = 0.5f;
constexpr float sameBackground = 0.77f;
constexpr float samePicture = 0.55f;

Gray reduce(const Gray &from, int by)
{
	Gray to{from.width / by, from.height / by, {}};
	to.pixels.resize(static_cast<size_t>(to.width) * to.height);
	for (int y = 0; y < to.height; y++)
		for (int x = 0; x < to.width; x++) {
			float sum = 0;
			for (int i = 0; i < by * by; i++)
				sum += from.at(x * by + i % by, y * by + i / by);
			to.pixels[static_cast<size_t>(y) * to.width + x] = sum / (by * by);
		}
	return to;
}

float sample(const Gray &gray, float x, float y)
{
	const int left = static_cast<int>(x);
	const int top = static_cast<int>(y);
	const float right = x - left, low = y - top;
	return (gray.at(left, top) * (1 - right) + gray.at(left + 1, top) * right) * (1 - low) +
	       (gray.at(left, top + 1) * (1 - right) + gray.at(left + 1, top + 1) * right) * low;
}

std::vector<uint8_t> covered(const Gray &gray, const std::vector<Box> &people, int around)
{
	std::vector<uint8_t> mask(gray.pixels.size());
	for (const Box &box : people) {
		const int left = std::max(0, static_cast<int>(box.left * gray.width) - around);
		const int right = std::min(gray.width, static_cast<int>(std::ceil(box.right * gray.width)) + around);
		const int bottom = std::min(gray.height, static_cast<int>(std::ceil(box.bottom * gray.height)) + around);
		for (int y = std::max(0, static_cast<int>(box.top * gray.height) - around); y < bottom; y++)
			for (int x = left; x < right; x++)
				mask[static_cast<size_t>(y) * gray.width + x] = 1;
	}
	return mask;
}

float likeness(const Gray &a, const Gray &b, const std::vector<uint8_t> &mask, int shiftX, int shiftY)
{
	float total = 0;
	int blocks = 0, possible = 0;
	for (int top = 0; top + block <= a.height; top += block)
		for (int left = 0; left + block <= a.width; left += block) {
			float sumA = 0, sumB = 0, sumAA = 0, sumBB = 0, sumAB = 0;
			int count = 0, open = 0;
			for (int i = 0; i < block * block; i++) {
				const int x = left + i % block, y = top + i / block;
				if (mask[static_cast<size_t>(y) * a.width + x])
					continue;
				open++;
				if (x + shiftX < 0 || y + shiftY < 0 || x + shiftX >= b.width || y + shiftY >= b.height)
					continue;
				const float pa = a.at(x, y), pb = b.at(x + shiftX, y + shiftY);
				sumA += pa;
				sumB += pb;
				sumAA += pa * pa;
				sumBB += pb * pb;
				sumAB += pa * pb;
				count++;
			}
			possible += open * 2 > block * block;
			if (count * 2 <= block * block)
				continue;
			const float spreadA = sumAA - sumA * sumA / count, spreadB = sumBB - sumB * sumB / count;
			const float same = sumAB - sumA * sumB / count;
			const float quiet = static_cast<float>(count);
			total += std::max(0.f, (same + quiet) / std::sqrt((spreadA + quiet) * (spreadB + quiet)));
			blocks++;
		}
	return blocks * 3 >= possible && blocks ? total / blocks : 0;
}

struct Step {
	float x, y;
	int left = 0;
};

std::optional<Step> follow(const Gray &a, const Gray &b, int left, int top, Step guess)
{
	float xx = 0, xy = 0, yy = 0;
	for (int y = top; y < top + patch; y++)
		for (int x = left; x < left + patch; x++) {
			const float gx = (a.at(x + 1, y) - a.at(x - 1, y)) / 2;
			const float gy = (a.at(x, y + 1) - a.at(x, y - 1)) / 2;
			xx += gx * gx;
			xy += gx * gy;
			yy += gy * gy;
		}
	const float weakest = (xx + yy - std::sqrt((xx - yy) * (xx - yy) + 4 * xy * xy)) / 2;
	if (weakest < leastDetail * patch * patch)
		return {};

	const float determinant = xx * yy - xy * xy;
	float difference = 0;
	for (int round = 0; round < 12; round++) {
		if (left + guess.x < 0 || top + guess.y < 0 || left + patch + guess.x >= b.width - 1 ||
		    top + patch + guess.y >= b.height - 1)
			return {};
		float seen[patch * patch];
		float meanA = 0, meanB = 0;
		for (int i = 0; i < patch * patch; i++) {
			const int x = left + i % patch, y = top + i / patch;
			seen[i] = sample(b, x + guess.x, y + guess.y);
			meanA += a.at(x, y) / (patch * patch);
			meanB += seen[i] / (patch * patch);
		}
		float spread = 0, together = 0;
		for (int i = 0; i < patch * patch; i++) {
			const float value = a.at(left + i % patch, top + i / patch) - meanA;
			spread += value * value;
			together += value * (seen[i] - meanB);
		}
		const float contrast = std::clamp(together / spread, 0.3f, 3.f);
		float ex = 0, ey = 0;
		difference = 0;
		for (int i = 0; i < patch * patch; i++) {
			const int x = left + i % patch, y = top + i / patch;
			const float error = a.at(x, y) - meanA - (seen[i] - meanB) / contrast;
			ex += error * (a.at(x + 1, y) - a.at(x - 1, y)) / 2;
			ey += error * (a.at(x, y + 1) - a.at(x, y - 1)) / 2;
			difference += error * error;
		}
		const Step move{(yy * ex - xy * ey) / determinant, (xx * ey - xy * ex) / determinant};
		guess.x += std::clamp(move.x, -2.f, 2.f);
		guess.y += std::clamp(move.y, -2.f, 2.f);
		if (std::abs(move.x) + std::abs(move.y) < 0.02f)
			break;
	}
	return difference < 0.35f * (xx + yy) ? std::optional(guess) : std::nullopt;
}

}

Shift measureShift(const Gray &before, const Gray &after, const std::vector<Box> &people)
{
	const Gray smallBefore = reduce(before, coarse), smallAfter = reduce(after, coarse);
	std::vector<uint8_t> smallMask = covered(smallBefore, people, 0);
	const bool hidden = std::count(smallMask.begin(), smallMask.end(), 0) * 7 < static_cast<int>(smallMask.size());
	if (hidden)
		smallMask.assign(smallMask.size(), 0);
	const int reachX = smallBefore.width / 3, reachY = smallBefore.height / 3;
	Step guess{};
	float alike = likeness(smallBefore, smallAfter, smallMask, 0, 0) + 0.02f;
	for (int y = -reachY; y <= reachY; y++)
		for (int x = -reachX; x <= reachX; x++) {
			const float value = likeness(smallBefore, smallAfter, smallMask, x, y);
			if (value > alike) {
				alike = value;
				guess = {static_cast<float>(x * coarse), static_cast<float>(y * coarse)};
			}
		}

	const std::vector<uint8_t> mask = covered(before, people, margin);
	std::vector<Step> found;
	for (int top = 2; top + patch < before.height - 1; top += patch / 2)
		for (int left = 2; left + patch < before.width - 1; left += patch / 2) {
			const uint8_t *corner = &mask[static_cast<size_t>(top) * before.width + left];
			const size_t low = static_cast<size_t>(patch) * before.width;
			if (corner[0] || corner[patch] || corner[low] || corner[low + patch] ||
			    corner[low / 2 + patch / 2])
				continue;
			if (const auto step = follow(before, after, left, top, guess))
				found.push_back({step->x, step->y, left});
		}

	size_t most = 0;
	int spread = 0;
	Step centre{};
	for (const Step &one : found) {
		size_t agree = 0;
		int first = before.width, last = 0;
		Step sum{};
		for (const Step &other : found)
			if (std::abs(one.x - other.x) < sameSpot && std::abs(one.y - other.y) < sameSpot) {
				agree++;
				sum.x += other.x;
				sum.y += other.y;
				first = std::min(first, other.left);
				last = std::max(last, other.left);
			}
		if (agree > most) {
			most = agree;
			centre = {sum.x / agree, sum.y / agree};
			spread = last - first + patch;
		}
	}
	Shift result;
	const bool agreed = most >= 6 && most * 3 >= found.size();
	result.measured = agreed && spread >= widerThanAPerson;
	if (result.measured) {
		result.x = centre.x / before.width;
		result.y = centre.y / before.height;
	}
	result.cut = !agreed && alike < (hidden ? samePicture : sameBackground);
	return result;
}
