#include "../src/rig.hpp"
#include "check.hpp"
#include "sketch.hpp"

#include <atomic>
#include <chrono>
#include <fcntl.h>
#include <thread>
#include <unistd.h>
#include <util.h>

using namespace std::chrono_literals;

struct Board {
	int host = -1;
	int device = -1;
	std::string path;
	SketchEmulator sketch;

	Board()
	{
		char name[128];
		CHECK(openpty(&host, &device, name, nullptr, nullptr) == 0);
		fcntl(host, F_SETFL, O_NONBLOCK);
		path = name;
	}

	void unplug()
	{
		::close(host);
		::close(device);
	}

	std::string listen(double seconds)
	{
		sketch.received.clear();
		for (const double end = now() + seconds; now() < end; std::this_thread::sleep_for(1ms)) {
			char byte;
			while (read(host, &byte, 1) == 1)
				sketch.receive(byte, now());
			sketch.advance(now());
		}
		return sketch.received;
	}
};

static void speaksTheOriginalSketch()
{
	const RigConfig plain, flipped{"", Sketch::Original, true, true};
	CHECK(Rig::encode(plain, Rig::achievable(Sketch::Original, 200, 0, 9)) == "5R");
	CHECK(Rig::encode(plain, Rig::achievable(Sketch::Original, -5000, 0, 9)) == "9L");
	CHECK(Rig::encode(plain, Rig::achievable(Sketch::Original, -5000, 0, 6)) == "6L");
	CHECK(Rig::encode(plain, Rig::achievable(Sketch::Original, 0, 1, 9)) == "1U");
	CHECK(Rig::encode(plain, Rig::achievable(Sketch::Original, 100, -300, 9)) == "6D");
	CHECK(Rig::encode(plain, {}) == "S");
	CHECK(Rig::encode(flipped, {200, 0}) == "5L");
	CHECK(Rig::encode(flipped, {0, 200}) == "5D");
}

static void smoothFramesNeverMoveTheOriginalSketch()
{
	const RigConfig smooth{"", Sketch::Smooth};
	for (int pan = -1300; pan <= 1300; pan += 37) {
		for (int tilt = -1300; tilt <= 1300; tilt += 41) {
			const std::string frame = Rig::encode(smooth, {double(pan), double(tilt)});
			CHECK(frame.size() == 6);
			for (unsigned char byte : frame)
				CHECK(byte >= 0x80);
		}
	}
}

static void movesStopsAndReconnects()
{
	Board board;
	Rig rig;
	CHECK(rig.link() == Link::NoPort);
	rig.drive(1250, 0);
	std::this_thread::sleep_for(50ms);
	CHECK(rig.travel().at(now()) == Motion{});
	rig.configure({board.path});
	board.listen(0.2);
	CHECK(rig.link() == Link::Ready);

	rig.drive(200, 0);
	std::string heard;
	for (int i = 0; i < 5; i++) {
		heard += board.listen(0.1);
		rig.drive(200, 0);
	}
	CHECK(heard.starts_with("5R"));
	CHECK(heard.size() >= 10 && heard.size() <= 18);
	CHECK(board.sketch.moving(now()));

	rig.stop();
	const std::string ending = board.listen(0.15);
	const size_t halt = ending.find('S');
	CHECK(halt == 0 || (halt == 2 && ending.starts_with("5R")));
	CHECK(ending.find_first_not_of('S', halt) == std::string::npos);
	CHECK(!board.sketch.moving(now()));
	CHECK(std::abs(rig.travel().at(now()).pan - board.sketch.pan) < 10);

	rig.drive(0, 1250);
	board.listen(0.3);
	CHECK(board.sketch.moving(now()));
	board.listen(0.6);
	CHECK(!board.sketch.moving(now()));

	Board second;
	board.unplug();
	std::this_thread::sleep_for(700ms);
	CHECK(rig.link() == Link::Missing);
	const Motion place = rig.travel().at(now());
	rig.drive(1250, 0);
	std::this_thread::sleep_for(50ms);
	CHECK(rig.travel().at(now()) == place);
	rig.configure({second.path});
	second.listen(0.2);
	CHECK(rig.link() == Link::Ready);
}

static void closingStopsTheCamera()
{
	Board board;
	{
		Rig rig;
		rig.configure({board.path});
		board.listen(0.2);
		rig.drive(-1250, 0);
		CHECK(board.listen(0.1).starts_with("9L"));
	}
	CHECK(board.listen(0.05).ends_with("S"));
}

int main()
{
	speaksTheOriginalSketch();
	smoothFramesNeverMoveTheOriginalSketch();
	movesStopsAndReconnects();
	closingStopsTheCamera();
	std::puts("rig ok");
}
