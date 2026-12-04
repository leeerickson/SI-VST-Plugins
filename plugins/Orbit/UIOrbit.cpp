// SI Orbit - UI. The screen: your head from above (nose = front), the sound as a glowing dot
// with its trail and four doubled voices around it, the two flange swirls turning opposite ways,
// and the left and right rooms as clouds. The Crazy Town button throws every setting somewhere wild.
#include "DistrhoUI.hpp"
#include "FxOrbit.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <chrono>
#include <random>

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 292;
static constexpr float kCTX = 588, kCTY = 18, kCTW = 196, kCTH = 44;      // Crazy Town button

static std::vector<Preset> orbitPresets() {
    return {
        { "Slow Halo",      "a slow circle round your head", { {obPath,0}, {obSpeed,0.05f}, {obBehind,50}, {obDistance,30}, {obChaos,10}, {obFlange,40}, {obFlangeRate,0.02f}, {obDouble,50}, {obReverb,40}, {obSkew,50} } },
        { "Behind You",     "front to back, lingers behind", { {obPath,2}, {obSpeed,0.04f}, {obBehind,100}, {obDistance,55}, {obChaos,15}, {obFlange,35}, {obDouble,40}, {obReverb,45}, {obSkew,60}, {obWidth,130} } },
        { "Swirling Choir", "spiral, voices everywhere",     { {obPath,3}, {obSpeed,0.12f}, {obDouble,100}, {obFlange,60}, {obFlangeRate,0.05f}, {obReverb,55}, {obSkew,70}, {obChaos,30} } },
        { "Haunted Hall",   "wanders through a big room",    { {obPath,4}, {obSpeed,0.06f}, {obBehind,80}, {obDistance,75}, {obReverb,85}, {obSkew,90}, {obFlange,50}, {obFlangeRate,0.015f}, {obLowCut,400}, {obHighCut,4000}, {obChaos,50} } },
        { "Out-of-Body",    "figure 8 through your head",    { {obPath,1}, {obSpeed,0.1f}, {obBehind,90}, {obDistance,45}, {obChaos,40}, {obFlange,80}, {obFlangeRate,0.02f}, {obDouble,70}, {obReverb,60}, {obSkew,80} } },
        { "Fly-by",         "passes front to back",          { {obPath,2}, {obSpeed,0.25f}, {obDistance,60}, {obBehind,70}, {obFlange,30}, {obReverb,35} } },
        { "Ghost Whisper",  "far behind, thin and dark",     { {obPath,4}, {obSpeed,0.03f}, {obBehind,100}, {obDistance,85}, {obReverb,70}, {obSkew,100}, {obHighCut,3500}, {obLowCut,500}, {obDouble,80}, {obFlange,60}, {obFlangeRate,0.01f}, {obMix,85} } },
        { "Seasick",        "fast figure 8, lots of chaos",  { {obPath,1}, {obSpeed,0.7f}, {obChaos,60}, {obFlange,70}, {obFlangeRate,0.3f}, {obDouble,60}, {obReverb,40} } },
        { "Gentle Width",   "just wider and alive",          { {obPath,0}, {obSpeed,0.02f}, {obBehind,20}, {obDistance,15}, {obChaos,0}, {obFlange,15}, {obDouble,35}, {obReverb,20}, {obMix,45} } },
        { "Start Fresh",    "back to defaults",              { } },
    };
}

class UIOrbit : public FxUIBase
{
public:
    UIOrbit()
        : FxUIBase(kOrbitCount, &OrbitEngine::info, Color(176, 255, 46), Color(255, 46, 200), "SI", "ORBIT", kGlyphOrbit),
          rng((unsigned)std::chrono::steady_clock::now().time_since_epoch().count())
    {
        static const uint32_t a[7] = { obMix, obSpeed, obPath, obBehind, obDistance, obChaos, obWidth };
        static const char* la[7] = { "Mix", "Orbit Speed", "Path", "Behind", "Distance", "Chaos", "Width" };
        for (int i = 0; i < 7; ++i) knob(a[i], 90 + i * 130.f, 430, 26, la[i], i < 4 || i == 5 ? T.accent : T.ink);
        static const uint32_t b[7] = { obFlange, obFlangeRate, obDouble, obReverb, obSkew, obLowCut, obHighCut };
        static const char* lb[7] = { "Flange", "Flange Rate", "Double", "Reverb", "L/R Skew", "Low Cut", "High Cut" };
        for (int i = 0; i < 7; ++i) knob(b[i], 90 + i * 130.f, 548, 17, lb[i], T.inkSoft);
        toggle(obMono, 806, 28, 140, "Mono check");
        presets(orbitPresets(), 300, 270);
        last = std::chrono::steady_clock::now();
        finish();
    }

protected:
    float px = 0.f, py = 1.f, out = -60.f;
    float trailX[160] = {}, trailY[160] = {}; int tpos = 0, tcount = 0;
    double flA = 0.0, vA = 0.0, tSec = 0.0;
    float crazy = 0.f; bool ctHover = false, ctDown = false;
    std::mt19937 rng;
    std::chrono::steady_clock::time_point last;

    void onMeter(uint32_t p, float v) override {
        if (p == obPosX) px = v;
        else if (p == obPosY) { py = v; trailX[tpos] = px; trailY[tpos] = py; tpos = (tpos + 1) % 160; if (tcount < 160) ++tcount; }
        else out = follow(out, v);
    }

    // ---- Crazy Town: every setting somewhere wild ----
    float uni(float a, float b) { std::uniform_real_distribution<float> d(a, b); return d(rng); }
    float logUni(float a, float b) { return std::exp(uni(std::log(a), std::log(b))); }
    void crazyTown() {
        setValue(obMix, uni(60, 100));          setValue(obSpeed, logUni(0.04f, 1.6f));
        setValue(obPath, std::floor(uni(0, 4.999f)));
        setValue(obBehind, uni(40, 100));       setValue(obDistance, uni(10, 90));
        setValue(obChaos, uni(35, 100));        setValue(obWidth, uni(80, 150));
        setValue(obFlange, uni(30, 100));       setValue(obFlangeRate, logUni(0.01f, 0.45f));
        setValue(obDouble, uni(30, 100));       setValue(obReverb, uni(20, 92));
        setValue(obSkew, uni(30, 100));         setValue(obLowCut, logUni(120, 650));
        setValue(obHighCut, logUni(2800, 11000));
        crazy = 1.f;
    }
    bool onCT(double x, double y) const { return x >= kCTX && x <= kCTX + kCTW && y >= kCTY && y <= kCTY + kCTH; }
    bool bodyPress(double x, double y, uint32_t) override { if (onCT(x, y)) { ctDown = true; crazyTown(); return true; } return false; }
    bool bodyRelease() override { if (ctDown) { ctDown = false; return true; } return false; }
    bool bodyMotion(double x, double y) override { const bool h = onCT(x, y); if (h != ctHover) { ctHover = h; return true; } return false; }

    void drawCrazyTown() {
        const float x = kCTX, y = kCTY + (ctDown ? 2.f : 0.f), w = kCTW, h = kCTH;
        // rainbow key that drifts in colour, glows harder after a press
        const float t = (float)tSec;
        const Color c1 = Color(Color(176, 255, 46), Color(255, 46, 200), 0.5f + 0.5f * std::sin(t * 0.9f));
        const Color c2 = Color(Color(46, 200, 255), Color(255, 210, 46), 0.5f + 0.5f * std::sin(t * 1.3f + 2.f));
        beginPath(); rect(x - 24, y - 24, w + 48, h + 48);
        fillPaint(boxGradient(x, y, w, h, h * 0.5f, 14.f + 18.f * crazy, withAlpha(c1, 0.35f + 0.45f * crazy), withAlpha(c1, 0.f))); fill();
        Surface::raised(*this, x, y, w, h, h * 0.5f, ctHover ? lighter(c1, 0.08f) : c1, ctHover);
        beginPath(); roundedRect(x + 2, y + 2, w - 4, h - 7, h * 0.5f - 2);
        fillPaint(linearGradient(x, y, x + w, y, withAlpha(c1, 0.0f), withAlpha(c2, 0.75f))); fill();
        // the letters jitter and change colour for a moment after each press
        const char* word = "CRAZY TOWN";
        fontFace(kFontBold); fontSize(19.f); textLetterSpacing(1.5f); textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
        Rectangle<float> bnd; textBounds(0, 0, word, nullptr, bnd);
        float lx = std::round(x + (w - bnd.getWidth()) * 0.5f);
        const float ly = std::round(y + (h - 3) * 0.5f + 1);
        char one[2] = { 0, 0 };
        for (int i = 0; word[i]; ++i) {
            one[0] = word[i];
            const float jx = crazy * uni(-3.f, 3.f), jy = crazy * uni(-4.f, 4.f);
            fillColor(Color(0, 0, 0, 0.35f)); text(lx + jx + 1, ly + jy + 1.5f, one, nullptr);
            const Color lc = crazy > 0.05f ? Color(Color(255, 255, 255), Color(uni(0, 1), uni(0, 1), uni(0, 1)), crazy) : Color(20, 12, 40);
            fillColor(lc); text(lx + jx, ly + jy, one, nullptr);
            Rectangle<float> cb; textBounds(0, 0, one, nullptr, cb);
            lx += cb.getWidth() + 1.5f;
        }
        textLetterSpacing(0.f);
    }

    void drawBody() override
    {
        // timing for the animated parts
        const auto now = std::chrono::steady_clock::now();
        const double dt = std::min(0.1, std::chrono::duration<double>(now - last).count());
        last = now; tSec += dt;
        flA += dt * vals[obFlangeRate] * 6.2831853; vA += dt * 0.6;
        crazy = std::fmax(0.f, crazy - (float)dt * 1.4f);

        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float cx = kSX + kSW * 0.5f, cy = kSY + kSH * 0.5f + 8, R = 106.f;
        const int path = std::max(0, std::min(4, (int)std::lround(vals[obPath])));
        char head[80]; std::snprintf(head, sizeof head, "%s  \xC2\xB7  %.2f Hz  \xC2\xB7  chaos %.0f%%", kOrbitPaths[path], vals[obSpeed], vals[obChaos]);
        Surface::text(*this, kSX + 22, kSY + 26, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        char ol[24]; if (out <= -59.f) std::snprintf(ol, sizeof ol, "silent"); else std::snprintf(ol, sizeof ol, "%.1f dB", out);
        Surface::text(*this, kSX + kSW - 22, kSY + 26, ol, 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        char rooms[64]; std::snprintf(rooms, sizeof rooms, "rooms %s to %s", formatValue(desc(obLowCut), vals[obLowCut]).c_str(), formatValue(desc(obHighCut), vals[obHighCut]).c_str());
        Surface::text(*this, kSX + 22, kSY + kSH - 22, rooms, 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        save(); intersectScissor(kSX + 8, kSY + 8, kSW - 16, kSH - 16);
        // the two rooms: left and right clouds, sized by Reverb and pulled apart by Skew
        const float rv = vals[obReverb] * 0.01f, sk = vals[obSkew] * 0.01f;
        const float rl = (90 + 160 * rv) * (1.f - 0.45f * sk), rr = (90 + 160 * rv) * (1.f + 0.45f * sk);
        beginPath(); circle(cx - 250, cy, rl); fillPaint(radialGradient(cx - 250, cy, rl * 0.1f, rl, withAlpha(T.accent, 0.10f + 0.12f * rv), withAlpha(T.accent, 0.f))); fill();
        beginPath(); circle(cx + 250, cy, rr); fillPaint(radialGradient(cx + 250, cy, rr * 0.1f, rr, withAlpha(T.accent2, 0.10f + 0.12f * rv), withAlpha(T.accent2, 0.f))); fill();
        Surface::text(*this, cx - 330, cy - 92, "left room", 10, withAlpha(T.accent, 0.8f), true);
        Surface::text(*this, cx + 330, cy - 92, "right room", 10, withAlpha(T.accent2, 0.8f), true);
        // behind zone
        const float bh = vals[obBehind] * 0.01f;
        beginPath(); moveTo(cx, cy); arc(cx, cy, R * 1.35f, 0.35f, 3.1416f - 0.35f, CW); closePath();
        fillPaint(radialGradient(cx, cy, R * 0.2f, R * 1.35f, withAlpha(T.accent2, 0.18f * bh), withAlpha(T.accent2, 0.f))); fill();
        Surface::text(*this, cx, cy - R * 1.22f, "FRONT", 10, T.inkSoft, true);
        Surface::text(*this, cx, cy + R * 1.18f, "BEHIND", 10, withAlpha(T.accent2, 0.6f + 0.4f * bh), true);
        // distance rings
        for (int k = 1; k <= 3; ++k) { beginPath(); circle(cx, cy, R * 0.45f * k); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke(); }
        // flange swirls: two arcs turning in opposite directions
        const float fa = vals[obFlange] * 0.01f;
        for (int s = 0; s < 2; ++s) {
            const float a0 = (float)(s ? -flA : flA) + s * 3.1416f;
            beginPath(); arc(cx, cy, 44 + 6 * s, a0, a0 + 1.6f, CW);
            strokeColor(withAlpha(s ? T.accent2 : T.accent, 0.25f + 0.6f * fa)); strokeWidth(3.f); lineCap(ROUND); stroke();
        }
        // trail
        for (int k = 0; k < tcount; ++k) {
            const int idx = (tpos - tcount + k + 160) % 160;
            const float a = (float)k / std::max(1, tcount);
            beginPath(); circle(cx + trailX[idx] * R, cy - trailY[idx] * R, 1.5f + 2.5f * a);
            fillColor(withAlpha(Color(T.accent, T.accent2, a), 0.15f + 0.45f * a)); fill();
        }
        // the head: nose points to the front
        beginPath(); circle(cx, cy + 2, 30); fillPaint(radialGradient(cx, cy + 2, 14, 32, Color(0, 0, 0, 0.5f), Color(0, 0, 0, 0.f))); fill();
        beginPath(); ellipse(cx - 24, cy, 5, 9); ellipse(cx + 24, cy, 5, 9); fillColor(Color(190, 186, 222)); fill();
        beginPath(); circle(cx, cy, 22); fillPaint(radialGradient(cx - 6, cy - 8, 2, 28, T.white, Color(176, 172, 210))); fill();
        beginPath(); moveTo(cx - 6, cy - 20); lineTo(cx, cy - 29); lineTo(cx + 6, cy - 20); fillColor(Color(176, 172, 210)); fill();
        // the sound and its four doubled voices
        const float sx = cx + px * R, sy = cy - py * R, dv = vals[obDouble] * 0.01f;
        for (int k = 0; k < 4; ++k) {
            const float a = (float)vA * (k < 2 ? 1.f : -1.3f) + k * 1.5708f, rr2 = 14.f + 6.f * (k & 1);
            const float vx = sx + std::cos(a) * rr2 * (k < 2 ? -1.f : 1.f), vy = sy + std::sin(a) * rr2 * 0.6f;
            beginPath(); circle(vx, vy, 3.f); fillColor(withAlpha(k < 2 ? T.accent : T.accent2, 0.2f + 0.7f * dv)); fill();
        }
        beginPath(); circle(sx, sy, 22); fillPaint(radialGradient(sx, sy, 2, 22, withAlpha(Color(T.accent, T.accent2, 0.5f), 0.85f), withAlpha(T.accent2, 0.f))); fill();
        beginPath(); circle(sx, sy, 6); fillColor(T.white); fill();
        restore();
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }

    void drawOverlay() override { drawCrazyTown(); }
};

UI* createUI() { return new UIOrbit(); }

END_NAMESPACE_DISTRHO
