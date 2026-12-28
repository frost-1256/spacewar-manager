// SPDX-License-Identifier: MIT
//
// The open handle of one driver. A worker thread uses it; the window thread only calls OnRemove(), so
// that an open program does not keep a driver from being updated.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winioctl.h>
#include <dbt.h>
#include <mutex>

namespace epi {
namespace ui {

class DeviceLink {
public:
    explicit DeviceLink(const wchar_t* path) : path_(path) {}
    ~DeviceLink() { Close(); }
    DeviceLink(const DeviceLink&) = delete;
    DeviceLink& operator=(const DeviceLink&) = delete;
    void SetWindow(HWND window) { window_ = window; }

    // True if it is or was already open.
    bool Open()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (handle_ != INVALID_HANDLE_VALUE) return true;
        if (GetTickCount64() < pausedUntil_) return false;
        handle_ = CreateFileW(path_, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        openError_ = handle_ == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
        if (handle_ == INVALID_HANDLE_VALUE) return false;
        DEV_BROADCAST_HANDLE filter = {};
        filter.dbch_size = sizeof(filter);
        filter.dbch_devicetype = DBT_DEVTYP_HANDLE;
        filter.dbch_handle = handle_;
        notify_ = window_ ? RegisterDeviceNotificationW(window_, &filter, DEVICE_NOTIFY_WINDOW_HANDLE) : nullptr;
        return true;
    }
    void Close()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        CloseLocked();
    }
    // The device behind this handle is about to be removed or updated: let go, and stay away for a moment.
    void OnRemove(HANDLE handle)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (handle_ == INVALID_HANDLE_VALUE || handle != handle_) return;
        CloseLocked();
        pausedUntil_ = GetTickCount64() + 5000;
    }
    // The driver is there, but does not let this user in.
    bool Refused()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return openError_ == ERROR_ACCESS_DENIED;
    }
    // ERROR_SUCCESS, the error of the driver, ERROR_INVALID_HANDLE if it is not open, or ERROR_BAD_LENGTH
    // if the answer has another size than expected: a different version of the driver.
    DWORD Request(DWORD code, const void* in, DWORD inSize, void* out, DWORD outSize)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (handle_ == INVALID_HANDLE_VALUE) return ERROR_INVALID_HANDLE;
        DWORD written = 0;
        if (DeviceIoControl(handle_, code, const_cast<void*>(in), inSize, out, outSize, &written, nullptr)) return written == outSize ? ERROR_SUCCESS : ERROR_BAD_LENGTH;
        const DWORD error = GetLastError();
        return error == ERROR_SUCCESS ? ERROR_GEN_FAILURE : error;
    }
    template <class T> DWORD Read(DWORD code, T* out) { return Request(code, nullptr, 0, out, sizeof(T)); }
    template <class T> DWORD Write(DWORD code, const T& in) { return Request(code, &in, sizeof(T), nullptr, 0); }
    DWORD Call(DWORD code) { return Request(code, nullptr, 0, nullptr, 0); }

private:
    void CloseLocked()
    {
        if (notify_) UnregisterDeviceNotification(notify_);
        if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
        notify_ = nullptr;
        handle_ = INVALID_HANDLE_VALUE;
    }

    const wchar_t* path_;
    std::mutex mutex_;
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    HDEVNOTIFY notify_ = nullptr;
    HWND window_ = nullptr;
    ULONGLONG pausedUntil_ = 0;
    DWORD openError_ = 0;
};

} // namespace ui
} // namespace epi
