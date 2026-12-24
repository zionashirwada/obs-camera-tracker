#include "serial.hpp"

#include <fcntl.h>
#include <filesystem>
#include <termios.h>
#include <unistd.h>

bool Serial::open(const std::string &device, int baud)
{
	close();
	const int port = ::open(device.c_str(), O_RDWR | O_NOCTTY | O_NONBLOCK);
	if (port < 0)
		return false;
	termios state{};
	bool ready = tcgetattr(port, &state) == 0;
	cfmakeraw(&state);
	state.c_cflag |= CLOCAL | CREAD;
	ready = ready && cfsetspeed(&state, baud) == 0 && tcsetattr(port, TCSANOW, &state) == 0;
	if (!ready) {
		::close(port);
		return false;
	}
	handle = port;
	return true;
}

bool Serial::write(const std::string &bytes)
{
	return isOpen() && ::write(static_cast<int>(handle), bytes.data(), bytes.size()) ==
				   static_cast<ssize_t>(bytes.size());
}

void Serial::close()
{
	if (isOpen())
		::close(static_cast<int>(handle));
	handle = closed;
}

std::vector<Port> Serial::list()
{
	std::vector<Port> ports;
	std::error_code failed;
	for (const auto &entry : std::filesystem::directory_iterator("/dev", failed)) {
		const std::string path = entry.path().string();
		if (path.starts_with("/dev/cu.usb") || path.starts_with("/dev/ttyUSB") ||
		    path.starts_with("/dev/ttyACM"))
			ports.push_back({path, entry.path().filename().string()});
	}
	return ports;
}
