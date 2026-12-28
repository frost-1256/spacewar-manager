# Spacewar Manager 1.0.0.3 (work name EpiCenter)

Built 2026-12-28. Tested on a PC with simulated drivers only: **not run on the phone, nothing committed.**

| | |
|---|---|
| File | `build\SpacewarManager.exe`, ARM64, 916856 bytes, test-signed through `%CERT%` |
| SHA-256 | `7af9e69e42339aa8013532c3fa5854a83de2798d7a5d368c1a17075123e9359b` |
| Compiler | EWDK 10.0.28000.0, `/std:c++17 /W4 /WX /O2 /MT`, 0 warnings |
| DLLs | KERNEL32, USER32, ADVAPI32, SHELL32, ole32, d2d1, DWrite, dwmapi, CFGMGR32, SETUPAPI, HID |

## New in 1.0.0.3: the interlock of the drivers

EpiPort 1.0.0.8 and EpiFlash 1.0.0.3 refuse Battery Share and the light together for every program. Their final headers are in `src/ioctl`. The sizes and
versions of the interfaces have not changed, so EpiPort 1.0.0.7 and EpiFlash 1.0.0.2 still work.

- `EPIPORT_REVERSE_FLASH` (10): "Rear flashlight is on" as the reason of a stop, a refusal and a blocker, on the pages and in the notification.
- `EPIFLASH_BLOCK_REVERSE` (0x0400) alone is no error: EpiFlash stays green on the dashboard and in the diagnostics, with a note while Battery Share is on, and the
  verdict on the camera page says that it is locked. With any other bit it is red as before, and the whole number is shown.
- The bit is only the result of the last check of EpiFlash. It stays set after Battery Share has ended, until the light is switched on again. So the app
  never takes it as a reason to keep the light off; whether Battery Share is on, it asks EpiPort.

## New in 1.0.0.2

**Diagnostics page** (seventh tab; the driver card on the dashboard leads there, too)

- Score over 14 drivers and 9 system checks, so a phone in order shows 23/23. EpiCam is optional and does not count.
- Drivers: state and problem code from Windows, version, and what the driver itself says. Without EpiPort 1.0.0.7, or with errors counted: WARN.
  A missing open-source driver is WARN, missing hardware is ERR. A disabled device is WARN.
- System: test signing, memory of dwm.exe (300 / 450 MB), AutoGuard, SleepStudyDisabled, HibernateEnabled, ConvertibleSlateMode, qci2c (judged like
  `spacewar-doctor.ps1`), SoC peak (amber above 75, red above 85 degrees C) and battery (40 / 45).
- AutoGuard: EpiSensorRpc sets it by itself at every automatic start and clears it after a healthy minute. In the first three minutes after the start of
  Windows the page says that this is normal, and the button stays off. Clearing needs administrator rights and counts from the next start of Windows.
- "Copy report" gives Markdown without user, computer, network, path or instance names.
- The scan runs on a thread, when the page is opened, on "Check again", and after AutoGuard was cleared.

**Boost interlocks** (`src/common/boost.hxx`), after the hardware reset with Battery Share and the light at 300 mA

| Wanted | Refused while |
|---|---|
| Battery Share on | USB power is there (online, charging, VBUS from 1000 mV, charger as partner), or the LED is on |
| Light on, flash test | Battery Share is on |
| Either | the other driver is installed but does not answer |

- The switches are gray, with the reason next to them, on the dashboard, Power, Camera & Flash and in the tray menu.
- The workers check again, whatever the page says: one lock for both, and right before the request both drivers are asked for their real state. So a
  light of the camera app or a Battery Share of `epiport.exe` counts as well. Switching off always works.
- **Not covered:** a charger that is plugged in while Battery Share is on. With the older drivers (EpiPort 1.0.0.7, EpiFlash 1.0.0.2) also another program
  that uses the flash while Battery Share is on; the new ones stop that.

## Architecture

| Folder | Content |
|---|---|
| `src/ioctl` | byte-identical copies of the four driver interfaces (EpiPort 1.0.0.8, EpiFlash 1.0.0.3), and `layout.hxx` with the size checks |
| `src/common` | Direct2D widgets, dot font and icons, JSON, WASAPI loopback, device handle, autostart |
| `src/port`, `glyph`, `haptics` | the logic of the three Studio apps, each in a namespace of its own |
| `src/flash`, `src/system` | flashlight; devices, display, rotation, DWM |
| `src/app` | settings, seven pages, health rules, frame, one worker thread per driver, shared audio |
| `src/manager.cxx` | window, tray, start and end |

- Pages change settings and return requests; only the worker threads talk to drivers. A missing driver affects its own cards only.
- Hidden window: render target released, no timers. Glyph and haptics threads sleep until something needs them; EpiPort is read every 30 s for the
  history, and every second while Battery Share is on. Measured on the PC, without drivers: 0 ms of processor time in 4 s.
- One loopback capture feeds both analyses. Its thread exists only while one music mode is on and its driver is there, or its page is open.
- Touch and key input is only registered while haptics are on and the driver is connected.
- Quit switches off a light that this app switched on. Charge limit, bypass and USB role stay in the driver, as with EpiPort Studio.

## Interface check (`static_assert`, compiled into every build)

| Driver | Structures (bytes) | Control codes checked |
|---|---|---|
| EpiPort, version 7 | STATUS 236, PROBE_RESULT 1408, THERMAL 284, CHARGE 16, ROLE 8, UCSI_TRACE 32, UCSI_EVENT 12, WLS_PROBE_RESULT 908 | 7 |
| EpiGlyph, version 1 | STATUS 124, SET 40, SCALING 24, CURRENTS 64, DIAGNOSTICS 68 | 7 |
| EpiHaptics, version 1 | STATUS 164, DIRECT 8, EFFECT 12, FIFO 272, PERIPHERAL 32 | 4 |
| EpiFlash, version 1 | STATUS 136, TORCH 4, FLASH 8, PROBE_RESULT 396 | 4 |

Field offsets of the four STATUS structures are checked as well.

## Tests

- `logic_test` (ASan): 2894 checks: the two new values, every other block bit together with 0x0400, and the bit that is left over; health rules with every kind of trouble one by one, the report, the three interlock rules, the refusal in the
  device classes, and two threads that switch Battery Share and light 20000 times each on simulated hardware.
- `ui_test` (ASan): 38 parts: seven pages in two languages, 340 to 1500 DIPs wide, in order, degraded, blocked and without drivers. No text is cut off
  or lies on another one. Both tests together run in about 20 s, without compiling.
- `app_test.py`: the real x64 program on a desktop of its own: tray, single instance, autostart in a private registry file, zero work while hidden (0 ms in 4 s). The button for the clipboard is
  not pressed there, because the clipboard of the PC would be overwritten.
- No mutation runs, as asked.

## Pictures (`build/pictures`, 101 files; the new ones were looked at)

- `0_dashboard`, `1_power`, `2_glyph`, `3_haptics`, `4_camera`, `5_diagnostics`, `6_system`, each with `_portrait` (420x840) and `_landscape` (960x640), `_ja` and `_en`
- `full_*`: the same pages in full length; `0_dashboard_phone_side_*`: 840x420
- `0_dashboard_share_*`, `full_on_*`: Battery Share with its warning, light on
- `full_5_diagnostics_share_*`: Battery Share on, with the interlock of EpiFlash
- `full_5_diagnostics_degraded_*`: AutoGuard 1, touch with code 10, dwm.exe at 512 MB, old EpiPort and more
- `full_0_dashboard_light_on_*`: the light keeps Battery Share off
- `mode_0..6_*`: every Glyph mode; `none_*`: without drivers

## Different from the task, or good to know

- **Name:** Spacewar Manager everywhere, as decided by the owner. The build script is `src\build_manager.cmd`.
- **Glyph places** follow the check on the phone: C1..C4 = ch 3, 4, 1, 2; D1_1..D1_8 = ch 7, 14, 13, 9, 11, 8, 10, 12. The EpiGlyph driver still
  reports the old places to Windows, so effects of Dynamic Lighting that move are mirrored until the driver is changed. So does EpiGlyph Studio.
- **Current limit:** the slider ends at 6500 mA. The driver refuses more; 6547 mA is what "Auto" allows, and the page says so.
- **Driver versions:** the power page needs EpiPort 1.0.0.7. With 1.0.0.6 it shows "old driver" and changes nothing.
- **Devices** are found by hardware ID, not by instance number. The page shows the number.
- **Automatic rotation** can only be switched when the app runs as administrator; otherwise the button opens the display settings.

## On the phone

1. Install the drivers first if needed: EpiPort 1.0.0.8, EpiGlyph, EpiHaptics 1.0.0.3, EpiFlash 1.0.0.3.
2. Exit EpiPort, EpiGlyph and EpiHaptics Studio in their tray menus.
3. Copy `SpacewarManager.exe` to a folder that stays, for example `C:\Program Files\SpacewarManager`, and start it. The test certificate has to be trusted, as for the Studio apps.
4. System > App: "Disable autostart of the old Studio apps", then switch on "Start with Windows".
5. Check:
   - Dashboard: all dots green; flashlight at 30 mA; 60, 90 and 120 Hz.
   - Diagnostics: compare with `spacewar-doctor.ps1 -Local`. Copy the report into Notepad.
   - Interlocks, **without any charger**: light on at 30 mA, Battery Share must be gray. Light off, Battery Share on: light and flash test must be gray, also in
     the tray menu. Then off again. With a charger connected Battery Share must be gray.
     EpiFlash must stay green in the diagnostics all the time, and the light must work again after Battery Share.
   - Glyph > Solid: tap C1, C4, D1 and D8 in the picture. The same light has to go on at the back.
   - Haptics: test pulse; touch feedback with another app in front.
   - Music sync and kick sync at the same time.
   - Hide the window: Task Manager should show about 0 % for the app with the music modes off.
   - Battery Share on **without any charger**: warning and notification, then off again. Do not plug in a USB-PD charger while it is on.
6. Way back: Quit in the tray menu, delete the file and `%LOCALAPPDATA%\SpacewarManager`, and switch the Studio autostarts on again in those apps.
