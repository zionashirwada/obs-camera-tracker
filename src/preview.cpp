#include "preview.hpp"

#include <obs-frontend-api.h>

#include <QMouseEvent>
#include <QScrollBar>

#include <algorithm>
#include <cmath>

namespace {

constexpr float edge = 10;
constexpr uint32_t oldestKnown = MAKE_SEMANTIC_VERSION(30, 2, 0);
constexpr uint32_t newestKnown = MAKE_SEMANTIC_VERSION(34, 0, 0);

Box around(const matrix4 &matrix, const Box &box)
{
	Box result{1e9f, 1e9f, -1e9f, -1e9f};
	for (const float x : {box.left, box.right}) {
		for (const float y : {box.top, box.bottom}) {
			vec3 corner;
			vec3_set(&corner, x, y, 0);
			vec3_transform(&corner, &corner, &matrix);
			result = {std::min(result.left, corner.x), std::min(result.top, corner.y),
				  std::max(result.right, corner.x), std::max(result.bottom, corner.y)};
		}
	}
	return result;
}

void fill(float x, float y, float width, float height)
{
	gs_matrix_push();
	gs_matrix_translate3f(x, y, 0);
	gs_draw_sprite(nullptr, 0, static_cast<uint32_t>(std::max(1.f, std::round(width))),
		       static_cast<uint32_t>(std::max(1.f, std::round(height))));
	gs_matrix_pop();
}

void brackets(const Box &box, float thick)
{
	const float length = std::max(thick * 2, std::min(box.width(), box.height()) * 0.3f);
	for (const float x : {box.left, box.right - length})
		for (const float y : {box.top, box.bottom - thick})
			fill(x, y, length, thick);
	for (const float x : {box.left, box.right - thick})
		for (const float y : {box.top, box.bottom - length})
			fill(x, y, thick, length);
}

}

Preview::Preview(CameraApp &app, QWidget *window) : app(app), window(window), widget(window->findChild<QWidget *>("preview"))
{
	if (!widget || !supported())
		return;
	widget->installEventFilter(this);
	connect(widget, SIGNAL(DisplayCreated(OBSQTDisplay *)), this, SLOT(renewed()), Qt::QueuedConnection);
	const QMetaObject *type = widget->metaObject();
	if (type->indexOfSignal("scalingChanged(float)") >= 0 && type->indexOfSignal("fixedScalingChanged(bool)") >= 0) {
		connect(widget, SIGNAL(scalingChanged(float)), this, SLOT(scaled(float)));
		connect(widget, SIGNAL(fixedScalingChanged(bool)), this, SLOT(fixed(bool)));
	}
	connect(&clock, &QTimer::timeout, this, &Preview::refresh);
	clock.start(100);
}

Preview::~Preview()
{
	obs_display_t *display = current();
	if (hooked && display == hooked)
		obs_display_remove_draw_callback(display, draw, this);
	obs_weak_source_release(view.scene);
}

bool Preview::supported()
{
	const uint32_t version = obs_get_version();
	return version >= oldestKnown && version < newestKnown;
}

obs_display_t *Preview::current() const
{
	if (!widget || !supported())
		return nullptr;
	return *reinterpret_cast<obs_display_t *const *>(reinterpret_cast<const char *>(widget.data()) + sizeof(QWidget));
}

void Preview::renewed()
{
	hooked = nullptr;
	refresh();
}

void Preview::scaled(float amount)
{
	std::lock_guard lock(mutex);
	view.scale = amount;
}

void Preview::fixed(bool on)
{
	std::lock_guard lock(mutex);
	view.fixed = on;
}

void Preview::refresh()
{
	obs_display_t *display = current();
	if (display && display != hooked) {
		obs_display_remove_draw_callback(display, draw, this);
		obs_display_add_draw_callback(display, draw, this);
		hooked = display;
	}

	const Status status = app.status();
	if (widget && picking != status.picking) {
		picking = status.picking;
		if (picking)
			widget->setCursor(Qt::PointingHandCursor);
		else
			widget->unsetCursor();
	}

	obs_source_t *scene = obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
									  : obs_frontend_get_current_scene();
	const auto scroll = [&](const char *name) {
		const auto *bar = window->findChild<QScrollBar *>(name);
		return bar && bar->isVisible() ? -static_cast<float>(bar->value()) : 0.f;
	};
	const float x = scroll("previewXScrollBar"), y = scroll("previewYScrollBar");
	{
		std::lock_guard lock(mutex);
		view.camera = app.camera();
		view.scrollX = x;
		view.scrollY = y;
		if (!view.scene || !obs_weak_source_references_source(view.scene, scene)) {
			obs_weak_source_release(view.scene);
			view.scene = obs_source_get_weak_source(scene);
		}
	}
	obs_source_release(scene);
	View now;
	app.setInPreview(!spots(now).empty());
}

void Preview::find(obs_scene_t *scene, const std::string &camera, const matrix4 &outer, std::vector<Spot> &found)
{
	struct Walk {
		const std::string &camera;
		const matrix4 &outer;
		std::vector<Spot> &found;
	} walk{camera, outer, found};

	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *data) {
			auto &walk = *static_cast<Walk *>(data);
			obs_source_t *source = obs_sceneitem_get_source(item);
			if (!obs_sceneitem_visible(item) || walk.found.size() > 8)
				return true;
			matrix4 toScene;
			obs_sceneitem_get_draw_transform(item, &toScene);
			matrix4_mul(&toScene, &toScene, &walk.outer);

			obs_sceneitem_crop crop;
			obs_sceneitem_get_crop(item, &crop);
			const float fullWidth = static_cast<float>(obs_source_get_width(source));
			const float fullHeight = static_cast<float>(obs_source_get_height(source));
			Spot spot{toScene,
				  static_cast<float>(crop.left),
				  static_cast<float>(crop.top),
				  fullWidth - crop.left - crop.right,
				  fullHeight - crop.top - crop.bottom,
				  fullWidth,
				  fullHeight};

			if (obs_sceneitem_get_bounds_crop(item) && obs_sceneitem_get_bounds_type(item) != OBS_BOUNDS_NONE) {
				vec2 bounds;
				obs_sceneitem_get_bounds(item, &bounds);
				matrix4 own;
				obs_sceneitem_get_draw_transform(item, &own);
				const uint32_t align = obs_sceneitem_get_bounds_alignment(item);
				const auto trim = [](float &start, float &size, float scale, float limit, float share) {
					const float extra = std::max(0.f, size - limit / std::max(scale, 0.0001f));
					start += extra * share;
					size -= extra;
				};
				const auto share = [&](uint32_t first, uint32_t last, bool flipped) {
					const float usual = align & first ? 0.f : align & last ? 1.f : 0.5f;
					return flipped ? 1 - usual : usual;
				};
				trim(spot.left, spot.width, vec4_len(&own.x), bounds.x,
				     share(OBS_ALIGN_LEFT, OBS_ALIGN_RIGHT, own.x.x < 0));
				trim(spot.top, spot.height, vec4_len(&own.y), bounds.y,
				     share(OBS_ALIGN_TOP, OBS_ALIGN_BOTTOM, own.y.y < 0));
			}

			if (walk.camera == obs_source_get_uuid(source)) {
				if (fullWidth > 0 && fullHeight > 0)
					walk.found.push_back(spot);
				return true;
			}
			obs_scene_t *inner = obs_sceneitem_is_group(item) ? obs_sceneitem_group_get_scene(item)
									  : obs_scene_from_source(source);
			if (inner) {
				matrix4 shifted;
				matrix4_identity(&shifted);
				shifted.t.x = -spot.left;
				shifted.t.y = -spot.top;
				matrix4_mul(&shifted, &shifted, &toScene);
				find(inner, walk.camera, shifted, walk.found);
			}
			return true;
		},
		&walk);
}

std::vector<Preview::Spot> Preview::spots(View &now)
{
	{
		std::lock_guard lock(mutex);
		now = view;
		obs_weak_source_addref(now.scene);
	}
	obs_source_t *source = obs_weak_source_get_source(now.scene);
	obs_weak_source_release(now.scene);
	std::vector<Spot> found;
	matrix4 plain;
	matrix4_identity(&plain);
	if (obs_scene_t *scene = obs_scene_from_source(source); scene && !now.camera.empty())
		find(scene, now.camera, plain, found);
	obs_source_release(source);
	return found;
}

Preview::Placing Preview::placing(const View &view, float width, float height)
{
	obs_video_info video;
	if (!obs_get_video_info(&video))
		return {0, 0, 0};
	const float baseWidth = static_cast<float>(video.base_width), baseHeight = static_cast<float>(video.base_height);
	if (view.fixed)
		return {(width - baseWidth * view.scale) / 2 + view.scrollX, (height - baseHeight * view.scale) / 2 + view.scrollY,
			view.scale};
	const float innerWidth = width - edge * 2, innerHeight = height - edge * 2;
	const float scale = std::min(innerWidth / baseWidth, innerHeight / baseHeight);
	return {(width - baseWidth * scale) / 2, (height - baseHeight * scale) / 2, scale};
}

void Preview::draw(void *data, uint32_t width, uint32_t height)
{
	auto &preview = *static_cast<Preview *>(data);
	const std::vector<Marked> marks = preview.app.marks();
	if (marks.empty())
		return;

	View now;
	const std::vector<Spot> spots = preview.spots(now);
	const Placing at = placing(now, static_cast<float>(width), static_cast<float>(height));

	gs_viewport_push();
	gs_projection_push();
	gs_set_viewport(0, 0, static_cast<int>(width), static_cast<int>(height));
	gs_ortho(0, static_cast<float>(width), 0, static_cast<float>(height), -100, 100);
	gs_blend_state_push();
	gs_reset_blend_state();

	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_eparam_t *colour = gs_effect_get_param_by_name(solid, "color");
	const float thin = std::max(2.f, std::round(static_cast<float>(width) / 450));
	for (const Spot &spot : spots) {
		const Box shown{0, 0, spot.width, spot.height};
		for (const Marked &mark : marks) {
			Box box{mark.head.left * spot.fullWidth - spot.left, mark.head.top * spot.fullHeight - spot.top,
				mark.head.right * spot.fullWidth - spot.left, mark.head.bottom * spot.fullHeight - spot.top};
			if (box.shared(shown) < box.area() * 0.4f)
				continue;
			box = around(spot.toScene, box);
			box = {box.left * at.scale + at.x, box.top * at.scale + at.y, box.right * at.scale + at.x,
			       box.bottom * at.scale + at.y};
			vec4 tint;
			if (mark.kind == Mark::Followed)
				vec4_set(&tint, 0.18f, 0.86f, 0.4f, 1);
			else if (mark.kind == Mark::Choice)
				vec4_set(&tint, 1, 0.75f, 0.15f, 1);
			else
				vec4_set(&tint, 0.75f, 0.77f, 0.8f, 1);
			gs_effect_set_vec4(colour, &tint);
			while (gs_effect_loop(solid, "Solid"))
				brackets(box, mark.kind == Mark::Person ? thin : thin * 1.5f);
		}
	}

	gs_blend_state_pop();
	gs_projection_pop();
	gs_viewport_pop();
}

bool Preview::eventFilter(QObject *watched, QEvent *event)
{
	if (!picking || watched != widget)
		return false;
	if (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonDblClick)
		return true;
	if (event->type() != QEvent::MouseButtonPress)
		return false;
	const auto *mouse = static_cast<QMouseEvent *>(event);
	if (mouse->button() != Qt::LeftButton)
		return false;

	View now;
	const std::vector<Spot> places = spots(now);

	const float ratio = static_cast<float>(widget->devicePixelRatioF());
	const Placing at = placing(now, widget->width() * ratio, widget->height() * ratio);
	const float x = (static_cast<float>(mouse->position().x()) * ratio - at.x) / at.scale;
	const float y = (static_cast<float>(mouse->position().y()) * ratio - at.y) / at.scale;
	for (auto spot = places.rbegin(); spot != places.rend(); ++spot) {
		matrix4 back;
		if (!matrix4_inv(&back, &spot->toScene))
			continue;
		vec3 point;
		vec3_set(&point, x, y, 0);
		vec3_transform(&point, &point, &back);
		if (point.x >= 0 && point.y >= 0 && point.x <= spot->width && point.y <= spot->height &&
		    app.pick((point.x + spot->left) / spot->fullWidth, (point.y + spot->top) / spot->fullHeight))
			break;
	}
	return true;
}
