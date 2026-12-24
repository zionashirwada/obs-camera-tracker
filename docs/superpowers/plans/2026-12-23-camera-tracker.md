# Camera Tracker Implementation Plan

> **For agentic workers:** executed inline by the author in one session.

**Goal:** an OBS plugin that tracks a person with the pan/tilt rig, controlled from the strip between Preview and Program.

**Architecture:** a core library with no OBS or Qt (rig, vision, tracker, steering) that is tested on its own, plus a thin OBS and Qt layer (capture, overlay, panel).

**Tech stack:** C++20, Qt 6.6 (the version OBS 30.2 ships), ONNX Runtime 1.24.4 with DirectML, CMake.

**Spec:** `docs/superpowers/specs/2026-12-23-camera-tracker-design.md`

## Global constraints

- Loads on OBS 30.2.0 and newer.
- No comments in code, no em dashes in code or copy, no Claude co-author lines in commits.
- `onnxruntime.dll` is loaded by full path from the plugin folder, never by name.
- OBS frontend and Qt calls only on the UI thread. The draw callback only reads a snapshot.

## Review focus

1. Cable pulled while moving: status says so, reconnects by itself, no crash, camera stopped.
2. Studio Mode toggled while tracking: panel comes back, tracking state intact.
3. The locked person leaves and someone else is in shot: camera holds still.
4. ATEM cut to another input: camera holds still until the locked person is confirmed.
5. Preview zoomed or scrolled, source cropped, flipped or inside a group: boxes still land on heads.

## Tasks

Each task ends with its tests passing and a commit.

- [x] **1. Rig link.** `src/serial.*`, `src/rig.*`. `Rig::drive(Motion)`, `Rig::stop()`, `Rig::status()`. Tests drive a pseudo terminal with an emulated sketch and assert the exact bytes, a resend inside 100 ms, `S` on stop and on close, and reconnect.
- [x] **2. Panel.** `src/panel.*`, `src/settings_dialog.*`, `src/camera_app.*`, `src/plugin.cpp`. Placement in the strip, pad, speed, status, settings, hotkeys, import of the test app's `config.json`.
- [x] **3. Windows build.** Installer, then a CI job that starts real OBS (30.2.3, 31.1.2, 32.2.2 and 33.0.3) in Studio Mode with the plugin and saves a screenshot.
- [x] **4. Vision and tracker.** `src/vision.*`, `src/sight.*`, `src/shift.*`, `src/tracker.*`, `src/follower.*`. `Vision::people(Frame)`, `Tracker::update(...)`, lock, re-find. Tests on synthetic motion and on real stage footage.
- [x] **5. Capture and overlay.** `src/camera.*`, `src/preview.*`. Geometry tested against crop, flip, rotation, groups, nested scenes and preview zoom.
- [x] **6. Steering.** `src/steering.*`. Closed loop against a simulated rig with the sketch's real speed table and 100 to 400 ms delay: settles inside the deadzone, no hunting, survives a wrong gain and a lens zoom.
- [x] **7. Windows end to end.** Real OBS, a virtual COM port, the emulated sketch and a moving picture.
- [x] **8. Smooth sketch.** `firmware/smooth_ptz/smooth_ptz.ino`, both axes at once with ramps, old commands still accepted. No position limits, because the rig has no end switches to measure from. Compiled for the Nano and tested on a simulated one.
- [x] **9. Hand over.** README with install and first-use steps, installer delivered.
