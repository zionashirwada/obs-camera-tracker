#include "panel.hpp"
#include "settings_dialog.hpp"

#include <QBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QToolButton>

static constexpr int panelWidth = 208;

static const char *colour(Tone tone)
{
	switch (tone) {
	case Tone::Good:
		return "#3ecf6e";
	case Tone::Busy:
		return "#f0b429";
	case Tone::Bad:
		return "#f0565a";
	default:
		return "#8b8f98";
	}
}

Panel::Panel(App &app, QWidget *parent) : QFrame(parent), app(app)
{
	setObjectName("cameraTrackerPanel");
	setFixedWidth(panelWidth);

	status = new QLabel;
	status->setTextFormat(Qt::RichText);
	status->setWordWrap(true);
	status->setAlignment(Qt::AlignHCenter | Qt::AlignVCenter);
	status->setMinimumHeight(fontMetrics().height() * 2 + 2);

	start = new QPushButton(tr("Start tracking"));
	start->setCheckable(true);
	start->setToolTip(tr("Follow the locked person, or whoever is most prominent"));
	stop = new QPushButton(tr("Stop"));
	stop->setToolTip(tr("Stop tracking and stop the camera"));
	auto *track = new QHBoxLayout;
	track->setSpacing(4);
	track->addWidget(start, 3);
	track->addWidget(stop, 2);

	lock = new QPushButton;
	lock->setCheckable(true);
	auto *gear = new QPushButton;
	gear->setProperty("class", "icon-gear");
	gear->setProperty("themeID", "propertiesIconSmall");
	gear->setToolTip(tr("Camera settings"));
	gear->setAccessibleName(gear->toolTip());
	auto *target = new QHBoxLayout;
	target->setSpacing(4);
	target->addWidget(lock, 1);
	target->addWidget(gear);

	speed = new QSlider(Qt::Horizontal);
	speed->setRange(1, 9);
	speed->setPageStep(1);
	speed->setValue(app.settings().padSpeed);
	speed->setToolTip(tr("Speed of the arrow buttons"));
	auto *speedLabel = new QLabel(tr("Speed"));
	speedLabel->setBuddy(speed);
	auto *speedValue = new QLabel(QString::number(speed->value()));
	speedValue->setMinimumWidth(fontMetrics().horizontalAdvance("9") + 2);
	auto *speedRow = new QHBoxLayout;
	speedRow->setSpacing(6);
	speedRow->addWidget(speedLabel);
	speedRow->addWidget(speed, 1);
	speedRow->addWidget(speedValue);

	auto *column = new QVBoxLayout(this);
	column->setContentsMargins(0, 8, 0, 0);
	column->setSpacing(6);
	column->addWidget(status);
	column->addLayout(track);
	column->addLayout(target);
	column->addWidget(pad(), 0, Qt::AlignHCenter);
	column->addLayout(speedRow);

	connect(start, &QPushButton::clicked, this, [this] {
		this->app.startTracking();
		refresh();
	});
	connect(stop, &QPushButton::clicked, this, [this] {
		this->app.stopTracking();
		refresh();
	});
	connect(lock, &QPushButton::clicked, this, [this] {
		const Status current = this->app.status();
		if (current.locked)
			this->app.unlock();
		else
			this->app.setPicking(!current.picking);
		refresh();
	});
	connect(gear, &QPushButton::clicked, this, &Panel::openSettings);
	connect(speed, &QSlider::valueChanged, this, [this, speedValue](int value) {
		speedValue->setText(QString::number(value));
		Settings settings = this->app.settings();
		settings.padSpeed = value;
		this->app.apply(settings);
	});

	connect(&clock, &QTimer::timeout, this, &Panel::refresh);
	clock.start(100);
	refresh();
}

Panel::~Panel()
{
	release();
}

QWidget *Panel::pad()
{
	auto *box = new QWidget;
	auto *grid = new QGridLayout(box);
	grid->setContentsMargins(0, 0, 0, 0);
	grid->setSpacing(3);

	const auto arrow = [&](Qt::ArrowType type, const QString &name, int row, int column, int pan, int tilt) {
		auto *button = new QToolButton;
		button->setArrowType(type);
		button->setFixedSize(44, 30);
		button->setToolTip(name);
		button->setAccessibleName(name);
		connect(button, &QToolButton::pressed, this, [this, button, pan, tilt] {
			release();
			held = button;
			letGo = [this, pan, tilt] { app.press(pan, tilt, false); };
			app.press(pan, tilt, true);
		});
		connect(button, &QToolButton::released, this, &Panel::release);
		grid->addWidget(button, row, column);
	};
	arrow(Qt::UpArrow, tr("Tilt up"), 0, 1, 0, 1);
	arrow(Qt::LeftArrow, tr("Pan left"), 1, 0, -1, 0);
	arrow(Qt::RightArrow, tr("Pan right"), 1, 2, 1, 0);
	arrow(Qt::DownArrow, tr("Tilt down"), 2, 1, 0, -1);
	return box;
}

void Panel::release()
{
	if (held)
		letGo();
	held = nullptr;
}

void Panel::refresh()
{
	if (held && !held->isDown())
		release();
	app.tick();

	const Status current = app.status();
	status->setText(QStringLiteral("<span style='color:%1'>&#9679;</span>&nbsp;%2")
				.arg(colour(current.tone), QString::fromStdString(current.text).toHtmlEscaped()));
	start->setChecked(current.tracking);
	start->setText(current.tracking ? tr("Tracking") : tr("Start tracking"));
	lock->setChecked(current.picking || current.locked);
	lock->setText(current.locked    ? tr("Unlock person")
		      : current.picking ? tr("Click them in Preview")
					: tr("Lock a person"));
	lock->setEnabled(current.pickable || current.locked);
	lock->setToolTip(current.pickable ? tr("Pick who to follow by clicking them in Preview")
					  : tr("Not available, this OBS version is newer than the plugin"));
}

void Panel::openSettings()
{
	auto *dialog = new SettingsDialog(app, window());
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->open();
}

Panel *Panel::place(App &app, QMainWindow *window)
{
	auto *row = window->findChild<QHBoxLayout *>("previewLayout");
	if (!row)
		return nullptr;

	QBoxLayout *home = row;
	for (QSlider *slider : window->findChildren<QSlider *>()) {
		QWidget *column = slider->parentWidget();
		auto *layout = column ? qobject_cast<QBoxLayout *>(column->layout()) : nullptr;
		if (layout && row->indexOf(column) >= 0) {
			home = layout;
			break;
		}
	}

	auto *panel = new Panel(app);
	home->addWidget(panel, 0, Qt::AlignCenter);
	return panel;
}
