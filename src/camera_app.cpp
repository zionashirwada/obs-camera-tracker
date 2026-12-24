#include "camera_app.hpp"

#include <obs-module.h>
#include <util/platform.h>

#include <algorithm>
#include <cstdlib>
#include <memory>

namespace {

struct Release {
	void operator()(obs_data_t *data) const { obs_data_release(data); }
	void operator()(obs_source_t *source) const { obs_source_release(source); }
	void operator()(char *text) const { bfree(text); }
};
using Data = std::unique_ptr<obs_data_t, Release>;
using Source = std::unique_ptr<obs_source_t, Release>;
using Text = std::unique_ptr<char, Release>;

bool isCameraType(const obs_source_t *source)
{
	const std::string id = obs_source_get_unversioned_id(source);
	return id == "dshow_input" || id == "decklink-input" || id == "av_capture_input" || id == "macos-avcapture" ||
	       id == "v4l2_input";
}

bool exists(const std::string &id)
{
	return !id.empty() && Source(obs_get_source_by_uuid(id.c_str()));
}

template<typename Apply> void eachField(Settings &s, Apply apply)
{
	apply("port", s.port);
	apply("smooth_sketch", s.smooth);
	apply("reverse_pan", s.invertPan);
	apply("reverse_tilt", s.invertTilt);
	apply("follow_pan", s.followPan);
	apply("follow_tilt", s.followTilt);
	apply("pad_speed", s.padSpeed);
	apply("top_speed", s.topSpeed);
	apply("free_movement", s.deadzone);
	apply("head_height", s.headHeight);
}

struct Reader {
	obs_data_t *data;

	void operator()(const char *key, std::string &to) const
	{
		if (obs_data_has_user_value(data, key))
			to = obs_data_get_string(data, key);
	}
	void operator()(const char *key, bool &to) const
	{
		if (obs_data_has_user_value(data, key))
			to = obs_data_get_bool(data, key);
	}
	void operator()(const char *key, int &to) const
	{
		if (obs_data_has_user_value(data, key))
			to = static_cast<int>(obs_data_get_int(data, key));
	}
};

struct Writer {
	obs_data_t *data;

	void operator()(const char *key, const std::string &from) const
	{
		obs_data_set_string(data, key, from.c_str());
	}
	void operator()(const char *key, bool from) const { obs_data_set_bool(data, key, from); }
	void operator()(const char *key, int from) const { obs_data_set_int(data, key, from); }
};

bool importTestApp(Settings &s)
{
	const char *roaming = std::getenv("APPDATA");
	if (!roaming)
		return false;
	const std::string path = std::string(roaming) + "/NextSystems/CameraTracker/config.json";
	if (!os_file_exists(path.c_str()))
		return false;
	const Data old(obs_data_create_from_json_file(path.c_str()));
	if (!old)
		return false;
	const Reader read{old.get()};
	read("com_port", s.port);
	read("invert_pan", s.invertPan);
	read("invert_tilt", s.invertTilt);
	read("auto_pan", s.followPan);
	read("auto_tilt", s.followTilt);
	read("track_speed", s.topSpeed);
	read("deadzone", s.deadzone);
	return true;
}

void clampFields(Settings &s)
{
	s.padSpeed = std::clamp(s.padSpeed, 1, 9);
	s.topSpeed = std::clamp(s.topSpeed, 1, 9);
	s.deadzone = std::clamp(s.deadzone, 3, 30);
	s.headHeight = std::clamp(s.headHeight, 20, 60);
}

}

CameraApp::CameraApp()
{
	load();
	configureRig();
}

CameraApp::~CameraApp()
{
	shutdown();
}

void CameraApp::shutdown()
{
	stopTracking();
	rig.configure({});
}

void CameraApp::load()
{
	const Text path(obs_module_config_path("settings.json"));
	const Data saved(path ? obs_data_create_from_json_file_safe(path.get(), "bak") : nullptr);
	if (saved) {
		eachField(current, Reader{saved.get()});
	} else if (importTestApp(current)) {
		blog(LOG_INFO, "[camera-tracker] took port, reverse, speed and free movement from the test app");
	}
	clampFields(current);
}

void CameraApp::save() const
{
	const Text folder(obs_module_config_path(""));
	const Text path(obs_module_config_path("settings.json"));
	if (!folder || !path)
		return;
	os_mkdirs(folder.get());
	const Data data(obs_data_create());
	Settings copy = settings();
	eachField(copy, Writer{data.get()});
	if (!obs_data_save_json_safe(data.get(), path.get(), "tmp", "bak"))
		blog(LOG_WARNING, "[camera-tracker] could not save settings to %s", path.get());
}

void CameraApp::configureRig()
{
	const Settings s = settings();
	rig.configure({s.port, s.smooth ? Sketch::Smooth : Sketch::Original, s.invertPan, s.invertTilt});
}

Settings CameraApp::settings() const
{
	std::lock_guard lock(mutex);
	return current;
}

void CameraApp::apply(const Settings &next)
{
	{
		std::lock_guard lock(mutex);
		if (next == current)
			return;
		current = next;
		clampFields(current);
	}
	configureRig();
	save();
}

std::string CameraApp::camera() const
{
	std::lock_guard lock(mutex);
	return cameraId;
}

void CameraApp::setCamera(const std::string &id)
{
	if (id == camera())
		return;
	stopTracking();
	std::lock_guard lock(mutex);
	cameraId = id;
}

std::vector<Choice> CameraApp::cameras() const
{
	struct Found {
		std::vector<Choice> cameras, others;
	} found;
	obs_enum_sources(
		[](void *data, obs_source_t *source) {
			auto &list = *static_cast<Found *>(data);
			if (obs_source_get_output_flags(source) & OBS_SOURCE_VIDEO)
				(isCameraType(source) ? list.cameras : list.others)
					.push_back({obs_source_get_uuid(source), obs_source_get_name(source)});
			return true;
		},
		&found);
	found.cameras.insert(found.cameras.end(), found.others.begin(), found.others.end());
	return found.cameras;
}

void CameraApp::adoptCamera()
{
	if (exists(camera()))
		return;
	std::string only;
	int count = 0;
	for (const Choice &choice : cameras()) {
		const Source source(obs_get_source_by_uuid(choice.id.c_str()));
		if (source && isCameraType(source.get())) {
			only = choice.id;
			count++;
		}
	}
	setCamera(count == 1 ? only : "");
}

void CameraApp::startTracking()
{
	tracking = true;
}

void CameraApp::stopTracking()
{
	tracking = false;
	picking = false;
	rig.stop();
}

void CameraApp::setPicking(bool on)
{
	picking = on;
}

void CameraApp::unlock()
{
	picking = false;
}

void CameraApp::press(int pan, int tilt, bool down)
{
	if (pan)
		heldPan = down ? pan : 0;
	if (tilt)
		heldTilt = down ? tilt : 0;
	if (down)
		stopTracking();
	drivePad();
}

void CameraApp::tick()
{
	if (heldPan || heldTilt)
		drivePad();
}

void CameraApp::drivePad()
{
	const int speed = settings().padSpeed;
	const double rate = Rig::speeds[speed - 1];
	rig.drive(heldPan * rate, heldTilt * rate, speed);
}

Status CameraApp::status() const
{
	Status s;
	s.tracking = tracking;
	s.picking = picking;
	switch (rig.link()) {
	case Link::NoPort:
		s.text = "Choose the Arduino port in settings";
		s.tone = Tone::Busy;
		return s;
	case Link::Missing:
		s.text = "Arduino not connected";
		s.tone = Tone::Bad;
		return s;
	case Link::Ready:
		break;
	}
	s.text = rig.motion().moving() ? "Moving" : "Ready";
	s.tone = Tone::Good;
	return s;
}
