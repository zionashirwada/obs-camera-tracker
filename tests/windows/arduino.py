import threading
import time

import serial

INTERVALS = (20000, 15000, 10000, 7000, 5000, 3500, 2200, 1400, 800)


class Sketch:
    def __init__(self):
        self.pan = self.tilt = 0.0
        self.command = "S"
        self.interval = 6000
        self.heard = -1.0
        self.clock = 0.0

    def receive(self, letter, now):
        self.advance(now)
        if "1" <= letter <= "9":
            self.interval = INTERVALS[int(letter) - 1]
        elif letter in "RLUDS":
            self.command = letter
            self.heard = now

    def advance(self, now):
        until = min(now, self.heard + 0.25)
        if until > self.clock:
            steps = (until - self.clock) * 1e6 / self.interval
            self.pan += {"R": steps, "L": -steps}.get(self.command, 0)
            self.tilt += {"U": steps, "D": -steps}.get(self.command, 0)
        self.clock = max(self.clock, now)

    def moving(self, now):
        return self.command != "S" and now < self.heard + 0.25


class Arduino(threading.Thread):
    def __init__(self, port, moved=lambda pan, tilt: None, sketch=None):
        super().__init__(daemon=True)
        self.wire = serial.Serial(port, 9600, timeout=0)
        self.moved = moved
        self.sketch = sketch or Sketch()
        self.heard = []
        self.ending = False
        self.problem = None

    def run(self):
        shown, shown_at = None, 0
        try:
            while not self.ending:
                now = time.perf_counter()
                for byte in self.wire.read(256):
                    self.sketch.receive(chr(byte), now)
                    self.heard.append((now, chr(byte)))
                self.sketch.advance(now)
                place = (self.sketch.pan, self.sketch.tilt)
                if place != shown and now - shown_at > 0.03:
                    self.moved(*place)
                    shown, shown_at = place, now
                time.sleep(0.004)
        except Exception as problem:
            self.problem = problem
            raise

    def since(self, moment):
        return "".join(letter for when, letter in list(self.heard) if when >= moment)

    def close(self):
        self.ending = True
        self.join()
        self.wire.close()
