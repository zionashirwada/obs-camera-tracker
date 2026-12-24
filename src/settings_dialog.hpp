#pragma once

#include "app.hpp"

#include <QDialog>

class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	SettingsDialog(App &app, QWidget *parent);
};
