#pragma once

#include "camera_app.hpp"

#include <graphics/matrix4.h>
#include <obs.h>

#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <mutex>
#include <string>
#include <vector>

class Preview : public QObject {
	Q_OBJECT

public:
	Preview(CameraApp &app, QWidget *window);
	~Preview() override;

	static bool supported();

protected:
	bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
	void renewed();
	void scaled(float amount);
	void fixed(bool on);
	void refresh();

private:
	struct View {
		std::string camera;
		obs_weak_source_t *scene = nullptr;
		bool fixed = false;
		float scale = 1;
		float scrollX = 0;
		float scrollY = 0;
	};
	struct Spot {
		matrix4 toScene;
		float left, top, width, height;
		float fullWidth, fullHeight;
	};
	struct Placing {
		float x, y, scale;
	};

	static void draw(void *data, uint32_t width, uint32_t height);
	std::vector<Spot> spots(View &now);
	static void find(obs_scene_t *scene, const std::string &camera, const matrix4 &outer, std::vector<Spot> &found);
	static Placing placing(const View &view, float width, float height);
	obs_display_t *current() const;

	CameraApp &app;
	QWidget *window;
	QPointer<QWidget> widget;
	QTimer clock;
	obs_display_t *hooked = nullptr;
	bool picking = false;
	std::mutex mutex;
	View view;
};
