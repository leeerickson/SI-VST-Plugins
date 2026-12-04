// SI Flanger - UI. The screen draws the comb filter the flanger makes right now: the notches
// slide across the spectrum as the delay sweeps. Faint curves mark the ends of the sweep.
#include "DistrhoUI.hpp"
#include "FxModDelay.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <complex>

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 268;

static std::vector<Preset> flangerPresets() {
    return {
        { "Jet Plane",            "slow, deep, lots of feedback", { {flRate,0.08f}, {flDepth,90}, {flManual,2.f}, {flFeedback,85}, {flMix,50} } },
        { "Tape Flange (Through-Zero)", "two tape machines", { {flThru,1}, {flRate,0.15f}, {flDepth,80}, {flManual,2.f}, {flFeedback,0}, {flMix,100} } },
        { "Slow Swirl",           "gentle movement",             { {flRate,0.1f}, {flDepth,60}, {flFeedback,40} } },
        { "Metallic Comb",        "ringing, almost pitched",     { {flRate,0.05f}, {flDepth,30}, {flManual,3.f}, {flFeedback,90} } },
        { "Hollow (Negative)",    "negative feedback",           { {flRate,0.2f}, {flDepth,70}, {flFeedback,-70} } },
        { "Fast Wobble",          "3 Hz",                        { {flRate,3.f}, {flDepth,25}, {flFeedback,30} } },
        { "Drum Bus Sweep",       "parallel, 40%",               { {flRate,0.25f}, {flDepth,75}, {flManual,1.2f}, {flFeedback,55}, {flMix,40} } },
        { "Stereo Spin",          "left and right opposite",     { {flPhase,180}, {flRate,0.3f}, {flDepth,70}, {flFeedback,50} } },
        { "Subtle Motion",        "just a touch",                { {flRate,0.2f}, {flDepth,40}, {flFeedback,20}, {flMix,30} } },
        { "Start Fresh",          "back to defaults",            { } },
    };
}

class UIFlanger : public FxUIBase
{
public:
    UIFlanger()
        : FxUIBase(kFlangerCount, &FlangerEngine::info, Color(255, 64, 150), Color(255, 196, 64), "SI", "FLANGER", kGlyphFlanger)
    {
        static const uint32_t p[7] = { flMix, flRate, flDepth, flManual, flFeedback, flPhase, flTone };
        static const char* lab[7] = { "Mix", "Rate", "Depth", "Manual", "Feedback", "Stereo", "Tone" };
        for (int i = 0; i < 7; ++i) knob(p[i], 90 + i * 120.f, 420, 26, lab[i], i < 3 ? T.accent : T.ink);
        toggle(flThru, 690, 28, 170, "Through-zero");
        presets(flangerPresets(), 330);
        finish();
    }

protected:
    float dNow = 1.5f, out = -60.f;
    void onMeter(uint32_t p, float v) override { if (p == flDelayNow) dNow = v; else out = follow(out, v); }

    static float xAt(double f, float x0, float x1) { return x0 + (x1 - x0) * (float)(std::log10(f / 20.0) / 3.0); }
    // the engine's transfer function: wet = z^-D x / (1 - fb z^-D); out = dry*(1-m/2) + sign*wet*(m/2),
    // where in through-zero mode the dry path is itself delayed by Manual
    double responseDb(double f, double dms) const {
        const double m = vals[flMix] * 0.01, fb = vals[flFeedback] * 0.01;
        const bool thru = vals[flThru] > 0.5f;
        const double sign = (thru || fb < 0) ? -1.0 : 1.0;
        // through-zero: dry delayed by a fixed 10.5 ms, wet at 10.5 ms + (sweep - Manual)
        const double wetMs = thru ? std::max(0.05, FlangerEngine::kTzDryMs + dms - (double)vals[flManual]) : dms;
        const std::complex<double> zd = std::polar(1.0, -2 * kPi * f * wetMs * 0.001);
        const std::complex<double> zm = thru ? std::polar(1.0, -2 * kPi * f * FlangerEngine::kTzDryMs * 0.001) : std::complex<double>(1.0, 0.0);
        const std::complex<double> h = (1.0 - 0.5 * m) * zm + sign * 0.5 * m * zd / (1.0 - fb * zd);
        return 20.0 * std::log10(std::max(1e-6, std::abs(h)));
    }
    void curve(double dms, float x0, float x1, float y0, float y1, Color c, float w, float a, bool filled) {
        auto yAt = [&](double db) { return y0 + (y1 - y0) * (float)std::min(1.0, std::max(0.0, (12.0 - db) / 48.0)); };
        beginPath();
        for (int k = 0; k <= 300; ++k) {
            const double f = 20.0 * std::pow(1000.0, k / 300.0);
            const float x = xAt(f, x0, x1), y = yAt(responseDb(f, dms));
            if (k == 0) moveTo(x, y); else lineTo(x, y);
        }
        if (filled) {
            lineTo(x1, y1); lineTo(x0, y1); closePath();
            fillPaint(linearGradient(0, y0, 0, y1, withAlpha(c, 0.35f), withAlpha(c, 0.04f))); fill();
            beginPath();
            for (int k = 0; k <= 300; ++k) {
                const double f = 20.0 * std::pow(1000.0, k / 300.0);
                const float x = xAt(f, x0, x1), y = yAt(responseDb(f, dms));
                if (k == 0) moveTo(x, y); else lineTo(x, y);
            }
        }
        strokeColor(withAlpha(c, a)); strokeWidth(w); lineJoin(ROUND); stroke();
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float x0 = kSX + 50, x1 = kSX + kSW - 30, y0 = kSY + 48, y1 = kSY + kSH - 40;
        char head[64]; std::snprintf(head, sizeof head, "Delay now %.2f ms  \xC2\xB7  feedback %+.0f%%", dNow, vals[flFeedback]);
        Surface::text(*this, kSX + 22, kSY + 26, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        static const double marks[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
        static const char* ml[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
        for (int i = 0; i < 8; ++i) {
            const float x = xAt(marks[i], x0, x1);
            beginPath(); moveTo(x, y0); lineTo(x, y1); strokeColor(Color(255, 255, 255, 0.07f)); strokeWidth(1.f); stroke();
            Surface::text(*this, x, y1 + 18, ml[i], 10, T.inkSoft);
        }
        for (int db = 12; db >= -36; db -= 12) {
            const float y = y0 + (y1 - y0) * (12.f - db) / 48.f;
            beginPath(); moveTo(x0, y); lineTo(x1, y); strokeColor(Color(255, 255, 255, db == 0 ? 0.18f : 0.06f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%+d", db); Surface::text(*this, x0 - 8, y, b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        save(); intersectScissor(x0, y0 - 2, x1 - x0, y1 - y0 + 4);
        const bool thru = vals[flThru] > 0.5f;
        const double man = vals[flManual], dep = vals[flDepth] * 0.01;
        const double dLo = thru ? std::max(0.02, man * (1 - 0.98 * dep)) : FlangerEngine::sweepMs(man, dep, -1.0);
        const double dHi = thru ? man * (1 + 0.98 * dep) : FlangerEngine::sweepMs(man, dep, 1.0);
        curve(dLo, x0, x1, y0, y1, T.accent2, 1.f, 0.30f, false);
        curve(dHi, x0, x1, y0, y1, T.accent2, 1.f, 0.30f, false);
        curve(dNow, x0, x1, y0, y1, T.accent, 2.2f, 1.f, true);
        restore();
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UIFlanger(); }

END_NAMESPACE_DISTRHO
