#include "image.hpp"

#include <cmath>

namespace {

struct Span {
	int first;
	std::vector<float> weights;
};

std::vector<Span> spans(int from, int to)
{
	std::vector<Span> result(to);
	const double scale = static_cast<double>(from) / to;
	for (int i = 0; i < to; i++) {
		const double start = i * scale;
		const double end = std::min<double>(from, start + scale);
		Span &span = result[i];
		if (scale <= 1) {
			const double centre = std::clamp(start + scale / 2 - 0.5, 0.0, from - 1.0);
			span.first = std::min(static_cast<int>(centre), std::max(0, from - 2));
			const float second = static_cast<float>(centre - span.first);
			span.weights = {1 - second, second};
			if (from == 1)
				span.weights = {1};
			continue;
		}
		span.first = static_cast<int>(start);
		for (int p = span.first; p < end && p < from; p++)
			span.weights.push_back(static_cast<float>((std::min<double>(end, p + 1) - std::max<double>(start, p)) / (end - start)));
	}
	return result;
}

}

std::vector<float> shrink(const Frame &frame, int width, int height)
{
	const auto across = spans(frame.width, width);
	const auto down = spans(frame.height, height);
	const size_t plane = static_cast<size_t>(width) * height;
	std::vector<float> result(plane * 3);
	std::vector<float> row(static_cast<size_t>(frame.width) * 3);

	for (int y = 0; y < height; y++) {
		std::fill(row.begin(), row.end(), 0.f);
		for (size_t i = 0; i < down[y].weights.size(); i++) {
			const float weight = down[y].weights[i];
			const uint8_t *from = frame.pixel(0, down[y].first + static_cast<int>(i));
			for (int x = 0; x < frame.width; x++) {
				row[x * 3 + 0] += weight * from[x * 4 + 0];
				row[x * 3 + 1] += weight * from[x * 4 + 1];
				row[x * 3 + 2] += weight * from[x * 4 + 2];
			}
		}
		float *to = &result[static_cast<size_t>(y) * width];
		for (int x = 0; x < width; x++) {
			float sum[3]{};
			const float *from = &row[static_cast<size_t>(across[x].first) * 3];
			for (const float weight : across[x].weights) {
				sum[0] += weight * from[0];
				sum[1] += weight * from[1];
				sum[2] += weight * from[2];
				from += 3;
			}
			to[x] = sum[0];
			to[x + plane] = sum[1];
			to[x + plane * 2] = sum[2];
		}
	}
	return result;
}

Gray luma(const Frame &frame, int width, int height)
{
	const std::vector<float> colour = shrink(frame, width, height);
	const size_t plane = static_cast<size_t>(width) * height;
	Gray gray{width, height, std::vector<float>(plane)};
	for (size_t i = 0; i < plane; i++)
		gray.pixels[i] = 0.114f * colour[i] + 0.587f * colour[i + plane] + 0.299f * colour[i + plane * 2];
	return gray;
}

std::vector<float> warp(const Frame &frame, const Affine &m, int width, int height, bool rgb)
{
	const size_t plane = static_cast<size_t>(width) * height;
	std::vector<float> result(plane * 3);
	for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
			const double fromX = m.a * x + m.b * y + m.x;
			const double fromY = m.c * x + m.d * y + m.y;
			const int left = static_cast<int>(std::floor(fromX));
			const int top = static_cast<int>(std::floor(fromY));
			const float right = static_cast<float>(fromX - left);
			const float low = static_cast<float>(fromY - top);
			const float weights[4] = {(1 - right) * (1 - low), right * (1 - low), (1 - right) * low, right * low};
			for (int i = 0; i < 4; i++) {
				const int px = left + (i & 1);
				const int py = top + (i >> 1);
				if (px < 0 || py < 0 || px >= frame.width || py >= frame.height)
					continue;
				const uint8_t *from = frame.pixel(px, py);
				for (int c = 0; c < 3; c++)
					result[plane * c + static_cast<size_t>(y) * width + x] +=
						weights[i] * from[rgb ? 2 - c : c];
			}
		}
	}
	return result;
}

Affine align(const std::array<float, 10> &from, const std::array<float, 10> &to)
{
	double fromX = 0, fromY = 0, toX = 0, toY = 0;
	for (int i = 0; i < 5; i++) {
		fromX += from[i * 2] / 5;
		fromY += from[i * 2 + 1] / 5;
		toX += to[i * 2] / 5;
		toY += to[i * 2 + 1] / 5;
	}
	double along = 0, turned = 0, size = 0;
	for (int i = 0; i < 5; i++) {
		const double fx = from[i * 2] - fromX, fy = from[i * 2 + 1] - fromY;
		const double tx = to[i * 2] - toX, ty = to[i * 2 + 1] - toY;
		along += fx * tx + fy * ty;
		turned += fx * ty - fy * tx;
		size += fx * fx + fy * fy;
	}
	const double a = along / size, b = turned / size;
	return {a, -b, toX - a * fromX + b * fromY, b, a, toY - b * fromX - a * fromY};
}
