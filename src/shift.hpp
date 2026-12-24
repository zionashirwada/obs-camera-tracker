#pragma once

#include "image.hpp"

#include <vector>

struct Shift {
	float x = 0;
	float y = 0;
	bool measured = false;
	bool cut = false;
};

Shift measureShift(const Gray &before, const Gray &after, const std::vector<Box> &people);
