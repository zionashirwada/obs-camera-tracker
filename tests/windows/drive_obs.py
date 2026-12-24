import sys
import time
import traceback

from obs_session import Obs, scene, source

obs = Obs(*sys.argv[1:4])
colour = source("color_source_v3", "Camera", {"color": 0xFF604020, "width": 1920, "height": 1080})
obs.configure([colour], [scene("Stage", (colour, {})), scene("Slides")], colour["uuid"], {"port": "COM250"})

try:
    obs.start()
    obs.picture("1-studio-mode")
    assert obs.lines(r"\[camera-tracker\] version"), "the plugin did not load"
    obs.request("SetStudioModeEnabled", studioModeEnabled=False)
    time.sleep(1)
    obs.picture("2-single-view")
    obs.request("SetStudioModeEnabled", studioModeEnabled=True)
    time.sleep(1)
    obs.hotkey("CameraTracker.Start")
    time.sleep(1)
    obs.picture("3-tracking-on")
    for enabled in (False, True, False, True):
        obs.request("SetStudioModeEnabled", studioModeEnabled=enabled)
    time.sleep(1)
    obs.picture("4-after-switching")
    code = obs.quit()
    leaks = obs.lines("memory leaks")
    print("exit code", code, leaks)
    assert code == 0, "OBS did not close cleanly"
    assert leaks and leaks[-1].endswith(": 0"), "something was left behind in memory"
    print("passed")
except Exception:
    traceback.print_exc()
    sys.exit(1)
finally:
    for line in obs.lines("camera-tracker"):
        print(line)
    obs.keep_evidence()
