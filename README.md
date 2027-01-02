# Spacewar Manager (`spacewar-manager`)

Unified Windows 11 ARM64 control center (`SpacewarManager.exe`, `v1.0.0.12`) for the Nothing Phone (1) (`spacewar`, SM7325): battery and charging, Glyph LEDs, haptics, flashlight, cameras, display, cellular/SIM, UFS protection, and Windows Hello fingerprint in a single tray app (English and Japanese).

Independent open-source project; not affiliated with Nothing or Qualcomm. Verified on Windows 11 ARM64 22H2 and 26H2 (`26300.10253`).

> **Warning: switch Battery Share off before you plug in a USB-PD charger.** On the Nothing Phone (1), plugging one in while reverse wireless charging was on switched the phone off at once. The app displays this warning while Battery Share is active; the kernel driver polls once per second.

## Pages

- **Dashboard**: Battery, power, temperatures, driver/UFS-guard status, and quick toggles for flashlight, 60/90/120 Hz, Battery Share, charge limit, Glyph, and haptics.
- **Power**: USB-C, Qi wireless, and battery telemetry, charge/current limits, bypass charging, Battery Share, USB role, and history (`EpiPort 1.0.0.7+` / `EpiPmicGlink`).
- **Glyph**: Dynamic Lighting handoff, solid zones, battery bar, speaker-sync music visualizer, effects, 256-step sequencer, and raw 16-channel controls (`EpiGlyph`).
- **Haptics**: Touch, typing, and music kick feedback plus effect tester (`EpiHaptics 1.0.0.3+`).
- **Camera & Flash**: `10–300 mA` torch, strobe test, and 3-camera status (`EpiFlash`, `EpiCamAvs`).
- **Diagnostics**: Live status and counters across all `spacewar` drivers (QUPv3, Audio, Sensors, Modem Dual-SIM, UFS Guard, Fingerprint/`WbioSrvc`/`SpacewarFodOverlay`) with a privacy-scrubbed clipboard report.
- **System**: Refresh rate, sensor/auto-rotation check, touch wake, Windows Hello Fingerprint status, DWM restart, language, autostart, and cleanup of standalone Studio autostart entries.

### Safety & Resource Rules

- **Shared boost interlock:** Battery Share, the rear flash LED, and USB-C charging share one PMIC boost rail. Both `SpacewarManager.exe` and the kernel drivers (`EpiPort 1.0.0.8+` / `EpiFlash 1.0.0.3+`) query live state before enabling Battery Share or Torch and refuse concurrent activation.
- **Zero idle overhead & privacy:** Missing drivers simply gray out their cards. When hidden or when the display turns off, UI timers and audio loopback capture pause automatically. Contains zero network code; key/touch hooks only count press transitions when typing/touch haptics are enabled.

## Usage

Exit standalone `EpiPortStudio`, `EpiGlyphStudio`, and `EpiHapticsStudio` before running `SpacewarManager.exe` so two apps do not contend for the same driver (**System > App** can remove their autostart entries). Settings and history live in `%LOCALAPPDATA%\SpacewarManager`.

```text
SpacewarManager.exe [--minimized] [--software] [--tab 0..6] [--data DIR]
SpacewarManager.exe --autostart on|off
```

## Build

Requires EWDK (`10.0.28000.0`, default `H:` or set `EWDK`):

```bat
set CERT=<SHA-1 thumbprint of your certificate>
src\build_manager.cmd            rem build\SpacewarManager.exe (ARM64, signed)
tests\build_host_tests.cmd       rem x64 AddressSanitizer tests + screenshots in build\pictures
tests\build_host_tests.cmd app   rem then run: python tests\app_test.py
```

`src/ioctl/` holds unmodified driver IOCTL headers verified at compile time by `layout.hxx`.

## License

MIT — see [LICENSE](LICENSE).
