#pragma once

#include "app.hpp"

#include <QFrame>
#include <QTimer>

#include <functional>

class QLabel;
class QMainWindow;
class QPushButton;
class QSlider;
class QToolButton;

class Panel : public QFrame {
	Q_OBJECT

public:
	explicit Panel(App &app, QWidget *parent = nullptr);
	~Panel() override;

	static Panel *place(App &app, QMainWindow *window);

private:
	QWidget *pad();
	void release();
	void refresh();
	void openSettings();

	App &app;
	QLabel *status;
	QPushButton *start;
	QPushButton *stop;
	QPushButton *lock;
	QSlider *speed;
	QTimer clock;
	QToolButton *held = nullptr;
	std::function<void()> letGo;
};
