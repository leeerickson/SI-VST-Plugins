// Shared NanoVG control kit for both plugin UIs.
// Visual language: pale studio-hardware faceplate, navy "silkscreen" ink,
// knobs as ink discs inside a ring of printed ticks that light up.
// Include after "DistrhoUI.hpp".
#pragma once
#include <vector>
#include <string>
#include <cmath>
#include <cstdio>
#include <functional>
#include "FontData.hpp"

namespace uikit {

using DGL_NAMESPACE::Color;
using DGL_NAMESPACE::NanoVG;

struct Theme {
    Color plate   { 227, 231, 225 };   // faceplate
    Color well    { 211, 217, 210 };   // recessed areas
    Color wellDeep{ 196, 203, 196 };
    Color ink     { 30, 38, 56 };      // printed text, knob bodies
    Color inkSoft { 107, 115, 133 };   // secondary text
    Color tickOff { 30, 38, 56, 0.16f };
    Color onAir   { 232, 54, 75 };     // anything live / warning
    Color knobHi  { 255, 255, 255, 0.10f };
    Color white   { 250, 251, 249 };
    // band colours, low -> high
    Color band[4] = { Color(122, 62, 157), Color(47, 91, 234), Color(15, 157, 138), Color(201, 150, 0) };
};
static const Theme T;

static const char* const kFontBody = "si-regular";
static const char* const kFontBold = "si-semibold";
static const char* const kFontScriptName = "si-script";

inline void loadFonts(NanoVG& g) {
    if (g.findFont(kFontBody) < 0) g.createFontFromMemory(kFontBody, kFontRegular, (unsigned)kFontRegularSize, false);
    if (g.findFont(kFontBold) < 0) g.createFontFromMemory(kFontBold, kFontSemiBold, (unsigned)kFontSemiBoldSize, false);
    if (g.findFont(kFontScriptName) < 0) g.createFontFromMemory(kFontScriptName, kFontScript, (unsigned)kFontScriptSize, false);
}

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
    std::string hint;      // plain-language one-liner under big knobs
    std::string lo, hi;    // end-of-scale words (e.g. "Darker" / "Brighter")
    int page;              // 0 = always, 1 = simple only, 2 = detailed only
    bool contains(double px, double py) const {
        if (kind == kKnob) { const double dx = px - x, dy = py - y; return dx * dx + dy * dy <= (w + 8) * (w + 8); }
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
    if (u == "Hz")       { if (v >= 1000.f) std::snprintf(buf, sizeof buf, "%.1f kHz", v / 1000.f); else std::snprintf(buf, sizeof buf, "%.0f Hz", v); }
    else if (u == "ms")  { if (v < 10.f) std::snprintf(buf, sizeof buf, "%.1f ms", v); else std::snprintf(buf, sizeof buf, "%.0f ms", v); }
    else if (u == "dB")  std::snprintf(buf, sizeof buf, "%+.1f dB", v);
    else if (u == "dB-") std::snprintf(buf, sizeof buf, "-%.1f dB", v);
    else if (u == ":1")  std::snprintf(buf, sizeof buf, "%.1f : 1", v);
    else if (u == "%")   std::snprintf(buf, sizeof buf, "%.0f%%", v);
    else if (u == "s")   std::snprintf(buf, sizeof buf, "%.0f s", v);
    else if (u == "tilt"){ if (std::fabs(v) < 0.5f) std::snprintf(buf, sizeof buf, "Neutral"); else std::snprintf(buf, sizeof buf, "%s %.0f", v < 0 ? "Darker" : "Brighter", std::fabs(v)); }
    else                 std::snprintf(buf, sizeof buf, "%.2f", v);
    return buf;
}

class Surface {
public:
    std::vector<Control> ctrls;
    int page = 1;   // current page (1 simple, 2 detailed)
    std::function<void(uint32_t, float)> onSet;
    std::function<void(uint32_t, bool)>  onEdit;
    std::function<void(uint32_t)>        onButton;

    Control& add(Kind k, uint32_t param, float x, float y, float w, float h, const std::string& label, const Desc& d, Color c = T.ink, int pg = 0) {
        Control ct{ k, param, x, y, w, h, label, d, d.def, c, "", "", "", pg };
        ctrls.push_back(ct);
        return ctrls.back();
    }
    bool visible(const Control& c) const { return c.page == 0 || c.page == page; }
    Control* find(uint32_t param) { for (auto& c : ctrls) if (c.param == param && c.kind != kButton) return &c; return nullptr; }
    Control* findButton(uint32_t id) { for (auto& c : ctrls) if (c.param == id && c.kind == kButton) return &c; return nullptr; }
    bool setValue(uint32_t param, float v) {
        bool any = false;
        for (auto& c : ctrls) if (c.param == param && c.kind != kButton && c.value != v) { c.value = v; any = true; }
        return any;
    }

    void draw(NanoVG& g) {
        for (size_t i = 0; i < ctrls.size(); ++i) {
            const Control& c = ctrls[i];
            if (!visible(c)) continue;
            const bool hot = (int)i == hover || (int)i == drag;
            switch (c.kind) {
            case kKnob:    drawKnob(g, c, hot); break;
            case kToggle:  drawToggle(g, c, hot); break;
            case kButton:  drawButton(g, c, hot); break;
            case kVSlider: drawVSlider(g, c, hot); break;
            }
        }
    }

    bool mouse(int button, bool press, double x, double y, uint32_t mods, uint32_t timeMs) {
        if (button != 1) return false;
        if (press) {
            for (size_t i = 0; i < ctrls.size(); ++i) {
                Control& c = ctrls[i];
                if (!visible(c) || !c.contains(x, y)) continue;
                if (c.kind == kButton) { if (onButton) onButton(c.param); return true; }
                if (c.kind == kToggle) {
                    const float nv = c.value > 0.5f ? 0.f : 1.f;
                    c.value = nv;
                    if (onEdit) onEdit(c.param, true);
                    if (onSet) onSet(c.param, nv);
                    if (onEdit) onEdit(c.param, false);
                    return true;
                }
                const bool dbl = (int)i == lastClick && timeMs - lastClickTime < 350;
                lastClick = (int)i; lastClickTime = timeMs;
                if (dbl || (mods & DGL_NAMESPACE::kModifierControl)) {   // double-click resets
                    c.value = c.d.def;
                    if (onEdit) onEdit(c.param, true);
                    if (onSet) onSet(c.param, c.value);
                    if (onEdit) onEdit(c.param, false);
                    return true;
                }
                drag = (int)i; dragY = y; dragNorm = toNorm(c.d, c.value);
                if (c.kind == kVSlider) { dragNorm = 1.f - (float)((y - c.y) / c.h); c.value = fromNorm(c.d, dragNorm); }
                if (onEdit) onEdit(c.param, true);
                if (c.kind == kVSlider && onSet) onSet(c.param, c.value);
                return true;
            }
            return false;
        }
        if (drag >= 0) { if (onEdit) onEdit(ctrls[drag].param, false); drag = -1; return true; }
        return false;
    }

    bool motion(double x, double y, uint32_t mods) {
        if (drag < 0) {
            int h = -1;
            for (size_t i = 0; i < ctrls.size(); ++i) if (visible(ctrls[i]) && ctrls[i].contains(x, y)) { h = (int)i; break; }
            if (h != hover) { hover = h; return true; }
            return false;
        }
        Control& c = ctrls[drag];
        const double range = c.kind == kVSlider ? c.h : (c.w > 40 ? 260.0 : 200.0);
        const double sens = (mods & DGL_NAMESPACE::kModifierShift) ? 0.15 : 1.0;
        dragNorm = (float)std::fmin(1.0, std::fmax(0.0, dragNorm + (dragY - y) / range * sens));
        dragY = y;
        c.value = fromNorm(c.d, dragNorm);
        if (onSet) onSet(c.param, c.value);
        return true;
    }

    bool scroll(double x, double y, double dy, uint32_t mods) {
        for (auto& c : ctrls) {
            if (!visible(c) || !c.contains(x, y) || c.kind == kButton || c.kind == kToggle) continue;
            const float step = (mods & DGL_NAMESPACE::kModifierShift) ? 0.005f : 0.03f;
            c.value = fromNorm(c.d, toNorm(c.d, c.value) + (float)dy * step);
            if (onEdit) onEdit(c.param, true);
            if (onSet) onSet(c.param, c.value);
            if (onEdit) onEdit(c.param, false);
            return true;
        }
        return false;
    }

    // ---------- drawing helpers shared with the UIs ----------
    static void text(NanoVG& g, float x, float y, const char* s, float size, Color col, bool bold = false,
                     int align = NanoVG::ALIGN_CENTER | NanoVG::ALIGN_MIDDLE) {
        g.fontFace(bold ? kFontBold : kFontBody); g.fontSize(size); g.fillColor(col); g.textAlign(align); g.text(x, y, s, nullptr);
    }
    static void well(NanoVG& g, float x, float y, float w, float h, float r = 14.f, Color c = T.well) {
        g.beginPath(); g.roundedRect(x, y, w, h, r); g.fillColor(c); g.fill();
        // inner top shadow line: reads as a recess in the plate
        g.beginPath(); g.moveTo(x + r, y + 0.75f); g.lineTo(x + w - r, y + 0.75f);
        g.strokeColor(Color(0, 0, 0, 0.07f)); g.strokeWidth(1.5f); g.stroke();
    }
    // Segmented two-way switch; returns geometry so the UI can hit-test it.
    static void segmented(NanoVG& g, float x, float y, float w, float h, const char* a, const char* b, int sel) {
        g.beginPath(); g.roundedRect(x, y, w, h, h * 0.5f); g.fillColor(T.well); g.fill();
        const float hw = w * 0.5f;
        g.beginPath(); g.roundedRect(x + 2 + (sel ? hw : 0), y + 2, hw - 4, h - 4, (h - 4) * 0.5f); g.fillColor(T.ink); g.fill();
        text(g, x + hw * 0.5f, y + h * 0.5f + 1, a, 13, sel ? T.inkSoft : T.white, true);
        text(g, x + hw * 1.5f, y + h * 0.5f + 1, b, 13, sel ? T.white : T.inkSoft, true);
    }

    // "By StreamingIdiot.com" in chrome script on a dark nameplate.
    // NanoVG can't gradient-fill text, so the chrome is built from layers:
    // drop shadow, a bright upper half, a darker "horizon" band and a lower half.
    static void chromeBadge(NanoVG& g, float x, float y, float w, float h) {
        // plate with a brushed-metal edge
        g.beginPath(); g.roundedRect(x, y + 2, w, h, 9); g.fillColor(Color(0, 0, 0, 0.18f)); g.fill();
        g.beginPath(); g.roundedRect(x, y, w, h, 9); g.fillColor(Color(18, 20, 26)); g.fill();
        g.beginPath(); g.roundedRect(x + 1, y + 1, w - 2, h - 2, 8);
        g.strokePaint(g.linearGradient(x, y, x, y + h, Color(205, 210, 216), Color(92, 98, 108)));
        g.strokeWidth(1.6f); g.stroke();

        const char* s = "By StreamingIdiot.com";
        const float size = h * 0.80f, cx = x + w * 0.5f, cy = y + h * 0.5f + 1.f;
        g.fontFace(kFontScriptName); g.fontSize(size);
        g.textAlign(NanoVG::ALIGN_CENTER | NanoVG::ALIGN_MIDDLE);
        auto layer = [&](float dx, float dy, Color c) { g.fillColor(c); g.text(cx + dx, cy + dy, s, nullptr); };
        layer(1.2f, 1.8f, Color(0, 0, 0, 0.85f));                  // shadow
        layer(-0.6f, -0.7f, Color(255, 255, 255, 0.55f));          // edge highlight
        const float top = cy - size * 0.55f, mid = cy + size * 0.02f, band = size * 0.10f;
        g.scissor(x, y, w, mid - y);                 layer(0, 0, Color(248, 250, 252));   // sky
        g.scissor(x, mid, w, band);                  layer(0, 0, Color(96, 102, 114));    // horizon
        g.scissor(x, mid + band, w, y + h - (mid + band)); layer(0, 0, Color(196, 201, 208)); // ground
        g.resetScissor();
        (void)top;
    }

private:
    int drag = -1, hover = -1;
    double dragY = 0;
    float dragNorm = 0;
    int lastClick = -1;
    uint32_t lastClickTime = 0;

    static void drawKnob(NanoVG& g, const Control& c, bool hot) {
        const float PI = 3.14159265f;
        const float a0 = 0.75f * PI, a1 = 2.25f * PI;
        const bool big = c.w >= 40.f;
        const int nTicks = big ? 41 : 25;
        const float n = toNorm(c.d, c.value);
        const bool bipolar = c.d.min < 0 && c.d.max > 0 && !c.d.log;
        const float zn = bipolar ? toNorm(c.d, 0.f) : 0.f;
        const float rIn = c.w + (big ? 7.f : 5.f), rOut = c.w + (big ? 15.f : 10.f);

        // printed tick ring
        for (int t = 0; t < nTicks; ++t) {
            const float tn = t / float(nTicks - 1);
            const float a = a0 + (a1 - a0) * tn;
            const bool lit = bipolar ? ((tn >= std::fmin(zn, n) - 1e-4f) && (tn <= std::fmax(zn, n) + 1e-4f))
                                     : (tn <= n + 1e-4f && n > 0.002f);
            const bool major = (t % ((nTicks - 1) / 4)) == 0;
            const float ro = major ? rOut + 3 : rOut;
            g.beginPath();
            g.moveTo(c.x + std::cos(a) * rIn, c.y + std::sin(a) * rIn);
            g.lineTo(c.x + std::cos(a) * ro,  c.y + std::sin(a) * ro);
            g.strokeColor(lit ? c.color : T.tickOff);
            g.strokeWidth(big ? 2.6f : 2.0f); g.lineCap(NanoVG::ROUND); g.stroke();
        }
        // ink disc with a soft top highlight
        g.beginPath(); g.circle(c.x, c.y + (big ? 3.f : 2.f), c.w); g.fillColor(Color(0, 0, 0, 0.10f)); g.fill();   // drop
        g.beginPath(); g.circle(c.x, c.y, c.w); g.fillColor(T.ink); g.fill();
        g.beginPath(); g.circle(c.x, c.y - c.w * 0.18f, c.w * 0.78f); g.fillColor(T.knobHi); g.fill();
        // notch
        const float an = a0 + (a1 - a0) * n;
        g.beginPath();
        g.moveTo(c.x + std::cos(an) * c.w * 0.35f, c.y + std::sin(an) * c.w * 0.35f);
        g.lineTo(c.x + std::cos(an) * c.w * 0.86f, c.y + std::sin(an) * c.w * 0.86f);
        g.strokeColor(T.white); g.strokeWidth(big ? 4.f : 2.6f); g.lineCap(NanoVG::ROUND); g.stroke();

        if (big) {
            // value lives inside the disc while you touch it, the name below
            if (hot) text(g, c.x, c.y + 1, formatValue(c.d, c.value).c_str(), 14, T.white, true);
            text(g, c.x, c.y + rOut + 22, c.label.c_str(), 19, T.ink, true);
            text(g, c.x, c.y + rOut + 42, hot ? formatValue(c.d, c.value).c_str() : c.hint.c_str(), 13, T.inkSoft);
            if (!c.lo.empty()) {
                text(g, c.x - rOut + 2, c.y + rOut + 2, c.lo.c_str(), 11, T.inkSoft, false, NanoVG::ALIGN_CENTER | NanoVG::ALIGN_TOP);
                text(g, c.x + rOut - 2, c.y + rOut + 2, c.hi.c_str(), 11, T.inkSoft, false, NanoVG::ALIGN_CENTER | NanoVG::ALIGN_TOP);
            }
        } else {
            text(g, c.x, c.y + rOut + 13, c.label.c_str(), 12, T.ink, true);
            text(g, c.x, c.y + rOut + 28, formatValue(c.d, c.value).c_str(), 12, hot ? T.ink : T.inkSoft);
        }
    }
    static void drawToggle(NanoVG& g, const Control& c, bool hot) {
        const bool on = c.value > 0.5f;
        // switch track + thumb, label to the right
        const float tw = 38.f, th = 22.f, ty = c.y + (c.h - th) * 0.5f;
        g.beginPath(); g.roundedRect(c.x, ty, tw, th, th * 0.5f); g.fillColor(on ? c.color : T.wellDeep); g.fill();
        g.beginPath(); g.circle(on ? c.x + tw - th * 0.5f : c.x + th * 0.5f, ty + th * 0.5f, th * 0.5f - 3); g.fillColor(T.white); g.fill();
        text(g, c.x + tw + 10, c.y + c.h * 0.5f + 1, c.label.c_str(), 14, hot ? T.ink : T.ink, true, NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
    }
    static void drawButton(NanoVG& g, const Control& c, bool hot) {
        g.beginPath(); g.roundedRect(c.x, c.y + 2, c.w, c.h, c.h * 0.5f); g.fillColor(Color(0, 0, 0, 0.12f)); g.fill();
        g.beginPath(); g.roundedRect(c.x, c.y, c.w, c.h, c.h * 0.5f);
        g.fillColor(hot ? Color(c.color, T.white, 0.12f) : c.color); g.fill();
        text(g, c.x + c.w * 0.5f, c.y + c.h * 0.5f + 1, c.label.c_str(), c.h > 34 ? 17 : 14, T.white, true);
    }
    static void drawVSlider(NanoVG& g, const Control& c, bool hot) {
        const float n = toNorm(c.d, c.value);
        const float cx = c.x + c.w * 0.5f;
        g.beginPath(); g.roundedRect(cx - 2, c.y, 4, c.h, 2); g.fillColor(T.tickOff); g.fill();
        const float zy = c.y + c.h * (1.f - toNorm(c.d, 0.f));
        const float vy = c.y + c.h * (1.f - n);
        g.beginPath(); g.roundedRect(cx - 2, std::fmin(zy, vy), 4, std::fmax(1.f, std::fabs(zy - vy)), 2); g.fillColor(c.color); g.fill();
        g.beginPath(); g.roundedRect(c.x, vy - 5, c.w, 10, 5); g.fillColor(hot ? c.color : T.ink); g.fill();
    }
};

} // namespace uikit
