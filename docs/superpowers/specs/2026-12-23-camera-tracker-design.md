# Camera Tracker for OBS: design

Approved by the user on 2026-12-23.

## Why

The church stream has one Canon camera on an Arduino pan/tilt rig. The test app that tracks people is a separate program. The operator wants tracking and camera control inside OBS, where they already work.

## Goals

- Runs inside OBS on the operator's Windows PC. No second app, no second window.
- Controls sit between Preview and Program: start and stop tracking, lock a person, hold-to-move pad, speed, status.
- Boxes around people are drawn over the Preview pane.
- Tracks a head from any side, and recognises the locked person by face when others are around.
- Works with the sketch that is on the Arduino today.
- Takes COM port, invert, deadzone and speed from the test app's saved settings.

## Must never happen

- Boxes appear on the stream, the recording or a projector.
- The camera keeps moving after the person is lost, tracking is stopped, the cable is pulled or OBS closes.
- The tracker silently follows a different person than the one locked.

## Constraints

- One build loads on OBS 30.2.0 and newer.
- The rig listens at 9600 baud, accepts `1`-`9` `R` `L` `U` `D` `S`, moves one axis at a time, stops after 250 ms of silence and never replies.
- The rig has no zoom motor.
- Models must allow commercial use. DEIM (Apache 2.0), YuNet (MIT) and SFace (Apache 2.0) do. DEIMv2 does not.
- The plugin is GPL-2.0-or-later because it links to OBS.
- No comments in code and no em dashes in code or copy.

## Approaches

1. **New native plugin (picked).** The only one that can use the centre strip and draw on the main Preview.
2. Install obs-face-tracker and obs-ptz unchanged and teach the Arduino their protocol. Fast, but controls live in side docks, there is no overlay on Preview, and it needs a reflash.
3. Keep the Python app and drive it from an OBS script. Still a second program.

## How it works

- **Centre strip:** the panel is added to the end of OBS's own transition column. OBS deletes that column when Studio Mode turns off, so the panel is rebuilt on each switch and holds no state.
- **Overlay:** a draw callback on the main window's Preview display only. A filter or source overlay would also show on source projectors.
- **Frames:** the chosen OBS source is rendered to a small texture and only the newest frame goes to a worker thread.
- **Detection:** DEIM finds bodies, heads and faces in one pass. DirectML on the graphics card, CPU when there is none.
- **Identity:** YuNet and SFace compare the locked face with a small gallery kept in memory only and dropped when tracking stops.
- **Steering:** works in rig steps, not pixels. The delay between a command and the picture moving is measured, so the camera does not overshoot. Calibrate learns speed, direction and delay by nudging the camera, and is only ever run by hand. While following, the background shows the real speed. When the background is too plain, a head that looks bigger than when the speed was learned means a closer zoom, so the camera moves more gently. When the picture does not move with the motors (another camera on the ATEM, the end of the travel, a loose cable), the camera stops after a short way and waits, so it can never turn on and on.
- **Safety:** movement needs a confirmed target. Lost target, picture cut, stop or exit all send stop, and the rig's own 250 ms timeout backs that up.

## Not included

Zoom, several cameras, presets, a phone remote. The test app stays available as a fallback.

## Can only be checked on the real rig

Motor direction, real delay, and tracking quality with the real lens and stage light.
