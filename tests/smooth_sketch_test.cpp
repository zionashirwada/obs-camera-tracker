#include "../src/rig.hpp"
#include "check.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <random>
#include <string>
#include <vector>

using byte = uint8_t;
constexpr bool LOW = false;
constexpr int OUTPUT = 1, INPUT_PULLUP = 2, A0 = 14, A2 = 16;
constexpr int WGM12 = 3, CS10 = 0, OCIE1A = 1;
constexpr unsigned long F_CPU = 16000000;
#define _BV(bit) (1 << (bit))
#define ISR(vector) static void vector()

static uint8_t PORTD, PINB = 0xFF, TCCR1A, TCCR1B, TIMSK1;
static uint16_t OCR1A;
static double virtualTime;
static bool pins[20];
static int sticks[2] = {512, 512};

static unsigned long millis() { return static_cast<unsigned long>(virtualTime * 1000); }
static void delay(int milliseconds) { virtualTime += milliseconds / 1000.0; }
static void pinMode(int, int) {}
static void digitalWrite(int pin, bool level) { pins[pin] = level; }
static int analogRead(int pin) { return sticks[pin == A2]; }
static void noInterrupts() {}
static void interrupts() {}
static long map(long x, long fromLow, long fromHigh, long toLow, long toHigh)
{
	return (x - fromLow) * (toHigh - toLow) / (fromHigh - fromLow) + toLow;
}
template<typename T, typename L, typename H> static T constrain(T x, L low, H high)
{
	return x < low ? low : x > high ? high : x;
}
using std::max;
using std::min;
struct {
	void begin(int) {}
	int available() { return 0; }
	int read() { return -1; }
} Serial;

static void findJoystick();
#include "../firmware/smooth_ptz/smooth_ptz.ino"

struct Board {
	double baud = 9600;
	long panSteps = 0, tiltSteps = 0;
	std::vector<double> panTimes;

	void send(const std::string &bytes)
	{
		for (const char one : bytes) {
			const double start = std::max(virtualTime, line.empty() ? 0 : line.back().start + 10 / baud);
			line.push_back({start, static_cast<uint8_t>(one)});
		}
	}

	void run(double seconds)
	{
		const double tick = (OCR1A + 1.0) / F_CPU;
		for (const double end = virtualTime + seconds; virtualTime < end; virtualTime += tick) {
			PINB = level() ? 0xFF : 0xEF;
			const uint8_t before = PORTD;
			TIMER1_COMPA_vect();
			const uint8_t rising = PORTD & ~before;
			if (rising & _BV(5)) {
				panSteps += pins[2] ? 1 : -1;
				panTimes.push_back(virtualTime);
			}
			if (rising & _BV(6))
				tiltSteps += pins[3] ? 1 : -1;
			if (++ticks % 3 == 0)
				loop();
		}
	}

private:
	struct Sent {
		double start;
		uint8_t value;
	};

	bool level()
	{
		while (!line.empty() && virtualTime >= line.front().start + 10 / baud)
			line.pop_front();
		if (line.empty() || virtualTime < line.front().start)
			return true;
		const int bit = static_cast<int>((virtualTime - line.front().start) * baud);
		return bit == 0 ? false : bit > 8 ? true : line.front().value >> (bit - 1) & 1;
	}

	std::deque<Sent> line;
	long ticks = 0;
};

static const RigConfig smooth{"", Sketch::Smooth, false, false};
static const RigConfig original{"", Sketch::Original, false, false};

static void keep(Board &board, const std::string &bytes, double seconds, double every = Rig::resend)
{
	for (double sent = 0; sent < seconds; sent += every) {
		board.send(bytes);
		board.run(every);
	}
}

static void movesBothAxesAtOnce(double baud)
{
	Board board;
	board.baud = baud;
	keep(board, Rig::encode(smooth, {400, -123}), 0.5);
	board.panSteps = board.tiltSteps = 0;
	keep(board, Rig::encode(smooth, {400, -123}), 2);
	CHECK(std::abs(board.panSteps - 800) < 12);
	CHECK(std::abs(board.tiltSteps + 246) < 6);
	board.send(Rig::encode(smooth, {}));
	board.run(0.3);
	const long pan = board.panSteps, tilt = board.tiltSteps;
	board.run(1);
	CHECK(board.panSteps == pan && board.tiltSteps == tilt);
}

static void understandsTheOldCommands()
{
	Board board;
	for (const auto &[pan, tilt] : {std::pair{200.0, 0.0}, {-1250.0, 0.0}, {0.0, 50.0}, {0.0, -714.0}}) {
		const std::string bytes = Rig::encode(original, {pan, tilt});
		keep(board, bytes, 0.6);
		board.panSteps = board.tiltSteps = 0;
		keep(board, bytes, 2);
		CHECK(std::abs(board.panSteps - pan * 2) < 4 + std::abs(pan) * 0.02);
		CHECK(std::abs(board.tiltSteps - tilt * 2) < 4 + std::abs(tilt) * 0.02);
	}
	board.send("S");
	board.run(0.4);
}

static void stopsWhenTheComputerGoesQuiet()
{
	Board board;
	keep(board, Rig::encode(smooth, {600, 0}), 0.4);
	const long before = board.panSteps;
	board.run(1);
	CHECK(board.panSteps - before > 90 && board.panSteps - before < 180);
	const long after = board.panSteps;
	board.run(1);
	CHECK(board.panSteps == after);
}

static void stepsEvenlyWhileListening()
{
	Board board;
	keep(board, Rig::encode(smooth, {450, 0}), 0.5);
	board.panTimes.clear();
	keep(board, Rig::encode(smooth, {450, 200}), 1.5, 0.03);
	CHECK(board.panTimes.size() > 600);
	for (size_t i = 1; i < board.panTimes.size(); i++)
		CHECK(std::abs(board.panTimes[i] - board.panTimes[i - 1] - 1 / 450.0) < 0.00006);
	board.send(Rig::encode(smooth, {}));
	board.run(0.3);
}

static void turnsAroundGently()
{
	Board board;
	keep(board, Rig::encode(smooth, {1000, 0}), 0.5);
	const long before = board.panSteps;
	keep(board, Rig::encode(smooth, {-1000, 0}), 0.08);
	CHECK(board.panSteps > before + 40);
	CHECK(pins[2]);
	keep(board, Rig::encode(smooth, {-1000, 0}), 0.4);
	CHECK(!pins[2]);
	board.send(Rig::encode(smooth, {}));
	board.run(0.5);
}

static void ignoresDamagedFrames()
{
	std::mt19937 random(4);
	int moved = 0;
	for (int i = 0; i < 300; i++) {
		Board board;
		std::string bytes = Rig::encode(smooth, {900, 900});
		bytes[random() % 6] ^= static_cast<char>(1 << random() % 8);
		board.send(bytes);
		board.run(0.03);
		board.send(Rig::encode(smooth, {}));
		board.run(0.25);
		moved += board.panSteps || board.tiltSteps;
	}
	CHECK(moved == 0);
}

static void handWins()
{
	Board board;
	sticks[0] = 1023;
	board.run(0.6);
	board.panSteps = 0;
	keep(board, Rig::encode(smooth, {-500, 0}), 1);
	CHECK(board.panSteps > 310 && board.panSteps < 350);
	sticks[0] = 512;
	board.run(0.35);
	const long after = board.panSteps;
	board.run(0.5);
	CHECK(board.panSteps == after);
}

int main()
{
	setup();
	CHECK(OCR1A == 554);
	for (const double baud : {9600.0, 9400.0, 9800.0})
		movesBothAxesAtOnce(baud);
	understandsTheOldCommands();
	stopsWhenTheComputerGoesQuiet();
	stepsEvenlyWhileListening();
	turnsAroundGently();
	ignoresDamagedFrames();
	handWins();
	std::puts("smooth sketch ok");
}
