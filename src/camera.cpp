#include "camera.hpp"
#include "rig.hpp"

#include <algorithm>
#include <cstring>

static constexpr uint32_t mostWidth = 1920;

Camera::Camera()
{
	obs_add_tick_callback(tick, this);
}

Camera::~Camera()
{
	obs_remove_tick_callback(tick, this);
	show(false);
	obs_enter_graphics();
	gs_texrender_destroy(picture);
	gs_stagesurface_destroy(stage);
	obs_leave_graphics();
}

void Camera::show(bool on)
{
	obs_source_t *old = shown ? obs_weak_source_get_source(shown) : nullptr;
	if (old)
		obs_source_dec_showing(old);
	obs_source_release(old);
	obs_weak_source_release(shown);
	shown = nullptr;
	sought = now();

	obs_source_t *source = on && !id.empty() ? obs_get_source_by_uuid(id.c_str()) : nullptr;
	if (source) {
		obs_source_inc_showing(source);
		shown = obs_source_get_weak_source(source);
	}
	obs_source_release(source);
}

void Camera::choose(const std::string &next)
{
	std::lock_guard lock(mutex);
	if (id == next)
		return;
	id = next;
	fresh = false;
	show(watching);
}

std::string Camera::chosen() const
{
	std::lock_guard lock(mutex);
	return id;
}

void Camera::watch(bool on)
{
	std::lock_guard lock(mutex);
	const bool gone = on && (!shown || obs_weak_source_expired(shown)) && now() - sought > 1;
	if (watching == on && !gone)
		return;
	watching = on;
	fresh = false;
	show(on);
}

void Camera::pace(double seconds)
{
	std::lock_guard lock(mutex);
	interval = seconds;
}

bool Camera::take(Frame &frame, double patience)
{
	std::unique_lock lock(mutex);
	if (!arrived.wait_for(lock, std::chrono::duration<double>(patience), [&] { return fresh; }))
		return false;
	std::swap(frame, latest);
	fresh = false;
	return true;
}

void Camera::tick(void *data, float)
{
	auto &camera = *static_cast<Camera *>(data);
	camera.collect();

	obs_source_t *source = nullptr;
	{
		std::lock_guard lock(camera.mutex);
		if (camera.watching && camera.shown && now() - camera.taken > camera.interval - 0.004)
			source = obs_weak_source_get_source(camera.shown);
	}
	if (source)
		camera.photograph(source);
	obs_source_release(source);
}

void Camera::photograph(obs_source_t *source)
{
	const uint32_t fullWidth = obs_source_get_width(source), fullHeight = obs_source_get_height(source);
	if (!fullWidth || !fullHeight)
		return;
	const double scale = std::min(1.0, static_cast<double>(mostWidth) / fullWidth);
	const uint32_t width = static_cast<uint32_t>(fullWidth * scale), height = static_cast<uint32_t>(fullHeight * scale);

	obs_enter_graphics();
	if (!picture)
		picture = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
	if (stage && (gs_stagesurface_get_width(stage) != width || gs_stagesurface_get_height(stage) != height)) {
		gs_stagesurface_destroy(stage);
		stage = nullptr;
	}
	if (!stage)
		stage = gs_stagesurface_create(width, height, GS_BGRA);

	gs_texrender_reset(picture);
	if (stage && gs_texrender_begin(picture, width, height)) {
		vec4 black;
		vec4_zero(&black);
		gs_clear(GS_CLEAR_COLOR, &black, 0, 0);
		gs_ortho(0, static_cast<float>(fullWidth), 0, static_cast<float>(fullHeight), -100, 100);
		gs_blend_state_push();
		gs_blend_function(GS_BLEND_ONE, GS_BLEND_ZERO);
		obs_source_video_render(source);
		gs_blend_state_pop();
		gs_texrender_end(picture);
		gs_stage_texture(stage, gs_texrender_get_texture(picture));
		staged = true;
		taken = now();
	}
	obs_leave_graphics();
}

void Camera::collect()
{
	if (!staged)
		return;
	staged = false;

	obs_enter_graphics();
	uint8_t *pixels = nullptr;
	uint32_t stride = 0;
	if (gs_stagesurface_map(stage, &pixels, &stride)) {
		const uint32_t width = gs_stagesurface_get_width(stage), height = gs_stagesurface_get_height(stage);
		std::lock_guard lock(mutex);
		latest.width = static_cast<int>(width);
		latest.height = static_cast<int>(height);
		latest.time = taken;
		latest.bgra.resize(static_cast<size_t>(width) * height * 4);
		for (uint32_t y = 0; y < height; y++)
			std::memcpy(&latest.bgra[static_cast<size_t>(y) * width * 4], pixels + static_cast<size_t>(y) * stride, width * 4);
		fresh = watching;
		gs_stagesurface_unmap(stage);
	}
	obs_leave_graphics();
	arrived.notify_one();
}
