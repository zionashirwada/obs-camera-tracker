#pragma once

#include "vision.hpp"

#include <atomic>
#include <functional>

class Sight {
public:
	using Log = std::function<void(const std::string &)>;

	Sight(std::string folder, Log log, Device first = Device::GraphicsCard)
		: folder(std::move(folder)), log(std::move(log)), used(first)
	{
	}

	std::vector<Person> people(const Frame &frame);
	std::optional<Identity> identity(const Frame &frame, const Box &head) { return vision->identity(frame, head); }
	Device device() const { return used; }
	bool checked() const { return !judge; }

private:
	void open();
	void useProcessor(const std::string &reason);
	void check(const Frame &frame, const std::vector<Person> &found);

	std::string folder;
	Log log;
	std::atomic<Device> used;
	std::unique_ptr<Vision> vision;
	std::unique_ptr<Vision> judge;
	double nextCheck = 0;
};
