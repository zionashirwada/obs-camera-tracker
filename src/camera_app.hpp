#pragma once

#include "app.hpp"

#include <atomic>
#include <mutex>

class CameraApp final : public App {
public:
	CameraApp();
	~CameraApp() override;

	Settings settings() const override;
	void apply(const Settings &settings) override;
	std::string camera() const override;
	void setCamera(const std::string &id) override;
	std::vector<Choice> cameras() const override;
	void startTracking() override;
	void stopTracking() override;
	void setPicking(bool picking) override;
	void unlock() override;
	void press(int pan, int tilt, bool down) override;
	void tick() override;
	Status status() const override;

	void adoptCamera();
	void shutdown();

private:
	void load();
	void save() const;
	void configureRig();
	void drivePad();

	mutable std::mutex mutex;
	Settings current;
	std::string cameraId;
	std::atomic<bool> tracking = false;
	std::atomic<bool> picking = false;
	int heldPan = 0;
	int heldTilt = 0;
	Rig rig;
};
