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
#include "LogoData.hpp"

namespace uikit {

using DGL_NAMESPACE::Color;
using DGL_NAMESPACE::NanoVG;

// StreamingIdiot dark theme: indigo night with neon accents taken from the logo.
// Each plugin sets its own signature colour (accent / accent2) before building its controls.
struct Theme {
    Color plate   { 40, 37, 76 };      // background
    Color well    { 55, 51, 102 };     // panels
    Color wellDeep{ 70, 65, 126 };     // inset tracks, quiet controls
    Color ink     { 241, 238, 255 };   // text
    Color inkSoft { 190, 186, 226 };   // secondary text
    Color tickOff { 255, 255, 255, 0.20f };
    Color onAir   { 255, 77, 106 };    // anything live / warning
    Color knob    { 80, 73, 146 };     // knob bodies
    Color knobHi  { 255, 255, 255, 0.08f };
    Color white   { 255, 255, 255 };
    Color quiet   { 88, 81, 158 };     // secondary buttons
    // band colours, low -> high (neon versions of the logo palette)
    Color band[4] = { Color(178, 102, 255), Color(77, 124, 255), Color(34, 211, 176), Color(255, 194, 61) };
    // per-plugin signature colour (defaults: logo orange -> magenta)
    Color accent  { 255, 138, 61 };
    Color accent2 { 226, 62, 160 };
};
static Theme T;   // one per plugin UI; set T.accent / T.accent2 in the UI constructor

inline Color withAlpha(Color c, float a) { c.alpha = a; return c; }
inline Color lighter(const Color& c, float t) { return Color(c, Color(255, 255, 255), t); }
inline Color darker(const Color& c, float t)  { return Color(c, Color(0, 0, 0), t); }

// soft blurred shadow under a rounded rectangle
inline void softShadow(NanoVG& g, float x, float y, float w, float h, float r, float blur, float dy, float alpha) {
    g.beginPath(); g.rect(x - blur * 2, y - blur * 2 + dy, w + blur * 4, h + blur * 4);
    g.fillPaint(g.boxGradient(x, y + dy, w, h, r, blur, Color(0, 0, 0, alpha), Color(0, 0, 0, 0.f)));
    g.fill();
}

// Background wash: diagonal indigo gradient, lit by the plugin's own colour from the top right
// and a fainter glow of its second colour from the bottom left.
inline void background(NanoVG& g, float W, float H) {
    g.beginPath(); g.rect(0, 0, W, H);
    g.fillPaint(g.linearGradient(0, 0, W * 0.6f, H, lighter(T.plate, 0.04f), darker(T.plate, 0.30f))); g.fill();
    const float R = std::max(W, H);
    g.beginPath(); g.rect(0, 0, W, H);
    g.fillPaint(g.radialGradient(W * 0.95f, -H * 0.10f, 0.f, R * 0.70f,
                                 withAlpha(T.accent, 0.34f),
                                 withAlpha(T.accent, 0.f))); g.fill();
    g.beginPath(); g.rect(0, 0, W, H);
    g.fillPaint(g.radialGradient(W * 0.02f, H * 1.08f, 0.f, R * 0.6f,
                                 withAlpha(T.accent2, 0.20f),
                                 withAlpha(T.accent2, 0.f))); g.fill();
}

// readable text colour on top of a filled colour
inline Color textOn(const Color& c) {
    const float lum = 0.2126f * c.red + 0.7152f * c.green + 0.0722f * c.blue;
    return lum > 0.58f ? Color(20, 18, 43) : Color(255, 255, 255);
}

static const char* const kFontBody = "si-regular";
static const char* const kFontBold = "si-semibold";

inline void loadFonts(NanoVG& g) {
    if (g.findFont(kFontBody) < 0) g.createFontFromMemory(kFontBody, kFontRegular, (unsigned)kFontRegularSize, false);
    if (g.findFont(kFontBold) < 0) g.createFontFromMemory(kFontBold, kFontSemiBold, (unsigned)kFontSemiBoldSize, false);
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

// a UI can point this at a list of names for knobs whose unit is "enum" (value = index)
static const char* const* gEnumNames = nullptr;
static int gEnumCount = 0;

inline std::string formatValue(const Desc& d, float v) {
    char buf[32];
    const std::string u = d.unit ? d.unit : "";
    if (u == "enum" && gEnumNames) {
        const int i = (int)std::lround(v);
        return gEnumNames[i < 0 ? 0 : (i >= gEnumCount ? gEnumCount - 1 : i)];
    }
    if (u == "Hz")       { if (v >= 1000.f) std::snprintf(buf, sizeof buf, "%.1f kHz", v / 1000.f); else std::snprintf(buf, sizeof buf, "%.0f Hz", v); }
    else if (u == "ms")  { if (v < 10.f) std::snprintf(buf, sizeof buf, "%.1f ms", v); else std::snprintf(buf, sizeof buf, "%.0f ms", v); }
    else if (u == "dB")  std::snprintf(buf, sizeof buf, "%+.1f dB", v);
    else if (u == "dB-") std::snprintf(buf, sizeof buf, "-%.1f dB", v);
    else if (u == ":1")  std::snprintf(buf, sizeof buf, "%.1f : 1", v);
    else if (u == "%")   std::snprintf(buf, sizeof buf, "%.0f%%", v);
    else if (u == "s")   std::snprintf(buf, sizeof buf, "%.0f s", v);
    else if (u == "sec") std::snprintf(buf, sizeof buf, v < 10.f ? "%.1f s" : "%.0f s", v);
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
        if (!s || !s[0]) return;
        g.fontFace(bold ? kFontBold : kFontBody); g.fontSize(size); g.fillColor(col); g.textAlign(align); g.text(x, y, s, nullptr);
    }
    // Raised panel: soft drop shadow, top-lit body, light top edge, darker bottom edge.
    static void well(NanoVG& g, float x, float y, float w, float h, float r = 14.f, Color c = T.well) {
        softShadow(g, x, y, w, h, r, 16.f, 8.f, 0.45f);
        g.beginPath(); g.roundedRect(x, y, w, h, r);
        g.fillPaint(g.linearGradient(x, y, x, y + h, lighter(c, 0.07f), darker(c, 0.10f))); g.fill();
        // bevel: light along the top, dark along the bottom
        g.beginPath(); g.roundedRect(x + 0.5f, y + 0.5f, w - 1, h - 1, r);
        g.strokePaint(g.linearGradient(x, y, x, y + h, Color(255, 255, 255, 0.16f), Color(0, 0, 0, 0.30f)));
        g.strokeWidth(1.f); g.stroke();
        cornerSheen(g, x, y, w, h, r);
    }
    // Metal sheen on a panel's top-left corner: light catching a machined edge. A bright line
    // follows the corner's curve and fades out along the top and left edges, over a soft glow.
    static void cornerSheen(NanoVG& g, float x, float y, float w, float h, float r) {
        const float cx = x + r, cy = y + r;
        const float runTop = std::fmin(w * 0.42f, 210.f), runSide = std::fmin(h * 0.36f, 130.f);
        // soft glow tucked into the corner
        g.save(); g.intersectScissor(x, y, w, h);
        g.beginPath(); g.rect(x, y, runTop + r, runSide + r);
        g.fillPaint(g.radialGradient(x + r * 0.45f, y + r * 0.45f, 0.f, r * 3.4f, Color(255, 255, 255, 0.20f), Color(255, 255, 255, 0.f))); g.fill();
        g.restore();
        // the bright edge: corner arc at full strength, tails fading along each edge
        g.lineCap(NanoVG::ROUND);
        for (int pass = 0; pass < 2; ++pass) {
            const float sw = pass == 0 ? 4.5f : 1.6f, a = pass == 0 ? 0.30f : 1.0f, in = 0.6f + sw * 0.5f;
            g.beginPath(); g.arc(cx, cy, r - in, 3.14159f * 1.08f, 3.14159f * 1.42f, NanoVG::CW);
            g.strokeColor(Color(255, 255, 255, a)); g.strokeWidth(sw); g.stroke();
            g.beginPath(); g.moveTo(cx, y + in); g.lineTo(cx + runTop, y + in);
            g.strokePaint(g.linearGradient(cx, y, cx + runTop, y, Color(255, 255, 255, a), Color(255, 255, 255, 0.f)));
            g.strokeWidth(sw); g.stroke();
            g.beginPath(); g.moveTo(x + in, cy); g.lineTo(x + in, cy + runSide);
            g.strokePaint(g.linearGradient(x, cy, x, cy + runSide, Color(255, 255, 255, a * 0.7f), Color(255, 255, 255, 0.f)));
            g.strokeWidth(sw); g.stroke();
            // join the arc to both tails
            g.beginPath(); g.arc(cx, cy, r - in, 3.14159f * 1.42f, 3.14159f * 1.5f, NanoVG::CW);
            g.strokeColor(Color(255, 255, 255, a)); g.strokeWidth(sw); g.stroke();
            g.beginPath(); g.arc(cx, cy, r - in, 3.14159f * 1.0f, 3.14159f * 1.08f, NanoVG::CW);
            g.strokeColor(Color(255, 255, 255, a * 0.85f)); g.strokeWidth(sw); g.stroke();
        }
    }
    // Inset (carved) area: for tracks and pickers
    static void inset(NanoVG& g, float x, float y, float w, float h, float r, Color c = T.wellDeep) {
        g.beginPath(); g.roundedRect(x, y, w, h, r); g.fillColor(darker(c, 0.18f)); g.fill();
        g.beginPath(); g.roundedRect(x, y, w, h, r);
        g.fillPaint(g.boxGradient(x, y + 2, w, h, r, 4.f, Color(0, 0, 0, 0.f), Color(0, 0, 0, 0.35f))); g.fill();
        g.beginPath(); g.roundedRect(x + 0.5f, y + 0.5f, w - 1, h - 1, r);
        g.strokePaint(g.linearGradient(x, y, x, y + h, Color(0, 0, 0, 0.30f), Color(255, 255, 255, 0.10f)));
        g.strokeWidth(1.f); g.stroke();
    }
    // Raised pill (selected segment, button face)
    static void raised(NanoVG& g, float x, float y, float w, float h, float r, Color c, bool hot = false) {
        softShadow(g, x, y, w, h, r, 6.f, 3.f, 0.45f);
        const Color base = hot ? lighter(c, 0.08f) : c;
        g.beginPath(); g.roundedRect(x, y, w, h, r);
        g.fillPaint(g.linearGradient(x, y, x, y + h, lighter(base, 0.16f), darker(base, 0.12f))); g.fill();
        g.beginPath(); g.roundedRect(x + 0.5f, y + 0.5f, w - 1, h - 1, r);
        g.strokePaint(g.linearGradient(x, y, x, y + h, Color(255, 255, 255, 0.35f), Color(0, 0, 0, 0.25f)));
        g.strokeWidth(1.f); g.stroke();
    }
    // Segmented two-way switch; returns geometry so the UI can hit-test it.
    static void segmented(NanoVG& g, float x, float y, float w, float h, const char* a, const char* b, int sel) {
        inset(g, x, y, w, h, h * 0.5f, T.well);
        const float hw = w * 0.5f;
        raised(g, x + 3 + (sel ? hw : 0), y + 3, hw - 6, h - 6, (h - 6) * 0.5f, T.accent);
        text(g, x + hw * 0.5f, y + h * 0.5f + 1, a, 13, sel ? T.inkSoft : textOn(T.accent), true);
        text(g, x + hw * 1.5f, y + h * 0.5f + 1, b, 13, sel ? textOn(T.accent) : T.inkSoft, true);
    }

private:
    int drag = -1, hover = -1;
    double dragY = 0;
    float dragNorm = 0;
    int lastClick = -1;
    uint32_t lastClickTime = 0;

    // Clean knob: thin track arc, coloured value arc, flat disc with a pointer.
    // Big knobs show their one-line explanation only while you hover them.
    static void drawKnob(NanoVG& g, const Control& c, bool hot) {
        const float PI = 3.14159265f;
        const float a0 = 0.75f * PI, a1 = 2.25f * PI;
        const bool big = c.w >= 30.f;
        const float n = toNorm(c.d, c.value);
        const bool bipolar = c.d.min < 0 && c.d.max > 0 && !c.d.log;
        const float zn = bipolar ? toNorm(c.d, 0.f) : 0.f;
        const float ra = c.w + (big ? 10.f : 7.f);           // arc radius
        const float sw = big ? 4.f : 3.f;

        // carved groove the value arc runs in: dark channel with a light lower lip
        g.beginPath(); g.arc(c.x, c.y + 1, ra, a0, a1, NanoVG::CW);
        g.strokeColor(Color(255, 255, 255, 0.08f)); g.strokeWidth(sw + 2.f); g.lineCap(NanoVG::ROUND); g.stroke();
        g.beginPath(); g.arc(c.x, c.y, ra, a0, a1, NanoVG::CW);
        g.strokeColor(Color(0, 0, 0, 0.30f)); g.strokeWidth(sw + 2.f); g.lineCap(NanoVG::ROUND); g.stroke();
        const float an = a0 + (a1 - a0) * n, az = a0 + (a1 - a0) * zn;
        if (std::fabs(an - az) > 0.01f) {
            g.beginPath(); g.arc(c.x, c.y, ra, std::fmin(an, az), std::fmax(an, az), NanoVG::CW);
            g.strokeColor(c.color); g.strokeWidth(sw); g.lineCap(NanoVG::ROUND); g.stroke();
            // a little light on the lit arc
            g.beginPath(); g.arc(c.x, c.y - 0.6f, ra, std::fmin(an, az), std::fmax(an, az), NanoVG::CW);
            g.strokeColor(Color(255, 255, 255, 0.25f)); g.strokeWidth(1.f); g.stroke();
        }

        // sculpted knob: shadow, domed body lit from the upper left, bevelled rim, cap
        const float r = c.w;
        g.beginPath(); g.circle(c.x, c.y, r + 8.f);
        g.fillPaint(g.radialGradient(c.x + r * 0.06f, c.y + r * 0.16f, r * 0.90f, r * 1.18f, Color(0, 0, 0, 0.38f), Color(0, 0, 0, 0.f))); g.fill();
        const Color body = hot ? lighter(T.knob, 0.06f) : T.knob;
        g.beginPath(); g.circle(c.x, c.y, r);
        g.fillPaint(g.radialGradient(c.x - r * 0.35f, c.y - r * 0.45f, r * 0.10f, r * 1.25f, lighter(body, 0.26f), darker(body, 0.30f))); g.fill();
        g.beginPath(); g.circle(c.x, c.y, r - 0.75f);
        g.strokePaint(g.linearGradient(c.x, c.y - r, c.x, c.y + r, Color(255, 255, 255, 0.38f), Color(0, 0, 0, 0.45f)));
        g.strokeWidth(1.5f); g.stroke();
        const float rc = r * 0.68f;   // cap: slightly recessed centre
        g.beginPath(); g.circle(c.x, c.y, rc);
        g.fillPaint(g.linearGradient(c.x, c.y - rc, c.x, c.y + rc, darker(body, 0.10f), lighter(body, 0.10f))); g.fill();
        g.beginPath(); g.circle(c.x, c.y, rc);
        g.strokePaint(g.linearGradient(c.x, c.y - rc, c.x, c.y + rc, Color(0, 0, 0, 0.30f), Color(255, 255, 255, 0.18f)));
        g.strokeWidth(1.f); g.stroke();
        // pointer with a hairline shadow
        for (int pass = 0; pass < 2; ++pass) {
            const float off = pass == 0 ? 1.2f : 0.f;
            g.beginPath();
            g.moveTo(c.x + std::cos(an) * r * 0.30f, c.y + std::sin(an) * r * 0.30f + off);
            g.lineTo(c.x + std::cos(an) * r * 0.84f, c.y + std::sin(an) * r * 0.84f + off);
            g.strokeColor(pass == 0 ? Color(0, 0, 0, 0.45f) : T.white); g.strokeWidth(big ? 3.5f : 2.5f); g.lineCap(NanoVG::ROUND); g.stroke();
        }

        if (big) {
            if (hot) text(g, c.x, c.y + 1, formatValue(c.d, c.value).c_str(), 14, T.white, true);
            text(g, c.x, c.y + ra + 24, c.label.c_str(), 18, T.ink, true);
            if (hot) {
                text(g, c.x, c.y + ra + 44, c.hint.c_str(), 12, T.inkSoft);
                if (!c.lo.empty()) {
                    text(g, c.x - ra + 4, c.y + ra + 2, c.lo.c_str(), 11, T.inkSoft, false, NanoVG::ALIGN_CENTER | NanoVG::ALIGN_TOP);
                    text(g, c.x + ra - 4, c.y + ra + 2, c.hi.c_str(), 11, T.inkSoft, false, NanoVG::ALIGN_CENTER | NanoVG::ALIGN_TOP);
                }
            }
        } else {
            text(g, c.x, c.y + ra + 14, c.label.c_str(), 12, T.ink, true);
            text(g, c.x, c.y + ra + 29, formatValue(c.d, c.value).c_str(), 12, hot ? T.ink : T.inkSoft);
        }
    }
    static void drawToggle(NanoVG& g, const Control& c, bool hot) {
        const bool on = c.value > 0.5f;
        // switch track + thumb, label to the right
        const float tw = 38.f, th = 22.f, ty = c.y + (c.h - th) * 0.5f;
        inset(g, c.x, ty, tw, th, th * 0.5f, on ? c.color : T.wellDeep);
        if (on) { g.beginPath(); g.roundedRect(c.x + 1, ty + 1, tw - 2, th - 2, th * 0.5f - 1); g.fillColor(withAlpha(c.color, 0.65f)); g.fill(); }
        const float tx = on ? c.x + tw - th * 0.5f : c.x + th * 0.5f, tyc = ty + th * 0.5f, tr = th * 0.5f - 3;
        g.beginPath(); g.circle(tx, tyc + 2, tr + 2); g.fillPaint(g.radialGradient(tx, tyc + 2, tr * 0.6f, tr + 3, Color(0, 0, 0, 0.45f), Color(0, 0, 0, 0.f))); g.fill();
        g.beginPath(); g.circle(tx, tyc, tr); g.fillPaint(g.linearGradient(tx, tyc - tr, tx, tyc + tr, Color(255, 255, 255), Color(206, 202, 230))); g.fill();
        text(g, c.x + tw + 10, c.y + c.h * 0.5f + 1, c.label.c_str(), 14, hot ? T.ink : T.ink, true, NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
    }
    static void drawButton(NanoVG& g, const Control& c, bool hot) {
        raised(g, c.x, c.y, c.w, c.h, c.h * 0.5f, c.color, hot);
        const Color tc = textOn(c.color);
        if (tc.red > 0.5f) text(g, c.x + c.w * 0.5f, c.y + c.h * 0.5f + 2, c.label.c_str(), c.h > 34 ? 17 : 14, Color(0, 0, 0, 0.30f), true);
        text(g, c.x + c.w * 0.5f, c.y + c.h * 0.5f + 1, c.label.c_str(), c.h > 34 ? 17 : 14, tc, true);
    }
    static void drawVSlider(NanoVG& g, const Control& c, bool hot) {
        const float n = toNorm(c.d, c.value);
        const float cx = c.x + c.w * 0.5f;
        inset(g, cx - 3, c.y, 6, c.h, 3, T.well);
        const float zy = c.y + c.h * (1.f - toNorm(c.d, 0.f));
        const float vy = c.y + c.h * (1.f - n);
        g.beginPath(); g.roundedRect(cx - 2, std::fmin(zy, vy), 4, std::fmax(1.f, std::fabs(zy - vy)), 2); g.fillColor(c.color); g.fill();
        raised(g, c.x, vy - 5, c.w, 10, 5, hot ? c.color : Color(214, 210, 240), hot);
    }
};

// Plugin name in white on a rounded badge filled with the logo's gradient
// (orange -> magenta -> purple). NanoVG gradients have two stops, so the badge is
// filled in two halves that meet at magenta. Returns the badge width.
inline float titleBadge(NanoVG& g, float x, float cy, const char* name, float h = 34.f) {
    g.fontFace(kFontBold); g.fontSize(h * 0.58f);
    DGL_NAMESPACE::Rectangle<float> r;
    g.textBounds(0, 0, name, nullptr, r);
    const float pad = h * 0.5f, w = r.getWidth() + pad * 2.f, y = cy - h * 0.5f, mid = x + w * 0.5f;
    // the plugin's signature gradient: accent -> mix -> accent2
    const Color orange = T.accent, purple = T.accent2, magenta(T.accent, T.accent2, 0.5f);
    softShadow(g, x, y, w, h, h * 0.5f, 10.f, 5.f, 0.50f);
    g.scissor(x, y, mid - x + 1.5f, h);   // halves overlap so no seam shows
    g.beginPath(); g.roundedRect(x, y, w, h, h * 0.5f); g.fillPaint(g.linearGradient(x, y, mid, y, orange, magenta)); g.fill();
    g.scissor(mid - 0.5f, y, x + w - mid + 0.5f, h);
    g.beginPath(); g.roundedRect(x, y, w, h, h * 0.5f); g.fillPaint(g.linearGradient(mid, y, x + w, y, magenta, purple)); g.fill();
    g.resetScissor();
    // gloss on the upper half, bevel edge
    g.beginPath(); g.roundedRect(x + 2, y + 2, w - 4, h * 0.46f, h * 0.23f);
    g.fillPaint(g.linearGradient(x, y, x, y + h * 0.5f, Color(255, 255, 255, 0.30f), Color(255, 255, 255, 0.02f))); g.fill();
    g.beginPath(); g.roundedRect(x + 0.5f, y + 0.5f, w - 1, h - 1, h * 0.5f);
    g.strokePaint(g.linearGradient(x, y, x, y + h, Color(255, 255, 255, 0.45f), Color(0, 0, 0, 0.30f))); g.strokeWidth(1.f); g.stroke();
    g.fontFace(kFontBold); g.fontSize(h * 0.58f); g.textAlign(NanoVG::ALIGN_CENTER | NanoVG::ALIGN_MIDDLE);
    const Color tc = textOn(magenta);
    g.fillColor(Color(0, 0, 0, 0.35f)); g.text(x + w * 0.5f, cy + 2.2f, name, nullptr);   // embossed: dark below
    g.fillColor(tc); g.text(x + w * 0.5f, cy + 1, name, nullptr);
    return w;
}

// Preset pulldown: a button showing the current preset, and a list that drops over the UI.
// A preset lists only the values it changes; everything else goes back to its default.
struct Preset { const char* name; const char* about; std::vector<std::pair<uint32_t, float>> v; };

class PresetMenu {
public:
    std::vector<Preset> list;
    int current = -1;      // -1 = the knobs don't match any preset ("Custom")
    bool open = false;
    float x = 0, y = 0, w = 220, h = 36, listW = 380;
    bool alignRight = false;   // open the list leftwards from the button's right edge
    const char* label = "Preset";
    float nameX = 66.f;        // where the chosen name starts, after the label
    static constexpr float kItem = 34.f;
    float listX() const { return alignRight ? x + w - listW : x; }

    void place(float X, float Y, float W, float H, float LW) { x = X; y = Y; w = W; h = H; listW = LW; }

    // value a preset gives parameter p (its own value, else defaultValue)
    static float valueFor(const Preset& pr, uint32_t p, float defaultValue) {
        for (auto& kv : pr.v) if (kv.first == p) return kv.second;
        return defaultValue;
    }
    // which preset the current values match, if any (vals/defs indexed by parameter)
    void match(const float* vals, const float* defs, const bool* settable, uint32_t count) {
        current = -1;
        for (size_t i = 0; i < list.size() && current < 0; ++i) {
            bool ok = true;
            for (uint32_t p = 0; p < count && ok; ++p) {
                if (!settable[p]) continue;
                const float want = valueFor(list[i], p, defs[p]);
                ok = std::fabs(vals[p] - want) <= 1e-3f * std::fmax(1.f, std::fabs(want));
            }
            if (ok) current = (int)i;
        }
    }

    void draw(NanoVG& g) const {
        Surface::inset(g, x, y, w, h, h * 0.5f, T.well);
        Surface::text(g, x + 18, y + h * 0.5f + 1, label, 11, T.inkSoft, true, NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
        const char* name = current >= 0 ? list[current].name : "Custom";
        g.save(); g.scissor(x + nameX, y, w - nameX - 30, h);
        Surface::text(g, x + nameX + 2, y + h * 0.5f + 1, name, 14, T.ink, true, NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
        g.restore();
        const float cx = x + w - 20, cy = y + h * 0.5f + (open ? -1.5f : 1.5f), d = open ? -1.f : 1.f;
        g.beginPath(); g.moveTo(cx - 5, cy - 2.5f * d); g.lineTo(cx, cy + 2.5f * d); g.lineTo(cx + 5, cy - 2.5f * d);
        g.strokeColor(T.accent); g.strokeWidth(2.f); g.lineCap(NanoVG::ROUND); g.lineJoin(NanoVG::ROUND); g.stroke();
    }

    // draw last, on top of everything else
    void drawList(NanoVG& g) const {
        if (!open) return;
        const float lx = listX(), ly = y + h + 6, lh = kItem * list.size() + 12;
        softShadow(g, lx, ly, listW, lh, 14.f, 18.f, 10.f, 0.6f);
        g.beginPath(); g.roundedRect(lx, ly, listW, lh, 14.f);
        g.fillPaint(g.linearGradient(lx, ly, lx, ly + lh, lighter(T.wellDeep, 0.04f), darker(T.wellDeep, 0.12f))); g.fill();
        g.beginPath(); g.roundedRect(lx + 0.5f, ly + 0.5f, listW - 1, lh - 1, 14.f);
        g.strokePaint(g.linearGradient(lx, ly, lx, ly + lh, Color(255, 255, 255, 0.22f), Color(0, 0, 0, 0.35f))); g.strokeWidth(1.f); g.stroke();
        for (size_t i = 0; i < list.size(); ++i) {
            const float iy = ly + 6 + kItem * i;
            const bool sel = (int)i == current, hot = (int)i == hover;
            if (hot || sel) {
                g.beginPath(); g.roundedRect(lx + 6, iy + 2, listW - 12, kItem - 4, 9.f);
                g.fillColor(sel ? withAlpha(T.accent, hot ? 0.38f : 0.26f) : Color(255, 255, 255, 0.08f)); g.fill();
            }
            if (sel) { g.beginPath(); g.circle(lx + 18, iy + kItem * 0.5f, 3.5f); g.fillColor(T.accent); g.fill(); }
            Surface::text(g, lx + 30, iy + kItem * 0.5f + 1, list[i].name, 13.5f, T.ink, true, NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
            Surface::text(g, lx + listW - 16, iy + kItem * 0.5f + 1, list[i].about, 11.5f, hot ? T.ink : T.inkSoft, false, NanoVG::ALIGN_RIGHT | NanoVG::ALIGN_MIDDLE);
        }
    }

    // press handling. Returns: -2 not for us, -1 handled (opened/closed), >=0 the preset picked
    int press(double px, double py) {
        const bool onButton = px >= x && px <= x + w && py >= y && py <= y + h;
        if (!open) { if (onButton) { open = true; hover = -1; return -1; } return -2; }
        open = false;
        const int i = itemAt(px, py);
        return i >= 0 ? i : -1;   // any click while open is ours (it closes the list)
    }
    bool motion(double px, double py) {
        if (!open) return false;
        const int i = itemAt(px, py);
        if (i != hover) { hover = i; return true; }
        return true;
    }
private:
    int hover = -1;
    int itemAt(double px, double py) const {
        const float ly = y + h + 6 + 6;
        if (px < listX() + 6 || px > listX() + listW - 6 || py < ly) return -1;
        const int i = (int)((py - ly) / kItem);
        return i < (int)list.size() ? i : -1;
    }
};

// ---------------------------------------------------------------------------------------
// Plugin logos. Each plugin gets an emblem built from the StreamingIdiot logo's language:
// a slightly tilted gradient tile (the camera body) in the plugin's own colours, speed
// streaks trailing off to the left, a little flash dot, and a white glyph with a soft
// shadow (like the play button). Beside it, a heavy uppercase wordmark: the first word in
// white, the second in the plugin's gradient, with "by STREAMING IDIOT" underneath.
enum Glyph { kGlyphFixer, kGlyphRoom, kGlyphVerb, kGlyphVoice, kGlyphEcho, kGlyphUpmix };

inline void drawGlyph(NanoVG& g, Glyph gl, float cx, float cy, float s, Color c) {
    g.fillColor(c); g.strokeColor(c); g.lineCap(NanoVG::ROUND); g.lineJoin(NanoVG::ROUND);
    switch (gl) {
    case kGlyphFixer: {   // four band bars, different heights (multiband)
        static const float hgt[4] = { 0.50f, 0.86f, 0.64f, 1.0f };
        const float bw = s * 0.15f, gap = s * 0.08f, x0 = cx - (4 * bw + 3 * gap) * 0.5f, base = cy + s * 0.42f;
        for (int i = 0; i < 4; ++i) {
            const float hh = s * 0.84f * hgt[i];
            g.beginPath(); g.roundedRect(x0 + i * (bw + gap), base - hh, bw, hh, bw * 0.5f); g.fill();
        }
        break; }
    case kGlyphRoom: {    // speaker cone with sound waves
        g.beginPath(); g.circle(cx - s * 0.16f, cy, s * 0.30f); g.strokeWidth(s * 0.10f); g.stroke();
        g.beginPath(); g.circle(cx - s * 0.16f, cy, s * 0.10f); g.fill();
        for (int i = 0; i < 2; ++i) {
            g.beginPath(); g.arc(cx - s * 0.16f, cy, s * (0.48f + 0.17f * i), -0.75f, 0.75f, NanoVG::CW);
            g.strokeWidth(s * 0.08f); g.stroke();
        }
        break; }
    case kGlyphVerb: {    // a source with reflections spreading out and fading
        g.beginPath(); g.circle(cx - s * 0.30f, cy, s * 0.11f); g.fill();
        for (int i = 0; i < 3; ++i) {
            g.beginPath(); g.arc(cx - s * 0.30f, cy, s * (0.26f + 0.19f * i), -0.95f, 0.95f, NanoVG::CW);
            g.strokeColor(withAlpha(c, 1.f - 0.25f * i)); g.strokeWidth(s * 0.085f); g.stroke();
        }
        break; }
    case kGlyphVoice: {   // microphone
        const float w = s * 0.30f, h = s * 0.50f;
        g.beginPath(); g.roundedRect(cx - w * 0.5f, cy - s * 0.46f, w, h, w * 0.5f); g.fill();
        g.beginPath(); g.arc(cx, cy - s * 0.10f, s * 0.27f, 0.f, 3.14159f, NanoVG::CW); g.strokeWidth(s * 0.08f); g.stroke();
        g.beginPath(); g.moveTo(cx, cy + s * 0.17f); g.lineTo(cx, cy + s * 0.36f); g.stroke();
        g.beginPath(); g.moveTo(cx - s * 0.17f, cy + s * 0.40f); g.lineTo(cx + s * 0.17f, cy + s * 0.40f); g.stroke();
        break; }
    case kGlyphEcho: {    // the play button, echoing away
        static const float sz[3] = { 1.f, 0.72f, 0.50f }, al[3] = { 1.f, 0.62f, 0.34f };
        float x = cx - s * 0.40f;
        for (int i = 0; i < 3; ++i) {
            const float t = s * 0.46f * sz[i];
            g.beginPath(); g.moveTo(x - t * 0.45f, cy - t * 0.55f); g.lineTo(x + t * 0.55f, cy); g.lineTo(x - t * 0.45f, cy + t * 0.55f); g.closePath();
            g.fillColor(withAlpha(c, al[i])); g.fill();
            x += t * 1.0f + s * 0.09f;
        }
        break; }
    case kGlyphUpmix: {   // a play button in the middle, five speakers around it
        const float t = s * 0.22f;
        g.beginPath(); g.moveTo(cx - t * 0.45f, cy - t * 0.6f); g.lineTo(cx + t * 0.6f, cy); g.lineTo(cx - t * 0.45f, cy + t * 0.6f); g.closePath(); g.fill();
        static const float ang[5] = { -30.f, 0.f, 30.f, 110.f, -110.f };
        for (int i = 0; i < 5; ++i) {
            const float a = ang[i] * 0.0174533f;
            g.beginPath(); g.circle(cx + std::sin(a) * s * 0.44f, cy - std::cos(a) * s * 0.40f, s * 0.085f); g.fill();
        }
        break; }
    }
}

// x = left edge (streaks start here), cy = vertical centre, h = emblem height. Returns total width.
inline float pluginLogo(NanoVG& g, float x, float cy, const char* first, const char* second, Glyph gl, float h = 44.f, bool joined = false) {
    const float tw = h * 1.16f, th = h, tx = x + h * 0.42f, ty = cy - th * 0.5f, r = h * 0.26f;
    // speed streaks (rounded strokes and a dot) trailing off the tile's left edge
    struct Streak { float dy, len, w, a; };
    static const Streak st[4] = { { -0.30f, 0.62f, 0.10f, 0.95f }, { -0.06f, 0.88f, 0.12f, 1.f }, { 0.18f, 0.70f, 0.10f, 0.9f }, { 0.38f, 0.44f, 0.08f, 0.7f } };
    for (const Streak& k : st) {
        const float yy = cy + k.dy * h, x1 = tx + tw * 0.25f, x0 = x1 - k.len * h;
        g.beginPath(); g.moveTo(x0, yy); g.lineTo(x1, yy);
        g.strokePaint(g.linearGradient(x0, yy, x1, yy, withAlpha(T.accent, 0.f), withAlpha(T.accent, k.a)));
        g.strokeWidth(k.w * h); g.lineCap(NanoVG::ROUND); g.stroke();
    }
    g.beginPath(); g.circle(x + h * 0.10f, cy + h * 0.38f, h * 0.05f); g.fillColor(withAlpha(T.accent, 0.8f)); g.fill();

    // the tile, tilted a touch like the camera body
    g.save();
    g.translate(tx + tw * 0.5f, cy); g.rotate(-0.06f); g.translate(-(tx + tw * 0.5f), -cy);
    softShadow(g, tx, ty, tw, th, r, 10.f, 5.f, 0.55f);
    g.beginPath(); g.roundedRect(tx, ty, tw, th, r);
    g.fillPaint(g.linearGradient(tx, ty, tx + tw, ty + th * 0.4f, T.accent, T.accent2)); g.fill();
    // gloss and bevel
    g.beginPath(); g.roundedRect(tx + 2, ty + 2, tw - 4, th * 0.48f, r * 0.8f);
    g.fillPaint(g.linearGradient(tx, ty, tx, ty + th * 0.5f, Color(255, 255, 255, 0.34f), Color(255, 255, 255, 0.02f))); g.fill();
    g.beginPath(); g.roundedRect(tx + 0.5f, ty + 0.5f, tw - 1, th - 1, r);
    g.strokePaint(g.linearGradient(tx, ty, tx, ty + th, Color(255, 255, 255, 0.5f), Color(0, 0, 0, 0.35f))); g.strokeWidth(1.f); g.stroke();
    // flash dot (top left), like the camera's
    g.beginPath(); g.circle(tx + th * 0.22f, ty + th * 0.21f, th * 0.075f); g.fillColor(withAlpha(lighter(T.accent, 0.45f), 0.95f)); g.fill();
    // glyph with a soft shadow
    const float gx = tx + tw * 0.55f, gy = cy + 1.f, gs = th * 0.62f;
    drawGlyph(g, gl, gx + 1.5f, gy + 2.f, gs, Color(0, 0, 0, 0.28f));
    drawGlyph(g, gl, gx, gy, gs, Color(255, 255, 255));
    g.restore();

    // wordmark: heavy caps, first word white, second word in the gradient
    const float fs = h * 0.50f, wx = tx + tw + h * 0.30f, wy = cy - h * 0.10f;
    g.fontFace(kFontBold); g.fontSize(fs); g.textLetterSpacing(fs * 0.06f); g.textAlign(NanoVG::ALIGN_LEFT | NanoVG::ALIGN_MIDDLE);
    DGL_NAMESPACE::Rectangle<float> b1, b2;
    g.textBounds(0, 0, first, nullptr, b1);
    const float w1 = b1.getWidth(), gap = second[0] && !joined ? fs * 0.32f : (joined ? fs * 0.02f : 0.f);
    float w2 = 0.f;
    if (second[0]) { g.textBounds(0, 0, second, nullptr, b2); w2 = b2.getWidth(); }
    // shadow
    g.fillColor(Color(0, 0, 0, 0.40f));
    g.text(wx + 1.f, wy + 2.f, first, nullptr);
    if (second[0]) g.text(wx + w1 + gap + 1.f, wy + 2.f, second, nullptr);
    // first word: white, drawn twice for weight
    g.fillColor(T.ink);
    g.text(wx, wy, first, nullptr); g.text(wx + 0.6f, wy, first, nullptr);
    // second word: vertical slices stepping from accent to accent2 (NanoVG text takes one colour)
    if (second[0]) {
        const float sx = wx + w1 + gap;
        const int N = 28;
        for (int i = 0; i < N; ++i) {
            const float x0 = sx + w2 * i / N - 0.5f, ww = w2 / N + 1.0f;
            g.save(); g.intersectScissor(x0, wy - fs, ww, fs * 2.f);
            g.fillColor(Color(T.accent, T.accent2, (i + 0.5f) / N));
            g.text(sx, wy, second, nullptr); g.text(sx + 0.6f, wy, second, nullptr);
            g.restore();
        }
    }
    // byline
    g.fontFace(kFontBold); g.fontSize(h * 0.20f); g.textLetterSpacing(h * 0.055f);
    g.fillColor(withAlpha(T.inkSoft, 0.85f));
    g.text(wx + 1.f, cy + h * 0.30f, "BY STREAMING IDIOT", nullptr);
    g.textLetterSpacing(0.f);
    return (wx + std::max(w1 + gap + w2, h * 2.6f)) - x;
}

// The StreamingIdiot logo (icon with the name beside it), drawn from the embedded PNG.
// One per UI: the image belongs to that window's drawing context.
class Logo {
public:
    // x = left edge, cy = vertical centre, h = height in layout pixels
    void draw(NanoVG& g, float x, float cy, float h) {
        if (!img.isValid()) img = g.createImageFromMemory(kLogoPng, (unsigned)kLogoPngSize, NanoVG::IMAGE_GENERATE_MIPMAPS);
        if (!img.isValid()) return;
        const auto sz = img.getSize();
        const float w = h * float(sz.getWidth()) / float(sz.getHeight()), y = cy - h * 0.5f;
        g.beginPath(); g.rect(x, y, w, h);
        g.fillPaint(g.imagePattern(x, y, w, h, 0.f, img, 1.f));
        g.fill();
    }
private:
    DGL_NAMESPACE::NanoImage img;
};

} // namespace uikit
