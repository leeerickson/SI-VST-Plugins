// SI Meter - UI. The screen scrolls the last two minutes of loudness against the chosen target,
// with the integrated reading, the verdict and the other delivery numbers on the right. Below:
// a 1/3-octave spectrum, the stereo correlation, and what streaming players will do to the level.
#include "DistrhoUI.hpp"
#include "FxMeter.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <chrono>

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 292;
static constexpr int kHist = 240;   // one point every 500 ms = two minutes
static constexpr uint32_t kBtnReset = 1000;

static std::vector<Preset> meterPresets() {
    std::vector<Preset> v;
    static const char* const about[kMeterStandards] = {
        "Spotify, YouTube, Tidal: -1 dBTP", "Sound Check: -1 dBTP", "stereo podcasts: -1 dBTP",
        "European TV and radio: +-0.5 LU", "US TV (CALM Act): -2 dBTP", "recitals, shows, venues",
        "your own target and ceiling" };
    for (int i = 0; i < kMeterStandards; ++i) v.push_back({ meterSpec(i).name, about[i], { { mtStandard, (float)i } } });
    return v;
}

class UIMeter : public FxUIBase
{
public:
    UIMeter()
        : FxUIBase(kMeterCount, &MeterEngine::info, Color(255, 214, 92), Color(92, 230, 255), "SI", "METER", kGlyphMeter)
    {
        // only the standard is a preset; the custom target and ceiling stay where you put them
        for (uint32_t p = 0; p < kMeterCount; ++p) if (p != mtStandard) keepOutOfPresets(p);
        knob(mtTarget,  744, 436, 22, "Custom target", T.accent);
        knob(mtCeiling, 834, 436, 22, "Custom ceiling", T.accent2);
        toggle(mtAutoReset, 646, 28, 210, "Restart on play");
        surf.add(kButton, kBtnReset, 704, 506, 172, 26, "Reset", desc(mtReset), T.quiet);
        surf.onButton = [this](uint32_t id) {
            if (id != kBtnReset) return;
            setValue(mtReset, vals[mtReset] > 0.5f ? 0.f : 1.f);
            clearHistory();
        };
        presets(meterPresets(), 300, 316);
        menu.label = "Check against"; menu.nameX = 112.f;
        finish();
    }

protected:
    float mom = -70, st = -70, integ = -70, lra = 0, tpMax = -70, tpNow = -70, momMax = -70, corr = 0, secs = 0;
    float band[kMeterBands];
    float hSt[kHist], hMom[kHist];
    bool primed = false;
    int hpos = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

    void clearHistory() { for (int k = 0; k < kHist; ++k) hSt[k] = hMom[k] = -70.f; for (auto& b : band) b = -100.f; primed = true; }

    float target() const { const int s = std::lround(vals[mtStandard]); return s == kMeterStandards - 1 ? vals[mtTarget] : meterSpec(s).target; }
    float ceiling() const { const int s = std::lround(vals[mtStandard]); return s == kMeterStandards - 1 ? vals[mtCeiling] : meterSpec(s).tpMax; }
    float tolerance() const { return meterSpec(std::lround(vals[mtStandard])).tol; }

    void onMeter(uint32_t p, float v) override {
        if (!primed) clearHistory();
        switch (p) {
        case mtMom: mom = v; break;
        case mtShort: st = v; break;
        case mtInt: integ = v; break;
        case mtLRA: lra = v; break;
        case mtTPMax: tpMax = v; break;
        case mtTPNow: tpNow = follow(tpNow, v, 0.8f); break;
        case mtMomMax: momMax = v; break;
        case mtCorr: corr = corr * 0.7f + v * 0.3f; break;
        case mtTime: secs = v; break;
        default:
            if (p >= mtBand0 && p < (uint32_t)kMeterCount) { float& b = band[p - mtBand0]; b = follow(b, v, 0.7f); }
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - last >= std::chrono::milliseconds(500)) {
            last = now;
            hSt[hpos] = st; hMom[hpos] = mom;
            hpos = (hpos + 1) % kHist;
        }
    }

    void label(float x, float y, const char* s) { Surface::text(*this, x, y, s, 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE); }

    void drawBody() override
    {
        if (!primed) clearHistory();
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const float tgt = target(), tol = tolerance(), ceil = ceiling();
        char b[64];

        // ---- loudness history ----
        const float gx = kSX + 54, gy = kSY + 40, gw = 470, gh = 214;
        const float lo = tgt - 24.f, hi = tgt + 9.f;
        auto py = [&](float l) { return gy + gh * (1.f - (std::fmax(lo, std::fmin(hi, l)) - lo) / (hi - lo)); };
        for (float l = std::ceil(lo / 6.f) * 6.f; l <= hi; l += 6.f) {
            beginPath(); moveTo(gx, py(l)); lineTo(gx + gw, py(l)); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke();
            std::snprintf(b, sizeof b, "%.0f", l);
            Surface::text(*this, gx - 8, py(l), b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        beginPath(); rect(gx, py(tgt + tol), gw, py(tgt - tol) - py(tgt + tol)); fillColor(withAlpha(T.accent, 0.12f)); fill();
        for (float x = gx; x < gx + gw; x += 10) { beginPath(); moveTo(x, py(tgt)); lineTo(std::fmin(gx + gw, x + 5), py(tgt)); strokeColor(withAlpha(T.white, 0.6f)); strokeWidth(1.2f); stroke(); }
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
        trace(hMom, Color(255, 255, 255, 0.30f), 1.2f, false);
        trace(hSt, T.accent, 2.2f, true);
        restore();
        Surface::text(*this, gx, kSY + 20, "Loudness, last two minutes (LUFS)", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        float lx = gx + gw - 196;
        beginPath(); roundedRect(lx, kSY + 18, 14, 3, 1.5f); fillColor(Color(255, 255, 255, 0.45f)); fill();
        Surface::text(*this, lx + 20, kSY + 20, "momentary", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        lx += 96;
        beginPath(); roundedRect(lx, kSY + 18, 14, 3, 1.5f); fillColor(T.accent); fill();
        Surface::text(*this, lx + 20, kSY + 20, "short-term", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        // ---- the verdict ----
        const Color good(120, 230, 160), bad = T.onAir;
        const float rx = kSX + 560;
        const bool have = integ > -69.f;
        const bool peaksOver = tpMax > ceil + 0.05f;
        const float off = integ - tgt;
        label(rx, kSY + 24, "Integrated");
        if (have) std::snprintf(b, sizeof b, "%.1f LUFS", integ); else std::snprintf(b, sizeof b, "--");
        const bool onTarget = have && std::fabs(off) <= tol;
        Surface::text(*this, rx, kSY + 58, b, 34, !have ? T.inkSoft : (onTarget && !peaksOver) ? good : T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        const char* verdict; Color vc;
        if (!have)            { verdict = "Waiting for audio"; vc = T.inkSoft; }
        else if (peaksOver)   { std::snprintf(b, sizeof b, "Peaks over %.1f dBTP", ceil); verdict = b; vc = bad; }
        else if (onTarget)    { verdict = "On target"; vc = good; }
        else                  { std::snprintf(b, sizeof b, "%.1f LU too %s", std::fabs(off), off > 0 ? "loud" : "quiet"); verdict = b; vc = bad; }
        Surface::inset(*this, rx, kSY + 84, 262, 30, 15, T.well);
        beginPath(); circle(rx + 16, kSY + 99, 4.5f); fillColor(vc); fill();
        Surface::text(*this, rx + 28, kSY + 99, verdict, 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (have && secs < 10.f) Surface::text(*this, rx + 254, kSY + 99, "measuring...", 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);

        auto cell = [&](float x, float y, const char* name, const char* val, Color c) {
            label(x, y, name);
            Surface::text(*this, x, y + 22, val, 18, c, true, ALIGN_LEFT | ALIGN_MIDDLE);
        };
        const float c2 = rx + 136;
        if (st > -69.f) std::snprintf(b, sizeof b, "%.1f", st); else std::snprintf(b, sizeof b, "--");
        cell(rx, kSY + 134, "Short-term", b, T.ink);
        if (mom > -69.f) std::snprintf(b, sizeof b, "%.1f", mom); else std::snprintf(b, sizeof b, "--");
        cell(c2, kSY + 134, "Momentary", b, T.ink);
        std::snprintf(b, sizeof b, "%.1f LU", lra);
        cell(rx, kSY + 184, "Loudness range", b, T.ink);
        if (tpMax > -69.f) std::snprintf(b, sizeof b, "%.1f dBTP", tpMax); else std::snprintf(b, sizeof b, "--");
        cell(c2, kSY + 184, "True peak max", b, peaksOver ? bad : T.ink);
        const int mins = (int)(secs / 60.f), s = (int)secs % 60;
        if (momMax > -69.f) std::snprintf(b, sizeof b, "%d:%02d measured, loudest moment %.1f", mins, s, momMax);
        else std::snprintf(b, sizeof b, "%d:%02d measured", mins, s);
        label(rx, kSY + 240, b);
        std::snprintf(b, sizeof b, "Target %.0f LUFS +-%.1f, peaks under %.1f dBTP", tgt, tol, ceil);
        label(rx, kSY + 262, b);
        Surface::glass(*this, kSX, kSY, kSW, kSH);

        // ---- spectrum ----
        const float px = kSX, pY = 384, pw = 450, ph = 144;
        Surface::inset(*this, px, pY, pw, ph, 12, T.well);
        label(px + 14, pY + 16, "Spectrum (1/3 octave)");
        const float bx = px + 14, by = pY + 30, bw = pw - 28, bh = ph - 56;
        const float slot = bw / kMeterBands;
        for (int k = 0; k < kMeterBands; ++k) {
            const float n = std::fmax(0.f, std::fmin(1.f, (band[k] + 72.f) / 72.f));
            const float h = bh * n, x = bx + k * slot + 1.5f;
            beginPath(); roundedRect(x, by, slot - 3, bh, 2); fillColor(Color(255, 255, 255, 0.04f)); fill();
            if (h > 0.5f) {
                beginPath(); roundedRect(x, by + bh - h, slot - 3, h, 2);
                fillPaint(linearGradient(x, by + bh, x, by, withAlpha(T.accent2, 0.85f), withAlpha(T.accent, 0.95f))); fill();
            }
        }
        static const struct { int k; const char* t; } ticks[] = { { 3, "40" }, { 10, "200" }, { 17, "1k" }, { 24, "5k" }, { 30, "20k" } };
        for (auto& t : ticks) Surface::text(*this, bx + (t.k + 0.5f) * slot, by + bh + 12, t.t, 10, T.inkSoft, false);

        // ---- correlation ----
        const float qx = 488, qy = 384, qw = 200;
        Surface::inset(*this, qx, qy, qw, 144, 12, T.well);
        label(qx + 14, qy + 16, "Stereo correlation");
        const float cx0 = qx + 14, cw = qw - 28, cy0 = qy + 34;
        Surface::inset(*this, cx0, cy0, cw, 10, 5, T.wellDeep);
        const float mid = cx0 + cw * 0.5f, at = cx0 + cw * (0.5f + 0.5f * std::fmax(-1.f, std::fmin(1.f, corr)));
        beginPath(); roundedRect(std::fmin(mid, at), cy0, std::fabs(at - mid) + 1, 10, 5); fillColor(corr < -0.05f ? bad : withAlpha(T.accent2, 0.9f)); fill();
        Surface::text(*this, cx0, cy0 + 22, "-1", 10, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, mid, cy0 + 22, "0", 10, T.inkSoft, false);
        Surface::text(*this, cx0 + cw, cy0 + 22, "+1", 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        const char* cs = corr < -0.05f ? "Out of phase: cancels in mono" : corr < 0.3f ? "Very wide" : corr > 0.95f ? "Mono" : "Healthy stereo";
        Surface::text(*this, qx + 14, cy0 + 42, cs, 12, corr < -0.05f ? bad : T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);

        // ---- what streaming players will do ----
        label(qx + 14, qy + 94, "Players will turn it");
        struct Pl { const char* n; float t; bool up; };
        static const Pl pl[3] = { { "YouTube", -14.f, false }, { "Spotify", -14.f, true }, { "Apple", -16.f, true } };
        for (int i = 0; i < 3; ++i) {
            const float x = qx + 14 + i * 60;
            Surface::text(*this, x, qy + 112, pl[i].n, 10, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
            if (!have) { std::snprintf(b, sizeof b, "--"); }
            else {
                // down to the target; up only as far as the peaks allow (1 dB under full scale)
                float d = pl[i].t - integ;
                if (d > 0) d = pl[i].up ? std::fmin(d, std::fmax(0.f, -1.f - tpMax)) : 0.f;
                if (std::fabs(d) < 0.05f) std::snprintf(b, sizeof b, "as is");
                else std::snprintf(b, sizeof b, "%+.1f", d);
            }
            Surface::text(*this, x, qy + 130, b, 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        }

        // custom controls are only used by the Custom standard
        const bool custom = std::lround(vals[mtStandard]) == kMeterStandards - 1;
        Surface::text(*this, 789, 392, custom ? "Custom standard" : "Pick Custom to use these", 11, T.inkSoft, false);
    }
};

UI* createUI() { return new UIMeter(); }

END_NAMESPACE_DISTRHO
