#pragma once

#include <cmath>
#include <string>

class SketchEmulator {
public:
	double pan = 0;
	double tilt = 0;
	std::string received;

	void receive(char byte, double time)
	{
		advance(time);
		received += byte;
		if (byte >= '1' && byte <= '9') {
			interval = table[byte - '1'];
		} else if (byte == 'R' || byte == 'L' || byte == 'U' || byte == 'D' || byte == 'S') {
			command = byte;
			heard = time;
		}
	}

	void advance(double time)
	{
		const double until = std::min(time, heard + 0.25);
		if (until > clock) {
			const double steps = (until - clock) * 1e6 / interval;
			pan += command == 'R' ? steps : command == 'L' ? -steps : 0;
			tilt += command == 'U' ? steps : command == 'D' ? -steps : 0;
		}
		clock = std::max(clock, time);
	}

	bool moving(double time) const { return command != 'S' && time < heard + 0.25; }

private:
	static constexpr double table[9] = {20000, 15000, 10000, 7000, 5000, 3500, 2200, 1400, 800};
	char command = 'S';
	double interval = 6000;
	double heard = -1;
	double clock = 0;
};
