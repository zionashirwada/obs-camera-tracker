#pragma once

#include "image.hpp"

#include <graphics/graphics.h>
#include <obs.h>

#include <condition_variable>
#include <mutex>
#include <string>

class Camera {
public:
	Camera();
	Camera(const Camera &) = delete;
	Camera &operator=(const Camera &) = delete;
	~Camera();

	void choose(const std::string &id);
	std::string chosen() const;
	void watch(bool on);
	void pace(double seconds);
	bool take(Frame &frame, double patience);

private:
	static void tick(void *data, float);
	void collect();
	void photograph(obs_source_t *source);
	void show(bool on);

	mutable std::mutex mutex;
	std::condition_variable arrived;
	std::string id;
	obs_weak_source_t *shown = nullptr;
	double sought = 0;
	bool watching = false;
	bool fresh = false;
	double interval = 1.0 / 30;
	Frame latest;

	gs_texrender_t *picture = nullptr;
	gs_stagesurf_t *stage = nullptr;
	double taken = 0;
	bool staged = false;
};
