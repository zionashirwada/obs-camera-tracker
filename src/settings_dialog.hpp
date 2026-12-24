#pragma once

#include "app.hpp"

#include <QDialog>
#include <QTimer>

class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	SettingsDialog(App &app, QWidget *parent);

private:
	QTimer clock;
	bool calibrated = false;
};
