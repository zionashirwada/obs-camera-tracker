import json
import os
import pathlib
import re
import sys
import time
import traceback

import av
import win32api
import win32con
import win32gui
import win32process
from pywinauto import Application

from arduino import Arduino
from obs_session import AMBER, CONFIG, GREEN, TOO_SLOW, Obs, Remote, click, extent, hold, let_go, move, picture, press, scene

HEAD = (1269, 626)
START = (1000, 320)
WIDTHS_PER_STEP, HEIGHTS_PER_STEP = 0.002, 0.0036
WORKING = f"Following|{TOO_SLOW}"
TEST_APP = pathlib.Path(os.environ["APPDATA"]) / "NextSystems/CameraTracker/config.json"

obs = Obs(*sys.argv[1:4])
obs.rate = 5
plugin_port, arduino_port = sys.argv[4:6]
photo = picture("Photo", "stage.jpg")
camera = scene("Camera", (photo, {"pos": {"x": -float(START[0]), "y": -float(START[1])}}))
stage = scene("Stage", (camera, {}))
slides = scene("Slides")


def view(pan, tilt):
    return START[0] + pan * WIDTHS_PER_STEP * 1920, START[1] - tilt * HEIGHTS_PER_STEP * 1080


def head():
    left, top = view(arduino.sketch.pan, arduino.sketch.tilt)
    return (HEAD[0] - left) / 1920, (HEAD[1] - top) / 1080


def turn(pan, tilt):
    left, top = view(pan, tilt)
    hands.request("SetSceneItemTransform", sceneName="Camera", sceneItemId=1,
                  sceneItemTransform={"positionX": -left, "positionY": -top})


def button(window, title):
    area = window.child_window(title=title, found_index=0).rectangle()
    return (area.left + area.right) / 2, (area.top + area.bottom) / 2


def settled(seconds, limit):
    began, quiet = time.time(), None
    while time.time() - began < limit:
        x, y = head()
        moving = arduino.sketch.moving(time.perf_counter())
        print(f"{time.time() - began:5.1f} s head at {x:.3f} {y:.3f} {'moving ' + arduino.sketch.command if moving else ''}")
        good = abs(x - 0.5) < 0.15 and abs(y - 0.4) < 0.17 and not moving
        quiet = (quiet or time.time()) if good else None
        if quiet and time.time() - quiet > seconds:
            return
        time.sleep(0.5)
    raise AssertionError(f"the camera did not settle on the person, the head is at {head()}")


def wait_for_green_box(when):
    deadline = time.time() + 25
    while not extent(obs.screen(), GREEN, obs.preview()):
        assert time.time() < deadline, f"no green box in Preview {when}"
        time.sleep(0.2)


def without_boxes(pixels, area, where):
    left, top, right, bottom = area
    assert pixels[top:bottom, left:right].std() > 15, f"{where} shows no picture"
    for colour in (GREEN, AMBER):
        assert not extent(pixels, colour, area), f"a box is in {where}"


def check_projector(kind):
    wait_for_green_box(f"before the {kind.lower()} projector opens")
    before = {handle for handle, _ in obs.windows()}
    obs.request("OpenVideoMixProjector", videoMixType=f"OBS_WEBSOCKET_VIDEO_MIX_TYPE_{kind}", monitorIndex=-1)
    time.sleep(1.5)
    projector = next(handle for handle, _ in obs.windows() if handle not in before)
    win32gui.SetWindowPos(projector, win32con.HWND_TOPMOST, 100, 100, 1200, 720, 0)
    time.sleep(1.5)
    obs.picture(f"projector-{kind.lower()}")
    left, top, right, bottom = win32gui.GetClientRect(projector)
    left, top = win32gui.ClientToScreen(projector, (left, top))
    for _ in range(6):
        without_boxes(obs.screen(), (left, top, left + right, top + bottom), f"the {kind.lower()} projector")
        time.sleep(0.4)
    win32gui.PostMessage(projector, win32con.WM_CLOSE, 0, 0)
    time.sleep(0.5)


def calibrate(when):
    click(*buttons["Camera settings"])
    time.sleep(2)
    handle = next(handle for handle, title in obs.windows() if title == "Camera settings")
    dialog = Application(backend="uia").connect(handle=handle).window(handle=handle)
    since = obs.mark()
    began = time.perf_counter()
    click(*button(dialog, "Calibrate"))
    time.sleep(1.5)
    obs.picture(f"calibrating-{when}")
    obs.wait_for(f"Calibrating|{TOO_SLOW}", 90, since)
    deadline = time.time() + 120
    while time.time() < deadline and not re.search("calibrated:|Calibration needs|did not move", obs.log()[since:]):
        time.sleep(0.5)
    print(f"calibrating {when} took {time.perf_counter() - began:.0f} s and sent {arduino.since(began)}")
    time.sleep(1.5)
    obs.picture(f"calibrated-{when}")
    said = obs.log()[since:]
    assert "No picture from the camera" not in said, "a false alarm while calibrating"
    learned = re.search(r"calibrated: ([\d.]+) widths and ([\d.]+) heights", said)
    assert learned, f"calibration {when} did not succeed"
    pan, tilt = (float(value) for value in learned.groups())
    assert abs(pan / WIDTHS_PER_STEP - 1) < 0.25 and abs(tilt / HEIGHTS_PER_STEP - 1) < 0.25, "calibration learned wrong speeds"
    click(*button(dialog, "Close"))
    time.sleep(1)


try:
    obs.configure([photo], [stage, camera, slides], camera["uuid"])
    TEST_APP.parent.mkdir(parents=True, exist_ok=True)
    TEST_APP.write_text(json.dumps({"cam_index": 0, "com_port": plugin_port, "deadzone": 14, "track_speed": 7,
                                    "invert_pan": False, "invert_tilt": False, "auto_pan": True, "auto_tilt": True}, indent=2))
    obs.start()
    hands = Remote()
    win32process.SetPriorityClass(win32api.GetCurrentProcess(), win32process.HIGH_PRIORITY_CLASS)
    arduino = Arduino(arduino_port, turn)
    arduino.start()
    obs.wait_for("Ready. Click the gear, then Calibrate", 20)
    main = Application(backend="uia").connect(process=obs.process.pid).window(handle=obs.window)
    buttons = {name: button(main, name) for name in
               ("Pan left", "Pan right", "Tilt up", "Tilt down", "Start tracking", "Stop", "Camera settings")}
    print(buttons)

    for name, letter in {"Pan right": "R", "Pan left": "L", "Tilt up": "U", "Tilt down": "D"}.items():
        began = time.perf_counter()
        hold(*buttons[name], 1.0)
        time.sleep(0.4)
        heard = arduino.since(began)
        print(name, heard)
        assert re.fullmatch(rf"S*(4{letter}){{8,16}}S{{1,4}}", heard), f"{name} sent {heard}"
        time.sleep(0.6)
    pan, tilt = arduino.sketch.pan, arduino.sketch.tilt
    print("after the four arrows the camera is at", pan, tilt)
    assert abs(pan) < 30 and abs(tilt) < 30, "the arrows do not cancel out"

    calibrate("first")

    alone = obs.frame_rate()
    print(f"OBS draws {alone:.1f} pictures per second without tracking")
    since = obs.mark()
    click(*buttons["Start tracking"])
    obs.wait_for(WORKING, 90, since)
    assert "No picture from the camera" not in obs.log()[since:], "a false alarm after pressing Start"
    settled(4, 90)
    obs.picture("following")
    tracked = obs.frame_rate()
    print(f"OBS draws {tracked:.1f} pictures per second with tracking")

    obs.request("SetCurrentProgramScene", sceneName="Stage")
    time.sleep(1)
    obs.request("SetCurrentPreviewScene", sceneName="Stage")
    check_projector("PREVIEW")
    check_projector("PROGRAM")
    wait_for_green_box("before recording")
    obs.request("StartRecord")
    time.sleep(4)
    wait_for_green_box("while recording")
    obs.picture("recording")
    video = obs.request("StopRecord")["outputPath"]
    deadline = time.time() + 30
    while obs.request("GetRecordStatus")["outputActive"]:
        assert time.time() < deadline, "the recording does not end"
        time.sleep(0.2)
    count = 0
    with av.open(video) as film:
        for count, frame in enumerate(film.decode(video=0), 1):
            if count % 5 == 1:
                without_boxes(frame.to_ndarray(format="rgb24").astype(int), (0, 0, frame.width, frame.height), "the recording")
    print(video, count, "frames")
    assert count > 10

    since = obs.mark()
    arduino.close()
    obs.wait_for("Arduino not connected", 10, since)
    obs.picture("cable-pulled")
    since = obs.mark()
    arduino = Arduino(arduino_port, turn, arduino.sketch)
    arduino.start()
    obs.wait_for(WORKING, 10, since)
    began = time.perf_counter()
    settled(3, 60)
    assert arduino.since(began), "the camera hears nothing after the cable is back"

    click(*buttons["Stop"])
    began = time.perf_counter() + 0.3
    time.sleep(2)
    assert set(arduino.since(began)) <= {"S"}, f"after Stop the camera still got {arduino.since(began)}"

    calibrate("again")

    since = obs.mark()
    click(*buttons["Start tracking"])
    obs.wait_for(WORKING, 30, since)
    move(*buttons["Pan right"])
    press()
    time.sleep(0.6)
    assert arduino.sketch.moving(time.perf_counter()), "the arrow does not move the camera"
    arduino.moved = lambda pan, tilt: None
    time.sleep(0.5)
    hands.close()
    obs.quit()
    let_go()
    assert arduino.heard[-1][1] == "S", "the camera was not stopped when OBS closed"
    assert not arduino.problem, arduino.problem
    saved = json.loads((CONFIG / "plugin_config/camera-tracker/settings.json").read_text())
    print("saved settings", saved)
    assert (saved["port"], saved["free_movement"], saved["top_speed"]) == (plugin_port, 14, 7), "the test app's settings are gone"
    assert saved["widths_per_step"] != WIDTHS_PER_STEP, "the calibration was not saved"
    print("passed")
except Exception:
    traceback.print_exc()
    sys.exit(1)
finally:
    let_go()
    obs.keep_evidence("following")
