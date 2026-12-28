// SPDX-License-Identifier: MIT
//
// What the default speaker plays, through WASAPI loopback, into one sink. There is a thread only while
// it is wanted. It follows a change of the default device, and tries again when there is none.
// Shared mode: other programs may listen at the same time.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <wrl/client.h>
#include <atomic>
#include <mutex>
#include <string>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

namespace epi {
namespace ui {

enum class AudioState { Off, Running, NoDevice, Failed };

class IAudioSink {                              // everything runs on the capture thread
public:
    virtual ~IAudioSink() = default;
    virtual void Samples(const float* mono, uint32_t frames, uint32_t rate) = 0;
    virtual void Frame(float dt) = 0;           // after every packet, about 100 times a second
    virtual void Silence() = 0;                 // the end of a session
};

class AudioCapture {
public:
    explicit AudioCapture(IAudioSink& sink) : sink_(sink), wake_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {}
    ~AudioCapture() { Want(false); if (wake_) CloseHandle(wake_); }
    AudioCapture(const AudioCapture&) = delete;
    AudioCapture& operator=(const AudioCapture&) = delete;

    // One thread at a time may call this. When it returns after false, the capture thread is gone.
    void Want(bool on)
    {
        if (on == thread_.joinable()) return;
        want_ = on;
        if (on) {
            if (wake_) ResetEvent(wake_);
            thread_ = std::thread([this] { Run(); });
            return;
        }
        if (wake_) SetEvent(wake_);
        thread_.join();
    }
    bool Running() const { return thread_.joinable(); }
    AudioState State(std::wstring* name, HRESULT* error)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        *name = name_;
        *error = error_;
        return state_;
    }

private:
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    struct TaskMemory {                         // frees what a call returned
        void* P = nullptr;
        ~TaskMemory() { CoTaskMemFree(P); }
    };

    class Timer {                               // 8 ms, also while the clock ticks every 15.6 ms
    public:
        Timer() : handle_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
        ~Timer() { if (handle_) CloseHandle(handle_); }
        Timer(const Timer&) = delete;
        Timer& operator=(const Timer&) = delete;
        void Wait() const
        {
            LARGE_INTEGER due;
            due.QuadPart = -80000;
            if (!handle_ || !SetWaitableTimer(handle_, &due, 0, nullptr, nullptr, FALSE) || WaitForSingleObject(handle_, 100) != WAIT_OBJECT_0) Sleep(8);
        }
    private:
        HANDLE handle_;
    };

    void Set(AudioState state, HRESULT error, const std::wstring& name = {})
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        state_ = state;
        error_ = error;
        name_ = name;
    }
    bool Active() const { return want_; }
    void Rest(DWORD ms) const { if (!wake_ || WaitForSingleObject(wake_, ms) == WAIT_FAILED) Sleep(50); }

    void Run()
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        while (Active()) {
            const HRESULT result = Session();
            sink_.Silence();
            if (!Active() || SUCCEEDED(result)) continue;   // switched off, or another default device
            Set(result == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) ? AudioState::NoDevice : AudioState::Failed, result);
            Rest(2000);
        }
        Set(AudioState::Off, S_OK);
        if (SUCCEEDED(com)) CoUninitialize();
    }

    static HRESULT DefaultId(IMMDeviceEnumerator* devices, ComPtr<IMMDevice>* device, std::wstring* id)
    {
        const HRESULT hr = devices->GetDefaultAudioEndpoint(eRender, eConsole, device->ReleaseAndGetAddressOf());
        if (FAILED(hr)) return hr;
        TaskMemory text;
        const HRESULT result = (*device)->GetId(reinterpret_cast<LPWSTR*>(&text.P));
        if (SUCCEEDED(result)) *id = static_cast<const wchar_t*>(text.P);
        return result;
    }

    HRESULT Session()
    {
        ComPtr<IMMDeviceEnumerator> devices;
        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices));
        if (FAILED(hr)) return hr;
        ComPtr<IMMDevice> device;
        std::wstring id;
        if (FAILED(hr = DefaultId(devices.Get(), &device, &id))) return hr;

        std::wstring name;
        ComPtr<IPropertyStore> properties;
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &properties)) && SUCCEEDED(properties->GetValue(PKEY_Device_FriendlyName, &value)) && value.vt == VT_LPWSTR) name = value.pwszVal;
        PropVariantClear(&value);

        ComPtr<IAudioClient> client;
        if (FAILED(hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(client.GetAddressOf())))) return hr;
        TaskMemory memory;
        if (FAILED(hr = client->GetMixFormat(reinterpret_cast<WAVEFORMATEX**>(&memory.P)))) return hr;
        const WAVEFORMATEX* format = static_cast<const WAVEFORMATEX*>(memory.P);
        const Sample sample = SampleOf(format);
        if (sample == Sample::Unknown) return AUDCLNT_E_UNSUPPORTED_FORMAT;
        if (FAILED(hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 2000000, 0, format, nullptr))) return hr;
        ComPtr<IAudioCaptureClient> capture;
        if (FAILED(hr = client->GetService(IID_PPV_ARGS(&capture)))) return hr;
        if (FAILED(hr = client->Start())) return hr;
        Set(AudioState::Running, S_OK, name);

        std::vector<float> mono;
        ULONGLONG checked = GetTickCount64();
        const Timer timer;
        LARGE_INTEGER frequency, last, now;
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&last);
        while (Active()) {
            timer.Wait();
            UINT32 frames = 0;
            bool fresh = false;
            while (SUCCEEDED(hr = capture->GetNextPacketSize(&frames)) && frames != 0) {
                BYTE* data = nullptr;
                DWORD flags = 0;
                if (FAILED(hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) break;
                mono.resize(frames);
                if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0) std::fill(mono.begin(), mono.end(), 0.0f);
                else ToMono(data, frames, format->nChannels, sample, mono.data());
                sink_.Samples(mono.data(), frames, format->nSamplesPerSec);
                fresh = true;
                if (FAILED(hr = capture->ReleaseBuffer(frames))) break;
            }
            if (FAILED(hr)) break;
            // A frame between two packets would look like a gap in the music. Without any packets,
            // while nothing plays, frames go on so that everything decays.
            QueryPerformanceCounter(&now);
            const float dt = static_cast<float>(now.QuadPart - last.QuadPart) / static_cast<float>(frequency.QuadPart);
            if (fresh || dt > 0.025f) { last = now; sink_.Frame(std::clamp(dt, 0.001f, 0.25f)); }
            if (GetTickCount64() - checked < 1000) continue;
            checked = GetTickCount64();
            std::wstring current;
            if (FAILED(hr = DefaultId(devices.Get(), &device, &current)) || current != id) break;
        }
        (void)client->Stop();
        return hr;
    }

    enum class Sample { Unknown, Float32, Int16, Int24, Int32 };
    static Sample SampleOf(const WAVEFORMATEX* f)
    {
        WORD tag = f->wFormatTag;
        if (tag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX))
            tag = static_cast<WORD>(reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f)->SubFormat.Data1);
        if (f->nChannels == 0 || f->nBlockAlign != f->nChannels * f->wBitsPerSample / 8) return Sample::Unknown;
        if (tag == WAVE_FORMAT_IEEE_FLOAT && f->wBitsPerSample == 32) return Sample::Float32;
        if (tag != WAVE_FORMAT_PCM) return Sample::Unknown;
        return f->wBitsPerSample == 16 ? Sample::Int16 : f->wBitsPerSample == 24 ? Sample::Int24 : f->wBitsPerSample == 32 ? Sample::Int32 : Sample::Unknown;
    }
    static void ToMono(const BYTE* p, UINT32 frames, UINT32 channels, Sample sample, float* out)
    {
        for (UINT32 i = 0; i < frames; ++i) {
            float sum = 0;
            for (UINT32 c = 0; c < channels; ++c) {
                switch (sample) {
                case Sample::Float32: { float v; memcpy(&v, p, 4); sum += v; p += 4; break; }
                case Sample::Int16: { int16_t v; memcpy(&v, p, 2); sum += v / 32768.0f; p += 2; break; }
                case Sample::Int24: sum += static_cast<float>(static_cast<int32_t>((static_cast<uint32_t>(p[0]) << 8) | (static_cast<uint32_t>(p[1]) << 16) | (static_cast<uint32_t>(p[2]) << 24))) / 2147483648.0f; p += 3; break;
                default: { int32_t v; memcpy(&v, p, 4); sum += static_cast<float>(v) / 2147483648.0f; p += 4; break; }
                }
            }
            out[i] = sum / static_cast<float>(channels);
        }
    }

    IAudioSink& sink_;
    HANDLE wake_;
    std::thread thread_;
    std::atomic<bool> want_{false};
    std::mutex mutex_;
    AudioState state_ = AudioState::Off;
    HRESULT error_ = S_OK;
    std::wstring name_;
};

} // namespace ui
} // namespace epi
