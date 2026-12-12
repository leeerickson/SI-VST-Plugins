// SI Meter engine: a loudness and delivery meter. Audio passes through untouched.
//   Loudness per ITU-R BS.1770-4 / EBU R128: momentary (400 ms), short-term (3 s), integrated
//   (gated: -70 LUFS absolute, then 10 LU under the ungated level), and loudness range
//   (EBU Tech 3342: short-term values, gated -70 absolute and 20 LU relative, 10th to 95th
//   percentile). True peak from the same 8x detector as SI Limiter. Stereo correlation and a
//   1/3-octave spectrum for the screen.
//   Standard picks the target the reading is checked against (Streaming, Apple Music, podcast,
//   EBU R128, US A/85, or your own target and ceiling).
#pragma once
#include "FxLoudness.hpp"
#include <cstdio>

namespace afx {

enum MeterParam : uint32_t {
    mtStandard = 0, mtTarget, mtCeiling, mtAutoReset, mtReset,
    // readings
    mtMom, mtShort, mtInt, mtLRA, mtTPMax, mtTPNow, mtMomMax, mtCorr, mtTime,
    mtBand0,
    kMeterCount = mtBand0 + 31
};
static const int kMeterBands = 31;

// what each standard asks for: integrated target, allowed deviation, true-peak maximum
struct MeterSpec { const char* name; float target, tol, tpMax; };
static const int kMeterStandards = 7;
inline const MeterSpec& meterSpec(int i) {
    static const MeterSpec S[kMeterStandards] = {
        { "Streaming (-14 LUFS)",  -14.f, 1.0f, -1.f },   // Spotify and YouTube normalise to about -14
        { "Apple Music (-16 LUFS)",-16.f, 1.0f, -1.f },
        { "Podcast (-16 LUFS)",    -16.f, 1.0f, -1.f },   // the common stereo podcast delivery level
        { "EBU R128 (-23 LUFS)",   -23.f, 0.5f, -1.f },   // R128: +-0.5 LU for programmes that can be normalised
        { "US A/85 (-24 LKFS)",    -24.f, 2.0f, -2.f },   // ATSC A/85 / CALM Act: +-2 dB, -2 dBTP
        { "Live Event (-18 LUFS)", -18.f, 2.0f, -2.f },
        { "Custom",                -16.f, 1.0f, -1.f },   // uses Target and Ceiling
    };
    return S[i < 0 ? 0 : (i >= kMeterStandards ? kMeterStandards - 1 : i)];
}

// 1/3-octave band centres (base-2), 19.7 Hz .. 20.2 kHz
inline double meterBandHz(int k) { return 1000.0 * std::pow(2.0, (k - 17) / 3.0); }

class MeterEngine {
public:
    enum { kCount = kMeterCount };
    static const FxParam& info(uint32_t i) {
        static const char* const stdNames[kMeterStandards] = {
            "Streaming (-14)", "Apple Music (-16)", "Podcast (-16)", "EBU R128 (-23)", "US A/85 (-24)", "Live Event (-18)", "Custom" };
        static FxParam P[kMeterCount];
        static bool init = false;
        if (!init) {
            init = true;
            P[mtStandard]  = { "Standard",        "standard",  "",     0.f, (float)(kMeterStandards - 1), 0.f, fxInt, stdNames, kMeterStandards };
            P[mtTarget]    = { "Custom Target",   "target",    "LUFS", -36.f, -6.f, -16.f, 0, nullptr, 0 };
            P[mtCeiling]   = { "Custom Ceiling",  "ceiling",   "dBTP", -6.f,   0.f,  -1.f, 0, nullptr, 0 };
            P[mtAutoReset] = { "Restart on Play", "autoreset", "",      0.f,   1.f,   1.f, fxInt | fxBool, nullptr, 0 };
            P[mtReset]     = { "Reset",           "reset",     "",      0.f,   1.f,   0.f, fxInt | fxBool, nullptr, 0 };
            P[mtMom]       = { "Momentary",       "momentary", "LUFS", -70.f, 10.f, -70.f, fxOut, nullptr, 0 };
            P[mtShort]     = { "Short-term",      "shortterm", "LUFS", -70.f, 10.f, -70.f, fxOut, nullptr, 0 };
            P[mtInt]       = { "Integrated",      "integrated","LUFS", -70.f, 10.f, -70.f, fxOut, nullptr, 0 };
            P[mtLRA]       = { "Loudness Range",  "lra",       "LU",    0.f, 60.f,   0.f, fxOut, nullptr, 0 };
            P[mtTPMax]     = { "True Peak Max",   "tp_max",    "dBTP", -70.f, 12.f, -70.f, fxOut, nullptr, 0 };
            P[mtTPNow]     = { "True Peak",       "tp_now",    "dBTP", -70.f, 12.f, -70.f, fxOut, nullptr, 0 };
            P[mtMomMax]    = { "Momentary Max",   "mom_max",   "LUFS", -70.f, 10.f, -70.f, fxOut, nullptr, 0 };
            P[mtCorr]      = { "Correlation",     "corr",      "",     -1.f,   1.f,   0.f, fxOut, nullptr, 0 };
            P[mtTime]      = { "Measured",        "time",      "s",     0.f, 1e6f,   0.f, fxOut, nullptr, 0 };
            static char names[kMeterBands][16], syms[kMeterBands][12];
            for (int k = 0; k < kMeterBands; ++k) {
                std::snprintf(names[k], sizeof names[k], "Band %d", k + 1);
                std::snprintf(syms[k], sizeof syms[k], "band%d", k + 1);
                P[mtBand0 + k] = { names[k], syms[k], "dB", -100.f, 6.f, -100.f, fxOut, nullptr, 0 };
            }
        }
        return P[i < (uint32_t)kMeterCount ? i : 0];
    }

    float params[kMeterCount];

    MeterEngine() { for (uint32_t i = 0; i < kMeterCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) {
        if (i >= kMeterCount) return;
        if (i == mtReset && (v > 0.5f) != (params[mtReset] > 0.5f)) pendingReset = true;   // any flip of the button restarts
        params[i] = v;
    }
    void setPlaying(bool p) {
        if (p && !playing && params[mtAutoReset] > 0.5f) pendingReset = true;
        playing = p;
    }
    float output(uint32_t i) const {
        switch (i) {
        case mtMom:    return mMom;
        case mtShort:  return mShort;
        case mtInt:    return mInt;
        case mtLRA:    return mLRA;
        case mtTPMax:  return std::max(-70.f, gainToDb(tpMax + 1e-9f));
        case mtTPNow:  return std::max(-70.f, gainToDb(tpNow + 1e-9f));
        case mtMomMax: return mMomMax;
        case mtCorr:   return mCorr;
        case mtTime:   return (float)(samples / fs_);
        default:
            if (i >= mtBand0 && i < (uint32_t)kMeterCount) return band[i - mtBand0];
            return 0.f;
        }
    }
    void setSampleRate(double fs) {
        fs_ = fs;
        km.setSampleRate(fs);
        corrA = (float)std::exp(-1.0 / (fs * 0.3));
        tpFall = (float)std::exp(-1.0 / (fs * 0.5));
        bandA = (float)std::exp(-1.0 / (fs * 0.25));
        for (int k = 0; k < kMeterBands; ++k) {
            const double f = meterBandHz(k);
            bandOn[k] = f < 0.45 * fs;
            if (bandOn[k]) { bp[k].bandpass(fs, f, 2.78); bp2[k] = bp[k]; }   // two in a row: 1/3 octave wide, steeper sides
        }
        reset();
    }
    void reset() {
        tp[0].reset(); tp[1].reset();
        for (int k = 0; k < kMeterBands; ++k) { bp[k].reset(); bp2[k].reset(); bandMs[k] = 0; band[k] = -100.f; }
        sLL = sRR = sLR = 0;
        clearProgramme();
    }

    // the programme readings (integrated, range, maxima, time); the running meters keep going
    void clearProgramme() {
        km.reset();   // the 400 ms and 3 s windows start empty, so nothing from before counts
        std::fill(iCount, iCount + kBins, 0u); std::fill(iPow, iPow + kBins, 0.0);
        std::fill(sCount, sCount + kBins, 0u); std::fill(sPow, sPow + kBins, 0.0);
        nI = 0; nS = 0; samples = 0;
        mInt = -70.f; mLRA = 0.f; mMomMax = -70.f; tpMax = 0.f;
        pendingReset = false;
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (pendingReset) clearProgramme();
        for (uint32_t i = 0; i < n; ++i) {
            const float l = inL[i], r = inR[i];
            outL[i] = l; outR[i] = r;
            if (km.process(l, r)) block();
            const float pk = std::max(tp[0].process(l), tp[1].process(r));
            tpMax = std::max(tpMax, pk);
            tpNow = pk > tpNow ? pk : tpNow * tpFall;
            sLL = corrA * sLL + (1 - corrA) * l * l;
            sRR = corrA * sRR + (1 - corrA) * r * r;
            sLR = corrA * sLR + (1 - corrA) * l * r;
            const float m = 0.5f * (l + r);
            for (int k = 0; k < kMeterBands; ++k) {
                if (!bandOn[k]) continue;
                const float y = bp2[k].process(bp[k].process(m));
                bandMs[k] = bandA * bandMs[k] + (1 - bandA) * y * y;
            }
        }
        samples += n;
        const double e = std::sqrt((double)sLL * sRR);
        mCorr = e > 1e-9 ? (float)std::max(-1.0, std::min(1.0, sLR / e)) : 0.f;
        for (int k = 0; k < kMeterBands; ++k)
            band[k] = bandOn[k] ? std::max(-100.f, 10.f * std::log10(bandMs[k] * 2.f + 1e-12f)) : -100.f;   // sine peak = 0 dB
    }

    // the result of the integrated gating, for tests
    float integrated() const { return mInt; }
    float range() const { return mLRA; }

private:
    static constexpr int kBins = 800;   // 0.1 LU from -70 to +10
    double fs_ = 48000.0;
    KMeter km;
    TruePeak tp[2];
    Biquad bp[kMeterBands], bp2[kMeterBands];
    bool bandOn[kMeterBands] = {};
    float bandMs[kMeterBands] = {}, band[kMeterBands] = {};
    float bandA = 0.999f, corrA = 0.999f, tpFall = 0.999f;
    float sLL = 0, sRR = 0, sLR = 0;
    float tpMax = 0, tpNow = 0;
    float mMom = -70, mShort = -70, mInt = -70, mLRA = 0, mMomMax = -70, mCorr = 0;
    uint64_t samples = 0;
    bool playing = false, pendingReset = false;
    // histograms of gated blocks: 400 ms (integrated) and 3 s (range), with the power in each bin
    uint32_t iCount[kBins] = {}, sCount[kBins] = {};
    double iPow[kBins] = {}, sPow[kBins] = {};
    uint64_t nI = 0, nS = 0;

    static int binOf(double lufs) { return std::max(0, std::min(kBins - 1, (int)std::floor((lufs + 70.0) * 10.0))); }
    static double powOf(double lufs) { return std::pow(10.0, (lufs + 0.691) / 10.0); }
    static double lufsOf(double p) { return -0.691 + 10.0 * std::log10(p + 1e-30); }

    // every 100 ms (a 75% overlap of the 400 ms blocks, a 97% overlap of the 3 s ones)
    void block() {
        const int seen = km.blocksSeen();
        const double mom = km.momentary(), st = km.shortTerm();
        mMom = seen >= 4 ? (float)std::max(-70.0, mom) : -70.f;
        mShort = seen >= 30 ? (float)std::max(-70.0, st) : mMom;
        if (seen >= 4 && mom >= -70.0) {
            const int b = binOf(mom); ++iCount[b]; iPow[b] += powOf(mom); ++nI;
            mMomMax = std::max(mMomMax, (float)mom);
        }
        if (seen >= 30 && st >= -70.0) { const int b = binOf(st); ++sCount[b]; sPow[b] += powOf(st); ++nS; }
        gate();
    }

    void gate() {
        // integrated: mean power over blocks above -70, then over blocks above (that - 10 LU)
        if (nI > 0) {
            double p = 0; uint64_t c = 0;
            for (int b = 0; b < kBins; ++b) { p += iPow[b]; c += iCount[b]; }
            const double rel = lufsOf(p / c) - 10.0;
            p = 0; c = 0;
            for (int b = 0; b < kBins; ++b) if (iCount[b] && lufsOf(iPow[b] / iCount[b]) >= rel) { p += iPow[b]; c += iCount[b]; }
            mInt = c ? (float)std::max(-70.0, lufsOf(p / c)) : -70.f;
        }
        // range: short-term values above -70 and above (their mean - 20 LU), 10th to 95th percentile
        if (nS > 0) {
            double p = 0; uint64_t c = 0;
            for (int b = 0; b < kBins; ++b) { p += sPow[b]; c += sCount[b]; }
            const double rel = lufsOf(p / c) - 20.0;
            uint64_t tot = 0;
            for (int b = 0; b < kBins; ++b) if (sCount[b] && lufsOf(sPow[b] / sCount[b]) >= rel) tot += sCount[b];
            if (tot < 2) { mLRA = 0.f; return; }
            const double q10 = 0.10 * (tot - 1), q95 = 0.95 * (tot - 1);
            double lo = 0, hi = 0; uint64_t run = 0; bool gotLo = false;
            for (int b = 0; b < kBins; ++b) {
                if (!sCount[b] || lufsOf(sPow[b] / sCount[b]) < rel) continue;
                const double v = lufsOf(sPow[b] / sCount[b]);
                run += sCount[b];
                if (!gotLo && (double)run > q10) { lo = v; gotLo = true; }
                if ((double)run > q95) { hi = v; break; }
            }
            mLRA = (float)std::max(0.0, hi - lo);
        }
    }
};

} // namespace afx
