// SPDX-License-Identifier: MIT
//
// Battery history: every reading of the last 30 minutes in memory, and one average a minute for
// 24 hours, which is also kept in a file. No windows, no clock of its own: the caller gives the time.
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace epi {
namespace port {

enum class PowerState : uint8_t { NoData, OnBattery, Charging, Bypass, LimitPaused, Full, PluggedIn, Count };
inline bool Paused(PowerState s) { return s == PowerState::Bypass || s == PowerState::LimitPaused; }

constexpr int16_t kNoTemperature = INT16_MIN;
struct Sample {
    int64_t Time = 0;                           // seconds since 1970, UTC
    int32_t Mw = 0, Ma = 0;                     // > 0: into the battery
    uint16_t Mv = 0;
    int16_t DeciC = 0;
    int16_t Cpu = kNoTemperature, Gpu = kNoTemperature, Ddr = kNoTemperature;    // 0.1 degrees C; not in the file
    uint8_t Soc = 0;                            // percent
    PowerState State = PowerState::NoData;
};
enum class Metric { Power, Current, Voltage, Temperature, Level, Cpu, Gpu, Ddr, Count };
inline bool Known(const Sample& s, Metric m)
{
    return m == Metric::Cpu ? s.Cpu != kNoTemperature : m == Metric::Gpu ? s.Gpu != kNoTemperature : m == Metric::Ddr ? s.Ddr != kNoTemperature : true;
}
inline float ValueOf(const Sample& s, Metric m)
{
    switch (m) {
    case Metric::Power: return static_cast<float>(s.Mw) / 1000;
    case Metric::Current: return static_cast<float>(s.Ma);
    case Metric::Voltage: return static_cast<float>(s.Mv);
    case Metric::Temperature: return static_cast<float>(s.DeciC) / 10;
    case Metric::Cpu: return static_cast<float>(s.Cpu) / 10;
    case Metric::Gpu: return static_cast<float>(s.Gpu) / 10;
    case Metric::Ddr: return static_cast<float>(s.Ddr) / 10;
    default: return static_cast<float>(s.Soc);
    }
}

// Keeps the newest N, oldest first.
class Ring {
public:
    explicit Ring(size_t capacity) : capacity_(capacity) {}
    void Push(const Sample& s)
    {
        if (items_.size() < capacity_) { items_.push_back(s); return; }
        items_[first_] = s;
        first_ = (first_ + 1) % capacity_;
    }
    size_t Size() const { return items_.size(); }
    size_t Capacity() const { return capacity_; }
    const Sample& operator[](size_t i) const { return items_[(first_ + i) % items_.size()]; }
    // Everything from this time on is forgotten.
    void DropFrom(int64_t time)
    {
        std::vector<Sample> keep;
        for (size_t i = 0; i < Size(); ++i) if ((*this)[i].Time < time) keep.push_back((*this)[i]);
        items_ = std::move(keep);
        first_ = 0;
    }
    void Clear() { items_.clear(); first_ = 0; }

private:
    size_t capacity_, first_ = 0;
    std::vector<Sample> items_;
};

class History {
public:
    static constexpr size_t kLive = 1800, kMinutes = 1440;
    static constexpr int64_t kDay = 24 * 3600;

    const Ring& Live() const { return live_; }
    const Ring& Minutes() const { return minutes_; }

    void Add(const Sample& s)
    {
        // The clock was set back: what lies in the future now would never leave the picture.
        if (s.Time < newest_ - 120) {
            live_.DropFrom(s.Time);
            minutes_.DropFrom(s.Time / 60 * 60);
            count_ = 0;
        } else if (s.Time < newest_) {
            return;                             // a small correction: wait until time goes on
        }
        newest_ = s.Time;
        live_.Push(s);
        if (count_ != 0 && s.Time / 60 != last_.Time / 60) CloseMinute();
        ++count_;
        mw_ += s.Mw;
        ma_ += s.Ma;
        mv_ += s.Mv;
        deciC_ += s.DeciC;
        last_ = s;
    }

    // The unfinished minute is in the file, too.
    std::string Save() const
    {
        History copy = *this;
        if (copy.count_ != 0) copy.CloseMinute();
        const Ring& m = copy.minutes_;
        std::string out(kMagic, 4);
        Put(&out, kVersion, 4);
        Put(&out, m.Size(), 4);
        for (size_t i = 0; i < m.Size(); ++i) {
            const Sample& s = m[i];
            Put(&out, static_cast<uint64_t>(s.Time), 8);
            Put(&out, static_cast<uint32_t>(s.Mw), 4);
            Put(&out, static_cast<uint32_t>(s.Ma), 4);
            Put(&out, s.Mv, 2);
            Put(&out, static_cast<uint16_t>(s.DeciC), 2);
            Put(&out, s.Soc, 1);
            Put(&out, static_cast<uint8_t>(s.State), 1);
        }
        Put(&out, Checksum(out.data(), out.size()), 4);
        return out;
    }
    // False, and nothing changes, if the file is damaged. Leaves out what is older than a day or in the future.
    bool Load(const std::string& in, int64_t now)
    {
        if (in.size() < 16 || in.compare(0, 4, kMagic, 4) != 0 || Get(in, 4, 4) != kVersion) return false;
        const size_t count = static_cast<size_t>(Get(in, 8, 4));
        if (count > kMinutes || in.size() != 16 + count * kRecord || Get(in, in.size() - 4, 4) != Checksum(in.data(), in.size() - 4)) return false;
        Ring minutes(kMinutes);
        int64_t previous = INT64_MIN;
        for (size_t i = 0; i < count; ++i) {
            const size_t at = 12 + i * kRecord;
            Sample s;
            s.Time = static_cast<int64_t>(Get(in, at, 8));
            s.Mw = static_cast<int32_t>(Get(in, at + 8, 4));
            s.Ma = static_cast<int32_t>(Get(in, at + 12, 4));
            s.Mv = static_cast<uint16_t>(Get(in, at + 16, 2));
            s.DeciC = static_cast<int16_t>(Get(in, at + 18, 2));
            s.Soc = static_cast<uint8_t>(Get(in, at + 20, 1));
            const uint64_t state = Get(in, at + 21, 1);
            if (s.Time <= previous || s.Soc > 100 || state >= static_cast<uint64_t>(PowerState::Count)) return false;
            previous = s.Time;
            s.State = static_cast<PowerState>(state);
            if (s.Time > now - kDay && s.Time <= now) minutes.Push(s);
        }
        minutes_ = std::move(minutes);
        live_.Clear();
        count_ = 0;
        newest_ = minutes_.Size() ? minutes_[minutes_.Size() - 1].Time : 0;
        // A new start within the same minute goes on with it, not with a second entry.
        if (minutes_.Size() && now / 60 == newest_ / 60) {
            const Sample s = minutes_[minutes_.Size() - 1];
            minutes_.DropFrom(s.Time);
            Accumulate(s);
        }
        return true;
    }

private:
    static constexpr char kMagic[5] = "EPIH";
    static constexpr uint32_t kVersion = 1;
    static constexpr size_t kRecord = 22;

    void Accumulate(const Sample& s)
    {
        count_ = 1;
        mw_ = s.Mw;
        ma_ = s.Ma;
        mv_ = s.Mv;
        deciC_ = s.DeciC;
        last_ = s;
    }
    void CloseMinute()
    {
        Sample s = last_;                       // level and state: how the minute ended
        s.Mw = static_cast<int32_t>(mw_ / count_);
        s.Ma = static_cast<int32_t>(ma_ / count_);
        s.Mv = static_cast<uint16_t>(mv_ / count_);
        s.DeciC = static_cast<int16_t>(deciC_ / count_);
        minutes_.Push(s);
        count_ = mw_ = ma_ = mv_ = deciC_ = 0;
    }
    static void Put(std::string* out, uint64_t value, int bytes) { for (int i = 0; i < bytes; ++i) out->push_back(static_cast<char>(value >> 8 * i & 0xFF)); }
    static uint64_t Get(const std::string& in, size_t at, int bytes)
    {
        uint64_t value = 0;
        for (int i = 0; i < bytes; ++i) value |= static_cast<uint64_t>(static_cast<unsigned char>(in[at + static_cast<size_t>(i)])) << 8 * i;
        return value;
    }
    static uint32_t Checksum(const char* data, size_t size)     // FNV-1a
    {
        uint32_t h = 2166136261u;
        for (size_t i = 0; i < size; ++i) h = (h ^ static_cast<unsigned char>(data[i])) * 16777619u;
        return h;
    }

    Ring live_{kLive}, minutes_{kMinutes};
    int64_t newest_ = 0, count_ = 0, mw_ = 0, ma_ = 0, mv_ = 0, deciC_ = 0;
    Sample last_;                               // of the unfinished minute, if count_ != 0
};

struct Curve {
    struct Dot { int64_t Time; float Value; PowerState State; bool Gap; size_t Index; };     // Gap: not joined to the one before. Index: in the ring
    std::vector<Dot> Dots;
    float Min = 0, Max = 0, Average = 0;        // of all samples, not only of the dots
    size_t Count = 0;
};
// Samples from <= Time <= to. Not more than two dots for each of the buckets, the lowest and the
// highest, so that no peak is lost. Leaves out samples without this value. A pause of more than gap seconds breaks the line.
inline Curve MakeCurve(const Ring& ring, Metric metric, int64_t from, int64_t to, size_t buckets, int64_t gap)
{
    Curve c;
    if (to <= from || buckets == 0) return c;
    double sum = 0;
    size_t low = 0, high = 0, bucket = SIZE_MAX;
    bool broken = true, first = true;
    int64_t before = 0;
    const auto dot = [&](size_t i, bool g) { c.Dots.push_back({ring[i].Time, ValueOf(ring[i], metric), ring[i].State, g, i}); };
    const auto flush = [&] {
        if (bucket == SIZE_MAX) return;
        dot(std::min(low, high), broken);
        if (low != high) dot(std::max(low, high), false);
        broken = false;
    };
    for (size_t i = 0; i < ring.Size(); ++i) {
        const Sample& s = ring[i];
        if (s.Time < from || s.Time > to || !Known(s, metric)) continue;
        const float v = ValueOf(s, metric);
        const bool pause = !first && s.Time - before > gap;
        const size_t b = std::min(buckets - 1, static_cast<size_t>((s.Time - from) * static_cast<int64_t>(buckets) / (to - from)));
        if (b != bucket || pause) {
            flush();
            if (pause) broken = true;
            bucket = b;
            low = high = i;
        } else {
            if (v < ValueOf(ring[low], metric)) low = i;
            if (v > ValueOf(ring[high], metric)) high = i;
        }
        c.Min = first ? v : std::min(c.Min, v);
        c.Max = first ? v : std::max(c.Max, v);
        sum += static_cast<double>(v);
        ++c.Count;
        before = s.Time;
        first = false;
    }
    flush();
    if (c.Count) c.Average = static_cast<float>(sum / static_cast<double>(c.Count));
    return c;
}
// The dot next to a time, or null.
inline const Curve::Dot* Nearest(const Curve& c, int64_t time)
{
    const Curve::Dot* best = nullptr;
    const auto away = [&](const Curve::Dot& d) { return d.Time > time ? d.Time - time : time - d.Time; };
    for (const Curve::Dot& d : c.Dots) if (!best || away(d) < away(*best)) best = &d;
    return best;
}

} // namespace port
} // namespace epi
