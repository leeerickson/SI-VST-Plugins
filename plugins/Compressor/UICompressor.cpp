// SI Compressor - UI. Left of the screen: the transfer curve (input level against output level)
// with a dot riding it at the current level. Right: gain reduction over the last few seconds,
// and input / reduction / output meters.
#include "DistrhoUI.hpp"
#include "FxSpaceDyn.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 280;

// Settings follow common studio practice for each job; the "-style" presets use the attack and
// release ranges typical of those classic compressor designs.
static std::vector<Preset> compPresets() {
    return {
        { "Vocal Leveler (3:1)",      "even, natural vocals",     { {cpThreshold,-20}, {cpRatio,3}, {cpAttack,10}, {cpRelease,120}, {cpKnee,6}, {cpAuto,1} } },
        { "Broadcast Voice (4:1)",    "radio-tight speech",       { {cpThreshold,-22}, {cpRatio,4}, {cpAttack,5}, {cpRelease,150}, {cpKnee,8}, {cpScHpf,100}, {cpAuto,1} } },
        { "Podcast Smooth (2.5:1)",   "RMS, gentle",              { {cpThreshold,-24}, {cpRatio,2.5f}, {cpAttack,15}, {cpRelease,250}, {cpKnee,10}, {cpDetect,1}, {cpAuto,1} } },
        { "Opto-Style (3:1, slow)",   "soft and musical",         { {cpThreshold,-20}, {cpRatio,3}, {cpAttack,10}, {cpRelease,500}, {cpKnee,12}, {cpDetect,1}, {cpAuto,1} } },
        { "FET-Style (4:1, fast)",    "aggressive, punchy",       { {cpThreshold,-18}, {cpRatio,4}, {cpAttack,0.2f}, {cpRelease,50}, {cpKnee,0}, {cpAuto,1} } },
        { "Mix Bus Glue (2:1)",       "30 ms attack lets transients through", { {cpThreshold,-16}, {cpRatio,2}, {cpAttack,30}, {cpRelease,300}, {cpKnee,4}, {cpScHpf,60}, {cpAuto,1} } },
        { "Drum Smash (parallel)",    "10:1 blended at 40%",      { {cpThreshold,-30}, {cpRatio,10}, {cpAttack,1}, {cpRelease,80}, {cpKnee,0}, {cpMakeup,10}, {cpMix,40} } },
        { "Bass Control (4:1)",       "steady low end",           { {cpThreshold,-20}, {cpRatio,4}, {cpAttack,20}, {cpRelease,150}, {cpKnee,6}, {cpAuto,1} } },
        { "Mastering Gentle (1.5:1)", "barely there",             { {cpThreshold,-12}, {cpRatio,1.5f}, {cpAttack,30}, {cpRelease,200}, {cpKnee,10}, {cpDetect,1} } },
        { "No Pumping (SC 150 Hz)",   "ignores the kick drum",    { {cpThreshold,-18}, {cpRatio,3}, {cpAttack,20}, {cpRelease,200}, {cpScHpf,150}, {cpAuto,1} } },
        { "Peak Limiter (20:1)",      "catches overs",            { {cpThreshold,-6}, {cpRatio,20}, {cpAttack,0.1f}, {cpRelease,60}, {cpKnee,2} } },
        { "Start Fresh",              "back to defaults",         { } },
    };
}

class UICompressor : public FxUIBase
{
public:
    UICompressor()
        : FxUIBase(kCompCount, &CompEngine::info, Color(255, 72, 72), Color(255, 160, 52), "SI", "COMPRESSOR", kGlyphComp)
    {
        static const uint32_t p[8] = { cpThreshold, cpRatio, cpAttack, cpRelease, cpKnee, cpMakeup, cpMix, cpScHpf };
        static const char* lab[8] = { "Threshold", "Ratio", "Attack", "Release", "Knee", "Makeup", "Mix", "SC Filter" };
        for (int i = 0; i < 8; ++i) knob(p[i], 72 + i * 108.f, 436, 26, lab[i], i < 2 ? T.accent : T.ink);
        toggle(cpAuto, 630, 28, 140, "Auto makeup");
        toggle(cpDetect, 790, 28, 90, "RMS");
        presets(compPresets(), 330, 270);
        finish();
    }

protected:
    float inL = -60, outL = -60, gr = 0, det = -60;
    float hist[240] = {}; int hpos = 0;
    void onMeter(uint32_t p, float v) override {
        if (p == cpInLvl) inL = follow(inL, v);
        else if (p == cpOutLvl) outL = follow(outL, v);
        else if (p == cpGR) { gr = follow(gr, v, 0.7f); hist[hpos] = v; hpos = (hpos + 1) % 240; }
        else det = follow(det, v, 0.6f);
    }

    void meterBar(float x, float y, float w, const char* lab, float val, float lo, float hi, bool fromRight, Color c) {
        Surface::text(*this, x, y - 10, lab, 11, T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        char v[16]; std::snprintf(v, sizeof v, fromRight ? "-%.1f dB" : (val <= -59.f ? "silent" : "%.1f dB"), fromRight ? val : val);
        Surface::text(*this, x + w, y - 10, v, 11, T.ink, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::inset(*this, x, y, w, 10, 5, T.well);
        const float n = std::fmax(0.f, std::fmin(1.f, (val - lo) / (hi - lo)));
        if (n > 0.005f) {
            beginPath();
            if (fromRight) roundedRect(x + w - 2 - (w - 4) * n, y + 2, (w - 4) * n, 6, 3); else roundedRect(x + 2, y + 2, (w - 4) * n, 6, 3);
            fillColor(c); fill();
        }
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        // transfer curve
        const float gx = kSX + 54, gy = kSY + 30, gs = kSH - 66;
        auto px = [&](float db) { return gx + gs * (db + 60.f) / 60.f; };
        auto py = [&](float db) { return gy + gs * (1.f - (db + 60.f) / 60.f); };
        for (int db = -60; db <= 0; db += 12) {
            beginPath(); moveTo(px((float)db), gy); lineTo(px((float)db), gy + gs); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke();
            beginPath(); moveTo(gx, py((float)db)); lineTo(gx + gs, py((float)db)); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%d", db);
            Surface::text(*this, px((float)db), gy + gs + 14, b, 10, T.inkSoft);
            Surface::text(*this, gx - 8, py((float)db), b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        beginPath(); moveTo(px(-60), py(-60)); lineTo(px(0), py(0)); strokeColor(Color(255, 255, 255, 0.14f)); strokeWidth(1.f); stroke();
        const float thr = vals[cpThreshold], ratio = vals[cpRatio], knee = vals[cpKnee];
        const float make = vals[cpMakeup] + (vals[cpAuto] > 0.5f ? -compCurve(-18.f, thr, ratio, knee) * 0.6f : 0.f);
        save(); intersectScissor(gx, gy, gs, gs);
        beginPath();
        for (int k = 0; k <= 120; ++k) {
            const float in = -60.f + 60.f * k / 120.f, out = in + compCurve(in, thr, ratio, knee) + make;
            if (k == 0) moveTo(px(in), py(out)); else lineTo(px(in), py(out));
        }
        strokeColor(withAlpha(T.accent, 0.35f)); strokeWidth(7.f); lineCap(ROUND); lineJoin(ROUND); stroke();
        strokeColor(T.accent); strokeWidth(2.4f); stroke();
        beginPath(); moveTo(px(thr), gy); lineTo(px(thr), gy + gs); strokeColor(withAlpha(T.accent2, 0.5f)); strokeWidth(1.f); stroke();
        if (det > -59.f) {
            const float d = std::fmin(0.f, det), o = d + compCurve(d, thr, ratio, knee) + make;
            beginPath(); circle(px(d), py(o), 11); fillPaint(radialGradient(px(d), py(o), 1, 12, withAlpha(T.accent2, 0.9f), withAlpha(T.accent2, 0.f))); fill();
            beginPath(); circle(px(d), py(o), 4); fillColor(T.white); fill();
        }
        restore();
        Surface::text(*this, gx + 6, gy + 10, "out", 10, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, gx + gs - 4, gy + gs - 10, "in", 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);

        // gain reduction history
        const float hx = gx + gs + 50, hw = kSX + kSW - 30 - hx, hy = kSY + 40, hh = 120;
        char head[48]; std::snprintf(head, sizeof head, "Gain reduction  -%.1f dB", gr);
        Surface::text(*this, hx, kSY + 24, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        for (int db = 0; db <= 24; db += 6) {
            const float y = hy + hh * db / 24.f;
            beginPath(); moveTo(hx, y); lineTo(hx + hw, y); strokeColor(Color(255, 255, 255, db == 0 ? 0.16f : 0.06f)); strokeWidth(1.f); stroke();
        }
        beginPath(); moveTo(hx, hy);
        for (int k = 0; k < 240; ++k) {
            const float v = hist[(hpos + k) % 240];
            lineTo(hx + hw * k / 239.f, hy + hh * std::fmin(1.f, v / 24.f));
        }
        lineTo(hx + hw, hy); closePath();
        fillPaint(linearGradient(0, hy, 0, hy + hh, withAlpha(T.accent2, 0.15f), withAlpha(T.accent, 0.55f))); fill();
        meterBar(hx, hy + hh + 36, hw, "Input", inL, -60.f, 6.f, false, T.inkSoft);
        meterBar(hx, hy + hh + 74, hw, "Output", outL, -60.f, 6.f, false, T.accent2);
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UICompressor(); }

END_NAMESPACE_DISTRHO
