// SPDX-License-Identifier: MIT
//
// Settings to JSON and back. A function template lists the fields once for both directions, so the two
// cannot differ. Reading clamps every number and skips what is missing.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "json.hxx"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>

namespace epi {
namespace ui {

class JsonWriter {
public:
    Json Out = Json::Obj();
    template <class T> void Int(const char* n, const T& v, int, int) { Out.Set(n, Json::Num(static_cast<double>(v))); }
    void Float(const char* n, const float& v, float, float) { Out.Set(n, Json::Num(v)); }
    void Flag(const char* n, const bool& v) { Out.Set(n, Json::Bool(v)); }
    template <class E, size_t N> void Name(const char* n, const E& v, const char* const (&names)[N]) { Out.Set(n, Json::Str(names[static_cast<size_t>(v)])); }
    template <class T, size_t N> void List(const char* n, const std::array<T, N>& v, int) { Out.Set(n, ToList(v)); }
    template <class T, size_t N> void Lists(const char* n, const std::vector<std::array<T, N>>& v, size_t, int)
    {
        Json list = Json::Arr();
        for (const std::array<T, N>& item : v) list.Add(ToList(item));
        Out.Set(n, std::move(list));
    }
    template <class F> void Group(const char* n, F f) { JsonWriter w; f(w); Out.Set(n, std::move(w.Out)); }

private:
    template <class T, size_t N> static Json ToList(const std::array<T, N>& v)
    {
        Json list = Json::Arr();
        for (const T x : v) list.Add(Json::Num(x));
        return list;
    }
};

class JsonReader {
public:
    explicit JsonReader(const Json* in) : in_(in) {}
    template <class T> void Int(const char* n, T& v, int lo, int hi) { if (const Json* j = Get(n, Json::Type::Number)) v = static_cast<T>(Clamp(j->Number, lo, hi)); }
    void Float(const char* n, float& v, float lo, float hi) { if (const Json* j = Get(n, Json::Type::Number)) v = static_cast<float>(std::clamp(j->Number, static_cast<double>(lo), static_cast<double>(hi))); }
    void Flag(const char* n, bool& v) { if (const Json* j = Get(n, Json::Type::Bool)) v = j->Number != 0; }
    template <class E, size_t N> void Name(const char* n, E& v, const char* const (&names)[N])
    {
        if (const Json* j = Get(n, Json::Type::String))
            for (size_t i = 0; i < N; ++i) if (j->String == names[i]) v = static_cast<E>(i);
    }
    template <class T, size_t N> void List(const char* n, std::array<T, N>& v, int max) { if (const Json* j = Get(n, Json::Type::Array)) FromList(*j, v, max); }
    // An empty list changes nothing.
    template <class T, size_t N> void Lists(const char* n, std::vector<std::array<T, N>>& v, size_t most, int max)
    {
        const Json* j = Get(n, Json::Type::Array);
        if (!j || j->Items.empty()) return;
        v.assign(std::min(j->Items.size(), most), std::array<T, N>{});
        for (size_t i = 0; i < v.size(); ++i) if (j->Items[i].Kind == Json::Type::Array) FromList(j->Items[i], v[i], max);
    }
    template <class F> void Group(const char* n, F f) { JsonReader r(Get(n, Json::Type::Object)); f(r); }

private:
    static double Clamp(double v, int lo, int hi) { return std::clamp(std::floor(v + 0.5), static_cast<double>(lo), static_cast<double>(hi)); }
    template <class T, size_t N> static void FromList(const Json& j, std::array<T, N>& v, int max)
    {
        for (size_t i = 0; i < N && i < j.Items.size(); ++i)
            if (j.Items[i].Kind == Json::Type::Number) v[i] = static_cast<T>(Clamp(j.Items[i].Number, 0, max));
    }
    const Json* Get(const char* n, Json::Type type) const
    {
        const Json* j = in_ ? in_->Find(n) : nullptr;
        return j && j->Kind == type ? j : nullptr;
    }
    const Json* in_;
};

} // namespace ui
} // namespace epi
