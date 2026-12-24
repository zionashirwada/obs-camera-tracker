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


class Arduino:
    def __init__(self, port, moved=lambda pan, tilt: None, sketch=None):
        self.wire = serial.Serial(port, 9600, timeout=0.05)
        self.moved = moved
        self.sketch = sketch or Sketch()
        self.heard = []
        self.shown = None
        self.ending = False
        self.problem = None
        self.lock = threading.Lock()
        self.threads = [threading.Thread(target=self.keep, args=(work,), daemon=True) for work in (self.listen, self.show)]

    def start(self):
        for thread in self.threads:
            thread.start()

    def keep(self, work):
        try:
            while not self.ending:
                work()
        except Exception as problem:
            self.problem = problem
            raise

    def listen(self):
        letters = self.wire.read(self.wire.in_waiting or 1).decode("ascii")
        now = time.perf_counter()
        with self.lock:
            for letter in letters:
                self.sketch.receive(letter, now)
                self.heard.append((now, letter))

    def show(self):
        with self.lock:
            self.sketch.advance(time.perf_counter())
            place = (self.sketch.pan, self.sketch.tilt)
        if place != self.shown:
            self.moved(*place)
            self.shown = place
        time.sleep(0.03)

    def since(self, moment):
        return "".join(letter for when, letter in list(self.heard) if when >= moment)

    def close(self):
        self.ending = True
        for thread in self.threads:
            thread.join()
        self.wire.close()
