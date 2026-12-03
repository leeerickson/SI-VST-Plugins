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

// StreamingIdiot dark theme: deep indigo night with neon accents taken from the logo.
// Each plugin sets its own signature colour (accent / accent2) before building its controls.
struct Theme {
    Color plate   { 20, 18, 43 };      // background
    Color well    { 32, 29, 64 };      // panels
    Color wellDeep{ 46, 42, 88 };      // inset tracks, quiet controls
    Color ink     { 241, 238, 255 };   // text
    Color inkSoft { 156, 151, 194 };   // secondary text
    Color tickOff { 255, 255, 255, 0.13f };
    Color onAir   { 255, 77, 106 };    // anything live / warning
    Color knob    { 54, 49, 104 };     // knob bodies
    Color knobHi  { 255, 255, 255, 0.08f };
    Color white   { 255, 255, 255 };
    Color quiet   { 66, 60, 122 };     // secondary buttons
    // band colours, low -> high (neon versions of the logo palette)
    Color band[4] = { Color(178, 102, 255), Color(77, 124, 255), Color(34, 211, 176), Color(255, 194, 61) };
    // per-plugin signature colour (defaults: logo orange -> magenta)
    Color accent  { 255, 138, 61 };
    Color accent2 { 226, 62, 160 };
};
static Theme T;   // one per plugin UI; set T.accent / T.accent2 in the UI constructor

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
        g.fontFace(bold ? kFontBold : kFontBody); g.fontSize(size); g.fillColor(col); g.textAlign(align); g.text(x, y, s, nullptr);
    }
    static void well(NanoVG& g, float x, float y, float w, float h, float r = 14.f, Color c = T.well) {
        g.beginPath(); g.roundedRect(x, y, w, h, r); g.fillColor(c); g.fill();
        // inner top shadow line: reads as a recess in the plate
        g.beginPath(); g.moveTo(x + r, y + 0.75f); g.lineTo(x + w - r, y + 0.75f);
        g.strokeColor(Color(255, 255, 255, 0.06f)); g.strokeWidth(1.5f); g.stroke();
    }
    // Segmented two-way switch; returns geometry so the UI can hit-test it.
    static void segmented(NanoVG& g, float x, float y, float w, float h, const char* a, const char* b, int sel) {
        g.beginPath(); g.roundedRect(x, y, w, h, h * 0.5f); g.fillColor(T.well); g.fill();
        const float hw = w * 0.5f;
        g.beginPath(); g.roundedRect(x + 2 + (sel ? hw : 0), y + 2, hw - 4, h - 4, (h - 4) * 0.5f); g.fillColor(T.accent); g.fill();
        text(g, x + hw * 0.5f, y + h * 0.5f + 1, a, 13, sel ? T.inkSoft : textOn(T.accent), true);
        text(g, x + hw * 1.5f, y + h * 0.5f + 1, b, 13, sel ? textOn(T.accent) : T.inkSoft, true);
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
        const bool big = c.w >= 30.f;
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
            if (lit) {   // neon glow under lit ticks
                g.beginPath();
                g.moveTo(c.x + std::cos(a) * rIn, c.y + std::sin(a) * rIn);
                g.lineTo(c.x + std::cos(a) * ro,  c.y + std::sin(a) * ro);
                g.strokeColor(Color(c.color, Color(c.color.red * 255, c.color.green * 255, c.color.blue * 255, 0.0f), 0.72f));
                g.strokeWidth(big ? 7.f : 5.f); g.lineCap(NanoVG::ROUND); g.stroke();
            }
            g.beginPath();
            g.moveTo(c.x + std::cos(a) * rIn, c.y + std::sin(a) * rIn);
            g.lineTo(c.x + std::cos(a) * ro,  c.y + std::sin(a) * ro);
            g.strokeColor(lit ? c.color : T.tickOff);
            g.strokeWidth(big ? 2.6f : 2.0f); g.lineCap(NanoVG::ROUND); g.stroke();
        }
        // ink disc with a soft top highlight
        g.beginPath(); g.circle(c.x, c.y + (big ? 3.f : 2.f), c.w); g.fillColor(Color(0, 0, 0, 0.35f)); g.fill();   // drop
        g.beginPath(); g.circle(c.x, c.y, c.w); g.fillColor(T.knob); g.fill();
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
        g.beginPath(); g.roundedRect(c.x, c.y + 2, c.w, c.h, c.h * 0.5f); g.fillColor(Color(0, 0, 0, 0.30f)); g.fill();
        g.beginPath(); g.roundedRect(c.x, c.y, c.w, c.h, c.h * 0.5f);
        g.fillColor(hot ? Color(c.color, T.white, 0.12f) : c.color); g.fill();
        text(g, c.x + c.w * 0.5f, c.y + c.h * 0.5f + 1, c.label.c_str(), c.h > 34 ? 17 : 14, textOn(c.color), true);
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
    g.beginPath(); g.roundedRect(x - 3, y - 3, w + 6, h + 6, h * 0.5f + 3); g.fillColor(Color(magenta, T.plate, 0.75f)); g.fill();   // neon halo
    g.scissor(x, y, mid - x + 1.5f, h);   // halves overlap so no seam shows
    g.beginPath(); g.roundedRect(x, y, w, h, h * 0.5f); g.fillPaint(g.linearGradient(x, y, mid, y, orange, magenta)); g.fill();
    g.scissor(mid - 0.5f, y, x + w - mid + 0.5f, h);
    g.beginPath(); g.roundedRect(x, y, w, h, h * 0.5f); g.fillPaint(g.linearGradient(mid, y, x + w, y, magenta, purple)); g.fill();
    g.resetScissor();
    // light top edge, like the gloss on the logo's camera body
    g.beginPath(); g.roundedRect(x + 1, y + 1, w - 2, h * 0.5f, h * 0.25f); g.fillColor(Color(255, 255, 255, 0.10f)); g.fill();
    g.fontFace(kFontBold); g.fontSize(h * 0.58f); g.textAlign(NanoVG::ALIGN_CENTER | NanoVG::ALIGN_MIDDLE);
    const Color tc = textOn(magenta);
    if (tc.red > 0.5f) { g.fillColor(Color(0, 0, 0, 0.22f)); g.text(x + w * 0.5f, cy + 2, name, nullptr); }
    g.fillColor(tc); g.text(x + w * 0.5f, cy + 1, name, nullptr);
    return w;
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
