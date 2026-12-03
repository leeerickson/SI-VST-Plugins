// SI Delay - UI. The screen shows every repeat at its real time and level: left repeats above
// the line, right repeats below, so Stereo, Ping-Pong and R Offset are easy to see.
#include "DistrhoUI.hpp"
#include "FxModDelay.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 268;

// divisions: 0 1/32, 1 1/16T, 2 1/16, 3 1/16D, 4 1/8T, 5 1/8, 6 1/8D, 7 1/4T, 8 1/4, 9 1/4D, 10 1/2, 11 1 bar
static std::vector<Preset> delayPresets() {
    return {
        { "Slapback (120 ms)",     "50s rock and roll vocals",  { {dlSync,0}, {dlTime,120}, {dlFeedback,10}, {dlMix,30}, {dlHighCut,6000}, {dlDrive,20} } },
        { "Doubler (30 ms)",       "thickens without echo",     { {dlSync,0}, {dlTime,30}, {dlFeedback,0}, {dlMix,45}, {dlOffset,30} } },
        { "Dotted Eighth (3/16)",  "the rhythmic guitar echo",  { {dlDivision,6}, {dlFeedback,40}, {dlMix,30} } },
        { "Quarter Note Echo",     "on the beat, ducked",       { {dlDivision,8}, {dlFeedback,35}, {dlMix,28}, {dlDuck,40} } },
        { "Ping-Pong Eighths",     "bounces left and right",    { {dlDivision,5}, {dlMode,1}, {dlFeedback,45}, {dlMix,30} } },
        { "Triplet Bounce (1/8 T)","swinging repeats",          { {dlDivision,4}, {dlMode,1}, {dlFeedback,40}, {dlMix,28} } },
        { "Tape Echo (300 ms)",    "dark, saturated repeats",   { {dlSync,0}, {dlTime,300}, {dlFeedback,55}, {dlLowCut,150}, {dlHighCut,3500}, {dlDrive,60}, {dlMix,32} } },
        { "Vocal Throw (1/4)",     "only between phrases",      { {dlDivision,8}, {dlFeedback,30}, {dlMix,35}, {dlDuck,80}, {dlLowCut,250}, {dlHighCut,6000} } },
        { "Wide Stereo",           "right side 25% later",      { {dlDivision,8}, {dlOffset,25}, {dlFeedback,30}, {dlMix,28} } },
        { "Long Ambient (1/2)",    "slow trails",               { {dlDivision,10}, {dlMode,1}, {dlFeedback,65}, {dlMix,25}, {dlHighCut,4000}, {dlDuck,40} } },
        { "Start Fresh",           "back to defaults",          { } },
    };
}

class UIDelay : public FxUIBase
{
public:
    UIDelay()
        : FxUIBase(kDelayCount, &DelayEngine::info, Color(74, 110, 255), Color(40, 224, 255), "SI", "DELAY", kGlyphDelay)
    {
        const float y = 420, dx = 96, x0 = 66;
        knob(dlMix,      x0 + 0 * dx, y, 24, "Mix",      T.accent);
        knob(dlDivision, x0 + 1 * dx, y, 24, "Time",     T.accent, 1);
        knob(dlTime,     x0 + 1 * dx, y, 24, "Time",     T.accent, 2);
        knob(dlFeedback, x0 + 2 * dx, y, 24, "Feedback", T.accent);
        knob(dlMode,     x0 + 3 * dx, y, 24, "Mode",     T.ink);
        knob(dlOffset,   x0 + 4 * dx, y, 24, "R Offset", T.ink);
        knob(dlLowCut,   x0 + 5 * dx, y, 24, "Low Cut",  T.ink);
        knob(dlHighCut,  x0 + 6 * dx, y, 24, "High Cut", T.ink);
        knob(dlDuck,     x0 + 7 * dx, y, 24, "Duck",     T.ink);
        knob(dlDrive,    x0 + 8 * dx, y, 24, "Drive",    T.ink);
        toggle(dlSync, 720, 28, 150, "Tempo sync");
        presets(delayPresets(), 330);
        surf.page = vals[dlSync] > 0.5f ? 1 : 2;
        finish();
    }

protected:
    float echo = -60.f, duck = 0.f, bpm = 120.f;
    void onMeter(uint32_t p, float v) override {
        if (p == dlEcho) echo = follow(echo, v); else if (p == dlDuckGR) duck = follow(duck, v, 0.8f); else if (v != bpm) bpm = v;
    }
    void valueChanged(uint32_t p) override { if (p == dlSync) surf.page = vals[dlSync] > 0.5f ? 1 : 2; }

    double ms() const {
        if (vals[dlSync] > 0.5f) {
            const int d = std::max(0, std::min(kDlDivCount - 1, (int)std::lround(vals[dlDivision])));
            return std::min(5000.0, kDlDivBeats[d] * 60000.0 / std::max(20.f, bpm));
        }
        return vals[dlTime];
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float x0 = kSX + 34, x1 = kSX + kSW - 30, top = kSY + 52, bot = kSY + kSH - 40, mid = (top + bot) * 0.5f, half = (bot - top) * 0.5f;
        const int mode = std::max(0, std::min(2, (int)std::lround(vals[dlMode])));
        const double tL = ms(), tR = tL * (1.0 + vals[dlOffset] * 0.01);
        char head[80];
        if (vals[dlSync] > 0.5f) {
            const int d = std::max(0, std::min(kDlDivCount - 1, (int)std::lround(vals[dlDivision])));
            std::snprintf(head, sizeof head, "%s at %.0f BPM  =  %.0f ms  \xC2\xB7  %s", kDlDivNames[d], bpm, tL, kDlModeNames[mode]);
        } else std::snprintf(head, sizeof head, "Every %.0f ms  \xC2\xB7  %s", tL, kDlModeNames[mode]);
        Surface::text(*this, kSX + 22, kSY + 26, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (duck > 0.5f) { char dk[32]; std::snprintf(dk, sizeof dk, "ducking -%.0f dB", duck); Surface::text(*this, kSX + kSW - 22, kSY + 26, dk, 12, T.accent2, true, ALIGN_RIGHT | ALIGN_MIDDLE); }
        const double span = std::min(6000.0, std::max(600.0, std::max(tL, tR) * 7.5));
        auto xT = [&](double t) { return x0 + (x1 - x0) * (float)(t / span); };
        const double step = span > 3000 ? 1000 : span > 1200 ? 500 : span > 500 ? 100 : 50;
        for (double t = 0; t <= span + 1; t += step) {
            const float x = xT(t);
            beginPath(); moveTo(x, top - 4); lineTo(x, bot); strokeColor(Color(255, 255, 255, 0.07f)); strokeWidth(1.f); stroke();
            char l[16]; if (t >= 1000) std::snprintf(l, sizeof l, "%.1f s", t / 1000); else std::snprintf(l, sizeof l, "%.0f", t);
            Surface::text(*this, x, bot + 16, l, 10, T.inkSoft);
        }
        beginPath(); moveTo(x0, mid); lineTo(x1, mid); strokeColor(Color(255, 255, 255, 0.16f)); strokeWidth(1.f); stroke();
        Surface::text(*this, x1, top + 2, "L", 11, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::text(*this, x1, bot - 4, "R", 11, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        beginPath(); roundedRect(xT(0) - 3, mid - half * 0.92f, 6, half * 1.84f, 3); fillColor(T.inkSoft); fill();
        const double mix = vals[dlMix] * 0.01, fb = vals[dlFeedback] * 0.01;
        const float bright = 0.6f + 0.4f * std::fmax(0.f, std::fmin(1.f, (echo + 40.f) / 40.f));
        auto bar = [&](double t, double g, bool upper, int k) {
            if (t > span) return;
            const double db = 20.0 * std::log10(g + 1e-9) - duck;
            if (db < -48.0) return;
            const float h = (half - 6) * (float)((db + 48.0) / 48.0), x = xT(t);
            const Color c(T.accent, T.accent2, std::fmin(1.f, (k - 1) / 6.f));
            const float a = upper ? mid - h : mid + 2, b = upper ? mid - 2 : mid + h;
            beginPath(); circle(x, (a + b) * 0.5f, 13); fillPaint(radialGradient(x, (a + b) * 0.5f, 2, 14, withAlpha(c, 0.25f * bright), withAlpha(c, 0.f))); fill();
            beginPath(); roundedRect(x - 3.5f, a, 7, std::fmax(2.f, b - a), 3.5f);
            fillPaint(linearGradient(x, a, x, b, withAlpha(lighter(c, 0.25f), bright), withAlpha(c, bright))); fill();
        };
        for (int k = 1; k < 80; ++k) {
            const double g = mix * std::pow(fb, k - 1);
            if (mode == 1) bar(tL * k, g, (k & 1) != 0, k);
            else if (mode == 2) { bar(tL * k, g, true, k); bar(tL * k, g, false, k); }
            else { bar(tL * k, g, true, k); bar(tR * k, g, false, k); }
            if (tL * k > span && tR * k > span) break;
        }
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UIDelay(); }

END_NAMESPACE_DISTRHO
