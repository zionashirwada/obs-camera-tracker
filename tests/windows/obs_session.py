import ctypes
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import uuid

import numpy
import websocket
import win32api
import win32con
import win32gui
import win32process
from PIL import ImageGrab

sys.stdout.reconfigure(encoding="utf-8", errors="replace", line_buffering=True)
ctypes.windll.shcore.SetProcessDpiAwareness(2)
CONFIG = pathlib.Path(os.environ["APPDATA"]) / "obs-studio"
PICTURES = pathlib.Path(__file__).resolve().parent / "pictures"
GREEN, AMBER = (46, 219, 102), (255, 191, 38)
TOO_SLOW = "This PC is too slow"


def source(kind, name, settings, **extra):
    return {"id": kind, "versioned_id": kind, "name": name, "uuid": str(uuid.uuid4()), "settings": settings, **extra}


def picture(name, file):
    return source("image_source", name, {"file": str(PICTURES / file).replace("\\", "/")})


def film(name, file):
    settings = {"is_local_file": True, "local_file": str(PICTURES / file).replace("\\", "/"), "looping": True, "restart_on_activate": False}
    return source("ffmpeg_source", name, settings)


def layout(placed):
    items = [
        {
            "name": child["name"],
            "source_uuid": child["uuid"],
            "id": number,
            "visible": True,
            "pos": {"x": 0.0, "y": 0.0},
            "scale": {"x": 1.0, "y": 1.0},
            **transform,
        }
        for number, (child, transform) in enumerate(placed, 1)
    ]
    return {"id_counter": len(items), "items": items}


def scene(name, *placed):
    return source("scene", name, {**layout(placed), "custom_size": False})


def group(name, width, height, *placed):
    return source("group", name, {**layout(placed), "custom_size": True, "cx": width, "cy": height})


class Remote:
    def __init__(self):
        self.socket = websocket.create_connection("ws://127.0.0.1:4455", timeout=20)
        assert json.loads(self.socket.recv())["op"] == 0
        self.socket.send(json.dumps({"op": 1, "d": {"rpcVersion": 1, "eventSubscriptions": 0}}))
        assert json.loads(self.socket.recv())["op"] == 2

    def request(self, kind, **data):
        self.socket.send(json.dumps({"op": 6, "d": {"requestType": kind, "requestId": "1", "requestData": data}}))
        while True:
            reply = json.loads(self.socket.recv())
            if reply["op"] == 7:
                status = reply["d"]["requestStatus"]
                assert status["result"], f"{kind}: {status}"
                return reply["d"].get("responseData") or {}

    def close(self):
        self.socket.close()


class Obs:
    def __init__(self, folder, version, results):
        self.folder = pathlib.Path(folder).resolve()
        self.results = pathlib.Path(results).resolve()
        self.results.mkdir(parents=True, exist_ok=True)
        major, minor, patch = (int(part) for part in version.split("."))
        self.version = major << 24 | minor << 16 | patch
        self.process = None
        self.remote = None
        self.window = None
        self.rate = 30

    def configure(self, sources, scenes, camera="", plugin_settings=None, **collection):
        shutil.rmtree(CONFIG, ignore_errors=True)
        profile = CONFIG / "basic/profiles/Untitled"
        profile.mkdir(parents=True)
        (CONFIG / "basic/scenes").mkdir()
        (CONFIG / "plugin_config/obs-websocket").mkdir(parents=True)
        ini = (
            f"[General]\nFirstRun=true\nLastVersion={self.version}\nEnableAutoUpdates=false\n"
            "[Basic]\nProfile=Untitled\nProfileDir=Untitled\nSceneCollection=Untitled\nSceneCollectionFile=Untitled\n"
            "[BasicWindow]\nPreviewProgramMode=true\n"
        )
        (CONFIG / "global.ini").write_text(ini)
        (CONFIG / "user.ini").write_text(ini)
        (profile / "basic.ini").write_text(
            "[General]\nName=Untitled\n[Video]\nBaseCX=1920\nBaseCY=1080\nOutputCX=1280\nOutputCY=720\n"
            f"FPSType=1\nFPSInt={self.rate}\n"
        )
        (CONFIG / "basic/scenes/Untitled.json").write_text(
            json.dumps(
                {
                    "name": "Untitled",
                    "current_scene": scenes[0]["name"],
                    "current_program_scene": scenes[-1]["name"],
                    "scene_order": [{"name": entry["name"]} for entry in scenes],
                    "sources": sources + scenes,
                    "modules": {"camera-tracker": {"camera": camera}},
                    **collection,
                }
            )
        )
        (CONFIG / "plugin_config/obs-websocket/config.json").write_text(
            json.dumps(
                {"first_load": False, "server_enabled": True, "server_port": 4455, "alerts_enabled": False,
                 "auth_required": False, "server_password": ""}
            )
        )
        if plugin_settings:
            folder = CONFIG / "plugin_config/camera-tracker"
            folder.mkdir(parents=True)
            (folder / "settings.json").write_text(json.dumps(plugin_settings))

    def start(self, *options, **environment):
        program = self.folder / "bin/64bit/obs64.exe"
        self.process = subprocess.Popen(
            [program, "--multi", "--disable-updater", "--disable-missing-files-check", "--studio-mode", "--verbose", *options],
            cwd=program.parent,
            env={**os.environ, **environment},
        )
        deadline = time.time() + 90
        while not self.remote:
            assert self.process.poll() is None, f"OBS ended early with code {self.process.returncode}"
            assert time.time() < deadline, "OBS did not open its control port"
            try:
                self.remote = Remote()
            except OSError:
                time.sleep(0.5)
        time.sleep(3)
        self.window = next(handle for handle, title in self.windows() if title.startswith("OBS "))
        print("C++ runtime", self.runtime())
        win32gui.ShowWindow(self.window, win32con.SW_RESTORE)
        self.resize(1900, 1040)
        time.sleep(1)

    def runtime(self):
        rights = win32con.PROCESS_QUERY_INFORMATION | win32con.PROCESS_VM_READ
        process = win32api.OpenProcess(rights, False, self.process.pid)
        loaded = [win32process.GetModuleFileNameEx(process, module) for module in win32process.EnumProcessModules(process)]
        path = next(path for path in loaded if path.lower().endswith("msvcp140.dll"))
        version = win32api.GetFileVersionInfo(path, "\\")
        return f"{path} {version['FileVersionMS'] >> 16}.{version['FileVersionMS'] & 0xFFFF}.{version['FileVersionLS'] >> 16 & 0xFFFF}"

    def resize(self, width, height):
        win32gui.SetWindowPos(self.window, win32con.HWND_TOPMOST, 0, 0, width, height, 0)
        time.sleep(1)

    def windows(self):
        found = []

        def visit(handle, _):
            _, owner = win32process.GetWindowThreadProcessId(handle)
            if owner == self.process.pid and win32gui.IsWindowVisible(handle):
                found.append((handle, win32gui.GetWindowText(handle)))

        win32gui.EnumWindows(visit, None)
        return found

    def preview(self):
        areas, holders = {}, set()

        def visit(handle, _):
            if win32gui.IsWindowVisible(handle):
                areas[handle] = win32gui.GetWindowRect(handle)
                holders.add(win32gui.GetParent(handle))

        win32gui.EnumChildWindows(self.window, visit, None)
        left, _, right, _ = win32gui.GetWindowRect(self.window)
        panes = [area for handle, area in areas.items() if handle not in holders and area[0] < (left + right) / 2]
        return max(panes, key=lambda area: (area[2] - area[0]) * (area[3] - area[1]))

    def frame_rate(self, seconds=5):
        before = self.request("GetStats")
        time.sleep(seconds)
        after = self.request("GetStats")
        drawn = {key: after[key] - before[key] for key in ("renderTotalFrames", "renderSkippedFrames")}
        return (drawn["renderTotalFrames"] - drawn["renderSkippedFrames"]) / seconds

    def request(self, kind, **data):
        return self.remote.request(kind, **data)

    def hotkey(self, name):
        self.request("TriggerHotkeyByName", hotkeyName=f"CameraTracker.{name}")

    def screen(self):
        return numpy.asarray(ImageGrab.grab(all_screens=True).convert("RGB")).astype(int)

    def picture(self, name):
        ImageGrab.grab(all_screens=True).save(self.results / f"{name}.png")

    def log(self):
        logs = sorted((CONFIG / "logs").glob("*.txt"), key=lambda path: path.stat().st_mtime)
        return logs[-1].read_text(encoding="utf-8", errors="replace") if logs else ""

    def lines(self, pattern):
        return [line for line in self.log().splitlines() if re.search(pattern, line)]

    def mark(self):
        return len(self.log())

    def wait_for(self, text, seconds, since=0):
        deadline = time.time() + seconds
        while time.time() < deadline:
            if re.search(text, self.log()[since:]):
                return
            time.sleep(0.2)
        said = [line for line in self.log()[since:].splitlines() if "[camera-tracker]" in line]
        raise AssertionError(f"waited {seconds} s for '{text}', but got {said[-6:]}")

    def quit(self):
        self.remote.close()
        self.remote = None
        win32gui.PostMessage(self.window, win32con.WM_CLOSE, 0, 0)
        code = self.process.wait(timeout=60)
        leaks = int(self.lines("memory leaks")[-1].rsplit(":", 1)[1])
        print("exit code", code, "leaks", leaks)
        assert code == 0, "OBS did not close cleanly"
        return leaks

    def keep_evidence(self, name):
        for line in self.lines("camera-tracker"):
            print(line)
        if self.process and self.process.poll() is None:
            try:
                self.picture(f"{name}-last")
            finally:
                self.process.kill()
        for kind in ("logs", "crashes", "plugin_config/camera-tracker"):
            if (CONFIG / kind).exists():
                shutil.copytree(CONFIG / kind, self.results / name / kind.replace("/", "_"), dirs_exist_ok=True)


def move(x, y):
    win32api.SetCursorPos((round(x), round(y)))
    time.sleep(0.1)


def click(x, y):
    hold(x, y, 0.06)


def press():
    win32api.mouse_event(win32con.MOUSEEVENTF_LEFTDOWN, 0, 0)


def let_go():
    win32api.mouse_event(win32con.MOUSEEVENTF_LEFTUP, 0, 0)


def hold(x, y, seconds):
    move(x, y)
    press()
    time.sleep(seconds)
    let_go()


def extent(pixels, colour, area):
    left, top, right, bottom = (round(value) for value in area)
    left, top = max(0, left), max(0, top)
    match = (abs(pixels[top:bottom, left:right] - colour) < 14).all(2)
    rows, columns = numpy.nonzero(match.any(1))[0], numpy.nonzero(match.any(0))[0]
    if match.sum() < 30:
        return None
    return left + columns[0], top + rows[0], left + columns[-1] + 1, top + rows[-1] + 1
