#pragma once

#include "image.hpp"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct Person {
	Box head;
	float score = 0;
	std::optional<Box> face;
	std::optional<Box> body;
};

using Identity = std::array<float, 128>;

struct FaceReading {
	Identity identity;
	float score;
	float roll;
	float turn;
	float strength;
};

float similarity(const Identity &a, const Identity &b);

enum class Device { GraphicsCard, SoftwareCard, Processor };

class Vision {
public:
	Vision(const std::string &folder, Device device);
	~Vision();

	std::vector<Person> people(const Frame &frame);
	std::optional<FaceReading> read(const Frame &frame, const Box &head);

private:
	struct Models;
	std::unique_ptr<Models> models;
};
