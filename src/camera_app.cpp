#include "camera_app.hpp"
#include "preview.hpp"
#include "sight.hpp"

#include <obs-module.h>
#include <util/platform.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <memory>

namespace {

constexpr double slowest = 1.5;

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

void readLens(Lens &lens, obs_data_t *data)
{
	const auto read = [&](const char *key, double &to, double low, double high) {
		if (const double value = obs_data_get_double(data, key); value >= low && value <= high)
			to = value;
	};
	read("widths_per_step", lens.pan, 0.0001, 0.05);
	read("heights_per_step", lens.tilt, 0.0001, 0.05);
	read("picture_delay", lens.delay, 0.04, 0.7);
	read("learned_at_head_height", lens.head, 0.01, 2);
}

bool differs(const Lens &a, const Lens &b)
{
	return std::abs(a.pan / b.pan - 1) > 0.03 || std::abs(a.tilt / b.tilt - 1) > 0.03 || std::abs(a.delay - b.delay) > 0.02;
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
	configure();
	follower.setLens(lens);
	watcher = std::thread([this] { watch(); });
	helm = std::thread([this] { pilot(); });
}

CameraApp::~CameraApp()
{
	shutdown();
}

void CameraApp::shutdown()
{
	stopTracking();
	quitting = true;
	for (std::thread *thread : {&watcher, &helm})
		if (thread->joinable())
			thread->join();
	eye.watch(false);
	rig.configure({});
}

void CameraApp::load()
{
	const Text path(obs_module_config_path("settings.json"));
	const Data saved(path ? obs_data_create_from_json_file_safe(path.get(), "bak") : nullptr);
	const bool imported = !saved && importTestApp(current);
	if (saved) {
		eachField(current, Reader{saved.get()});
		readLens(lens, saved.get());
	}
	clampFields(current);
	if (imported) {
		blog(LOG_INFO, "[camera-tracker] took port, reverse, speed and free movement from the test app");
		save();
	}
}

void CameraApp::save() const
{
	const Text folder(obs_module_config_path(""));
	const Text path(obs_module_config_path("settings.json"));
	if (!folder || !path)
		return;
	os_mkdirs(folder.get());
	const Data data(obs_data_create());
	Settings copy;
	Lens optics;
	{
		std::lock_guard lock(mutex);
		copy = current;
		optics = lens;
	}
	eachField(copy, Writer{data.get()});
	obs_data_set_double(data.get(), "widths_per_step", optics.pan);
	obs_data_set_double(data.get(), "heights_per_step", optics.tilt);
	obs_data_set_double(data.get(), "picture_delay", optics.delay);
	obs_data_set_double(data.get(), "learned_at_head_height", optics.head);
	if (!obs_data_save_json_safe(data.get(), path.get(), "tmp", "bak"))
		blog(LOG_WARNING, "[camera-tracker] could not save settings to %s", path.get());
}

void CameraApp::configure()
{
	const Settings s = settings();
	const Sketch sketch = s.smooth ? Sketch::Smooth : Sketch::Original;
	rig.configure({s.port, sketch, s.invertPan, s.invertTilt});
	follower.configure({sketch, s.followPan, s.followTilt, s.topSpeed, s.deadzone / 100.0, s.headHeight / 100.0});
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
	configure();
	save();
}

void CameraApp::keepLens()
{
	{
		std::lock_guard lock(mutex);
		const Lens learned = follower.lens();
		if (!differs(learned, lens))
			return;
		lens = learned;
	}
	save();
}

void CameraApp::setCamera(const std::string &id)
{
	if (id == camera())
		return;
	stopTracking();
	eye.choose(id);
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
	adoptCamera();
	std::lock_guard lock(moves);
	heldPan = heldTilt = 0;
	if (health == Health::Broken)
		health = Health::Idle;
	follower.start();
}

void CameraApp::stopTracking()
{
	if (follower.state().active() && lookTime > 0)
		blog(LOG_INFO, "[camera-tracker] stopped, %s", detector().c_str());
	{
		std::lock_guard lock(moves);
		heldPan = heldTilt = 0;
		follower.stop();
		rig.stop();
	}
	keepLens();
}

void CameraApp::setPicking(bool on)
{
	if (on)
		adoptCamera();
	if (on && health == Health::Broken)
		health = Health::Idle;
	follower.setPicking(on);
}

bool CameraApp::pick(float x, float y)
{
	std::lock_guard lock(moves);
	if (!follower.pick(x, y))
		return false;
	heldPan = heldTilt = 0;
	return true;
}

void CameraApp::unlock()
{
	follower.unlock();
}

void CameraApp::calibrate()
{
	adoptCamera();
	std::lock_guard lock(moves);
	heldPan = heldTilt = 0;
	rig.stop();
	follower.calibrate(now());
}

void CameraApp::press(int pan, int tilt, bool down)
{
	std::lock_guard lock(moves);
	if (pan)
		heldPan = down ? pan : 0;
	if (tilt)
		heldTilt = down ? tilt : 0;
	if (down)
		follower.pause();
	drivePad();
}

void CameraApp::drivePad()
{
	const int speed = settings().padSpeed;
	const double rate = Rig::speeds[speed - 1];
	rig.drive(heldPan * rate, heldTilt * rate, speed);
}

void CameraApp::tick()
{
	report();
	{
		std::lock_guard lock(moves);
		if (heldPan || heldTilt)
			drivePad();
	}
	if (const auto found = follower.calibrated()) {
		Settings next = settings();
		next.invertPan ^= found->flipPan;
		next.invertTilt ^= found->flipTilt;
		apply(next);
		{
			std::lock_guard lock(mutex);
			lens = found->lens;
		}
		save();
		blog(LOG_INFO, "[camera-tracker] calibrated: %.5f widths and %.5f heights per step, %.0f ms delay%s%s",
		     found->lens.pan, found->lens.tilt, found->lens.delay * 1000, found->flipPan ? ", pan reversed" : "",
		     found->flipTilt ? ", tilt reversed" : "");
	}
}

void CameraApp::report()
{
	const std::string text = status().text;
	if (text == reported || now() - reportedAt < 1)
		return;
	reported = text;
	reportedAt = now();
	blog(LOG_INFO, "[camera-tracker] %s", text.c_str());
}

void CameraApp::pilot()
{
	bool watching = false;
	while (!quitting) {
		const bool active = follower.state().active();
		if (active != watching)
			awake = active ? now() : std::numeric_limits<double>::infinity();
		watching = active;
		eye.watch(active);
		{
			std::lock_guard lock(moves);
			if (const auto motion = follower.steer(now(), rig.travel()))
				rig.drive(motion->pan, motion->tilt);
		}
		os_sleep_ms(30);
	}
}

void CameraApp::watch()
{
	const char *data = obs_get_module_data_path(obs_current_module());
	Sight sight(data ? data : "", [](const std::string &text) { blog(LOG_INFO, "[camera-tracker] %s", text.c_str()); });
	const Eyes eyes{[&](const Frame &frame) { return sight.people(frame); },
			[&](const Frame &frame, const Box &head) { return sight.identity(frame, head); }};
	Frame frame;

	while (!quitting) {
		if (!eye.take(frame, 0.2))
			continue;
		const double started = now();
		waitingSince = std::numeric_limits<double>::infinity();
		if (health != Health::Ready)
			health = Health::Loading;
		try {
			const bool looked = follower.look(frame, eyes, rig.travel());
			waitingSince = now();
			if (!looked)
				continue;
		} catch (const std::exception &problem) {
			waitingSince = now();
			blog(LOG_ERROR, "[camera-tracker] tracking stopped: %s", problem.what());
			stopTracking();
			health = Health::Broken;
			continue;
		}
		const double spent = now() - started;
		const bool loaded = health.exchange(Health::Ready) == Health::Ready;
		const bool processor = sight.device() == Device::Processor;
		if (onProcessor.exchange(processor) != processor) {
			lookTime = 0;
		} else if (loaded && (processor || spent < 1)) {
			lookTime = lookTime == 0 ? spent : lookTime + 0.1 * (spent - lookTime);
			eye.pace(std::max(1.0 / 30, lookTime * (processor ? 1.5 : 2)));
		}
	}
}

std::vector<Marked> CameraApp::marks() const
{
	return follower.marks(now(), rig.travel());
}

std::string CameraApp::detector() const
{
	if (lookTime == 0)
		return "";
	return std::string(onProcessor ? "Processor" : "Graphics card") + ", " +
	       std::to_string(static_cast<int>(std::lround(lookTime * 1000))) + " ms per picture";
}

Status CameraApp::status() const
{
	const Following now = follower.state();
	Status s;
	s.tracking = now.tracking;
	s.picking = now.picking;
	s.locked = now.locked;
	s.calibrating = now.calibrating;
	s.pickable = Preview::supported();
	const auto say = [&](Tone tone, const char *text) {
		s.tone = tone;
		s.text = text;
		return s;
	};

	if (health == Health::Broken)
		return say(Tone::Bad, "Tracking could not start, see the OBS log");
	switch (rig.link()) {
	case Link::NoPort:
		return say(Tone::Busy, "Choose the Arduino port in settings");
	case Link::Missing:
		return say(Tone::Bad, "Arduino not connected");
	case Link::Ready:
		break;
	}
	if (now.active()) {
		if (camera().empty())
			return say(Tone::Busy, "Choose the camera in settings");
		if (health != Health::Loading && ::now() - std::max<double>(waitingSince, awake) > 3)
			return say(Tone::Bad, "No picture from the camera");
		if (health != Health::Ready)
			return say(Tone::Busy, "Getting ready");
		if (lookTime > slowest)
			return say(Tone::Bad, "This PC is too slow for tracking");
	}
	if (now.calibrating)
		return say(Tone::Busy, "Calibrating, the camera moves by itself");
	if (now.picking)
		return say(Tone::Busy, inPreview ? "Click a person in Preview" : "Put the camera in Preview first");
	if (now.tracking) {
		if (now.stuck)
			return say(Tone::Bad, "On hold, the picture does not follow the motors");
		if (now.visible)
			return say(Tone::Good, now.locked ? "Following the locked person" : "Following");
		if (now.searching && now.locked && !now.recognisable)
			return say(Tone::Bad, "Lost them, lock them again");
		return say(Tone::Busy, now.searching ? "Looking for them" : "Looking for a person");
	}
	switch (now.note) {
	case Note::PanReversed:
		return say(Tone::Bad, "Pan goes the wrong way, change Reverse in settings");
	case Note::TiltReversed:
		return say(Tone::Bad, "Tilt goes the wrong way, change Reverse in settings");
	case Note::NoDetail:
		return say(Tone::Bad, "Calibration needs a brighter or busier picture");
	case Note::NoMovement:
		return say(Tone::Bad, "The picture did not move, check the Arduino port");
	default:
		break;
	}
	if (rig.motion().moving())
		return say(Tone::Good, "Moving");
	if (now.note == Note::Calibrated)
		return say(Tone::Good, "Calibrated");
	if (now.locked)
		return say(Tone::Good, "Locked, press Start to follow");
	if (follower.lens().pan == Lens{}.pan)
		return say(Tone::Busy, "Ready. Click the gear, then Calibrate");
	return say(Tone::Good, "Ready");
}
