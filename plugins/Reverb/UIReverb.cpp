// SI Reverb - UI. The screen draws the decay the way acousticians do: level against time.
// Early reflections appear as spikes, then the tail falls to -60 dB at the RT60 time; a second,
// lighter line shows the highs dying away sooner when Damping is low.
#include "DistrhoUI.hpp"
#include "FxSpaceDyn.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 262;

// Decay times (RT60) are typical published values for each kind of space.
static std::vector<Preset> reverbPresets() {
    return {
        { "Vocal Booth (0.3 s)",      "dead, close, intimate",     { {rvDecay,0.3f}, {rvSize,15}, {rvPreDelay,0}, {rvDamping,9000}, {rvEarly,70}, {rvMix,15} } },
        { "Small Room (0.5 s)",       "a furnished room",          { {rvDecay,0.5f}, {rvSize,25}, {rvPreDelay,3}, {rvEarly,60}, {rvMix,18} } },
        { "Studio Live Room (0.8 s)", "a tracking room",           { {rvDecay,0.8f}, {rvSize,40}, {rvPreDelay,8}, {rvEarly,50}, {rvDamping,8000}, {rvMix,20} } },
        { "Drum Ambience (0.4 s)",    "early reflections, no tail",{ {rvDecay,0.4f}, {rvSize,35}, {rvPreDelay,0}, {rvEarly,85}, {rvLowCut,150}, {rvMix,20} } },
        { "Vocal Plate (1.2 s)",      "bright, dense, no early",   { {rvDecay,1.2f}, {rvPreDelay,30}, {rvEarly,5}, {rvDiffusion,95}, {rvDamping,9000}, {rvLowCut,200}, {rvMix,20} } },
        { "Classic Plate (1.8 s)",    "the studio plate sound",    { {rvDecay,1.8f}, {rvSize,45}, {rvPreDelay,15}, {rvEarly,5}, {rvDiffusion,95}, {rvDamping,10000}, {rvWidth,120}, {rvMix,22} } },
        { "Opera House (1.4 s)",      "clear for words",           { {rvDecay,1.4f}, {rvSize,70}, {rvPreDelay,20}, {rvEarly,45}, {rvDamping,6000}, {rvMix,24} } },
        { "Concert Hall (2.0 s)",     "great shoebox halls",       { {rvDecay,2.0f}, {rvSize,80}, {rvPreDelay,25}, {rvEarly,40}, {rvDamping,5500}, {rvWidth,120}, {rvMix,25} } },
        { "Arena (3.5 s)",            "huge and echoing",          { {rvDecay,3.5f}, {rvSize,95}, {rvPreDelay,60}, {rvEarly,35}, {rvDamping,4000}, {rvWidth,130}, {rvMix,28} } },
        { "Cathedral (6 s)",          "stone, very long",          { {rvDecay,6.0f}, {rvSize,100}, {rvPreDelay,50}, {rvEarly,30}, {rvDamping,3500}, {rvWidth,140}, {rvMix,30} } },
        { "Infinite Freeze Pad",      "holds whatever it hears",   { {rvFreeze,1}, {rvDecay,20.f}, {rvSize,90}, {rvMod,50}, {rvMix,50} } },
        { "Start Fresh",              "back to defaults",          { } },
    };
}

class UIReverb : public FxUIBase
{
public:
    UIReverb()
        : FxUIBase(kReverbCount, &ReverbEngine::info, Color(176, 140, 255), Color(110, 220, 255), "SI", "REVERB", kGlyphReverb)
    {
        static const uint32_t a[5] = { rvMix, rvDecay, rvPreDelay, rvSize, rvDamping };
        static const char* la[5] = { "Mix", "Decay", "Pre-delay", "Size", "Damping" };
        for (int i = 0; i < 5; ++i) knob(a[i], 110 + i * 170.f, 404, 28, la[i], i < 2 ? T.accent : T.ink);
        static const uint32_t b[5] = { rvLowCut, rvEarly, rvDiffusion, rvWidth, rvMod };
        static const char* lb[5] = { "Low Cut", "Early", "Diffusion", "Width", "Modulation" };
        for (int i = 0; i < 5; ++i) knob(b[i], 110 + i * 170.f, 518, 17, lb[i], T.inkSoft);
        toggle(rvFreeze, 740, 28, 120, "Freeze");
        presets(reverbPresets(), 330);
        finish();
    }

protected:
    float wet = -60.f;
    void onMeter(uint32_t, float v) override { wet = follow(wet, v); }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float x0 = kSX + 54, x1 = kSX + kSW - 30, y0 = kSY + 50, y1 = kSY + kSH - 38;
        const bool freeze = vals[rvFreeze] > 0.5f;
        const float rt = vals[rvDecay], pre = vals[rvPreDelay] * 0.001f;
        const float size = 0.35f + 1.3f * vals[rvSize] * 0.01f, early = vals[rvEarly] * 0.01f;
        const float span = std::fmin(14.f, std::fmax(0.6f, (freeze ? 4.f : rt * 1.25f) + pre));
        auto xT = [&](float t) { return x0 + (x1 - x0) * t / span; };
        auto yD = [&](float db) { return y0 + (y1 - y0) * std::fmin(1.f, std::fmax(0.f, -db / 72.f)); };
        char head[64];
        if (freeze) std::snprintf(head, sizeof head, "Frozen  \xC2\xB7  holding the tail");
        else std::snprintf(head, sizeof head, "RT60 %.2f s  \xC2\xB7  pre-delay %.0f ms", rt, vals[rvPreDelay]);
        Surface::text(*this, kSX + 22, kSY + 26, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        char wl[24]; if (wet <= -59.f) std::snprintf(wl, sizeof wl, "silent"); else std::snprintf(wl, sizeof wl, "wet %.1f dB", wet);
        Surface::text(*this, kSX + kSW - 22, kSY + 26, wl, 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        for (int db = 0; db >= -72; db -= 12) {
            const float y = yD((float)db);
            beginPath(); moveTo(x0, y); lineTo(x1, y); strokeColor(Color(255, 255, 255, db == -60 ? 0.20f : 0.06f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%d", db); Surface::text(*this, x0 - 8, y, b, 10, db == -60 ? T.ink : T.inkSoft, db == -60, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        const float step = span > 8 ? 2.f : span > 3 ? 1.f : span > 1.2f ? 0.5f : 0.1f;
        for (float t = 0; t <= span + 0.001f; t += step) {
            const float x = xT(t);
            beginPath(); moveTo(x, y0); lineTo(x, y1); strokeColor(Color(255, 255, 255, 0.05f)); strokeWidth(1.f); stroke();
            char l[12]; std::snprintf(l, sizeof l, step < 0.5f ? "%.1f s" : "%.1f s", t); Surface::text(*this, x, y1 + 16, l, 10, T.inkSoft);
        }
        save(); intersectScissor(x0, y0 - 2, x1 - x0, y1 - y0 + 4);
        // early reflections
        static const float erMs[12] = { 4.3f, 7.1f, 9.7f, 13.9f, 17.3f, 21.1f, 26.9f, 31.3f, 38.9f, 44.7f, 53.3f, 61.1f };
        for (int t = 0; t < 12 && early > 0.01f; ++t) {
            const float tt = pre + erMs[t] * size * 0.001f, g = early * 0.8f * 0.75f * std::pow(0.86f, (float)t);
            const float db = 20.f * std::log10(g + 1e-6f), x = xT(tt);
            beginPath(); moveTo(x, y1); lineTo(x, yD(db)); strokeColor(withAlpha(T.accent2, 0.85f)); strokeWidth(2.f); stroke();
        }
        // late tail: full band and the highs (shorter when damping is low)
        const float onset = pre + 0.012f * size;
        const float rtHi = freeze ? 1e9f : rt * std::fmax(0.25f, std::fmin(1.f, vals[rvDamping] / 12000.f));
        auto tail = [&](float rtx, Color c, float a, bool fillIt) {
            beginPath(); moveTo(xT(onset), y1);
            const float peak = -6.f - 6.f * early;
            for (int k = 0; k <= 120; ++k) {
                const float t = onset + (span - onset) * k / 120.f;
                const float rise = std::fmin(1.f, (t - onset) / 0.02f);
                const float db = freeze ? peak : peak - 60.f * (t - onset) / rtx;
                lineTo(xT(t), yD(db + 20.f * std::log10(std::fmax(0.02f, rise))));
            }
            if (fillIt) {
                lineTo(xT(span), y1); closePath(); fillPaint(linearGradient(0, y0, 0, y1, withAlpha(c, 0.42f), withAlpha(c, 0.05f))); fill();
                beginPath();
                for (int k = 0; k <= 120; ++k) {   // outline along the top of the tail
                    const float t = onset + (span - onset) * k / 120.f, rise = std::fmin(1.f, (t - onset) / 0.02f);
                    const float db = (freeze ? peak : peak - 60.f * (t - onset) / rtx) + 20.f * std::log10(std::fmax(0.02f, rise));
                    if (k == 0) moveTo(xT(t), yD(db)); else lineTo(xT(t), yD(db));
                }
                strokeColor(c); strokeWidth(2.2f); lineJoin(ROUND); stroke();
            }
            else { strokeColor(withAlpha(c, a)); strokeWidth(1.6f); stroke(); }
        };
        tail(rt, T.accent, 1.f, true);
        tail(rtHi, T.white, 0.55f, false);
        if (!freeze) {   // where the tail reaches -60 dB
            const float xr = xT(onset + rt);
            beginPath(); moveTo(xr, yD(-60.f) - 8); lineTo(xr, yD(-60.f) + 8); strokeColor(T.ink); strokeWidth(1.5f); stroke();
        }
        restore();
        Surface::text(*this, x1 - 4, y0 + 10, "highs", 10, Color(255, 255, 255, 0.6f), false, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UIReverb(); }

END_NAMESPACE_DISTRHO
