import math
import sys
import time
import traceback

from arduino import Arduino
from obs_session import AMBER, GREEN, TOO_SLOW, Obs, click, extent, film, group, picture, scene

HEADS = {"left": (0.157, 0.149, 0.356, 0.581), "right": (0.639, 0.113, 0.847, 0.551)}
WIDTH, HEIGHT = 768, 432


def place(x=0, y=0, across=1, down=1, turn=0):
    cos, sin = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    return lambda u, v: (x + u * across * cos - v * down * sin, y + u * across * sin + v * down * cos)


def cut(left, top):
    return lambda u, v: (u - left, v - top)


def chain(*steps):
    def run(u, v):
        for step in steps:
            u, v = step(u, v)
        return u, v
    return run


camera = picture("Camera", "pair.jpg")
stage = scene("Plain", (camera, {"scale": {"x": 2.5, "y": 2.5}}))
bunch = group("Bunch", 1536, 864, (camera, {"scale": {"x": 2.0, "y": 2.0}}))
layouts = {
    "Plain": (stage, place(0, 0, 2.5, 2.5)),
    "Moved": (
        scene("Moved", (camera, {"pos": {"x": 500.0, "y": 240.0}, "scale": {"x": 1.5, "y": 1.5}})),
        place(500, 240, 1.5, 1.5),
    ),
    "Cropped": (
        scene("Cropped", (camera, {"pos": {"x": 200.0, "y": 100.0}, "scale": {"x": 2.2, "y": 2.2},
                                   "crop_left": 90, "crop_top": 40, "crop_right": 60, "crop_bottom": 30})),
        chain(cut(90, 40), place(200, 100, 2.2, 2.2)),
    ),
    "Flipped": (
        scene("Flipped", (camera, {"pos": {"x": 1920.0, "y": 0.0}, "scale": {"x": -2.5, "y": 2.5}})),
        place(1920, 0, -2.5, 2.5),
    ),
    "Turned": (
        scene("Turned", (camera, {"pos": {"x": 700.0, "y": 60.0}, "scale": {"x": 1.6, "y": 1.6}, "rot": 20.0})),
        place(700, 60, 1.6, 1.6, 20),
    ),
    "Filled": (
        scene("Filled", (camera, {"pos": {"x": 400.0, "y": 100.0}, "bounds_type": 3, "bounds_align": 0, "bounds_crop": True,
                                  "bounds": {"x": 1000.0, "y": 800.0}})),
        chain(cut((WIDTH - 1000 / (800 / HEIGHT)) / 2, 0), place(400, 100, 800 / HEIGHT, 800 / HEIGHT)),
    ),
    "Fitted and flipped": (
        scene("Fitted and flipped", (camera, {"pos": {"x": 300.0, "y": 50.0}, "scale": {"x": -1.0, "y": 1.0}, "bounds_type": 2,
                                              "bounds_align": 0, "bounds": {"x": 1200.0, "y": 900.0}})),
        place(1500, 50 + (900 - HEIGHT * 1200 / WIDTH) / 2, -1200 / WIDTH, 1200 / WIDTH),
    ),
    "Grouped": (
        scene("Grouped", (bunch, {"pos": {"x": 300.0, "y": 150.0}, "scale": {"x": 0.7, "y": 0.7}})),
        place(300, 150, 1.4, 1.4),
    ),
    "Nested": (
        scene("Nested", (stage, {"pos": {"x": 760.0, "y": 60.0}, "scale": {"x": 0.6, "y": 0.6}, "crop_left": 100})),
        chain(place(0, 0, 2.5, 2.5), cut(100, 0), place(760, 60, 0.6, 0.6)),
    ),
}

obs = Obs(*sys.argv[1:4])
obs.rate = 10
port = sys.argv[4]
Arduino(sys.argv[5]).start()
problems = []


def complain(problem):
    print(problem, flush=True)
    problems.append(problem)


def session(name, wanted, zoom=None, scrolled=(0.0, 0.0), **environment):
    collection = {}
    if zoom:
        collection = {"scaling_enabled": True, "scaling_level": zoom, "scaling_off_x": scrolled[0], "scaling_off_y": scrolled[1]}
    scenes = [layouts[key][0] for key in layouts] + [scene("Slides")]
    obs.configure([camera, bunch], scenes, camera["uuid"],
                  {"port": port, "follow_pan": False, "follow_tilt": False}, **collection)
    try:
        obs.start(**environment)
        obs.wait_for("Ready", 20)
        for number, key in enumerate(wanted):
            check(f"{name}-{key}".lower().replace(" ", "-"), key, zoom, scrolled, "left" if number % 2 else "right")
        obs.quit()
    finally:
        obs.keep_evidence(name)


def check(name, key, zoom, scrolled, side):
    obs.request("SetCurrentPreviewScene", sceneName=key)
    time.sleep(0.6)
    area = obs.preview()
    wide, tall = area[2] - area[0], area[3] - area[1]
    scale = 8 ** (zoom / 32) if zoom else min((wide - 20) / 1920, (tall - 20) / 1080)
    shown = {}
    for who, head in HEADS.items():
        points = [layouts[key][1](u * WIDTH, v * HEIGHT) for u in head[::2] for v in head[1::2]]
        xs = [area[0] + (wide - 1920 * scale) / 2 + scrolled[0] + x * scale for x, _ in points]
        ys = [area[1] + (tall - 1080 * scale) / 2 + scrolled[1] + y * scale for _, y in points]
        shown[who] = (min(xs), min(ys), max(xs), max(ys))

    since = obs.mark()
    obs.hotkey("Lock")
    obs.wait_for(f"Click a person in Preview|{TOO_SLOW}", 30, since)
    compare(name, shown, {"left": AMBER, "right": AMBER})

    box = shown[side]
    since = obs.mark()
    click((box[0] + box[2]) / 2, (box[1] + box[3]) / 2)
    try:
        obs.wait_for(f"Following the locked person|{TOO_SLOW}", 12, since)
        compare(f"{name}-{side}", shown, {side: GREEN})
    except AssertionError as problem:
        complain(f"{name}: clicking the {side} person: {problem}")
        obs.picture(f"{name}-{side}")
    since = obs.mark()
    obs.hotkey("Stop")
    obs.wait_for("Ready", 10, since)


def compare(name, shown, colours):
    deadline = time.time() + 8
    while True:
        pixels = obs.screen()
        wrong = []
        for side, colour in colours.items():
            box = shown[side]
            margin = (box[2] - box[0]) * 0.3
            found = extent(pixels, colour, (box[0] - margin, box[1] - margin, box[2] + margin, box[3] + margin))
            if not found or max(abs(a - b) for a, b in zip(found, box)) > 5:
                wrong.append(f"{name}: {side} box is at {found}, expected {tuple(round(value) for value in box)}")
        if not wrong or time.time() > deadline:
            break
        time.sleep(0.4)
    for problem in wrong:
        complain(problem)
    if not wrong:
        print(name, "ok", flush=True)
    obs.picture(name)


try:
    session("boxes", layouts)
    camera.update({**film("Camera", "pair.mp4"), "uuid": camera["uuid"]})
    view = {"zoom": -14, "scrolled": (12.0, -20.0)} if obs.version >= 31 << 24 | 1 << 16 else {}
    session("zoomed", ["Plain", "Cropped"], **view, QT_SCALE_FACTOR="1.25")
    print(f"{len(problems)} problems" if problems else "passed")
except Exception:
    traceback.print_exc()
    sys.exit(1)
sys.exit(bool(problems))
