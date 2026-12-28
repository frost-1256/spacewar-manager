// SPDX-License-Identifier: MIT
//
// The back of the phone: shapes of the light segments in millimeters, drawing, and hit test.
// Measured in Nothing's product image, see AW21018_HW_SPEC.md of spacewar-glyph.
#pragma once
#include "../common/gui.hxx"
#include "settings.hxx"
#include <vector>

namespace epi {
namespace led {

using ui::ComPtr;
using ui::Contains;
using ui::Gui;
using ui::Inset;
using ui::MakeRect;
using ui::Point;
using ui::Rect;
namespace color = ui::color;

class Phone {
public:
    static constexpr float kWidth = 75.8f, kHeight = 159.2f;

    Phone()
    {
        // Pixels of the product image; the phone is 238 pixels wide there.
        const auto lamp = [this](uint32_t index) -> std::vector<Point>& { return lines_[glyph::kLampMap[index].Channel]; };
        auto& camera = lamp(glyph::kLampCamera);
        camera = {P(217, 80), P(217, 91)};
        Arc(camera, 191, 91, 26, 0, 180);
        Arc(camera, 191, 43, 26, 180, 360);
        camera.push_back(P(217, 47));
        lamp(glyph::kLampDiagonal) = {P(352, 33), P(310, 85)};
        // The ring: a circle that is cut off left and right, open at the right.
        Arc(lamp(glyph::kLampRing), 267, 248, 127, -88, -41);                                   // C1 top right
        Arc(lamp(glyph::kLampRing + 1), 267, 248, 127, -92, -143.5f);                           // C2 top left
        lamp(glyph::kLampRing + 1).push_back(P(165, 246));
        lamp(glyph::kLampRing + 2) = {P(165, 250)};                                             // C3 bottom left
        Arc(lamp(glyph::kLampRing + 2), 267, 248, 127, 143.5f, 92);
        lamp(glyph::kLampRing + 3) = {P(370, 250)};                                             // C4 bottom right
        Arc(lamp(glyph::kLampRing + 3), 267, 248, 127, 35.8f, 88);
        for (uint32_t i = 0; i < glyph::kBarLamps; ++i) {
            const float y = 462 - 7.25f * (static_cast<float>(i) + 0.5f);
            lamp(glyph::kLampBar + i) = {P(267, y + 2.8f), P(267, y - 2.8f)};
        }
        lamp(glyph::kLampDot) = {P(267, 475.5f), P(267, 478.5f)};
        lines_[glyph::kChannelRed] = {P(359, 85.9f), P(359, 86.1f)};
    }

    void Place(const Rect& area)
    {
        scale_ = std::min((area.right - area.left) / kWidth, (area.bottom - area.top) / kHeight);
        x_ = (area.left + area.right - kWidth * scale_) / 2;
        y_ = (area.top + area.bottom - kHeight * scale_) / 2;
    }
    Rect Bounds() const { return MakeRect(x_, y_, kWidth * scale_, kHeight * scale_); }

    // The middle of a light, on the screen.
    Point Center(uint32_t channel) const
    {
        const Point& p = lines_[channel][lines_[channel].size() / 2];
        return {x_ + p.x * scale_, y_ + p.y * scale_};
    }
    // The channel under a point, or -1. Every segment also answers a little beside it.
    int Hit(float x, float y) const
    {
        if (!Contains(Bounds(), x, y)) return -1;
        const float px = (x - x_) / scale_, py = (y - y_) / scale_;
        float best = std::max(4.0f, 16 / scale_);
        int channel = -1;
        for (uint32_t c = 0; c < kChannels; ++c) {
            const auto& line = lines_[c];
            for (size_t i = 0; i + 1 < line.size(); ++i) {
                const float ax = line[i].x, ay = line[i].y, bx = line[i + 1].x - ax, by = line[i + 1].y - ay;
                const float t = std::clamp(((px - ax) * bx + (py - ay) * by) / std::max(1e-6f, bx * bx + by * by), 0.0f, 1.0f);
                const float d = std::hypot(px - ax - t * bx, py - ay - t * by);
                if (d < best) { best = d; channel = static_cast<int>(c); }
            }
        }
        return channel;
    }

    // light: 0..1 as the eye sees it. enabled: channels that take part. selected: -1 for none.
    void Draw(Gui& g, const std::array<float, kChannels>& light, uint32_t enabled, int selected)
    {
        ID2D1RenderTarget* t = g.Target;
        if (!t) return;
        if (!Prepare(t)) return;
        D2D1_MATRIX_3X2_F old;
        t->GetTransform(&old);
        t->SetTransform(D2D1::Matrix3x2F::Scale(scale_, scale_) * D2D1::Matrix3x2F::Translation(x_, y_) * old);

        const Rect body{0, 0, kWidth, kHeight};
        t->FillRoundedRectangle(D2D1::RoundedRect(body, 10.5f, 10.5f), g.Brush(color::Bg));
        t->DrawRoundedRectangle(D2D1::RoundedRect(Inset(body, 0.3f), 10.2f, 10.2f), g.Brush(color::Line2), 0.6f);
        const Point coil = P(267, 248);
        for (int i = 0; i < 9; ++i) t->DrawEllipse(D2D1::Ellipse(coil, 12 + 2.6f * static_cast<float>(i), 12 + 2.6f * static_cast<float>(i)), g.Brush(color::Line), 0.25f);
        t->DrawEllipse(D2D1::Ellipse(coil, 9.8f, 9.8f), g.Brush(color::Line2), 0.35f);
        t->DrawRoundedRectangle(D2D1::RoundedRect(Rect{P(241, 14).x, P(241, 14).y, P(312, 108).x, P(312, 108).y}, 2, 2), g.Brush(color::Line), 0.25f);
        t->DrawRoundedRectangle(D2D1::RoundedRect(Rect{P(160, 388).x, P(160, 388).y, P(258, 488).x, P(258, 488).y}, 3, 3), g.Brush(color::Line), 0.25f);
        t->DrawRoundedRectangle(D2D1::RoundedRect(Rect{P(276, 388).x, P(276, 388).y, P(376, 488).x, P(376, 488).y}, 3, 3), g.Brush(color::Line), 0.25f);
        for (const float y : {43.0f, 91.0f}) {
            t->FillEllipse(D2D1::Ellipse(P(191, y), 6.3f, 6.3f), g.Brush(color::Surface));
            t->DrawEllipse(D2D1::Ellipse(P(191, y), 6.3f, 6.3f), g.Brush(color::Line2), 0.4f);
            t->FillEllipse(D2D1::Ellipse(P(191, y), 2.6f, 2.6f), g.Brush(color::Line));
        }
        for (uint32_t c = 0; c < kChannels; ++c) {
            if (!shapes_[c]) continue;
            const float width = c == glyph::kChannelRed ? 2.4f : 2.7f, a = std::clamp(light[c], 0.0f, 1.0f);
            const bool red = c == glyph::kChannelRed;
            const uint32_t rgb = red ? color::Signal : color::Display;
            if (static_cast<int>(c) == selected) { Stroke(t, c, g.Brush(color::Secondary), width + 3); Stroke(t, c, g.Brush(color::Bg), width + 1.8f); }
            Stroke(t, c, g.Brush(((enabled >> c) & 1) != 0 ? color::Line2 : color::Raised), width);
            if (a <= 0) continue;
            Stroke(t, c, g.Brush(rgb, 0.05f * a), width + 9);
            Stroke(t, c, g.Brush(rgb, 0.08f * a), width + 5.5f);
            Stroke(t, c, g.Brush(rgb, 0.16f * a), width + 2.6f);
            Stroke(t, c, g.Brush(rgb, a), width);
        }
        t->SetTransform(old);
    }

private:
    static Point P(float x, float y) { return Point{(x - 148) * kWidth / 238, (y - 1) * kHeight / 500}; }
    static void Arc(std::vector<Point>& line, float cx, float cy, float r, float from, float to)
    {
        constexpr int kParts = 24;
        for (int i = 0; i <= kParts; ++i) {
            const float a = (from + (to - from) * static_cast<float>(i) / kParts) * 3.14159265f / 180;
            line.push_back(P(cx + r * std::cos(a), cy + r * std::sin(a)));
        }
    }
    void Stroke(ID2D1RenderTarget* t, uint32_t c, ID2D1Brush* brush, float width) { t->DrawGeometry(shapes_[c].Get(), brush, width, (glyph::kMaskBar >> c) & 1 ? nullptr : round_.Get()); }
    bool Prepare(ID2D1RenderTarget* t)
    {
        if (round_) return true;
        ComPtr<ID2D1Factory> factory;
        t->GetFactory(&factory);
        const D2D1_STROKE_STYLE_PROPERTIES style = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
        for (uint32_t c = 0; c < kChannels; ++c) {
            if (lines_[c].size() < 2) continue;
            ComPtr<ID2D1GeometrySink> sink;
            if (FAILED(factory->CreatePathGeometry(&shapes_[c])) || FAILED(shapes_[c]->Open(&sink))) return false;
            sink->BeginFigure(lines_[c][0], D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLines(&lines_[c][1], static_cast<UINT32>(lines_[c].size() - 1));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            if (FAILED(sink->Close())) return false;
        }
        return SUCCEEDED(factory->CreateStrokeStyle(style, nullptr, 0, &round_));
    }

    std::vector<Point> lines_[kChannels];
    ComPtr<ID2D1PathGeometry> shapes_[kChannels];
    ComPtr<ID2D1StrokeStyle> round_;
    float scale_ = 1, x_ = 0, y_ = 0;
};

} // namespace led
} // namespace epi
