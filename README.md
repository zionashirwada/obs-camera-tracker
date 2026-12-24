# Camera Tracker for OBS

Follows a person with your Arduino pan and tilt camera, from inside OBS. Boxes on the Preview show who it sees, and the controls sit between Preview and Program.

Needs Windows 10 or 11 and OBS 30.2 or newer. Works with the Arduino sketch you already use.

## Install

1. Close the old test app. Only one program can use the Arduino port at a time.
2. Close OBS and run `CameraTracker-1.0.0-setup.exe` from the [Releases page](../../releases). Windows may say the publisher is unknown because the installer is not signed: click **More info**, then **Run anyway**.
3. Open OBS and turn on **Studio Mode**. Without it, the controls sit to the right of the picture.

## First use

1. Click the gear and pick your camera (the ATEM Mini source) and the Arduino port. If the test app was used on this PC, its port, reverse, speed and free movement settings are already filled in.
2. Hold an arrow. If the camera goes the wrong way, tick **Reverse** for that direction.
3. Point the camera at something with detail, not a plain wall, and click **Calibrate** with the lens zoom you normally use. The first time it needs a few seconds to get ready. Then the camera moves by itself for about 10 seconds, so not while live.
4. Put the camera in Preview and click **Start tracking**.

## Controls

| Control | What it does |
| --- | --- |
| **Start tracking** | Follows the locked person, or whoever is most prominent |
| **Stop** | Stops tracking and the camera, and forgets the locked person |
| **Lock a person** | Click someone in Preview. The camera follows only them, and finds them again by their face |
| Arrows | Move the camera while held. Pressing one pauses tracking, Start continues with the same person |
| **Speed** | Speed of the arrows |

All of these can also be set as hotkeys in OBS under **Settings, Hotkeys**, names starting with "Camera:".

Green is the person being followed, amber is someone you can click, grey is everyone else. The boxes are only drawn on your Preview, never on the stream, the recording, the virtual camera or a projector.

## Good to know

- After changing the lens zoom a lot, the first moves can be too long or too short. It learns the new zoom within a few moves by watching the background. **Calibrate** does the same at once.
- In front of a plain wall or curtain there is no background to learn from. Turn the camera to something busier, click **Calibrate** with the zoom you use, and turn it back.
- If a locked person was only ever seen from behind and then leaves the picture, there is no face to recognise. The camera holds still and asks you to lock them again.
- If the ATEM shows another camera, this one moves a little at most and then waits. It carries on when its own picture is back.
- On OBS 30.2 to 31.0 the boxes only line up while the Preview is set to **Scale to Window**.
- The boxes are switched off on OBS 34 and newer until the plugin has been checked there. Everything else keeps working.

## Smoother movement (optional)

Your current sketch moves one direction at a time, in nine speeds. [smooth_ptz.ino](firmware/smooth_ptz/smooth_ptz.ino) moves pan and tilt together at any speed and starts and stops gently. The wiring stays the same (Arduino Nano, CNC shield, RS485 on D12), the joystick keeps working, and so does the test app.

It has been tested on a simulated Nano, not yet on a real one. Keep a copy of your current sketch so you can go back.

1. Open it in the Arduino IDE, choose **Arduino Nano**, and upload it.
2. In the plugin settings, set **Arduino sketch** to **Smooth (pan and tilt together)**. If you go back to the old sketch, set this back to **Original** too, otherwise the camera does not move.
3. Click **Calibrate** once.

## When something is wrong

| It says | Do this |
| --- | --- |
| Ready. Click the gear, then Calibrate | It does not know yet how fast your camera turns. With a zoomed-in lens it would turn too far, so do this before the first start |
| Arduino not connected | Check the USB cable, and close the test app if it is open. It reconnects by itself |
| Choose the camera in settings | Click the gear and pick the ATEM Mini source |
| No picture from the camera | Check that the source shows a picture in OBS |
| Pan (or Tilt) goes the wrong way | Tick or untick **Reverse**, or run **Calibrate** |
| Calibration needs a brighter or busier picture | Point the camera at something with more detail than a plain wall, and check that the source shows a picture in OBS |
| The picture did not move | The commands do not reach the motors: check the port, the RS485 cable and the motor power |
| On hold, the picture does not follow the motors | The ATEM shows another camera, the camera is at the end of its travel, or the commands do not reach the motors. It carries on by itself when its own picture is back. After fixing a cable, press **Stop** and **Start tracking** |
| This PC is too slow for tracking | It needs a graphics card with DirectX 12 or a faster processor. Close other heavy programs and press **Start tracking** again |
| Tracking could not start | Send the log: **Help, Log Files, View Current Log**, lines with `[camera-tracker]` |

The settings window shows whether the graphics card or the processor does the detection, and how long one picture takes. If the graphics card fails, gives wrong results or is slower, the plugin switches to the processor and says so in the log.

To remove it, uninstall **Camera Tracker for OBS** in Windows Settings.

## For developers

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build
```

This builds and tests on Windows and macOS. The GitHub workflow builds the installer, then runs the plugin inside real OBS with an emulated Arduino on a virtual serial cable. Run it by hand with **every_obs** to cover each supported OBS version, or with **publish** to also release the installer if everything passes.

People are found with DEIM Wholebody28, faces with YuNet and recognised with SFace. Everything runs on this PC, no picture leaves it. See [NOTICES.txt](NOTICES.txt) for their authors and licences. The plugin itself is GPL 2 or later, like OBS.
