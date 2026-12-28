// SPDX-License-Identifier: MIT
//
// One loopback capture for both listeners: the lights and the motor. Each has its own analysis, because
// the motor needs more hits a second than the lights. Nobody listens: no thread.
#pragma once
#include "../common/audio_capture.hxx"
#include "../glyph/audio_analysis.hxx"
#include "../haptics/music_hits.hxx"
#include <functional>

namespace epi {
namespace app {

class AudioHub final : public ui::IAudioSink {
public:
    // hit: runs on the capture thread.
    explicit AudioHub(std::function<void(const motor::Hit&)> hit) : hit_(std::move(hit)) {}

    led::AudioAnalyzer Lights;                  // the glyph thread calls Analyze() for its own frames

    // Window thread.
    void Want(bool lights, bool motor)
    {
        lights_ = lights;
        motor_ = motor;
        if (!motor) { const std::lock_guard<std::mutex> lock(mutex_); features_ = {}; }
        if (!lights) Lights.Clear();
        capture_.Want(lights || motor);
    }
    // For the tests: who gets Samples() and Frame(), without a capture.
    void TestListeners(bool lights, bool motor) { lights_ = lights; motor_ = motor; }
    void Configure(const motor::Settings& settings)
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        settings_ = settings;
    }
    motor::AudioFeatures Drums()
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        return features_;
    }
    bool Capturing() const { return capture_.Running(); }
    ui::AudioState State(std::wstring* name, HRESULT* error) { return capture_.State(name, error); }

    void Samples(const float* mono, uint32_t frames, uint32_t rate) override
    {
        if (lights_) Lights.Push(mono, frames, 1, rate);
        if (motor_) drums_.Push(mono, frames, 1, rate);
    }
    void Frame(float dt) override
    {
        if (!motor_) return;
        const motor::AudioFeatures features = drums_.Analyze(motor::AnalyzerSettings{}, dt);
        std::optional<motor::Hit> hit;
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            features_ = features;
            hit = hits_.Step(settings_, features, dt);
            if (!settings_.Enabled || !settings_.Music.On) hit.reset();         // switched off a moment ago
        }
        if (hit) hit_(*hit);
    }
    void Silence() override
    {
        Lights.Clear();
        drums_.Clear();
    }

private:
    std::function<void(const motor::Hit&)> hit_;
    motor::AudioAnalyzer drums_;
    std::atomic<bool> lights_{false}, motor_{false};
    std::mutex mutex_;                          // everything below
    motor::Settings settings_;
    motor::AudioFeatures features_;
    motor::MusicHits hits_;
    ui::AudioCapture capture_{*this};           // last: its thread uses the rest
};

} // namespace app
} // namespace epi
