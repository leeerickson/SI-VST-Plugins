// SI Limiter - UI. The screen scrolls the last few seconds: what came in (dim), what goes
// out (bright, flat at the ceiling) and the gain reduction hanging from the top. On the right:
// big readouts and input / output meters with the ceiling marked.
#include "DistrhoUI.hpp"
#include "FxLoudness.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <chrono>

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 280;
static constexpr int kHist = 240;

// Ceilings follow the published delivery specs: -1 dBTP for streaming services and EBU R128,
// -2 dBTP for ATSC A/85 (US broadcast) and lossy encoding at low bit rates.
static std::vector<Preset> limPresets() {
    return {
        { "Streaming Safe (-1 dBTP)",  "Spotify, YouTube, Apple",  { {lmCeiling,-1} } },
        { "Broadcast EBU R128 (-1)",   "European TV and radio",    { {lmCeiling,-1}, {lmRelease,150} } },
        { "Broadcast US A/85 (-2)",    "US TV",                    { {lmCeiling,-2}, {lmRelease,150} } },
        { "Podcast (-1, +3 dB)",       "a little louder",          { {lmCeiling,-1}, {lmDrive,3}, {lmRelease,100} } },
        { "Live PA Protection (-3)",   "keeps speakers safe",      { {lmCeiling,-3}, {lmRelease,200} } },
        { "OBS Stream Guard (-1)",     "catches shouts and alerts",{ {lmCeiling,-1}, {lmRelease,60} } },
        { "Transparent Master",        "+2 dB, slow and clean",    { {lmCeiling,-1}, {lmDrive,2}, {lmRelease,300} } },
        { "Loud Master (+6 dB)",       "competitive level",        { {lmCeiling,-1}, {lmDrive,6}, {lmRelease,40} } },
        { "Low Bit Rate (-2 dBTP)",    "for 128 kbps MP3/AAC",     { {lmCeiling,-2} } },
        // Dense, loud genres overshoot more when streamed as Opus (YouTube), so they get -1.5 dBTP
        // (from the bitwize-music mastering presets, CC0). Dynamic styles want a gentle, slow limiter.
        { "Loud Genres (-1.5 dBTP)",   "trap, metal, EDM, drum & bass", { {lmCeiling,-1.5f}, {lmRelease,40} } },
        { "Classical & Jazz (gentle)", "-1 dBTP, slow, no drive",   { {lmCeiling,-1}, {lmRelease,400}, {lmAuto,1} } },
        { "Start Fresh",               "back to defaults",         { } },
    };
}

class UILimiter : public FxUIBase
{
public:
    UILimiter()
        : FxUIBase(kLimCount, &LimEngine::info, Color(143, 183, 255), Color(226, 233, 255), "SI", "LIMITER", kGlyphLimiter)
    {
        knob(lmCeiling, 120, 436, 30, "Ceiling", T.accent);
        knob(lmDrive,   300, 436, 30, "Drive", T.accent);
        knob(lmRelease, 480, 436, 26, "Release", T.ink);
        knob(lmLink,    640, 436, 26, "Stereo link", T.ink);
        toggle(lmAuto, 720, 412, 150, "Auto release");
        toggle(lmDelta, 720, 452, 150, "Hear removed");
        presets(limPresets(), 330, 280);
        finish();
        for (int k = 0; k < kHist; ++k) { hIn[k] = hOut[k] = -60.f; hGr[k] = 0.f; }
    }

protected:
    float gr = 0, inPk = -60, outPk = -60, holdOut = -60;
    float hIn[kHist] = {}, hOut[kHist] = {}, hGr[kHist] = {};
    int hpos = 0;
    float accIn = -60, accOut = -60, accGr = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now(), holdAt = last;

    void onMeter(uint32_t p, float v) override {
        if (p == lmGR) { gr = follow(gr, v, 0.7f); accGr = std::max(accGr, v); }
        else if (p == lmInPeak) { inPk = follow(inPk, v); accIn = std::max(accIn, v); }
        else if (p == lmOutTP) {
            outPk = follow(outPk, v); accOut = std::max(accOut, v);
            const auto now = std::chrono::steady_clock::now();
            if (v >= holdOut || now - holdAt > std::chrono::seconds(2)) { holdOut = v; holdAt = now; }
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - last >= std::chrono::milliseconds(40)) {   // ~10 s of history
            last = now;
            hIn[hpos] = std::max(-48.f, accIn); hOut[hpos] = std::max(-48.f, accOut); hGr[hpos] = accGr;
            hpos = (hpos + 1) % kHist;
            accIn = -60; accOut = -60; accGr = 0;
        }
    }

    void bar(float x, float y, float h, float val, Color c, const char* lab) {
        Surface::inset(*this, x, y, 14, h, 7, T.well);
        const float n = std::fmax(0.f, std::fmin(1.f, (val + 48.f) / 54.f));
        if (n > 0.005f) { beginPath(); roundedRect(x + 2, y + h - 2 - (h - 4) * n, 10, (h - 4) * n, 5); fillColor(c); fill(); }
        Surface::text(*this, x + 7, y + h + 14, lab, 10, T.inkSoft);
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float ceil = vals[lmCeiling];
        // history area
        const float gx = kSX + 50, gy = kSY + 36, gw = kSW - 290, gh = kSH - 70;
        auto py = [&](float db) { return gy + gh * (1.f - (std::fmax(-48.f, std::fmin(6.f, db)) + 48.f) / 54.f); };
        for (int db = 0; db >= -48; db -= 12) {
            beginPath(); moveTo(gx, py((float)db)); lineTo(gx + gw, py((float)db)); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%d", db);
            Surface::text(*this, gx - 8, py((float)db), b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        save(); intersectScissor(gx, gy - 4, gw, gh + 8);
        // input peak (what came in, dim)
        beginPath(); moveTo(gx, gy + gh);
        for (int k = 0; k < kHist; ++k) lineTo(gx + gw * k / (kHist - 1.f), py(hIn[(hpos + k) % kHist]));
        lineTo(gx + gw, gy + gh); closePath();
        fillColor(Color(255, 255, 255, 0.10f)); fill();
        // output true peak (bright)
        beginPath();
        for (int k = 0; k < kHist; ++k) { const float x = gx + gw * k / (kHist - 1.f), y = py(hOut[(hpos + k) % kHist]); if (k == 0) moveTo(x, y); else lineTo(x, y); }
        strokeColor(withAlpha(T.accent, 0.35f)); strokeWidth(6.f); lineJoin(ROUND); stroke();
        strokeColor(T.accent); strokeWidth(2.f); stroke();
        // gain reduction hanging from the top (0..18 dB over the top third)
        beginPath(); moveTo(gx, gy);
        for (int k = 0; k < kHist; ++k) lineTo(gx + gw * k / (kHist - 1.f), gy + gh * 0.36f * std::fmin(1.f, hGr[(hpos + k) % kHist] / 18.f));
        lineTo(gx + gw, gy); closePath();
        fillPaint(linearGradient(0, gy, 0, gy + gh * 0.36f, withAlpha(T.accent2, 0.05f), withAlpha(T.accent2, 0.45f))); fill();
        restore();
        // the ceiling
        beginPath(); moveTo(gx, py(ceil)); lineTo(gx + gw, py(ceil)); strokeColor(withAlpha(T.white, 0.75f)); strokeWidth(1.4f); stroke();
        char cb[32]; std::snprintf(cb, sizeof cb, "Ceiling %.1f dBTP", ceil);
        Surface::text(*this, gx + gw - 6, py(ceil) - 9, cb, 10, T.ink, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::text(*this, gx, kSY + 20, "Last 10 seconds", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        // readouts and meters
        const float rx = kSX + kSW - 220;
        char b[48];
        Surface::text(*this, rx, kSY + 40, "Gain reduction", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        std::snprintf(b, sizeof b, gr < 0.05f ? "0.0 dB" : "-%.1f dB", gr);
        Surface::text(*this, rx, kSY + 70, b, 28, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, rx, kSY + 112, "Output true peak", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (holdOut <= -59.f) std::snprintf(b, sizeof b, "silent"); else std::snprintf(b, sizeof b, "%.1f dBTP", holdOut);
        Surface::text(*this, rx, kSY + 142, b, 28, T.accent, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (vals[lmDelta] > 0.5f)
            Surface::text(*this, rx, kSY + 176, "Hearing only what's removed", 11, T.accent2, true, ALIGN_LEFT | ALIGN_MIDDLE);
        const float mx = rx + 150, my = kSY + 34, mh = kSH - 80;
        bar(mx, my, mh, inPk, T.inkSoft, "In");
        bar(mx + 30, my, mh, outPk, T.accent, "Out");
        const float cy = my + mh - 2 - (mh - 4) * std::fmax(0.f, std::fmin(1.f, (ceil + 48.f) / 54.f));
        beginPath(); moveTo(mx - 6, cy); lineTo(mx + 50, cy); strokeColor(withAlpha(T.white, 0.8f)); strokeWidth(1.4f); stroke();
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UILimiter(); }

END_NAMESPACE_DISTRHO
