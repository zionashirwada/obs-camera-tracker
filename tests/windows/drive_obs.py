import sys
import time
import traceback

from obs_session import Obs, scene, source

obs = Obs(*sys.argv[1:4])
colour = source("color_source_v3", "Camera", {"color": 0xFF604020, "width": 1920, "height": 1080})


def session(*options):
    obs.configure([colour], [scene("Stage", (colour, {})), scene("Slides")], colour["uuid"], {"port": "COM250"})
    obs.start(*options)
    with_plugin = not options
    assert bool(obs.lines(r"\[camera-tracker\] version")) == with_plugin
    if with_plugin:
        obs.picture("1-studio-mode")
        obs.resize(1280, 720)
        obs.picture("1-small-window")
        obs.resize(1900, 1040)
    obs.request("SetStudioModeEnabled", studioModeEnabled=False)
    time.sleep(1)
    if with_plugin:
        obs.picture("2-single-view")
    obs.request("SetStudioModeEnabled", studioModeEnabled=True)
    time.sleep(1)
    if with_plugin:
        obs.hotkey("Start")
        time.sleep(1)
        obs.picture("3-tracking-on")
    for enabled in (False, True, False, True):
        obs.request("SetStudioModeEnabled", studioModeEnabled=enabled)
    time.sleep(1)
    if with_plugin:
        obs.picture("4-after-switching")
    return obs.quit()


try:
    usual = session("--only-bundled-plugins")
    assert session() <= usual, "the plugin left something behind in memory"
    print("passed")
except Exception:
    traceback.print_exc()
    sys.exit(1)
finally:
    obs.keep_evidence("loading")
