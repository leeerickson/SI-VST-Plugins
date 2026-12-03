// Mid Echo: a delay that lives in the middle of the spectrum.
// Echoes are band-limited going in and inside the feedback loop, so each repeat
// gets a little thinner and darker, like tape. Tempo sync, ping-pong, wobble, ducking.
#pragma once
#include "DspCommon.hpp"
#include <vector>

enum MidEchoParam : uint32_t {
    meMix = 0, meSync, meDivision, meTime, meFeedback, meLowCut, meHighCut, mePingPong, meWobble, meDuck,
    meEchoLevel, meDuckGR, meTempo,
    kMidEchoParamCount
};

static const int kDivCount = 9;
static const char* const kDivNames[kDivCount] = { "1/16", "1/8 T", "1/8", "1/8 D", "1/4 T", "1/4", "1/4 D", "1/2", "1 bar" };
static const double kDivBeats[kDivCount] = { 0.25, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0 };

struct MidEchoParamInfo { const char* name; const char* symbol; const char* unit; float min, max, def; bool log, output, integer, boolean; };

inline MidEchoParamInfo getMidEchoParamInfo(uint32_t i) {
    switch (i) {
    case meMix:       return { "Mix",       "mix",      "%",   0.f,   100.f,   30.f, false, false, false, false };
    case meSync:      return { "Sync",      "sync",     "",    0.f,     1.f,    1.f, false, false, true,  true  };
    case meDivision:  return { "Division",  "division", "",    0.f,     8.f,    5.f, false, false, true,  false };
    case meTime:      return { "Time",      "time",     "ms", 20.f,  2000.f,  375.f, true,  false, false, false };
    case meFeedback:  return { "Feedback",  "feedback", "%",   0.f,    95.f,   40.f, false, false, false, false };
    case meLowCut:    return { "Low Cut",   "lowcut",   "Hz", 60.f,  2000.f,  300.f, true,  false, false, false };
    case meHighCut:   return { "High Cut",  "highcut",  "Hz", 1000.f, 16000.f, 4000.f, true, false, false, false };
    case mePingPong:  return { "Ping-Pong", "pingpong", "",    0.f,     1.f,    0.f, false, false, true,  true  };
    case meWobble:    return { "Wobble",    "wobble",   "%",   0.f,   100.f,   15.f, false, false, false, false };
    case meDuck:      return { "Duck",      "duck",     "%",   0.f,   100.f,    0.f, false, false, false, false };
    case meEchoLevel: return { "Echo Level","echo_lvl", "dB", -60.f,    6.f,  -60.f, false, true,  false, false };
    case meDuckGR:    return { "Duck GR",   "duck_gr",  "dB",  0.f,    24.f,    0.f, false, true,  false, false };
    case meTempo:     return { "Host Tempo","tempo",    "BPM", 20.f,  400.f,  120.f, false, true,  false, false };
    }
    return { "?", "unknown", "", 0.f, 1.f, 0.f, false, false, false, false };
}

namespace afx {

class MidEchoEngine {
public:
    static constexpr double kMaxSeconds = 4.2;
    float params[kMidEchoParamCount] = {};
    float meterEcho = -60.f, meterDuck = 0.f;

    MidEchoEngine() {
        for (uint32_t i = 0; i < kMidEchoParamCount; ++i) params[i] = getMidEchoParamInfo(i).def;
        setSampleRate(48000.0);
    }

    void setParam(uint32_t i, float v) { if (i < kMidEchoParamCount) { params[i] = v; dirty = true; } }
    void setTempo(double bpm) { if (bpm > 20.0 && bpm < 400.0 && std::fabs(bpm - bpm_) > 1e-3) { bpm_ = bpm; } }
    double tempo() const { return bpm_; }

    // the echo time in milliseconds the engine is aiming for right now
    double targetMs() const {
        if (params[meSync] > 0.5f) {
            const int d = std::max(0, std::min(kDivCount - 1, (int)std::lround(params[meDivision])));
            return std::min(kMaxSeconds * 1000.0 - 50.0, kDivBeats[d] * 60000.0 / bpm_);
        }
        return params[meTime];
    }

    void setSampleRate(double fs) {
        fs_ = fs;
        const size_t n = (size_t)(fs * kMaxSeconds) + 8;
        for (int c = 0; c < 2; ++c) line[c].assign(n, 0.f);
        dirty = true;
        reset();
    }

    void reset() {
        for (int c = 0; c < 2; ++c) {
            std::fill(line[c].begin(), line[c].end(), 0.f);
            inHP[c].reset(); inLP[c].reset(); fbHP[c].reset(); fbLP[c].reset();
            fbState[c] = 0.f;
        }
        wpos = 0; duckEnv = 0.f; duckGr = 0.f; ph1 = ph2 = 0.0;
        update();
        curDelay = targetMs() * 0.001 * fs_;
        sMix.setTime(fs_, 30.0); sMix.snap(params[meMix] * 0.01f);
        sFb.setTime(fs_, 30.0);  sFb.snap(params[meFeedback] * 0.01f);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        sMix.target = params[meMix] * 0.01f;
        sFb.target = params[meFeedback] * 0.01f;
        const double tgt = std::max(2.0, targetMs() * 0.001 * fs_);
        const bool ping = params[mePingPong] > 0.5f;
        const float wob = params[meWobble] * 0.01f, duck = params[meDuck] * 0.01f;
        const double wowInc = 2 * kPi * 0.55 / fs_, flutInc = 2 * kPi * 6.3 / fs_;
        const double wowDepth = 0.0035 * fs_ * wob, flutDepth = 0.00035 * fs_ * wob;
        const float dA = (float)std::exp(-1.0 / (fs_ * 0.005)), dR = (float)std::exp(-1.0 / (fs_ * 0.250));
        const float gA = (float)std::exp(-1.0 / (fs_ * 0.010)), gR = (float)std::exp(-1.0 / (fs_ * 0.300));
        // time changes glide like a tape machine (about 150 ms to settle)
        const double glide = 1.0 - std::exp(-1.0 / (fs_ * 0.05));
        const size_t D = line[0].size();
        float pkWet = 0.f, maxDuck = 0.f;

        for (uint32_t i = 0; i < n; ++i) {
            const float mix = sMix.next(), fb = sFb.next();
            curDelay += (tgt - curDelay) * glide;
            ph1 += wowInc; ph2 += flutInc;
            if (ph1 > 2 * kPi) ph1 -= 2 * kPi;
            if (ph2 > 2 * kPi) ph2 -= 2 * kPi;
            const double mod = wowDepth * (1.0 + std::sin(ph1)) + flutDepth * (1.0 + std::sin(ph2));

            const float xL = inL[i], xR = inR[i];
            float rd[2];
            for (int c = 0; c < 2; ++c) {
                // right channel wobbles slightly differently so the stereo image breathes
                const double d = std::min((double)D - 4, curDelay + mod * (c ? 0.85 : 1.0));
                rd[c] = readFrac(c, d);
            }

            // into the lines: band-limited input plus filtered, gently saturated feedback
            float in[2];
            if (ping) {
                const float m = 0.5f * (xL + xR);
                in[0] = inLP[0].process(inHP[0].process(m));
                in[1] = 0.f;
            } else {
                in[0] = inLP[0].process(inHP[0].process(xL));
                in[1] = inLP[1].process(inHP[1].process(xR));
            }
            for (int c = 0; c < 2; ++c) {
                const float src = ping ? rd[1 - c] : rd[c];   // ping-pong: each side feeds the other
                const float f = fbLP[c].process(fbHP[c].process(src));
                fbState[c] = std::tanh(f * fb * 1.1f) / 1.1f;
                line[c][wpos] = in[c] + fbState[c];
            }
            wpos = (wpos + 1) % D;

            // ducking: echoes step back while you are playing or talking
            float g = 1.f;
            if (duck > 0.f) {
                const float a = std::max(std::fabs(xL), std::fabs(xR));
                duckEnv = a > duckEnv ? dA * duckEnv + (1 - dA) * a : dR * duckEnv + (1 - dR) * a;
                const float lvl = gainToDb(duckEnv + 1e-9f);
                const float t = std::max(0.f, std::min(1.f, (lvl + 45.f) / 30.f)) * 20.f * duck;
                duckGr = t > duckGr ? gA * duckGr + (1 - gA) * t : gR * duckGr + (1 - gR) * t;
                g = dbToGain(-duckGr);
                maxDuck = std::max(maxDuck, duckGr);
            } else duckGr = 0.f;

            const float wL = rd[0] * g * mix, wR = rd[1] * g * mix;
            outL[i] = xL + wL; outR[i] = xR + wR;
            pkWet = std::max(pkWet, std::max(std::fabs(wL), std::fabs(wR)));
        }
        meterEcho = std::max(-60.f, gainToDb(pkWet));
        meterDuck = maxDuck;
    }

private:
    double fs_ = 48000.0, bpm_ = 120.0, curDelay = 0.0, ph1 = 0.0, ph2 = 0.0;
    bool dirty = true;
    std::vector<float> line[2];
    size_t wpos = 0;
    Biquad inHP[2], inLP[2], fbHP[2], fbLP[2];
    float fbState[2] = {}, duckEnv = 0.f, duckGr = 0.f;
    Smoother sMix, sFb;

    // cubic (Hermite) read so wobble and time glides stay clean
    float readFrac(int c, double back) const {
        const std::vector<float>& b = line[c];
        const size_t D = b.size();
        const double p = (double)wpos - back + (double)D * 2.0;
        const size_t i1 = (size_t)p % D;
        const float f = (float)(p - std::floor(p));
        const float y0 = b[(i1 + D - 1) % D], y1 = b[i1], y2 = b[(i1 + 1) % D], y3 = b[(i1 + 2) % D];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    void update() {
        dirty = false;
        const double lo = params[meLowCut], hi = std::max((double)params[meHighCut], lo * 1.5);
        for (int c = 0; c < 2; ++c) {
            keep(inHP[c], [&](Biquad& b) { b.highpass(fs_, lo, kSqrtHalf); });
            keep(inLP[c], [&](Biquad& b) { b.lowpass(fs_, hi, kSqrtHalf); });
            // gentler filters inside the loop: repeats lose a little more each time
            keep(fbHP[c], [&](Biquad& b) { b.highpass(fs_, lo * 0.7, 0.6); });
            keep(fbLP[c], [&](Biquad& b) { b.lowpass(fs_, hi * 1.3, 0.6); });
        }
    }
    template <class F> static void keep(Biquad& b, F design) { const double z1 = b.z1, z2 = b.z2; design(b); b.z1 = z1; b.z2 = z2; }
};

} // namespace afx
