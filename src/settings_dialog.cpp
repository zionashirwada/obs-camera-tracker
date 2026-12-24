#include "settings_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSlider>

SettingsDialog::SettingsDialog(App &app, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Camera settings"));
	const Settings settings = app.settings();
	const auto update = [&app](auto change) {
		Settings next = app.settings();
		change(next);
		app.apply(next);
	};

	auto *form = new QFormLayout(this);
	form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

	auto *camera = new QComboBox;
	camera->addItem(tr("Choose a camera"), QString());
	for (const Choice &choice : app.cameras())
		camera->addItem(QString::fromStdString(choice.name), QString::fromStdString(choice.id));
	camera->setCurrentIndex(std::max(0, camera->findData(QString::fromStdString(app.camera()))));
	connect(camera, &QComboBox::currentIndexChanged, this,
		[&app, camera] { app.setCamera(camera->currentData().toString().toStdString()); });
	form->addRow(tr("Camera"), camera);

	auto *port = new QComboBox;
	port->addItem(tr("Choose a port"), QString());
	for (const Port &found : Serial::list())
		port->addItem(QString::fromStdString(found.label), QString::fromStdString(found.device));
	const QString saved = QString::fromStdString(settings.port);
	if (!saved.isEmpty() && port->findData(saved) < 0)
		port->addItem(tr("%1 (not plugged in)").arg(saved), saved);
	port->setCurrentIndex(std::max(0, port->findData(saved)));
	connect(port, &QComboBox::currentIndexChanged, this, [update, port] {
		update([&](Settings &s) { s.port = port->currentData().toString().toStdString(); });
	});
	form->addRow(tr("Arduino port"), port);

	auto *sketch = new QComboBox;
	sketch->addItem(tr("Original (one direction at a time)"), false);
	sketch->addItem(tr("Smooth (pan and tilt together)"), true);
	sketch->setCurrentIndex(settings.smooth);
	connect(sketch, &QComboBox::currentIndexChanged, this,
		[update](int index) { update([&](Settings &s) { s.smooth = index == 1; }); });
	form->addRow(tr("Arduino sketch"), sketch);

	const auto check = [&](const QString &text, bool Settings::*field) {
		auto *box = new QCheckBox(text);
		box->setChecked(settings.*field);
		connect(box, &QCheckBox::toggled, this,
			[update, field](bool on) { update([&](Settings &s) { s.*field = on; }); });
		return box;
	};
	const auto pair = [](QWidget *left, QWidget *right) {
		auto *row = new QHBoxLayout;
		row->addWidget(left);
		row->addWidget(right);
		row->addStretch();
		return row;
	};
	form->addRow(tr("Reverse"), pair(check(tr("Pan"), &Settings::invertPan), check(tr("Tilt"), &Settings::invertTilt)));
	form->addRow(tr("Follow"), pair(check(tr("Left and right"), &Settings::followPan),
					check(tr("Up and down"), &Settings::followTilt)));

	const auto slide = [&](const QString &name, const QString &tip, int low, int high, const QString &unit,
			       int Settings::*field) {
		auto *slider = new QSlider(Qt::Horizontal);
		slider->setRange(low, high);
		slider->setValue(settings.*field);
		slider->setMinimumWidth(180);
		slider->setToolTip(tip);
		auto *value = new QLabel(QString::number(settings.*field) + unit);
		value->setMinimumWidth(fontMetrics().horizontalAdvance("100%"));
		connect(slider, &QSlider::valueChanged, this, [update, field, value, unit](int to) {
			value->setText(QString::number(to) + unit);
			update([&](Settings &s) { s.*field = to; });
		});
		auto *row = new QHBoxLayout;
		row->addWidget(slider, 1);
		row->addWidget(value);
		form->addRow(name, row);
	};
	slide(tr("Free movement"), tr("How far they can move before the camera follows"), 3, 30, "%", &Settings::deadzone);
	slide(tr("Top speed"), tr("Fastest speed while tracking"), 1, 9, "", &Settings::topSpeed);
	slide(tr("Head position"), tr("Where to keep the head, measured from the top of the picture"), 20, 60, "%",
	      &Settings::headHeight);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	form->addRow(buttons);
}
