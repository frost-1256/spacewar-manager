// SPDX-License-Identifier: MIT
//
// A small immediate-mode widget set on Direct2D, made for fingers. The whole interface is run
// once per input event without drawing, and once per picture with drawing.
//
// Touch: a vertical drag scrolls, a horizontal drag moves a slider, and a tap presses. A slider
// that is touched therefore only moves once the direction is clear.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite_1.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <string>
#include <vector>
#include "dots.hxx"

namespace epi {
namespace ui {

using Microsoft::WRL::ComPtr;
using Rect = D2D1_RECT_F;
using Point = D2D1_POINT_2F;

struct Event {
    enum class Kind { None, Down, Move, Up, Cancel, Wheel, Key, Char };
    Kind What = Kind::None;
    float X = 0, Y = 0;
    bool Touch = false;
    float Delta = 0;                            // wheel, in lines
    uint32_t Code = 0;                          // virtual key or character
};

// Dark tokens of the Nothing-inspired design system github.com/wangbh030722/vibe-nothing-ui-design
// (MIT). Active controls invert black and white. Signal red is only for what is live and for
// errors.
namespace color {
constexpr uint32_t Bg = 0x000000, Surface = 0x111111, Raised = 0x171717, Line = 0x222222, Line2 = 0x333333, Border = 0x262626, Muted = 0x5A5A5A,
                   Secondary = 0x8C8C8C, Primary = 0xEDEDED, Display = 0xFFFFFF, Signal = 0xD71921, Alert = 0x26090B, SignalText = 0xFF4438, Success = 0x7BE38A;
}
constexpr float kRadiusControl = 6, kRadiusCard = 12;
enum class Font { Sans, Mono };

inline Rect MakeRect(float x, float y, float w, float h) { return Rect{x, y, x + w, y + h}; }
inline bool Contains(const Rect& r, float x, float y) { return x >= r.left && x < r.right && y >= r.top && y < r.bottom; }
inline Rect Inset(const Rect& r, float d) { return Rect{r.left + d, r.top + d, r.right - d, r.bottom - d}; }
enum class Align { Left, Center, Right };

struct SliderStyle {
    int Step = 1;                               // of the - and + buttons
    int Decimals = 0;                           // the value is in units of 10^-Decimals
    const wchar_t* Unit = L"";
    bool Log = false;
    int Mark = -1;                              // a tick on the track
    bool Selected = false;
};

class Gui {
public:
    ID2D1RenderTarget* Target = nullptr;        // null: input only
    // For the tests: every text that was drawn, where its letters are, and if some of it is missing.
    struct Drawn { Rect Ink; std::wstring Text; bool Cut; };
    std::vector<Drawn>* Audit = nullptr;
    std::vector<Rect>* Places = nullptr;        // everything that can be pressed
    IDWriteFactory* Write = nullptr;

    void Begin(ID2D1RenderTarget* target, const Event& e, double now, float width, float height)
    {
        Target = target;
        event_ = e;
        now_ = now;
        clip_ = all_ = MakeRect(0, 0, width, height);
        if (Target && brushOwner_ != Target) { brush_.Reset(); (void)Target->CreateSolidColorBrush(D2D1::ColorF(0), &brush_); brushOwner_ = Target; }
        dragX_ = dragY_ = 0;
        switch (e.What) {
        case Event::Kind::Down:
            down_ = true; touch_ = e.Touch; pressX_ = e.X; pressY_ = e.Y; pressTime_ = now; gesture_ = Gesture::Open; active_ = 0; repeated_ = false; velocity_ = 0;
            break;
        case Event::Kind::Move:
            if (down_) {
                dragX_ = e.X - x_;
                dragY_ = e.Y - y_;
                const float dx = std::fabs(e.X - pressX_), dy = std::fabs(e.Y - pressY_);
                if (gesture_ == Gesture::Open && touch_ && std::max(dx, dy) > kSlop) gesture_ = dx > dy ? Gesture::Horizontal : Gesture::Vertical;
                if (gesture_ == Gesture::Vertical && now > moveTime_) velocity_ = 0.6f * velocity_ + 0.4f * dragY_ / static_cast<float>(std::max(now - moveTime_, 0.004));
                moveTime_ = now;
            }
            break;
        default: break;
        }
        if (e.What != Event::Kind::None && e.What != Event::Kind::Key && e.What != Event::Kind::Char) { x_ = e.X; y_ = e.Y; }
        if (e.What == Event::Kind::Up && gesture_ != Gesture::Vertical) velocity_ = 0;
        if (e.What == Event::Kind::Up && now - moveTime_ > 0.08) velocity_ = 0;     // held still before the finger left
        modalPass_ = false;
        relayout_ = false;
    }
    void End()
    {
        RunKeypad();
        if (event_.What == Event::Kind::Up || event_.What == Event::Kind::Cancel) { down_ = false; active_ = 0; if (touch_) x_ = y_ = -1e6f; }
        lastTick_ = now_;
    }
    // True while time alone changes something: a held button, or a list that still rolls.
    bool WantsTicks() const { return committed_ != 0 || relayout_ || (down_ && active_ != 0) || std::fabs(velocity_) > 1; }
    bool KeypadOpen() const { return keypad_ != 0; }

    // --- Drawing --------------------------------------------------------------------------
    ID2D1SolidColorBrush* Brush(uint32_t rgb, float alpha = 1)
    {
        brush_->SetColor(D2D1::ColorF(rgb, alpha));
        return brush_.Get();
    }
    void Fill(const Rect& r, uint32_t rgb, float radius = 0, float alpha = 1)
    {
        if (!Target || r.right <= r.left || r.bottom <= r.top) return;
        if (radius > 0) Target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), Brush(rgb, alpha));
        else Target->FillRectangle(r, Brush(rgb, alpha));
    }
    void Frame(const Rect& r, uint32_t rgb, float radius, float width = 1, float alpha = 1)
    {
        if (Target) Target->DrawRoundedRectangle(D2D1::RoundedRect(Inset(r, width / 2), radius, radius), Brush(rgb, alpha), width);
    }
    void Circle(Point c, float radius, uint32_t rgb, float alpha = 1)
    {
        if (Target) Target->FillEllipse(D2D1::Ellipse(c, radius, radius), Brush(rgb, alpha));
    }
    void Text(const Rect& r, const std::wstring& text, float size, uint32_t rgb = color::Primary, Align align = Align::Left, bool bold = false, bool wrap = false, Font font = Font::Sans)
    {
        if (!Target || text.empty()) return;
        IDWriteTextFormat* format = Format(size, align, bold, wrap, font);
        if (Audit) Check(r, text, format);
        if (format) Target->DrawText(text.c_str(), static_cast<UINT32>(text.size()), format, r, Brush(rgb), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    // Height of a text that is wrapped at this width. The same with and without a target.
    float TextHeight(const std::wstring& text, float size, float width, bool bold = false)
    {
        return Measured(text, size, width, bold, Font::Sans, [&] { return MeasureHeight(text, size, width, bold); });
    }
    // Width of a text on one line. The same with and without a target.
    float TextWidth(const std::wstring& text, float size, bool bold = false, Font font = Font::Sans)
    {
        return Measured(text, size, -1, bold, font, [&] { return MeasureWidth(text, size, bold, font); });
    }

    // On one line if it fits, otherwise smaller, and at last on two lines.
    void Fit(const Rect& r, const std::wstring& text, float size, uint32_t rgb = color::Primary, Align align = Align::Left, bool bold = false, Font font = Font::Sans)
    {
        if (!Target || text.empty()) return;
        const float room = r.right - r.left;
        float now = size;
        while (now > size * 0.85f && TextWidth(text, now, bold, font) > room) now -= 0.5f;
        if (TextWidth(text, now, bold, font) <= room) { Text(r, text, now, rgb, align, bold, false, font); return; }
        const float height = TextHeight(text, now, room, bold);
        const float top = std::max(r.top, (r.top + r.bottom - height) / 2);
        Text(Rect{r.left, top, r.right, std::max(r.bottom, top + height)}, text, now, rgb, align, bold, true, font);
    }
    // Numbers and Latin letters look good in the fixed-width font. Japanese does not.
    static bool Plain(const std::wstring& text) { return std::all_of(text.begin(), text.end(), [](wchar_t c) { return c < 0x2E80; }); }
    void Mono(const Rect& r, const std::wstring& text, float size, uint32_t rgb = color::Primary, Align align = Align::Left) { Text(r, text, size, rgb, align, false, false, Plain(text) ? Font::Mono : Font::Sans); }
    // Small widely spaced capitals.
    void Label(const Rect& r, const std::wstring& text, float size, uint32_t rgb = color::Secondary)
    {
        IDWriteTextFormat* format = Target && Write && !text.empty() ? Format(size, Align::Left, false, false, Plain(text) ? Font::Mono : Font::Sans) : nullptr;
        ComPtr<IDWriteTextLayout> layout;
        ComPtr<IDWriteTextLayout1> spaced;
        if (!format || FAILED(Write->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, r.right - r.left, r.bottom - r.top, &layout))) return;
        if (SUCCEEDED(layout.As(&spaced))) (void)spaced->SetCharacterSpacing(0, size * (Plain(text) ? 0.1f : 0.04f), 0, {0, static_cast<UINT32>(text.size())});
        if (Audit) Check(r, text, layout.Get());
        Target->DrawTextLayout({r.left, r.top}, layout.Get(), Brush(rgb), D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    // Round-dot capitals and numbers, 7 dots high. Returns the width.
    static float DotsWidth(const std::wstring& text, float pitch) { return text.empty() ? 0 : (static_cast<float>(text.size()) * 6 - 1) * pitch; }
    float Dots(float x, float y, const std::wstring& text, float pitch, uint32_t rgb = color::Display)
    {
        if (Target) {
            ID2D1Brush* brush = Brush(rgb);
            const float radius = pitch * 0.42f;
            for (size_t i = 0; i < text.size(); ++i) {
                const DotGlyph* glyph = FindDots(text[i]);
                for (int row = 0; glyph && row < 7; ++row) for (int column = 0; column < 5; ++column) {
                    if (((glyph->Rows[row] >> (4 - column)) & 1) == 0) continue;
                    const Point c{x + (static_cast<float>(i) * 6 + static_cast<float>(column) + 0.5f) * pitch, y + (static_cast<float>(row) + 0.5f) * pitch};
                    Target->FillEllipse(D2D1::Ellipse(c, radius, radius), brush);
                }
            }
        }
        return DotsWidth(text, pitch);
    }
    void Icon(float x, float y, const DotIcon& icon, float pitch, uint32_t rgb = color::Display)
    {
        if (!Target) return;
        ID2D1Brush* brush = Brush(rgb);
        for (int row = 0; row < 9; ++row) for (int column = 0; column < 9; ++column)
            if (((icon.Rows[row] >> (8 - column)) & 1) != 0)
                Target->FillEllipse(D2D1::Ellipse({x + (static_cast<float>(column) + 0.5f) * pitch, y + (static_cast<float>(row) + 0.5f) * pitch}, pitch * 0.44f, pitch * 0.44f), brush);
    }
    // --- Layout: a column of rows ---------------------------------------------------------
    void BeginColumn(float left, float right, float top) { left_ = left; right_ = right; cursor_ = top; columns_ = 1; }
    // Two columns of cards from here on, or one if there is no room. After BeginScroll().
    void SplitColumns(int columns, float gap = 10)
    {
        columns_ = std::clamp(columns, 1, kMaxColumns);
        whole_ = {left_, cursor_, right_, cursor_};
        gap_ = gap;
        for (float& c : bottoms_) c = cursor_;
    }
    int Columns() const { return columns_; }
    // The next rows go below all columns, over the whole width.
    void JoinColumns()
    {
        CloseSection();
        SyncColumns();
        if (columns_ == 1) return;
        cursor_ = *std::max_element(bottoms_, bottoms_ + columns_);
        left_ = whole_.left;
        right_ = whole_.right;
        for (float& c : bottoms_) c = cursor_;
        column_ = -1;
    }
    Rect Row(float height, float gap = 8) { const Rect r{left_, cursor_, right_, cursor_ + height}; cursor_ += height + gap; return r; }
    float Width() const { return right_ - left_; }
    float Cursor() const { return cursor_; }
    float ContentHeight() const { return contentHeight_; }      // of the last list
    // Splits a row into equal cells.
    static Rect Cell(const Rect& r, int index, int count, float gap = 8)
    {
        const float w = (r.right - r.left - gap * static_cast<float>(count - 1)) / static_cast<float>(count);
        return MakeRect(r.left + static_cast<float>(index) * (w + gap), r.top, w, r.bottom - r.top);
    }

    // page: any number that tells the pages apart.
    void BeginScroll(const Rect& view, float* offset, int page)
    {
        page_ = page;
        section_ = 0;
        scroll_ = offset;
        view_ = view;
        if (keypad_ == 0) {
            if (event_.What == Event::Kind::Wheel && Contains(view, x_, y_)) *offset -= event_.Delta * 48;
            if (gesture_ == Gesture::Vertical && down_ && Contains(view, pressX_, pressY_)) *offset -= dragY_;
            if (!down_ && std::fabs(velocity_) > 1) {
                const float dt = static_cast<float>(std::clamp(now_ - lastTick_, 0.0, 0.05));
                *offset -= velocity_ * dt;
                velocity_ *= std::exp(-dt * 3.5f);
                if (std::fabs(velocity_) < 15) velocity_ = 0;
            }
        }
        *offset = std::clamp(*offset, 0.0f, std::max(0.0f, contentHeight_ - (view.bottom - view.top)));
        clip_ = view;
        if (Target) Target->PushAxisAlignedClip(view, D2D1_ANTIALIAS_MODE_ALIASED);
        cursor_ = view.top - *offset;
    }
    void EndScroll()
    {
        JoinColumns();
        columns_ = 1;
        contentHeight_ = cursor_ + *scroll_ - view_.top + 16;
        if (Target) Target->PopAxisAlignedClip();
        const float height = view_.bottom - view_.top;
        if (contentHeight_ > height) {
            const float size = std::max(24.0f, height * height / contentHeight_);
            const float y = view_.top + (height - size) * *scroll_ / std::max(1.0f, contentHeight_ - height);
            Fill(MakeRect(view_.right - 5, y, 3, size), color::Line2, 1.5f);
        }
        clip_ = all_;
    }

    // --- Input ----------------------------------------------------------------------------
    static uint32_t Id(const char* name, int index = 0)
    {
        uint32_t h = 2166136261u;
        for (; *name; ++name) h = (h ^ static_cast<unsigned char>(*name)) * 16777619u;
        h = (h ^ static_cast<uint32_t>(index + 1)) * 16777619u;
        return h ? h : 1;
    }
    struct Press { bool Hover, Held, Clicked, Drag; };
    // Drag: held, and it is no vertical scroll by touch.
    Press Area(uint32_t id, const Rect& r)
    {
        const bool open = keypad_ == 0 || modalPass_;
        if (Places && Visible(r)) Places->push_back(r);
        const bool over = open && Contains(r, x_, y_) && Contains(clip_, x_, y_);
        if (event_.What == Event::Kind::Down && over) active_ = id;
        const bool mine = active_ == id && down_ && gesture_ != Gesture::Vertical;
        Press p;
        p.Hover = over && (!down_ || active_ == id) && !(touch_ && !down_);
        p.Held = mine && event_.What != Event::Kind::Cancel;
        p.Clicked = mine && over && gesture_ == Gesture::Open && event_.What == Event::Kind::Up && !repeated_;
        p.Drag = p.Held && (!touch_ || gesture_ == Gesture::Horizontal);
        return p;
    }
    // The finger that is down came down in here. For lists that scroll to the side.
    bool PressedIn(const Rect& r) const { return down_ && Contains(r, pressX_, pressY_); }
    float WheelIn(const Rect& r) const { return event_.What == Event::Kind::Wheel && Contains(r, x_, y_) ? event_.Delta : 0; }
    void PushClip(const Rect& r) { clip_ = r; if (Target) Target->PushAxisAlignedClip(r, D2D1_ANTIALIAS_MODE_ALIASED); }
    void PopClip() { clip_ = all_; if (Target) Target->PopAxisAlignedClip(); }
    bool PressedNow() const { return event_.What == Event::Kind::Down; }
    float PointerX() const { return x_; }
    float PointerY() const { return y_; }
    float DragX() const { return gesture_ == Gesture::Horizontal ? dragX_ : 0; }
    bool Touching() const { return touch_; }
    bool Visible(const Rect& r) const { return r.bottom > clip_.top && r.top < clip_.bottom; }

    // --- Widgets --------------------------------------------------------------------------
    // Starts a card with a number and a title. Its height is known from the last run.
    // column: where it goes if there are several, -1: over all of them.
    void Section(const wchar_t* title, int column = -1)
    {
        CloseSection();
        SyncColumns();
        if (column < 0) JoinColumns();
        else if (columns_ > 1) {
            column_ = std::min(column, columns_ - 1);
            const Rect c = Cell(whole_, column_, columns_, gap_);
            left_ = c.left;
            right_ = c.right;
            cursor_ = bottoms_[column_];
        }
        ++section_;
        const int key = page_ * 64 + section_;
        const Rect card{left_, cursor_, right_, cursor_ + cards_[key]};
        if (Visible(card)) { Fill(card, color::Surface, kRadiusCard); Frame(card, color::Border, kRadiusCard); }
        cardTop_ = cursor_;
        left_ += kPadding;
        right_ -= kPadding;
        cursor_ += 16;
        const Rect row = Row(14, 14);
        if (!Visible(row)) return;
        wchar_t number[8];
        swprintf_s(number, L"%02d", section_);
        Dots(row.left, row.top + 2, number, 1.45f, color::Muted);
        Label(Rect{row.left + 26, row.top - 2, row.right, row.bottom + 2}, Upper(title), 12, color::Display);
    }
    // The card that is being filled, as far as it goes until now.
    Rect Card() const { return Rect{left_ - kPadding, cardTop_, right_ + kPadding, cursor_ + 10}; }
    static std::wstring Upper(std::wstring text)
    {
        for (wchar_t& c : text) if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
        return text;
    }
    // Some room after a list of lines.
    void EndLines() { cursor_ += 8; }
    void Divider() { Fill(Rect{left_, cursor_, right_, cursor_ + 1}, color::Line); cursor_ += 9; }
    // As high as its text.
    void Note(const std::wstring& text, uint32_t rgb = color::Secondary) { Text(Row(TextHeight(text, 12, Width()) + 1, 8), text, 12, rgb, Align::Left, false, true); }

    // A warning, as high as its text: dark red, a thin frame and a stripe on the left. Returns the box.
    Rect Banner(const std::wstring& text)
    {
        constexpr float kPadX = 12, kPadY = 9, kStripe = 3, kSize = 13;
        const float height = TextHeight(text, kSize, Width() - kStripe - 2 * kPadX, true);
        const Rect r = Row(height + 2 * kPadY, 8);
        if (!Visible(r)) return r;
        Fill(r, color::Alert, kRadiusControl);
        Frame(r, color::Signal, kRadiusControl);
        Fill(Rect{r.left, r.top + kRadiusControl, r.left + kStripe, r.bottom - kRadiusControl}, color::Signal);
        Text(Rect{r.left + kStripe + kPadX, r.top + kPadY, r.right - kPadX, r.top + kPadY + height}, text, kSize, color::Display, Align::Left, true, true);
        return r;
    }

    bool Button(uint32_t id, const Rect& r, const wchar_t* text, bool on = false, bool enabled = true, bool pill = false, float size = 13)
    {
        const Press p = Area(id, r);
        if (Visible(r)) {
            const float radius = pill ? (r.bottom - r.top) / 2 : kRadiusControl;
            const bool hot = enabled && (p.Hover || p.Held);
            if (on) Fill(r, color::Display, radius, hot ? 0.8f : 1.0f);
            else {
                if (hot) Fill(r, color::Raised, radius);
                if (!pill) Frame(r, enabled ? color::Line2 : color::Line, radius);
            }
            Fit(Rect{r.left + 4, r.top + 1, r.right - 4, r.bottom - 1}, text, size, !enabled ? color::Muted : on ? color::Bg : color::Primary, Align::Center, on && !pill, pill && Plain(text) ? Font::Mono : Font::Sans);
        }
        return p.Clicked && enabled;
    }
    bool Toggle(uint32_t id, const Rect& r, const wchar_t* text, bool* value, bool enabled = true)
    {
        const Press p = Area(id, r);
        const bool clicked = p.Clicked && enabled;
        if (clicked) *value = !*value;
        if (Visible(r)) {
            const Rect knob = MakeRect(r.right - 44, (r.top + r.bottom) / 2 - 12, 44, 24);
            Knob(knob, *value, enabled);
            Fit(Rect{r.left, r.top, knob.left - 10, r.bottom}, text, 13, enabled ? color::Primary : color::Muted);
        }
        return clicked;
    }
    void Knob(const Rect& r, bool on, bool enabled = true)
    {
        Fill(r, on ? color::Display : color::Raised, 12, enabled ? 1.0f : 0.4f);
        if (!on) Frame(r, color::Line2, 12);
        Circle({on ? r.right - 12 : r.left + 12, (r.top + r.bottom) / 2}, 8.5f, on ? color::Bg : color::Muted, enabled ? 1.0f : 0.5f);
    }
    // Only the track, for small cards.
    bool Bar(uint32_t id, const Rect& r, int* value, int lo, int hi, int step, bool lit)
    {
        const float x0 = r.left + 9, x1 = r.right - 9, y = (r.top + r.bottom) / 2;
        const Press p = Area(id, r);
        const int old = *value;
        if (p.Drag || p.Clicked) {
            const float t = std::clamp((x_ - x0) / std::max(1.0f, x1 - x0), 0.0f, 1.0f);
            *value = std::clamp(lo + static_cast<int>(std::lround(t * static_cast<float>(hi - lo) / static_cast<float>(step))) * step, lo, hi);
        }
        if (Visible(r)) {
            const float knob = x0 + (x1 - x0) * static_cast<float>(std::clamp(*value, lo, hi) - lo) / static_cast<float>(std::max(1, hi - lo));
            const Rect base{r.left, y - 3, r.right, y + 3};
            Fill(base, color::Raised, 3);
            Frame(base, color::Line2, 3);
            Fill(Rect{r.left, y - 3, knob, y + 3}, lit ? color::Display : color::Muted, 3);
            Circle({knob, y}, p.Held ? 10.0f : 8.0f, lit ? color::Display : color::Secondary);
        }
        return *value != old;
    }

    // Label, - and + buttons (hold to repeat), track, and the number, which opens a keypad.
    bool Slider(uint32_t id, const std::wstring& label, int* value, int lo, int hi, const SliderStyle& style = {}, const std::wstring& note = {})
    {
        const bool oneLine = Width() >= 520;
        const Rect row = Row(oneLine ? 40.0f : 66.0f, 4);
        const Rect line = oneLine ? row : Rect{row.left, row.bottom - 40, row.right, row.bottom};
        const Rect number = oneLine ? Rect{row.right - 84, row.top + 4, row.right, row.bottom - 4} : Rect{row.right - 84, row.top, row.right, row.top + 26};
        const float trackLeft = oneLine ? row.left + 200 : row.left, trackRight = oneLine ? number.left - 10 : row.right;
        const Rect minus{trackLeft, line.top + 2, trackLeft + 38, line.bottom - 2}, plus{trackRight - 38, line.top + 2, trackRight, line.bottom - 2};
        const Rect hit{minus.right + 4, line.top, plus.left - 4, line.bottom};
        const float x0 = hit.left + 11, x1 = hit.right - 11;
        const int old = *value;

        auto toUnit = [&](int v) {
            v = std::clamp(v, lo, hi);
            if (hi <= lo) return 0.0f;
            return style.Log ? std::log(static_cast<float>(v) / static_cast<float>(lo)) / std::log(static_cast<float>(hi) / static_cast<float>(lo))
                             : static_cast<float>(v - lo) / static_cast<float>(hi - lo);
        };
        if (style.Selected && Visible(row)) { Fill(Rect{row.left - 8, row.top - 2, row.right + 8, row.bottom + 2}, color::Raised, kRadiusControl); Fill(Rect{row.left - 8, row.top + 6, row.left - 6, row.bottom - 6}, color::Display); }
        const Press track = Area(id, hit);
        if (track.Drag || track.Clicked) {
            const float t = std::clamp((x_ - x0) / std::max(1.0f, x1 - x0), 0.0f, 1.0f);
            const float v = style.Log ? static_cast<float>(lo) * std::pow(static_cast<float>(hi) / static_cast<float>(lo), t) : static_cast<float>(lo) + t * static_cast<float>(hi - lo);
            *value = static_cast<int>(std::lround(v));
        }
        if (track.Held) focus_ = id;
        *value += style.Step * (Stepper(id + 1, plus, L"+") - Stepper(id + 2, minus, L"\u2212"));
        if (focus_ == id && event_.What == Event::Kind::Key && keypad_ == 0) {
            if (event_.Code == VK_LEFT) *value -= style.Step;
            if (event_.Code == VK_RIGHT) *value += style.Step;
            if (event_.Code == VK_PRIOR) *value += 10 * style.Step;
            if (event_.Code == VK_NEXT) *value -= 10 * style.Step;
        }
        const Press box = Area(id + 3, number);
        if (box.Clicked) { keypad_ = id; typed_.clear(); keypadTitle_ = label; keypadLo_ = lo; keypadHi_ = hi; keypadDecimals_ = style.Decimals; focus_ = id; }
        if (committed_ == id) { *value = committedValue_; committed_ = 0; }
        *value = std::clamp(*value, lo, hi);

        if (Visible(row)) {
            const Rect name = oneLine ? Rect{row.left, row.top, minus.left - 8, row.bottom} : Rect{row.left, row.top, number.left - 8, row.top + 26};
            if (note.empty()) Fit(name, label, 13);
            else {
                const float middle = (name.top + name.bottom) / 2;
                if (oneLine) { Text(Rect{name.left, name.top, name.right, middle + 2}, label, 13); Mono(Rect{name.left, middle, name.right, name.bottom}, note, 10.5f, color::Secondary); }
                else {
                    const float used = std::min(TextWidth(label, 13) + 10, (name.right - name.left) * 0.6f);
                    Fit(Rect{name.left, name.top, name.left + used, name.bottom}, label, 13);
                    Fit(Rect{name.left + used, name.top, name.right, name.bottom}, note, 10.5f, color::Secondary, Align::Left, false, Plain(note) ? Font::Mono : Font::Sans);
                }
            }
            const float y = (line.top + line.bottom) / 2, knob = x0 + toUnit(*value) * (x1 - x0);
            const Rect base{x0, y - 2.5f, x1, y + 2.5f};
            Fill(base, color::Raised, 2.5f);
            Frame(base, color::Line2, 2.5f);
            Fill(Rect{x0, y - 2, knob, y + 2}, color::Display, 2);
            if (style.Mark >= lo && style.Mark < hi) { const float m = x0 + toUnit(style.Mark) * (x1 - x0); Fill(Rect{m - 1, y - 9, m + 1, y + 9}, color::Secondary); }
            Circle({knob, y}, track.Held ? 11.0f : 9.0f, color::Display);
            if (focus_ == id) Circle({knob, y}, 3.5f, color::Bg);
            Fill(number, box.Hover ? color::Raised : color::Bg, kRadiusControl);
            Frame(number, color::Line2, kRadiusControl);
            Mono(number, FormatNumber(*value, style.Decimals) + style.Unit, 14, color::Display, Align::Center);
        }
        return *value != old;
    }

    static std::wstring FormatNumber(int value, int decimals)
    {
        wchar_t buffer[32];
        if (decimals == 0) swprintf_s(buffer, L"%d", value);
        else swprintf_s(buffer, L"%.*f", decimals, value / std::pow(10.0, decimals));
        return buffer;
    }

private:
    enum class Gesture { Open, Horizontal, Vertical };
    static constexpr float kSlop = 8, kPadding = 14;

    // One step for a click, and more while it is held.
    int Stepper(uint32_t id, const Rect& r, const wchar_t* text)
    {
        const Press p = Area(id, r);
        int steps = p.Clicked ? 1 : 0;
        if (p.Held && gesture_ == Gesture::Open && event_.What != Event::Kind::Up && now_ - pressTime_ > 0.4) {
            if (!repeated_) { repeated_ = true; repeatAt_ = now_; }
            const double held = now_ - pressTime_;
            const double interval = held > 3 ? 0.008 : held > 1.5 ? 0.02 : 0.06;
            while (repeatAt_ <= now_ && steps < 20) { ++steps; repeatAt_ += interval; }
        }
        if (Visible(r)) {
            if (p.Hover || p.Held) Fill(r, color::Raised, kRadiusControl);
            Frame(r, color::Line2, kRadiusControl);
            Text(r, text, 18, color::Primary, Align::Center);
        }
        return steps;
    }

    void RunKeypad()
    {
        if (keypad_ == 0) return;
        modalPass_ = true;
        Fill(all_, 0x000000, 0, 0.65f);
        const float w = std::min(300.0f, all_.right - 16), h = std::min(396.0f, all_.bottom - 16);
        const Rect box = MakeRect((all_.right - w) / 2, (all_.bottom - h) / 2, w, h);
        Fill(box, color::Surface, kRadiusCard);
        Frame(box, color::Line2, kRadiusCard);
        const Rect in = Inset(box, 14);
        Text(MakeRect(in.left, in.top, in.right - in.left, 20), keypadTitle_, 13, color::Primary);
        Mono(MakeRect(in.left, in.top + 20, in.right - in.left, 18), FormatNumber(keypadLo_, keypadDecimals_) + L" \u2013 " + FormatNumber(keypadHi_, keypadDecimals_), 12, color::Secondary);
        const Rect field = MakeRect(in.left, in.top + 42, in.right - in.left, 44);
        Fill(field, color::Bg, kRadiusControl);
        Frame(field, color::Display, kRadiusControl);
        double number = 0;
        const bool valid = Typed(&number);
        Mono(Inset(field, 8), typed_.empty() ? L"_" : typed_, 24, valid || typed_.empty() ? color::Display : color::SignalText, Align::Right);

        wchar_t key = 0;
        const wchar_t* keys[5][3] = {{L"7", L"8", L"9"}, {L"4", L"5", L"6"}, {L"1", L"2", L"3"}, {keypadDecimals_ ? L"." : keypadLo_ < 0 ? L"\u2212" : L"", L"0", L"\u232B"}, {L"Cancel", L"Max", L"OK"}};
        const float top = field.bottom + 10, rowHeight = (in.bottom - top) / 5;
        for (int r = 0; r < 5; ++r) for (int c = 0; c < 3; ++c) {
            if (!*keys[r][c]) continue;
            const Rect cell = Cell(Rect{in.left, top + static_cast<float>(r) * rowHeight, in.right, top + static_cast<float>(r + 1) * rowHeight - 8}, c, 3);
            if (Button(Id("keypad", r * 3 + c), cell, keys[r][c], r == 4 && c == 2)) key = r == 4 ? static_cast<wchar_t>(L"\x1B" L"M" L"\r"[c]) : r == 3 && c == 2 ? L'\b' : keys[r][c][0];
        }
        if (event_.What == Event::Kind::Char) key = static_cast<wchar_t>(event_.Code);
        if (key == L'\u2212') key = L'-';
        if (key == L'\x1B') { keypad_ = 0; return; }
        if (key == L'M') { typed_ = FormatNumber(keypadHi_, keypadDecimals_); return; }
        if (key == L'\b') { if (!typed_.empty()) typed_.pop_back(); return; }
        if (key == L'\r') {
            if (valid) { committed_ = keypad_; committedValue_ = static_cast<int>(std::lround(number * std::pow(10.0, keypadDecimals_))); }
            if (valid || typed_.empty()) keypad_ = 0;
            return;
        }
        const bool digit = key >= L'0' && key <= L'9';
        const bool point = key == L'.' && keypadDecimals_ && typed_.find(L'.') == std::wstring::npos;
        const bool sign = key == L'-' && keypadLo_ < 0 && typed_.empty();
        if ((digit || point || sign) && typed_.size() < 8) typed_ += key;
    }
    bool Typed(double* number) const
    {
        wchar_t* end = nullptr;
        *number = wcstod(typed_.c_str(), &end);
        const double scale = std::pow(10.0, keypadDecimals_);
        return !typed_.empty() && *end == 0 && *number * scale >= keypadLo_ - 0.001 && *number * scale <= keypadHi_ + 0.001;
    }

    // Most texts stay the same from picture to picture.
    template <class F> float Measured(const std::wstring& text, float size, float width, bool bold, Font font, F measure)
    {
        if (measured_.size() > 2000) measured_.clear();
        std::wstring key = text;
        for (const int part : {static_cast<int>(size * 2), static_cast<int>(width * 2), (bold ? 2 : 0) + (font == Font::Mono ? 1 : 0)}) {
            key += static_cast<wchar_t>(part & 0xFFFF);
            key += static_cast<wchar_t>(part >> 16 & 0xFFFF);
        }
        const auto [at, fresh] = measured_.try_emplace(std::move(key), 0.0f);
        if (fresh) at->second = measure();
        return at->second;
    }
    float MeasureHeight(const std::wstring& text, float size, float width, bool bold)
    {
        IDWriteTextFormat* format = Format(size, Align::Left, bold, true, Font::Sans);
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS m = {};
        if (!format || FAILED(Write->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, std::max(1.0f, width), 10000, &layout)) || FAILED(layout->GetMetrics(&m))) return size * 1.4f;
        return std::ceil(m.height);
    }
    float MeasureWidth(const std::wstring& text, float size, bool bold, Font font)
    {
        IDWriteTextFormat* format = Format(size, Align::Left, bold, false, font);
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS m = {};
        if (!format || FAILED(Write->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, 10000, 100, &layout)) || FAILED(layout->GetMetrics(&m))) return size * 0.6f * static_cast<float>(text.size());
        return std::ceil(m.widthIncludingTrailingWhitespace);
    }
    void Check(const Rect& r, const std::wstring& text, IDWriteTextFormat* format)
    {
        ComPtr<IDWriteTextLayout> layout;
        if (format && SUCCEEDED(Write->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), format, r.right - r.left, r.bottom - r.top, &layout))) Check(r, text, layout.Get());
    }
    void Check(const Rect& r, const std::wstring& text, IDWriteTextLayout* layout)
    {
        DWRITE_TEXT_METRICS m = {};
        if (!Visible(r) || FAILED(layout->GetMetrics(&m))) return;
        const float x = r.left + m.left, y = r.top + m.top;
        Audit->push_back({Rect{x, std::max(y, clip_.top), x + m.width, std::min(y + m.height, clip_.bottom)}, text, m.width > r.right - r.left + 0.75f || (m.lineCount > 1 && m.height > r.bottom - r.top + 1)});
    }

    // Rows over the whole width have moved the cursor.
    void SyncColumns() { if (columns_ > 1 && column_ < 0) for (float& c : bottoms_) c = cursor_; }
    void CloseSection()
    {
        if (cardTop_ < -1e5f) return;
        cursor_ += 10;
        float& height = cards_[page_ * 64 + section_];
        if (std::fabs(height - (cursor_ - cardTop_)) > 0.5f) { height = cursor_ - cardTop_; relayout_ = true; }
        cursor_ += 10;
        left_ -= kPadding;
        right_ += kPadding;
        cardTop_ = -1e6f;
        if (columns_ > 1 && column_ >= 0) bottoms_[column_] = cursor_;
        else if (columns_ > 1) for (float& c : bottoms_) c = cursor_;
    }

    IDWriteTextFormat* Format(float size, Align align, bool bold, bool wrap, Font font)
    {
        const int key = static_cast<int>(size * 2) * 32 + (font == Font::Mono ? 16 : 0) + static_cast<int>(align) * 4 + (bold ? 2 : 0) + (wrap ? 1 : 0);
        ComPtr<IDWriteTextFormat>& format = formats_[key];
        if (!format && Write && SUCCEEDED(Write->CreateTextFormat(font == Font::Mono ? L"Consolas" : L"Segoe UI", nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                                                 DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"ja-jp", &format))) {
            format->SetTextAlignment(align == Align::Left ? DWRITE_TEXT_ALIGNMENT_LEADING : align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
            format->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            format->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
        }
        return format.Get();
    }

    ComPtr<ID2D1SolidColorBrush> brush_;
    ID2D1RenderTarget* brushOwner_ = nullptr;
    std::map<int, ComPtr<IDWriteTextFormat>> formats_;
    std::unordered_map<std::wstring, float> measured_;
    Event event_;
    double now_ = 0, lastTick_ = 0, pressTime_ = 0, moveTime_ = 0, repeatAt_ = 0;
    float x_ = -1e6f, y_ = -1e6f, pressX_ = 0, pressY_ = 0, dragX_ = 0, dragY_ = 0, velocity_ = 0;
    bool down_ = false, touch_ = false, repeated_ = false, modalPass_ = false, relayout_ = false;
    std::map<int, float> cards_;                // heights
    int page_ = 0, section_ = 0;
    float cardTop_ = -1e6f;
    static constexpr int kMaxColumns = 3;
    int columns_ = 1, column_ = -1;
    float bottoms_[kMaxColumns] = {}, gap_ = 10;
    Rect whole_ = {};
    Gesture gesture_ = Gesture::Open;
    uint32_t active_ = 0, focus_ = 0;
    Rect all_ = {}, clip_ = {}, view_ = {};
    float left_ = 0, right_ = 0, cursor_ = 0, contentHeight_ = 0;
    float* scroll_ = nullptr;
    uint32_t keypad_ = 0, committed_ = 0;
    int committedValue_ = 0, keypadLo_ = 0, keypadHi_ = 0, keypadDecimals_ = 0;
    std::wstring typed_, keypadTitle_;

public:
    // The render target was thrown away; a new one may get the same address.
    void ForgetTarget() { brush_.Reset(); brushOwner_ = nullptr; }
};

} // namespace ui
} // namespace epi
