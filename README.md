# Spacewar Manager

One control center for the Nothing Phone (1) (`spacewar`, SM7325) under Windows 11 ARM64: battery and charging, Glyph lights, haptics,
flashlight, cameras, display and sensors in one app, with one tray icon and one autostart entry. English and Japanese.

An independent open-source project. Not affiliated with Nothing or Qualcomm.

> **Warning: switch Battery Share off before you plug in a USB-PD charger.** On the Nothing Phone (1), plugging one in while reverse wireless
> charging was on switched the phone off at once. The app shows this warning while Battery Share is on; the driver looks only once a second.

**Status:** `v1.0.0.12` — Live-verified on Nothing Phone (1) running Windows 11 ARM64 **22H2 and 26H2 (`26300.10253`)** with `EpiPort 1.0.0.8`, `EpiGlyph 1.0.0.5`, `EpiHaptics 1.0.0.3`, `EpiFlash 1.0.0.3`, `EpiCamAvs 1.0.0.9`, `EpiSensorRpc 1.0.0.6`, `EpiSensors 1.0.0.1`, `EpiAudio 1.3.0.6`, `EpiUfsGuard`, `spacewar-modem` Dual-SIM switcher, Epinephrine Adreno 642L, Windows Hello Fingerprint (`SpacewarFpWbdi 1.0.0.5` + `SpacewarFodOverlay`), and OSS QUPv3 (`EpiI2c 1.0.0.9`, `EpiI2cSpb 1.0.0.11`, `EpiUart 1.0.0.11`, `EpiGpi 1.0.0.7`, `EpiSpi 1.0.0.8`). Includes 3-layer UFS Storage Guard & Health status (`v1.0.0.11`) and Glyph AudioHub loopback pause on display-off/suspend (`v1.0.0.12`).

## Pages

- **Dashboard**: battery, power, temperatures; quick switches for flashlight, 60/90/120 Hz, Battery Share, charge limit, Glyph and haptics; state of key drivers including Fingerprint.
- **Power**: USB-C, Qi and battery values, charge limit, current limit, bypass charging, Battery Share, USB role, temperatures, history. Needs EpiPort 1.0.0.7.
- **Glyph**: Dynamic Lighting, solid, battery gauge, music sync, patterns, sequencer, raw channels, with a live picture of the back. Needs EpiGlyph.
- **Haptics**: touch, typing and music kick sync, test pulse. Needs EpiHaptics 1.0.0.3.
- **Camera & Flash**: flashlight 10 to 300 mA, flash test, state of the three cameras. Needs EpiFlash, EpiCamAvs.
- **Diagnostics**: state of all drivers (including optional Windows Hello Fingerprint and OSS QUPv3 drivers) and of the hardware, live counters, and the settings and services of Windows that the drivers need (`WbioSrvc`, `SpacewarFodOverlay`, `SpacewarEngineAdapter.dll`, `QcTrEE FSListener`); a report for the clipboard without names, addresses or paths.
- **System**: refresh rate, sensors, automatic rotation, touch wake, Fingerprint (`SpacewarFpWbdi`, `WbioSrvc`, `SpacewarFodOverlay`, Sign-in options), restart of the desktop window manager, language, autostart, tray.

Battery Share, the LED and a USB charger load the same boost converter. The app never switches on two of them: right before Battery Share or the light goes
on, it asks both drivers for their real state, and refuses if it cannot be sure. EpiPort 1.0.0.8 and EpiFlash 1.0.0.3
have the same rule for all programs, also for the camera app. Nothing can stop a charger from being plugged in while Battery Share is on.

A driver that is not installed only turns its own cards gray.

With a hidden window nothing is drawn and no timer runs. Both music modes share one sound capture, which only exists while one of them is on.
The app has no network code. Keys and touches are only counted for the vibration, never stored.

```
SpacewarManager.exe [--minimized] [--software] [--tab 0..6] [--data DIR]
SpacewarManager.exe --autostart on|off
```

Settings and history are in `%LOCALAPPDATA%\SpacewarManager`. It replaces EpiPort, EpiGlyph and EpiHaptics Studio: exit those first, two apps
on one driver get in each other's way. **System > App** can remove their autostart entries.

## Build

Needs the EWDK 10.0.28000 (drive `H:`, or set `EWDK`).

```
set CERT=<SHA-1 thumbprint of your certificate>
src\build_manager.cmd            build\SpacewarManager.exe, ARM64, signed
tests\build_host_tests.cmd       x64 tests with AddressSanitizer, pictures in build\pictures
tests\build_host_tests.cmd app   then: python tests\app_test.py
```

`src/ioctl` has unchanged copies of the driver interfaces; `layout.hxx` stops the build if one does not have the expected layout.

MIT license.
