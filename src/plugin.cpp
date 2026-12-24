#include "camera_app.hpp"
#include "panel.hpp"
#include "preview.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QMainWindow>
#include <QPointer>

#include <memory>

OBS_DECLARE_MODULE()

MODULE_EXPORT const char *obs_module_name()
{
	return "Camera Tracker";
}

MODULE_EXPORT const char *obs_module_description()
{
	return "Follows a person with a pan and tilt camera, controlled between Preview and Program.";
}

namespace {

std::unique_ptr<CameraApp> app;
QPointer<Panel> panel;
std::unique_ptr<Preview> preview;

struct Hotkey {
	const char *name;
	const char *title;
	void (*act)(CameraApp &app, bool pressed);
	obs_hotkey_id id = OBS_INVALID_HOTKEY_ID;
};

Hotkey hotkeys[] = {
	{"CameraTracker.Start", "Camera: start tracking", [](CameraApp &a, bool down) { if (down) a.startTracking(); }},
	{"CameraTracker.Stop", "Camera: stop", [](CameraApp &a, bool down) { if (down) a.stopTracking(); }},
	{"CameraTracker.Lock", "Camera: lock a person", [](CameraApp &a, bool down) { if (down) a.setPicking(true); }},
	{"CameraTracker.Unlock", "Camera: unlock person", [](CameraApp &a, bool down) { if (down) a.unlock(); }},
	{"CameraTracker.Left", "Camera: pan left (hold)", [](CameraApp &a, bool down) { a.press(-1, 0, down); }},
	{"CameraTracker.Right", "Camera: pan right (hold)", [](CameraApp &a, bool down) { a.press(1, 0, down); }},
	{"CameraTracker.Up", "Camera: tilt up (hold)", [](CameraApp &a, bool down) { a.press(0, 1, down); }},
	{"CameraTracker.Down", "Camera: tilt down (hold)", [](CameraApp &a, bool down) { a.press(0, -1, down); }},
};

void onHotkey(void *data, obs_hotkey_id, obs_hotkey_t *, bool pressed)
{
	if (app)
		static_cast<Hotkey *>(data)->act(*app, pressed);
}

void placePanel()
{
	delete panel;
	panel = Panel::place(*app, static_cast<QMainWindow *>(obs_frontend_get_main_window()));
	if (!panel)
		blog(LOG_WARNING, "[camera-tracker] this OBS version has no place for the controls");
}

void onSave(obs_data_t *data, bool saving, void *)
{
	if (saving) {
		obs_data_t *mine = obs_data_create();
		obs_data_set_string(mine, "camera", app->camera().c_str());
		for (const Hotkey &hotkey : hotkeys) {
			obs_data_array_t *keys = obs_hotkey_save(hotkey.id);
			obs_data_set_array(mine, hotkey.name, keys);
			obs_data_array_release(keys);
		}
		obs_data_set_obj(data, "camera-tracker", mine);
		obs_data_release(mine);
		return;
	}
	obs_data_t *mine = obs_data_get_obj(data, "camera-tracker");
	app->setCamera(mine ? obs_data_get_string(mine, "camera") : "");
	for (const Hotkey &hotkey : hotkeys) {
		obs_data_array_t *keys = mine ? obs_data_get_array(mine, hotkey.name) : nullptr;
		if (keys)
			obs_hotkey_load(hotkey.id, keys);
		obs_data_array_release(keys);
	}
	obs_data_release(mine);
}

void onEvent(enum obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		preview = std::make_unique<Preview>(*app, static_cast<QWidget *>(obs_frontend_get_main_window()));
		[[fallthrough]];
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
		app->adoptCamera();
		placePanel();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		app->adoptCamera();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		delete panel;
		preview.reset();
		app->shutdown();
		break;
	default:
		break;
	}
}

}

bool obs_module_load()
{
	app = std::make_unique<CameraApp>();
	if (!Preview::supported())
		blog(LOG_WARNING, "[camera-tracker] this OBS version is not known yet, so no boxes are drawn on the Preview");
	for (Hotkey &hotkey : hotkeys)
		hotkey.id = obs_hotkey_register_frontend(hotkey.name, hotkey.title, onHotkey, &hotkey);
	obs_frontend_add_save_callback(onSave, nullptr);
	obs_frontend_add_event_callback(onEvent, nullptr);
	blog(LOG_INFO, "[camera-tracker] version " PLUGIN_VERSION " loaded");
	return true;
}

void obs_module_unload()
{
	preview.reset();
	app.reset();
}
