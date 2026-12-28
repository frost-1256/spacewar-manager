// SPDX-License-Identifier: MIT
//
// Zero-idle-CPU event-driven Windows Proximity sensor bridge for FT3680 DT2W
// pocket mistouch prevention.
//
// Verified against spacewar-sensors/src/sensors/driver.cxx:
//   - Type GUID:   GUID_SensorType_Proximity {5220DAE9-3179-4430-9F90-06266D2A34DE}
//   - Data field:  PKEY_SensorData_ProximityDetection
//                  {C458F8A7-4AE8-4777-9607-2E9BDD65110A}, pid 90, VT_BOOL
//                  (true = covered / near, false = uncovered / far)
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sensorsapi.h>
#include <wrl/client.h>
#include <atomic>
#include <functional>

namespace epi {
namespace app {

// Exact GUIDs matching Windows SDK sensorsdef.h and EpiSensors.
inline constexpr GUID kGuidSensorTypeProximity = {
    0x5220DAE9, 0x3179, 0x4430, {0x9F, 0x90, 0x06, 0x26, 0x6D, 0x2A, 0x34, 0xDE}
};
inline constexpr PROPERTYKEY kPkeyProximityDetection = {
    {0xC458F8A7, 0x4AE8, 0x4777, {0x96, 0x07, 0x2E, 0x9B, 0xDD, 0x65, 0x11, 0x0A}}, 90
};
inline constexpr GUID kGuidConsoleDisplayState = {
    0x6FE69556, 0x704A, 0x47A0, {0x8F, 0x24, 0xC2, 0x8D, 0x93, 0x6F, 0xDA, 0x47}
};

class ProximityBridge {
public:
    using Callback = std::function<void(bool nearObj)>;

    explicit ProximityBridge(Callback onChange) : onChange_(std::move(onChange)) {}
    ~ProximityBridge() { Stop(); }
    ProximityBridge(const ProximityBridge&) = delete;
    ProximityBridge& operator=(const ProximityBridge&) = delete;

    bool Active() const { return active_; }

    void SetActive(bool wanted)
    {
        if (wanted == active_) return;
        if (wanted) Start();
        else Stop();
    }

    void Stop()
    {
        active_ = false;
        if (sensor_) {
            (void)sensor_->SetEventSink(nullptr);
            sensor_.Reset();
        }
        if (sink_) {
            sink_->Detach();
            sink_.Reset();
        }
        manager_.Reset();
        hasLast_ = false;
        // Ensure driver doesn't stay stuck "near" after unsubscribing? No: when
        // stopping because DisplayOn, DisplayOn exits gesture mode immediately;
        // when stopping because PocketGuard turned OFF, guard=0 ignores PocketNear.
    }

private:
    class Sink final : public ISensorEvents {
    public:
        explicit Sink(ProximityBridge* owner) : owner_(owner) {}
        void Detach() { owner_.store(nullptr, std::memory_order_release); }

        STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override
        {
            if (!ppv) return E_POINTER;
            if (riid == __uuidof(IUnknown) || riid == __uuidof(ISensorEvents)) {
                *ppv = static_cast<ISensorEvents*>(this);
                AddRef();
                return S_OK;
            }
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++refs_); }
        STDMETHODIMP_(ULONG) Release() override
        {
            const ULONG left = static_cast<ULONG>(--refs_);
            if (left == 0) delete this;
            return left;
        }
        STDMETHODIMP OnStateChanged(ISensor*, SensorState) override { return S_OK; }
        STDMETHODIMP OnDataUpdated(ISensor*, ISensorDataReport* report) override
        {
            ProximityBridge* owner = owner_.load(std::memory_order_acquire);
            if (owner && report) owner->HandleReport(report);
            return S_OK;
        }
        STDMETHODIMP OnEvent(ISensor*, REFGUID, IPortableDeviceValues*) override { return S_OK; }
        STDMETHODIMP OnLeave(REFSENSOR_ID) override
        {
            ProximityBridge* owner = owner_.load(std::memory_order_acquire);
            if (owner) owner->ReportNear(false);
            return S_OK;
        }

    private:
        std::atomic<LONG> refs_{1};
        std::atomic<ProximityBridge*> owner_;
    };

    void Start()
    {
        Stop();
        Microsoft::WRL::ComPtr<ISensorManager> manager;
        if (FAILED(CoCreateInstance(CLSID_SensorManager, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&manager)))) return;
        Microsoft::WRL::ComPtr<ISensorCollection> list;
        if (FAILED(manager->GetSensorsByType(kGuidSensorTypeProximity, &list)) || !list) return;
        ULONG count = 0;
        if (FAILED(list->GetCount(&count)) || count == 0) return;
        Microsoft::WRL::ComPtr<ISensor> sensor;
        if (FAILED(list->GetAt(0, &sensor)) || !sensor) return;

        Microsoft::WRL::ComPtr<Sink> sink;
        sink.Attach(new Sink(this));
        if (FAILED(sensor->SetEventSink(sink.Get()))) return;

        manager_ = std::move(manager);
        sensor_ = std::move(sensor);
        sink_ = std::move(sink);
        active_ = true;

        Microsoft::WRL::ComPtr<ISensorDataReport> initial;
        if (SUCCEEDED(sensor_->GetData(&initial)) && initial) HandleReport(initial.Get());
    }

    void HandleReport(ISensorDataReport* report)
    {
        PROPVARIANT pv;
        PropVariantInit(&pv);
        if (SUCCEEDED(report->GetSensorValue(kPkeyProximityDetection, &pv))) {
            if (pv.vt == VT_BOOL) ReportNear(pv.boolVal != VARIANT_FALSE);
        }
        PropVariantClear(&pv);
    }

    void ReportNear(bool nearObj)
    {
        if (hasLast_.load(std::memory_order_relaxed) && lastNear_.load(std::memory_order_relaxed) == nearObj) return;
        lastNear_.store(nearObj, std::memory_order_relaxed);
        hasLast_.store(true, std::memory_order_relaxed);
        if (onChange_) onChange_(nearObj);
    }

    Callback onChange_;
    Microsoft::WRL::ComPtr<ISensorManager> manager_;
    Microsoft::WRL::ComPtr<ISensor> sensor_;
    Microsoft::WRL::ComPtr<Sink> sink_;
    bool active_ = false;
    std::atomic<bool> hasLast_{false};
    std::atomic<bool> lastNear_{false};
};

} // namespace app
} // namespace epi
