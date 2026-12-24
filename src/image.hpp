#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

struct Box {
	float left = 0;
	float top = 0;
	float right = 0;
	float bottom = 0;

	float width() const { return right - left; }
	float height() const { return bottom - top; }
	float area() const { return std::max(0.f, width()) * std::max(0.f, height()); }
	float centreX() const { return (left + right) / 2; }
	float centreY() const { return (top + bottom) / 2; }
	bool contains(float x, float y) const { return x >= left && x <= right && y >= top && y <= bottom; }
	Box moved(float x, float y) const { return {left + x, top + y, right + x, bottom + y}; }
	float shared(const Box &other) const
	{
		return Box{std::max(left, other.left), std::max(top, other.top), std::min(right, other.right),
			   std::min(bottom, other.bottom)}
			.area();
	}
	float overlap(const Box &other) const
	{
		const float both = shared(other);
		const float either = area() + other.area() - both;
		return either > 0 ? both / either : 0;
	}
};

struct Frame {
	int width = 0;
	int height = 0;
	double time = 0;
	std::vector<uint8_t> bgra;

	const uint8_t *pixel(int x, int y) const { return &bgra[(static_cast<size_t>(y) * width + x) * 4]; }
};

struct Gray {
	int width = 0;
	int height = 0;
	std::vector<float> pixels;

	float at(int x, int y) const { return pixels[static_cast<size_t>(y) * width + x]; }
};

struct Affine {
	double a = 1, b = 0, x = 0;
	double c = 0, d = 1, y = 0;
};

std::vector<float> shrink(const Frame &frame, int width, int height);
Gray luma(const Frame &frame, int width, int height);
std::vector<float> warp(const Frame &frame, const Affine &toFrame, int width, int height, bool rgb);
Affine align(const std::array<float, 10> &from, const std::array<float, 10> &to);
