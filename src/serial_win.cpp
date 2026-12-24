#include "serial.hpp"

#include <windows.h>
#include <initguid.h>
#include <devguid.h>
#include <setupapi.h>

#include <algorithm>

bool Serial::open(const std::string &device, int baud)
{
	close();
	HANDLE port = CreateFileA(("\\\\.\\" + device).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
				  OPEN_EXISTING, 0, nullptr);
	if (port == INVALID_HANDLE_VALUE)
		return false;

	DCB state{};
	state.DCBlength = sizeof(state);
	bool ready = GetCommState(port, &state);
	state.BaudRate = baud;
	state.ByteSize = 8;
	state.Parity = NOPARITY;
	state.StopBits = ONESTOPBIT;
	state.fBinary = TRUE;
	state.fParity = FALSE;
	state.fOutxCtsFlow = FALSE;
	state.fOutxDsrFlow = FALSE;
	state.fDsrSensitivity = FALSE;
	state.fOutX = FALSE;
	state.fInX = FALSE;
	state.fNull = FALSE;
	state.fAbortOnError = FALSE;
	state.fDtrControl = DTR_CONTROL_ENABLE;
	state.fRtsControl = RTS_CONTROL_ENABLE;

	COMMTIMEOUTS timeouts{};
	timeouts.ReadIntervalTimeout = MAXDWORD;
	timeouts.WriteTotalTimeoutConstant = 200;

	ready = ready && SetCommState(port, &state) && SetCommTimeouts(port, &timeouts);
	if (!ready) {
		CloseHandle(port);
		return false;
	}
	handle = reinterpret_cast<intptr_t>(port);
	return true;
}

bool Serial::write(const std::string &bytes)
{
	if (!isOpen())
		return false;
	DWORD written = 0;
	return WriteFile(reinterpret_cast<HANDLE>(handle), bytes.data(), static_cast<DWORD>(bytes.size()), &written,
			 nullptr) &&
	       written == bytes.size();
}

void Serial::close()
{
	if (isOpen())
		CloseHandle(reinterpret_cast<HANDLE>(handle));
	handle = closed;
}

std::vector<Port> Serial::list()
{
	std::vector<Port> ports;
	HDEVINFO devices = SetupDiGetClassDevsA(&GUID_DEVCLASS_PORTS, nullptr, nullptr, DIGCF_PRESENT);
	if (devices == INVALID_HANDLE_VALUE)
		return ports;

	SP_DEVINFO_DATA info{};
	info.cbSize = sizeof(info);
	for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &info); i++) {
		char name[64]{};
		DWORD size = sizeof(name) - 1;
		HKEY key = SetupDiOpenDevRegKey(devices, &info, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
		if (key == INVALID_HANDLE_VALUE)
			continue;
		const LSTATUS found =
			RegQueryValueExA(key, "PortName", nullptr, nullptr, reinterpret_cast<BYTE *>(name), &size);
		RegCloseKey(key);
		if (found != ERROR_SUCCESS || strncmp(name, "COM", 3) != 0)
			continue;

		char label[256]{};
		SetupDiGetDeviceRegistryPropertyA(devices, &info, SPDRP_FRIENDLYNAME, nullptr,
						  reinterpret_cast<BYTE *>(label), sizeof(label) - 1, nullptr);
		ports.push_back({name, label[0] ? label : name});
	}
	SetupDiDestroyDeviceInfoList(devices);

	HKEY active;
	if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_READ, &active) != ERROR_SUCCESS)
		return ports;
	for (DWORD i = 0;; i++) {
		char device[256], name[64]{};
		DWORD deviceSize = sizeof(device), nameSize = sizeof(name) - 1;
		if (RegEnumValueA(active, i, device, &deviceSize, nullptr, nullptr, reinterpret_cast<BYTE *>(name),
				  &nameSize) != ERROR_SUCCESS)
			break;
		if (std::none_of(ports.begin(), ports.end(), [&](const Port &port) { return port.device == name; }))
			ports.push_back({name, name});
	}
	RegCloseKey(active);
	return ports;
}
