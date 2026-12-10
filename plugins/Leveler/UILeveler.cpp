// SI Leveler - UI. The screen scrolls the last minute: what came in (dim) and what goes out
// (bright), against the target with a +-1 LU band, and the gain the Leveler applied below.
// On the right: the output loudness, the gain and what it's doing right now.
#include "DistrhoUI.hpp"
#include "FxLoudness.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <chrono>

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 280;
static constexpr int kHist = 240;   // one point every 250 ms = one minute

// Targets follow published loudness specs: Spotify and YouTube normalise to about -14 LUFS,
// Apple Music to -16, podcasts are commonly delivered at -16 (stereo), EBU R128 broadcast is -23
// and US ATSC A/85 is -24. Venue and background levels are practical starting points.
static std::vector<Preset> levPresets() {
    return {
        { "Streaming (-14 LUFS)",      "Spotify, YouTube",          { {lvTarget,-14} } },
        { "Apple Music (-16 LUFS)",    "and most podcasts",         { {lvTarget,-16} } },
        { "Live Event Playback (-18)", "songs at one level",        { {lvTarget,-18}, {lvSpeed,6}, {lvFreeze,18}, {lvCeiling,-2} } },
        { "Dance Recital (-18)",       "even music, quick settle",  { {lvTarget,-18}, {lvSpeed,4}, {lvMaxBoost,15}, {lvFreeze,18} } },
        { "OBS Music Bed (-24)",       "sits under your voice",     { {lvTarget,-24}, {lvSpeed,10} } },
        { "Background Music (-26)",    "lobby, shop, restaurant",   { {lvTarget,-26}, {lvSpeed,12} } },
        { "Broadcast EBU R128 (-23)",  "European TV and radio",     { {lvTarget,-23}, {lvSpeed,10}, {lvCeiling,-1} } },
        { "Broadcast US A/85 (-24)",   "US TV",                     { {lvTarget,-24}, {lvSpeed,10}, {lvCeiling,-2} } },
        { "Speech and Clips (-16)",    "faster, for talk",          { {lvTarget,-16}, {lvSpeed,3}, {lvFreeze,24} } },
        // genre targets (from the bitwize-music mastering presets, CC0): quiet, dynamic styles sit lower
        { "Classical & Choir (-18)",   "keeps quiet passages quiet",{ {lvTarget,-18}, {lvSpeed,14}, {lvMaxBoost,8}, {lvFreeze,24} } },
        { "Jazz, Ambient, Prog (-16)", "dynamic styles",            { {lvTarget,-16}, {lvSpeed,10} } },
        { "Loud Dance (-12, -1.5 TP)", "hardstyle, reggaeton, rave",{ {lvTarget,-12}, {lvCeiling,-1.5f} } },
        { "Start Fresh",               "back to defaults",          { } },
    };
}

class UILeveler : public FxUIBase
{
public:
    UILeveler()
        : FxUIBase(kLevCount, &LevEngine::info, Color(92, 242, 194), Color(88, 184, 255), "SI", "LEVELER", kGlyphLeveler)
    {
        knob(lvTarget,   100, 436, 32, "Target", T.accent);
        knob(lvSpeed,    236, 436, 26, "Speed", T.ink);
        knob(lvMaxBoost, 356, 436, 26, "Max boost", T.ink);
        knob(lvMaxCut,   476, 436, 26, "Max cut", T.ink).d.unit = "dB-";          // shown as a cut
        knob(lvFreeze,   596, 436, 26, "Hold below", T.ink).d.unit = "dB-";       // under the target
        knob(lvCeiling,  716, 436, 26, "Ceiling", T.accent2);
        toggle(lvProtect, 650, 28, 200, "Peak protection");
        presets(levPresets(), 330, 280);
        finish();
    }

protected:
    float inL = -70, outL = -70, gain = 0, hold = 0, lim = 0;
    float hIn[kHist], hOut[kHist], hGain[kHist];
    bool primed = false;
    int hpos = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

    void onMeter(uint32_t p, float v) override {
        if (!primed) { for (int k = 0; k < kHist; ++k) { hIn[k] = hOut[k] = -70.f; hGain[k] = 0.f; } primed = true; }
        if (p == lvInLufs) inL = v;
        else if (p == lvOutLufs) outL = v;
        else if (p == lvGain) gain = v;
        else if (p == lvHolding) hold = v;
        else if (p == lvLimGR) lim = follow(lim, v, 0.8f);
        const auto now = std::chrono::steady_clock::now();
        if (now - last >= std::chrono::milliseconds(250)) {
            last = now;
            hIn[hpos] = inL; hOut[hpos] = outL; hGain[hpos] = gain;
            hpos = (hpos + 1) % kHist;
        }
    }

    void drawBody() override
    {
        if (!primed) { for (int k = 0; k < kHist; ++k) { hIn[k] = hOut[k] = -70.f; hGain[k] = 0.f; } primed = true; }
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float target = vals[lvTarget];
        // loudness history: target +-18 LU shown
        const float gx = kSX + 54, gy = kSY + 36, gw = kSW - 300, gh = 150;
        const float lo = target - 18.f, hi = target + 12.f;
        auto py = [&](float l) { return gy + gh * (1.f - (std::fmax(lo, std::fmin(hi, l)) - lo) / (hi - lo)); };
        for (float l = std::ceil(lo / 6.f) * 6.f; l <= hi; l += 6.f) {
            beginPath(); moveTo(gx, py(l)); lineTo(gx + gw, py(l)); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%.0f", l);
            Surface::text(*this, gx - 8, py(l), b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        // the target and a +-1 LU band around it
        beginPath(); rect(gx, py(target + 1.f), gw, py(target - 1.f) - py(target + 1.f)); fillColor(withAlpha(T.accent, 0.10f)); fill();
        for (float x = gx; x < gx + gw; x += 10) { beginPath(); moveTo(x, py(target)); lineTo(std::fmin(gx + gw, x + 5), py(target)); strokeColor(withAlpha(T.white, 0.6f)); strokeWidth(1.2f); stroke(); }
        save(); intersectScissor(gx, gy - 4, gw, gh + 8);
        auto trace = [&](const float* h, Color c, float w, bool glow) {
            beginPath(); bool pen = false;
            for (int k = 0; k < kHist; ++k) {
                const float v = h[(hpos + k) % kHist];
                const float x = gx + gw * k / (kHist - 1.f);
                if (v <= -69.f) { pen = false; continue; }
                if (!pen) { moveTo(x, py(v)); pen = true; } else lineTo(x, py(v));
            }
            if (glow) { strokeColor(withAlpha(c, 0.3f)); strokeWidth(w * 3.f); lineJoin(ROUND); stroke(); }
            strokeColor(c); strokeWidth(w); stroke();
        };
        trace(hIn, Color(255, 255, 255, 0.35f), 1.4f, false);
        trace(hOut, T.accent, 2.2f, true);
        restore();
        Surface::text(*this, gx, kSY + 20, "Loudness, last minute (LUFS, 3 s)", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        // legend
        float lx = gx + gw - 170;
        beginPath(); roundedRect(lx, kSY + 18, 14, 3, 1.5f); fillColor(Color(255, 255, 255, 0.45f)); fill();
        Surface::text(*this, lx + 20, kSY + 20, "in", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        lx += 50;
        beginPath(); roundedRect(lx, kSY + 18, 14, 3, 1.5f); fillColor(T.accent); fill();
        Surface::text(*this, lx + 20, kSY + 20, "out", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        lx += 54;
        beginPath(); roundedRect(lx, kSY + 18, 14, 3, 1.5f); fillColor(T.accent2); fill();
        Surface::text(*this, lx + 20, kSY + 20, "gain", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        // gain history underneath (-18..+18 dB)
        const float ty = gy + gh + 22, th = 56;
        auto pg = [&](float g) { return ty + th * 0.5f - th * 0.5f * std::fmax(-1.f, std::fmin(1.f, g / 18.f)); };
        beginPath(); moveTo(gx, pg(0)); lineTo(gx + gw, pg(0)); strokeColor(Color(255, 255, 255, 0.12f)); strokeWidth(1.f); stroke();
        beginPath(); moveTo(gx, pg(0));
        for (int k = 0; k < kHist; ++k) lineTo(gx + gw * k / (kHist - 1.f), pg(hGain[(hpos + k) % kHist]));
        lineTo(gx + gw, pg(0)); closePath();
        fillColor(withAlpha(T.accent2, 0.35f)); fill();
        Surface::text(*this, gx - 8, pg(12), "+12", 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::text(*this, gx - 8, pg(-12), "-12", 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);

        // readouts
        const float rx = kSX + kSW - 226;
        char b[48];
        Surface::text(*this, rx, kSY + 40, "Output", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (outL <= -69.f) std::snprintf(b, sizeof b, "silent"); else std::snprintf(b, sizeof b, "%.1f LUFS", outL);
        Surface::text(*this, rx, kSY + 70, b, 28, outL > -69.f && std::fabs(outL - target) <= 1.f ? T.accent : T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, rx, kSY + 108, "Gain", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        std::snprintf(b, sizeof b, "%+.1f dB", gain);
        Surface::text(*this, rx, kSY + 136, b, 24, T.accent2, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (inL > -69.f) { std::snprintf(b, sizeof b, "In  %.1f LUFS", inL); Surface::text(*this, rx, kSY + 168, b, 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE); }
        // what it's doing
        const char* st; Color sc;
        if (inL <= -69.f)           { st = "Waiting for audio"; sc = T.inkSoft; }
        else if (hold > 0.5f)       { st = "Holding (quiet or fading)"; sc = T.ink; }
        else if (lim > 0.5f && vals[lvProtect] > 0.5f) { st = "Leveling + catching peaks"; sc = T.accent2; }
        else                        { st = "Leveling"; sc = T.accent; }
        Surface::inset(*this, rx, kSY + 192, 196, 30, 15, T.well);
        beginPath(); circle(rx + 16, kSY + 207, 4.5f); fillColor(sc); fill();
        Surface::text(*this, rx + 28, kSY + 207, st, 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (vals[lvProtect] > 0.5f) {
            std::snprintf(b, sizeof b, lim > 0.05f ? "Peaks caught: -%.1f dB" : "Peaks under %.1f dBTP", lim > 0.05f ? lim : vals[lvCeiling]);
            Surface::text(*this, rx, kSY + 242, b, 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UILeveler(); }

END_NAMESPACE_DISTRHO
