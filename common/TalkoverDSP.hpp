// SI Talkover engine: makes room in a music bed for a voice, only where the voice needs it.
//
// The music and the voice are each split into six octave bands (200 Hz to 6.4 kHz). While the
// voice is talking, each band of the music is cut by just enough to sit Clarity dB under the
// voice in that band (up to Amount), and only in bands where the voice really has energy. So the
// beat, the bass and the cymbals carry on, and the words come through. Duck adds an ordinary
// whole-signal drop on top, for a classic radio ducker. Attack and Release set how fast it moves.
//
// The voice arrives on the sidechain, or from an SI Chord Sender on the mic track (the shared
// chord bus), which also works in OBS where plugins have no sidechain. No latency.
#pragma once
#include "DspCommon.hpp"
#include "FxParams.hpp"
#include "ChordBus.hpp"
#include <cmath>
#include <algorithm>

namespace afx {
namespace talk {

static constexpr int kBands = 6;
inline double bandHz(int k) { return 200.0 * std::pow(2.0, k); }   // 200, 400, 800, 1.6k, 3.2k, 6.4k
// how much each band matters to hearing words (the 1-4 kHz bands carry most of them)
static const float kWeight[kBands] = { 0.55f, 0.85f, 1.0f, 1.0f, 1.0f, 0.7f };

enum TkParam : uint32_t {
    tkSource = 0, tkAmount, tkClarity, tkDuck, tkThreshold, tkAttack, tkRelease, tkDelta,
    // readings
    oVoice, oActive, oTotal, oListen,
    oCut0,
    oMusic0 = oCut0 + kBands,
    oVoiceB0 = oMusic0 + kBands,
    kTkCount = oVoiceB0 + kBands
};

// Voice from: the sidechain, or one of the names on the chord bus
static const char* const* sourceNames() {
    static const char* n[1 + bus::kLabels];
    static bool built = false;
    if (!built) { built = true; n[0] = "Sidechain"; for (int i = 0; i < bus::kLabels; ++i) n[1 + i] = bus::kLabelNames[i]; }
    return n;
}

inline const FxParam& info(uint32_t i) {
    static FxParam P[kTkCount];
    static bool built = false;
    if (!built) {
        built = true;
        P[tkSource]    = { "Voice From",  "source",    "",    0.f, (float)bus::kLabels, (float)(1 + bus::kMic), fxInt, sourceNames(), 1 + bus::kLabels };
        P[tkAmount]    = { "Amount",      "amount",    "dB",  0.f, 24.f,  9.f, 0, nullptr, 0 };
        P[tkClarity]   = { "Clarity",     "clarity",   "dB",  0.f, 18.f,  6.f, 0, nullptr, 0 };
        P[tkDuck]      = { "Duck",        "duck",      "dB",  0.f, 20.f,  2.f, 0, nullptr, 0 };
        P[tkThreshold] = { "Voice Above", "threshold", "dB", -70.f, -10.f, -45.f, 0, nullptr, 0 };
        P[tkAttack]    = { "Attack",      "attack",    "ms",  2.f, 200.f, 15.f, fxLog, nullptr, 0 };
        P[tkRelease]   = { "Release",     "release",   "ms", 50.f, 3000.f, 500.f, fxLog, nullptr, 0 };
        P[tkDelta]     = { "Hear Removed","delta",     "",    0.f,  1.f,  0.f, fxInt | fxBool, nullptr, 0 };
        P[oVoice]      = { "Voice Level", "out_voice", "dB", -90.f, 6.f, -90.f, fxOut, nullptr, 0 };
        P[oActive]     = { "Talking",     "out_active","",    0.f,  1.f,  0.f, fxOut, nullptr, 0 };
        P[oTotal]      = { "Reduction",   "out_total", "dB",  0.f, 48.f,  0.f, fxOut, nullptr, 0 };
        P[oListen]     = { "Voice Link",  "out_link",  "",    0.f,  2.f,  0.f, fxOut, nullptr, 0 };
        static char nm[3][kBands][20], sy[3][kBands][16];
        static const char* const what[3] = { "Cut", "Music", "Voice" };
        static const char* const sym[3] = { "cut", "music", "voiceb" };
        for (int g = 0; g < 3; ++g)
            for (int k = 0; k < kBands; ++k) {
                const double f = bandHz(k);
                if (f >= 1000) std::snprintf(nm[g][k], sizeof nm[g][k], "%s %.1fk", what[g], f / 1000.0);
                else std::snprintf(nm[g][k], sizeof nm[g][k], "%s %.0f", what[g], f);
                std::snprintf(sy[g][k], sizeof sy[g][k], "out_%s%d", sym[g], k + 1);
                P[oCut0 + g * kBands + k] = { nm[g][k], sy[g][k], "dB", g == 0 ? 0.f : -90.f, g == 0 ? 24.f : 6.f, g == 0 ? 0.f : -90.f, fxOut, nullptr, 0 };
            }
    }
    return P[i < (uint32_t)kTkCount ? i : 0];
}

class TalkEngine {
public:
    enum { kCount = kTkCount };
    static const FxParam& info(uint32_t i) { return talk::info(i); }
    float params[kTkCount];

    TalkEngine() { for (uint32_t i = 0; i < kTkCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kTkCount) params[i] = v; }
    void setListenState(int s) { listenState = s; }
    float output(uint32_t i) const {
        if (i == oVoice) return voiceDb;
        if (i == oActive) return active ? 1.f : 0.f;
        if (i == oTotal) return mTotal;
        if (i == oListen) return (float)listenState;
        if (i >= oCut0 && i < oCut0 + kBands) return cut[i - oCut0];
        if (i >= oMusic0 && i < oMusic0 + kBands) return mDb[i - oMusic0];
        if (i >= oVoiceB0 && i < oVoiceB0 + kBands) return vDb[i - oVoiceB0];
        return 0.f;
    }
    void setSampleRate(double fs) {
        fs_ = fs;
        for (int k = 0; k < kBands; ++k) {
            const double f = std::min(bandHz(k), 0.42 * fs);
            for (int s = 0; s < 2; ++s) { va[k][s].bandpass(fs, f, 0.91); ma[k][s].bandpass(fs, f, 0.91); }   // two in a row: an octave wide
        }
        envA = (float)std::exp(-1.0 / (fs * 0.020));
        reset();
    }
    void reset() {
        for (int k = 0; k < kBands; ++k) {
            for (int s = 0; s < 2; ++s) { va[k][s].reset(); ma[k][s].reset(); }
            for (int c = 0; c < 2; ++c) eq[k][c].reset();
            vMs[k] = mMs[k] = 0; vSlow[k] = -90.f; cut[k] = 0; vDb[k] = mDb[k] = -90.f; applied[k] = 999.f;
        }
        duck = 0; hold = 0; active = false; voiceDb = -90.f; mTotal = 0;
        for (int k = 0; k < kBands; ++k) design(k, 0.f);
    }

    // l, r: the music; vl, vr: the voice. Any block size.
    void process(const float* l, const float* r, const float* vl, const float* vr, float* outL, float* outR, uint32_t n) {
        for (uint32_t off = 0; off < n; ) {
            const uint32_t m = std::min<uint32_t>(kChunk, n - off);
            chunk(l + off, r + off, vl + off, vr + off, outL + off, outR + off, m);
            off += m;
        }
    }

private:
    static constexpr uint32_t kChunk = 32;
    double fs_ = 48000.0;
    Biquad va[kBands][2], ma[kBands][2];   // analysis: voice, music
    Biquad eq[kBands][2];                  // the cuts, per channel
    float vMs[kBands] = {}, mMs[kBands] = {}, vSlow[kBands] = {}, vDb[kBands] = {}, mDb[kBands] = {};
    float cut[kBands] = {}, applied[kBands] = {};
    float duck = 0, envA = 0.999f, voiceDb = -90.f, mTotal = 0, hold = 0;
    bool active = false;
    int listenState = 0;

    void design(int k, float db) {
        if (std::fabs(db - applied[k]) < 0.01f) return;
        applied[k] = db;
        const double f = std::min(bandHz(k), 0.42 * fs_);
        Biquad t; t.peaking(fs_, f, 1.41, -db);
        for (int c = 0; c < 2; ++c) { eq[k][c].b0 = t.b0; eq[k][c].b1 = t.b1; eq[k][c].b2 = t.b2; eq[k][c].a1 = t.a1; eq[k][c].a2 = t.a2; }
    }

    void chunk(const float* l, const float* r, const float* vl, const float* vr, float* outL, float* outR, uint32_t n) {
        // 1. listen: band energies of the voice and the music
        for (uint32_t i = 0; i < n; ++i) {
            const float v = 0.5f * (vl[i] + vr[i]), mu = 0.5f * (l[i] + r[i]);
            for (int k = 0; k < kBands; ++k) {
                const float yv = va[k][1].process(va[k][0].process(v));
                const float ym = ma[k][1].process(ma[k][0].process(mu));
                vMs[k] = envA * vMs[k] + (1 - envA) * yv * yv;
                mMs[k] = envA * mMs[k] + (1 - envA) * ym * ym;
            }
        }
        const float dt = n / (float)fs_;
        float vSum = 0, vMax = -90.f;
        for (int k = 0; k < kBands; ++k) {
            vSum += vMs[k];
            vDb[k] = std::max(-90.f, 10.f * std::log10(vMs[k] * 2.f + 1e-12f));
            mDb[k] = std::max(-90.f, 10.f * std::log10(mMs[k] * 2.f + 1e-12f));
            // the voice's shape: rises at once, settles over 300 ms, so the gaps between syllables don't count
            const float a = std::exp(-dt / 0.3f);
            vSlow[k] = vDb[k] > vSlow[k] ? vDb[k] : a * vSlow[k] + (1 - a) * vDb[k];
            vMax = std::max(vMax, vSlow[k]);
        }
        voiceDb = std::max(-90.f, 10.f * std::log10(vSum * 2.f + 1e-12f));
        // 2. is someone talking? (with a 250 ms hold over the gaps between words)
        if (voiceDb > params[tkThreshold]) { active = true; hold = 0.25f; }
        else if ((hold -= dt) <= 0) active = false;
        // 3. how much each band of the music should step back
        const float amount = params[tkAmount], clarity = params[tkClarity];
        const float aAtt = std::exp(-dt / (params[tkAttack] * 0.001f)), aRel = std::exp(-dt / (params[tkRelease] * 0.001f));
        float maxCut = 0;
        for (int k = 0; k < kBands; ++k) {
            float want = 0;
            if (active && vSlow[k] > vMax - 24.f) {   // only where the voice has something to say
                want = std::min(amount, std::max(0.f, mDb[k] - vSlow[k] + clarity)) * kWeight[k];
            }
            const float a = want > cut[k] ? aAtt : aRel;
            cut[k] = a * cut[k] + (1 - a) * want;
            maxCut = std::max(maxCut, cut[k]);
            design(k, cut[k]);
        }
        const float dWant = active ? params[tkDuck] : 0.f;
        duck = (dWant > duck ? aAtt : aRel) * duck + (1 - (dWant > duck ? aAtt : aRel)) * dWant;
        mTotal = maxCut + duck;
        // 4. apply: the six cuts, then the duck
        const float g = dbToGain(-duck);
        const bool delta = params[tkDelta] > 0.5f;
        for (uint32_t i = 0; i < n; ++i) {
            float yl = l[i], yr = r[i];
            for (int k = 0; k < kBands; ++k) { yl = eq[k][0].process(yl); yr = eq[k][1].process(yr); }
            yl *= g; yr *= g;
            if (delta) { yl = l[i] - yl; yr = r[i] - yr; }
            outL[i] = yl; outR[i] = yr;
        }
    }
};

} // namespace talk
} // namespace afx
