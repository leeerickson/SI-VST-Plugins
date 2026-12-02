// Small NanoVG control kit shared by both plugin UIs: knobs, toggles, buttons, meters.
// Include after "DistrhoUI.hpp".
#pragma once
#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
#include <functional>

namespace uikit {

using DGL_NAMESPACE::Color;
using DGL_NAMESPACE::NanoVG;

struct Theme {
    Color bg      { 22, 24, 30 };
    Color panel   { 32, 35, 44 };
    Color panelHi { 44, 48, 60 };
    Color text    { 220, 224, 232 };
    Color dim     { 130, 136, 150 };
    Color accent  { 64, 196, 255 };
    Color accent2 { 255, 160, 64 };
    Color good    { 90, 220, 120 };
    Color warn    { 255, 90, 80 };
    Color track   { 60, 64, 78 };
};
static const Theme T;

struct Desc { float min, max, def; bool log, toggle; const char* unit; };

enum Kind { kKnob, kToggle, kButton, kVSlider };

struct Control {
    Kind kind;
    uint32_t param;
    float x, y, w, h;      // knob: centre x,y and radius in w ; others: rect
    std::string label;
    Desc d;
    float value;
    Color color;
    bool contains(double px, double py) const {
        if (kind == kKnob) { const double dx = px - x, dy = py - (y + 4); return dx * dx + dy * dy <= (w + 6) * (w + 6); }
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

inline float toNorm(const Desc& d, float v) {
    if (d.log && d.min > 0) return std::log(v / d.min) / std::log(d.max / d.min);
    return (v - d.min) / (d.max - d.min);
}
inline float fromNorm(const Desc& d, float n) {
    n = std::fmin(1.f, std::fmax(0.f, n));
    if (d.log && d.min > 0) return d.min * std::pow(d.max / d.min, n);
    return d.min + n * (d.max - d.min);
}

inline std::string formatValue(const Desc& d, float v) {
    char buf[32];
    const std::string u = d.unit ? d.unit : "";
    if (u == "Hz")      { if (v >= 1000.f) std::snprintf(buf, sizeof buf, "%.1f kHz", v / 1000.f); else std::snprintf(buf, sizeof buf, "%.0f Hz", v); }
    else if (u == "ms") { if (v < 10.f) std::snprintf(buf, sizeof buf, "%.1f ms", v); else std::snprintf(buf, sizeof buf, "%.0f ms", v); }
    else if (u == "dB") std::snprintf(buf, sizeof buf, "%+.1f dB", v);
    else if (u == "dB-") std::snprintf(buf, sizeof buf, "-%.1f dB", v);   // magnitude of a cut
    else if (u == ":1") std::snprintf(buf, sizeof buf, "%.1f:1", v);
    else if (u == "%")  std::snprintf(buf, sizeof buf, "%.0f%%", v);
    else if (u == "s")  std::snprintf(buf, sizeof buf, "%.0f s", v);
    else                std::snprintf(buf, sizeof buf, "%.2f", v);
    return buf;
}

// Owns the controls and implements drawing + mouse handling.
class Surface {
public:
    std::vector<Control> ctrls;
    std::function<void(uint32_t, float)> onSet;     // value changed by user
    std::function<void(uint32_t, bool)>  onEdit;    // gesture begin/end
    std::function<void(uint32_t)>        onButton;  // momentary button clicked

    Control& add(Kind k, uint32_t param, float x, float y, float w, float h, const std::string& label, const Desc& d, Color c = T.accent) {
        ctrls.push_back({ k, param, x, y, w, h, label, d, d.def, c });
        return ctrls.back();
    }
    Control* find(uint32_t param) { for (auto& c : ctrls) if (c.param == param && c.kind != kButton) return &c; return nullptr; }
    bool setValue(uint32_t param, float v) {
        bool any = false;
        for (auto& c : ctrls) if (c.param == param && c.kind != kButton && c.value != v) { c.value = v; any = true; }
        return any;
    }

    void draw(NanoVG& g) {
        for (auto& c : ctrls) {
            switch (c.kind) {
            case kKnob:    drawKnob(g, c); break;
            case kToggle:  drawToggle(g, c); break;
            case kButton:  drawButton(g, c); break;
            case kVSlider: drawVSlider(g, c); break;
            }
        }
    }

    // --- events (return true if handled; caller should repaint) ---
    bool mouse(int button, bool press, double x, double y, uint32_t mods, uint32_t timeMs) {
        if (button != 1) return false;
        if (press) {
            for (size_t i = 0; i < ctrls.size(); ++i) {
                Control& c = ctrls[i];
                if (!c.contains(x, y)) continue;
                if (c.kind == kButton) { if (onButton) onButton(c.param); return true; }
                if (c.kind == kToggle) {
                    const float nv = c.value > 0.5f ? 0.f : 1.f;
                    c.value = nv;
                    if (onEdit) onEdit(c.param, true);
                    if (onSet) onSet(c.param, nv);
                    if (onEdit) onEdit(c.param, false);
                    return true;
                }
                // double click -> default
                const bool dbl = (int)i == lastClick && timeMs - lastClickTime < 350;
                lastClick = (int)i; lastClickTime = timeMs;
                if (dbl || (mods & DGL_NAMESPACE::kModifierControl)) {
                    c.value = c.d.def;
                    if (onEdit) onEdit(c.param, true);
                    if (onSet) onSet(c.param, c.value);
                    if (onEdit) onEdit(c.param, false);
                    return true;
                }
                drag = (int)i; dragY = y; dragNorm = toNorm(c.d, c.value);
                if (c.kind == kVSlider) {   // click-to-position for sliders
                    dragNorm = 1.f - (float)((y - c.y) / c.h);
                    c.value = fromNorm(c.d, dragNorm);
                }
                if (onEdit) onEdit(c.param, true);
                if (c.kind == kVSlider && onSet) onSet(c.param, c.value);
                return true;
            }
            return false;
        }
        if (drag >= 0) {
            if (onEdit) onEdit(ctrls[drag].param, false);
            drag = -1;
            return true;
        }
        return false;
    }

    bool motion(double x, double y, uint32_t mods) {
        (void)x;
        if (drag < 0) return false;
        Control& c = ctrls[drag];
        const double range = c.kind == kVSlider ? c.h : 200.0;
        const double sens = (mods & DGL_NAMESPACE::kModifierShift) ? 0.15 : 1.0;
        dragNorm = (float)std::fmin(1.0, std::fmax(0.0, dragNorm + (dragY - y) / range * sens));
        dragY = y;
        c.value = fromNorm(c.d, dragNorm);
        if (onSet) onSet(c.param, c.value);
        return true;
    }

    bool scroll(double x, double y, double dy, uint32_t mods) {
        for (auto& c : ctrls) {
            if (!c.contains(x, y) || c.kind == kButton || c.kind == kToggle) continue;
            const float step = (mods & DGL_NAMESPACE::kModifierShift) ? 0.005f : 0.03f;
            const float n = std::fmin(1.f, std::fmax(0.f, toNorm(c.d, c.value) + (float)dy * step));
            c.value = fromNorm(c.d, n);
            if (onEdit) onEdit(c.param, true);
            if (onSet) onSet(c.param, c.value);
            if (onEdit) onEdit(c.param, false);
            return true;
        }
        return false;
    }

    // --- drawing helpers usable by the UIs too ---
    static void label(NanoVG& g, float x, float y, const char* s, float size, Color col, int align = NanoVG::ALIGN_CENTER | NanoVG::ALIGN_MIDDLE) {
        g.fontSize(size); g.fillColor(col); g.textAlign(align); g.text(x, y, s, nullptr);
    }
    static void panel(NanoVG& g, float x, float y, float w, float h, const char* title, Color titleCol = T.dim) {
        g.beginPath(); g.roundedRect(x, y, w, h, 8); g.fillColor(T.panel); g.fill();
        if (title && *title) label(g, x + 12, y + 14, title, 12, titleCol, NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
    }
    // vertical meter, v in 0..1, grows from top if fromTop (gain reduction)
    static void meter(NanoVG& g, float x, float y, float w, float h, float v, Color col, bool fromTop) {
        g.beginPath(); g.roundedRect(x, y, w, h, 3); g.fillColor(T.track); g.fill();
        v = std::fmin(1.f, std::fmax(0.f, v));
        if (v <= 0.f) return;
        g.beginPath();
        if (fromTop) g.rect(x, y, w, h * v); else g.rect(x, y + h * (1 - v), w, h * v);
        g.fillColor(col); g.fill();
    }

private:
    int drag = -1;
    double dragY = 0;
    float dragNorm = 0;
    int lastClick = -1;
    uint32_t lastClickTime = 0;

    static void drawKnob(NanoVG& g, const Control& c) {
        const float a0 = 0.75f * 3.14159265f, a1 = 2.25f * 3.14159265f;
        const float n = toNorm(c.d, c.value);
        const float cy = c.y + 4;
        // track
        g.beginPath(); g.arc(c.x, cy, c.w, a0, a1, NanoVG::CW);
        g.strokeColor(T.track); g.strokeWidth(4.f); g.lineCap(NanoVG::ROUND); g.stroke();
        // value arc (bipolar params start at centre)
        const bool bipolar = c.d.min < 0 && c.d.max > 0 && !c.d.log;
        const float an = a0 + (a1 - a0) * n;
        const float az = bipolar ? a0 + (a1 - a0) * toNorm(c.d, 0.f) : a0;
        if (std::fabs(an - az) > 0.01f) {
            g.beginPath(); g.arc(c.x, cy, c.w, std::fmin(an, az), std::fmax(an, az), NanoVG::CW);
            g.strokeColor(c.color); g.strokeWidth(4.f); g.stroke();
        }
        // body + pointer
        g.beginPath(); g.circle(c.x, cy, c.w - 6); g.fillColor(T.panelHi); g.fill();
        g.beginPath();
        g.moveTo(c.x + std::cos(an) * (c.w - 16), cy + std::sin(an) * (c.w - 16));
        g.lineTo(c.x + std::cos(an) * (c.w - 7),  cy + std::sin(an) * (c.w - 7));
        g.strokeColor(T.text); g.strokeWidth(2.5f); g.stroke();
        label(g, c.x, cy - c.w - 10, c.label.c_str(), 11, T.dim);
        label(g, c.x, cy + c.w + 10, formatValue(c.d, c.value).c_str(), 11, T.text);
    }
    static void drawToggle(NanoVG& g, const Control& c) {
        const bool on = c.value > 0.5f;
        g.beginPath(); g.roundedRect(c.x, c.y, c.w, c.h, c.h * 0.5f); g.fillColor(on ? c.color : T.track); g.fill();
        label(g, c.x + c.w * 0.5f, c.y + c.h * 0.5f, c.label.c_str(), 11, on ? T.bg : T.text);
    }
    static void drawButton(NanoVG& g, const Control& c) {
        g.beginPath(); g.roundedRect(c.x, c.y, c.w, c.h, 6); g.fillColor(c.color); g.fill();
        label(g, c.x + c.w * 0.5f, c.y + c.h * 0.5f, c.label.c_str(), 13, T.bg);
    }
    static void drawVSlider(NanoVG& g, const Control& c) {
        const float n = toNorm(c.d, c.value);
        const float cx = c.x + c.w * 0.5f;
        g.beginPath(); g.roundedRect(cx - 2, c.y, 4, c.h, 2); g.fillColor(T.track); g.fill();
        const float zy = c.y + c.h * (1.f - toNorm(c.d, 0.f));
        const float vy = c.y + c.h * (1.f - n);
        g.beginPath(); g.rect(cx - 2, std::fmin(zy, vy), 4, std::fabs(zy - vy)); g.fillColor(c.color); g.fill();
        g.beginPath(); g.roundedRect(c.x + 1, vy - 4, c.w - 2, 8, 3); g.fillColor(T.text); g.fill();
    }
};

} // namespace uikit
