// SI Chorus - UI. The screen draws every voice's delay sweeping over one LFO cycle,
// with a playhead showing where each voice is right now.
#include "DistrhoUI.hpp"
#include "FxModDelay.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 268;

static std::vector<Preset> chorusPresets() {
    return {
        { "Classic Ensemble",       "two voices, 0.5 Hz",        { {chRate,0.5f}, {chDepth,50}, {chVoices,2}, {chDelay,12}, {chWidth,80}, {chMix,50} } },
        { "Poly Synth I (0.5 Hz)",  "80s synth chorus, mode I",  { {chRate,0.5f}, {chDepth,45}, {chVoices,2}, {chDelay,8}, {chWidth,100}, {chMix,50}, {chTone,9000} } },
        { "Poly Synth II (0.83 Hz)","80s synth chorus, mode II", { {chRate,0.83f}, {chDepth,55}, {chVoices,2}, {chDelay,8}, {chWidth,100}, {chMix,50}, {chTone,9000} } },
        { "Shimmer (5 Hz shallow)", "fast and fine",             { {chRate,5.f}, {chDepth,12}, {chVoices,2}, {chDelay,6}, {chWidth,100}, {chMix,45} } },
        { "Vocal Doubler",          "a second singer, 22 ms",    { {chRate,0.3f}, {chDepth,20}, {chVoices,2}, {chDelay,22}, {chWidth,70}, {chMix,35} } },
        { "12-String Guitar",       "three tight voices",        { {chRate,0.9f}, {chDepth,25}, {chVoices,3}, {chDelay,7}, {chWidth,60}, {chMix,45}, {chTone,14000} } },
        { "Lush Pad",               "four voices, slow",         { {chRate,0.25f}, {chDepth,70}, {chVoices,4}, {chDelay,18}, {chWidth,100}, {chMix,55} } },
        { "Rotary Slow (0.8 Hz)",   "like a slow rotating speaker", { {chRate,0.8f}, {chDepth,60}, {chVoices,2}, {chDelay,5}, {chWidth,100}, {chMix,60}, {chFeedback,10} } },
        { "Bass Chorus",            "darker, one voice",         { {chRate,0.6f}, {chDepth,40}, {chVoices,1}, {chDelay,10}, {chWidth,50}, {chMix,35}, {chTone,6000} } },
        { "Subtle Width",           "just wider",                { {chRate,0.4f}, {chDepth,15}, {chVoices,2}, {chDelay,14}, {chWidth,100}, {chMix,25} } },
        { "Start Fresh",            "back to defaults",          { } },
    };
}

class UIChorus : public FxUIBase
{
public:
    UIChorus()
        : FxUIBase(kChorusCount, &ChorusEngine::info, Color(60, 230, 210), Color(140, 90, 255), "SI", "CHORUS", kGlyphChorus)
    {
        static const uint32_t p[8] = { chMix, chRate, chDepth, chVoices, chDelay, chWidth, chFeedback, chTone };
        static const char* lab[8] = { "Mix", "Rate", "Depth", "Voices", "Delay", "Width", "Feedback", "Tone" };
        for (int i = 0; i < 8; ++i) knob(p[i], 72 + i * 108.f, 420, 26, lab[i], i < 3 ? T.accent : T.ink);
        presets(chorusPresets(), 330);
        finish();
    }

protected:
    float lfo = 0.f, out = -60.f;
    void onMeter(uint32_t p, float v) override { if (p == chLfo) lfo = v; else out = follow(out, v); }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float x0 = kSX + 60, x1 = kSX + kSW - 30, y0 = kSY + 50, y1 = kSY + kSH - 40;
        const int V = std::max(1, std::min(4, (int)std::lround(vals[chVoices])));
        const float base = vals[chDelay], depth = vals[chDepth] * 0.01f * std::min(base * 0.85f, 8.f);
        const float dMax = 40.f;
        auto yAt = [&](float ms) { return y1 - (y1 - y0) * ms / dMax; };
        char head[64]; std::snprintf(head, sizeof head, "%d voice%s  \xC2\xB7  %.2f Hz  \xC2\xB7  %.0f ms", V, V > 1 ? "s" : "", vals[chRate], base);
        Surface::text(*this, kSX + 22, kSY + 26, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        char ol[24]; if (out <= -59.f) std::snprintf(ol, sizeof ol, "silent"); else std::snprintf(ol, sizeof ol, "%.1f dB", out);
        Surface::text(*this, kSX + kSW - 22, kSY + 26, ol, 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        // grid: delay in ms
        for (int ms = 0; ms <= 40; ms += 10) {
            const float y = yAt((float)ms);
            beginPath(); moveTo(x0, y); lineTo(x1, y); strokeColor(Color(255, 255, 255, ms == 0 ? 0.18f : 0.07f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%d ms", ms);
            Surface::text(*this, x0 - 10, y, b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        Surface::text(*this, (x0 + x1) * 0.5f, y1 + 22, "one LFO cycle", 11, T.inkSoft);
        // voices
        for (int v = 0; v < V; ++v) {
            const Color c(T.accent, T.accent2, V == 1 ? 0.f : (float)v / (V - 1));
            beginPath();
            for (int k = 0; k <= 160; ++k) {
                const float t = k / 160.f, ms = base + depth * std::sin(6.2831853f * (t + (float)v / V));
                if (k == 0) moveTo(x0 + (x1 - x0) * t, yAt(ms)); else lineTo(x0 + (x1 - x0) * t, yAt(ms));
            }
            strokeColor(withAlpha(c, 0.35f)); strokeWidth(6.f); lineCap(ROUND); stroke();
            strokeColor(c); strokeWidth(2.f); stroke();
            const float ms = base + depth * std::sin(6.2831853f * (lfo + (float)v / V));
            const float px = x0 + (x1 - x0) * lfo, py = yAt(ms);
            beginPath(); circle(px, py, 9); fillPaint(radialGradient(px, py, 1, 10, withAlpha(c, 0.8f), withAlpha(c, 0.f))); fill();
            beginPath(); circle(px, py, 3.5f); fillColor(T.white); fill();
        }
        const float px = x0 + (x1 - x0) * lfo;
        beginPath(); moveTo(px, y0 - 6); lineTo(px, y1); strokeColor(Color(255, 255, 255, 0.22f)); strokeWidth(1.f); stroke();
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UIChorus(); }

END_NAMESPACE_DISTRHO
