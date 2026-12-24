#include "../src/panel.hpp"
#include "../src/settings_dialog.hpp"
#include "check.hpp"

#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QEventLoop>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QToolButton>

class FakeApp final : public App {
public:
	Settings saved;
	Status now{"Ready", Tone::Good};
	std::string source;
	std::string log;
	int ticks = 0;

	Settings settings() const override { return saved; }
	void apply(const Settings &next) override { saved = next; }
	std::string camera() const override { return source; }
	void setCamera(const std::string &id) override { source = id; }
	std::vector<Choice> cameras() const override { return {{"a", "Canon via ATEM"}, {"b", "Lyrics"}}; }
	void startTracking() override
	{
		log += "start ";
		now = {"Following the locked person", Tone::Good, true, false, true};
	}
	void stopTracking() override
	{
		log += "stop ";
		now = {"Ready", Tone::Good};
	}
	void setPicking(bool on) override { now.picking = on; }
	void unlock() override { now.locked = false; }
	void calibrate() override
	{
		now = {"Calibrating, the camera moves by itself", Tone::Busy};
		now.calibrating = true;
	}
	std::string detector() const override { return "Graphics card, 12 ms per picture"; }
	void press(int pan, int tilt, bool down) override
	{
		log += (down ? "+" : "-") + std::to_string(pan) + "," + std::to_string(tilt) + " ";
	}
	void tick() override { ticks++; }
	Status status() const override { return now; }
};

struct Studio {
	QMainWindow window;
	QHBoxLayout *row = nullptr;
	QWidget *strip = nullptr;

	Studio()
	{
		auto *central = new QWidget;
		row = new QHBoxLayout(central);
		row->setObjectName("previewLayout");
		row->addWidget(view("#101216"), 1);
		window.setCentralWidget(central);
		window.resize(1280, 560);
	}

	static QWidget *view(const char *colour)
	{
		auto *pane = new QFrame;
		pane->setMinimumSize(200, 200);
		pane->setStyleSheet(QString("background:%1").arg(colour));
		return pane;
	}

	void enterStudioMode()
	{
		strip = new QWidget;
		auto *column = new QVBoxLayout(strip);
		column->setSpacing(4);
		column->addStretch();
		for (const char *name : {"Transition", "Cut", "Fade (300ms)", "Fade to Black (300ms)"})
			column->addWidget(new QPushButton(name));
		column->addWidget(new QSlider(Qt::Horizontal));
		column->addStretch();
		row->addWidget(strip);
		row->addWidget(view("#101216"), 1);
	}

	void leaveStudioMode()
	{
		delete strip;
		strip = nullptr;
	}
};

static QPushButton *button(Panel *panel, const QString &text)
{
	for (QPushButton *found : panel->findChildren<QPushButton *>())
		if (found->text() == text)
			return found;
	return nullptr;
}

static QToolButton *arrow(Panel *panel, const QString &name)
{
	for (QToolButton *found : panel->findChildren<QToolButton *>())
		if (found->accessibleName() == name)
			return found;
	return nullptr;
}

static void mouse(QWidget *widget, QEvent::Type type)
{
	const QPointF at = widget->rect().center();
	QMouseEvent event(type, at, widget->mapToGlobal(at), Qt::LeftButton,
			  type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
	QApplication::sendEvent(widget, &event);
}

static void press(QWidget *widget)
{
	mouse(widget, QEvent::MouseButtonPress);
}

static void click(QWidget *widget)
{
	press(widget);
	mouse(widget, QEvent::MouseButtonRelease);
}

static void wait(int milliseconds)
{
	QEventLoop loop;
	QTimer::singleShot(milliseconds, &loop, &QEventLoop::quit);
	loop.exec();
}

int main(int argc, char **argv)
{
	QApplication qt(argc, argv);
	const QString pictures = argc > 1 ? argv[1] : "";
	const auto picture = [&](QWidget &widget, const char *name) {
		if (!pictures.isEmpty())
			CHECK(widget.grab().save(pictures + "/" + name));
	};
	if (!pictures.isEmpty()) {
		qt.setStyle("Fusion");
		QPalette dark;
		dark.setColor(QPalette::Window, QColor("#272a33"));
		dark.setColor(QPalette::WindowText, QColor("#fefefe"));
		dark.setColor(QPalette::Base, QColor("#3c404d"));
		dark.setColor(QPalette::Button, QColor("#3c404d"));
		dark.setColor(QPalette::ButtonText, QColor("#fefefe"));
		dark.setColor(QPalette::Text, QColor("#fefefe"));
		dark.setColor(QPalette::Highlight, QColor("#476bd7"));
		qt.setPalette(dark);
	}

	FakeApp app;
	Studio studio;
	studio.window.show();

	Panel *beside = Panel::place(app, &studio.window);
	CHECK(beside && studio.row->indexOf(beside) == 1);
	delete beside;

	studio.enterStudioMode();
	Panel *panel = Panel::place(app, &studio.window);
	CHECK(panel && panel->parentWidget() == studio.strip);
	CHECK(studio.strip->layout()->indexOf(panel) == studio.strip->layout()->count() - 1);
	CHECK(panel->property("id").toInt() == 0);
	wait(150);
	CHECK(app.ticks > 0);
	picture(studio.window, "studio.png");

	click(arrow(panel, "Pan left"));
	click(arrow(panel, "Tilt up"));
	CHECK(app.log == "+-1,0 --1,0 +0,1 -0,1 ");

	app.log.clear();
	press(arrow(panel, "Pan right"));
	arrow(panel, "Pan right")->setDown(false);
	wait(150);
	CHECK(app.log == "+1,0 -1,0 ");

	app.log.clear();
	click(button(panel, "Start tracking"));
	CHECK(button(panel, "Tracking") && button(panel, "Unlock person"));
	picture(studio.window, "tracking.png");
	click(button(panel, "Tracking"));
	CHECK(button(panel, "Tracking")->isChecked());
	click(button(panel, "Stop"));
	CHECK(app.log == "start start stop " && button(panel, "Start tracking"));
	click(button(panel, "Lock a person"));
	CHECK(app.now.picking && button(panel, "Click them in Preview"));
	picture(studio.window, "picking.png");
	app.now = {"Ready", Tone::Good};
	app.now.pickable = false;
	wait(150);
	CHECK(!button(panel, "Lock a person")->isEnabled());
	app.now.pickable = true;

	app.log.clear();
	press(arrow(panel, "Tilt down"));
	studio.leaveStudioMode();
	CHECK(app.log == "+0,-1 -0,-1 ");

	app.saved.port = "COM7";
	SettingsDialog dialog(app, &studio.window);
	dialog.show();
	const auto boxes = dialog.findChildren<QComboBox *>();
	CHECK(boxes.size() == 3 && boxes[1]->currentData().toString() == "COM7");
	boxes[0]->setCurrentIndex(1);
	CHECK(app.source == "a");
	wait(50);
	picture(dialog, "settings.png");
	const auto *reverse = dialog.findChild<QCheckBox *>();
	CHECK(reverse && !reverse->isChecked());
	for (QPushButton *found : dialog.findChildren<QPushButton *>())
		if (found->text() == "Calibrate")
			click(found);
	CHECK(app.now.calibrating);
	app.saved.invertPan = true;
	wait(250);
	CHECK(reverse->isChecked() && app.saved.invertPan);
	picture(dialog, "calibrating.png");
	std::puts("panel ok");
}
