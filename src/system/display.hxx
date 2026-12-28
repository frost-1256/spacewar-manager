// SPDX-License-Identifier: MIT
//
// Refresh rate, resolution and adapter of one display.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <iterator>
#include <string>
#include <vector>

namespace epi {
namespace sys {

inline constexpr int kRates[] = {60, 90, 120};

struct DisplayInfo {
    std::wstring Device, Adapter;
    int Width = 0, Height = 0, Hz = 0, Dpi = 96;
    std::vector<int> Rates;                     // of this resolution, as Windows lists them
};

// Windows may list 59 for 59.94. 0: this display cannot do it.
inline int RateFor(const std::vector<int>& rates, int wanted)
{
    int best = 0;
    for (const int hz : rates) if (std::abs(hz - wanted) <= 1 && (best == 0 || std::abs(hz - wanted) < std::abs(best - wanted))) best = hz;
    return best;
}
inline bool SameRate(int hz, int wanted) { return hz != 0 && std::abs(hz - wanted) <= 1; }

inline DisplayInfo ReadDisplay(HWND window)
{
    DisplayInfo out;
    MONITORINFOEXW monitor = {};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY), &monitor)) return out;
    out.Device = monitor.szDevice;
    out.Dpi = static_cast<int>(GetDpiForWindow(window));
    DISPLAY_DEVICEW adapter = {};
    adapter.cb = sizeof(adapter);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &adapter, 0); ++i) if (out.Device == adapter.DeviceName) out.Adapter = adapter.DeviceString;
    DEVMODEW now = {};
    now.dmSize = sizeof(now);
    if (!EnumDisplaySettingsExW(out.Device.c_str(), ENUM_CURRENT_SETTINGS, &now, 0)) return out;
    out.Width = static_cast<int>(now.dmPelsWidth);
    out.Height = static_cast<int>(now.dmPelsHeight);
    out.Hz = static_cast<int>(now.dmDisplayFrequency);
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    for (DWORD i = 0; EnumDisplaySettingsExW(out.Device.c_str(), i, &mode, 0); ++i)
        if (mode.dmPelsWidth == now.dmPelsWidth && mode.dmPelsHeight == now.dmPelsHeight && mode.dmBitsPerPel == now.dmBitsPerPel) out.Rates.push_back(static_cast<int>(mode.dmDisplayFrequency));
    std::sort(out.Rates.begin(), out.Rates.end());
    out.Rates.erase(std::unique(out.Rates.begin(), out.Rates.end()), out.Rates.end());
    return out;
}

// Only the rate changes; resolution and orientation stay. Tested first, so that a mode the driver
// refuses is never written to the registry.
inline LONG SetRate(const DisplayInfo& display, int wanted)
{
    const int hz = RateFor(display.Rates, wanted);
    if (hz == 0) return DISP_CHANGE_BADMODE;
    DEVMODEW mode = {};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsExW(display.Device.c_str(), ENUM_CURRENT_SETTINGS, &mode, 0)) return DISP_CHANGE_FAILED;
    if (static_cast<int>(mode.dmDisplayFrequency) == hz) return DISP_CHANGE_SUCCESSFUL;
    mode.dmDisplayFrequency = static_cast<DWORD>(hz);
    mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_DISPLAYORIENTATION;
    const LONG test = ChangeDisplaySettingsExW(display.Device.c_str(), &mode, nullptr, CDS_TEST, nullptr);
    return test != DISP_CHANGE_SUCCESSFUL ? test : ChangeDisplaySettingsExW(display.Device.c_str(), &mode, nullptr, CDS_UPDATEREGISTRY, nullptr);
}

} // namespace sys
} // namespace epi
