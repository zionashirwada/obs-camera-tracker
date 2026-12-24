#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct Port {
	std::string device;
	std::string label;
};

class Serial {
public:
	Serial() = default;
	Serial(const Serial &) = delete;
	Serial &operator=(const Serial &) = delete;
	~Serial() { close(); }

	bool open(const std::string &device, int baud);
	bool write(const std::string &bytes);
	void close();
	bool isOpen() const { return handle != closed; }

	static std::vector<Port> list();

private:
	static constexpr intptr_t closed = -1;
	intptr_t handle = closed;
};
