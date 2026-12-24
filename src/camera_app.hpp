#pragma once

#include "app.hpp"
#include "camera.hpp"
#include "follower.hpp"

#include <atomic>
#include <mutex>
#include <thread>

class CameraApp final : public App {
public:
	CameraApp();
	~CameraApp() override;

	Settings settings() const override;
	void apply(const Settings &settings) override;
	std::string camera() const override { return eye.chosen(); }
	void setCamera(const std::string &id) override;
	std::vector<Choice> cameras() const override;
	void startTracking() override;
	void stopTracking() override;
	void setPicking(bool picking) override;
	void unlock() override;
	void calibrate() override;
	void press(int pan, int tilt, bool down) override;
	void tick() override;
	Status status() const override;
	std::string detector() const override;

	std::vector<Marked> marks() const;
	bool pick(float x, float y);
	void setInPreview(bool shown) { inPreview = shown; }
	void adoptCamera();
	void shutdown();

private:
	enum class Health { Idle, Loading, Ready, Broken };

	void load();
	void save() const;
	void configure();
	void keepLens();
	void drivePad();
	void report();
	void watch();
	void pilot();

	mutable std::mutex mutex;
	Settings current;
	Lens lens;

	std::mutex moves;
	int heldPan = 0;
	int heldTilt = 0;

	Rig rig;
	Camera eye;
	Follower follower;
	std::atomic<Health> health = Health::Idle;
	std::atomic<double> waitingSince = 0;
	std::atomic<double> awake = std::numeric_limits<double>::infinity();
	std::atomic<double> lookTime = 0;
	std::atomic<bool> onProcessor = false;
	std::atomic<bool> inPreview = false;
	std::atomic<bool> quitting = false;
	std::string reported;
	double reportedAt = 0;
	std::thread watcher, helm;
};
