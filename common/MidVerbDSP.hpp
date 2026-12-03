// Mid Verb: a simple reverb that only lives in the middle of the spectrum.
//
// dry ──────────────────────────────────────────────┐
// in ─> pre-delay ─> band-pass (in) ─> diffusion ─> 8-line FDN ─> band-pass (out) ─> width ─> mix ─> out
//
// The wet path is band-limited twice (before and after the tank, 12 dB/oct each,
// so 24 dB/oct overall), and the tank's damping tracks the high cut so the tail
// darkens naturally instead of ringing.
#pragma once
#include "DspCommon.hpp"
#include <vector>

enum MidVerbParam : uint32_t {
    mvMix = 0, mvLength, mvPreDelay, mvLowCut, mvHighCut, mvWidth,
    mvWetLevel,          // output: wet peak, dB
    kMidVerbParamCount
};

struct MidVerbParamInfo { const char* name; const char* symbol; const char* unit; float min, max, def; bool log, output; };

inline MidVerbParamInfo getMidVerbParamInfo(uint32_t i) {
    switch (i) {
    case mvMix:      return { "Mix",       "mix",      "%",    0.f,   100.f,   25.f, false, false };
    case mvLength:   return { "Length",    "length",   "s",   0.3f,    10.f,   1.8f, true,  false };
    case mvPreDelay: return { "Pre-delay", "predelay", "ms",   0.f,   200.f,   20.f, false, false };
    case mvLowCut:   return { "Low Cut",   "lowcut",   "Hz", 100.f,  1000.f,  300.f, true,  false };
    case mvHighCut:  return { "High Cut",  "highcut",  "Hz", 2000.f, 12000.f, 5000.f, true, false };
    case mvWidth:    return { "Width",     "width",    "%",    0.f,   150.f,  100.f, false, false };
    case mvWetLevel: return { "Wet Level", "wetlvl",   "dB", -60.f,     6.f,  -60.f, false, true };
    }
    return { "?", "unknown", "", 0.f, 1.f, 0.f, false, false };
}

namespace afx {

class MidVerbEngine {
public:
    float params[kMidVerbParamCount] = {};
    float meterWet = -60.f;

    static constexpr int N = 8;

    MidVerbEngine() {
        for (uint32_t i = 0; i < kMidVerbParamCount; ++i) params[i] = getMidVerbParamInfo(i).def;
        setSampleRate(48000.0);
    }

    void setParam(uint32_t i, float v) { if (i < kMidVerbParamCount) { params[i] = v; dirty = true; } }

    void setSampleRate(double fs) {
        fs_ = fs;
        const double r = fs / 48000.0;
        // tank: mutually prime-ish lengths, room for the largest size
        static const int base[N] = { 1499, 1877, 2137, 2467, 2741, 3089, 3371, 3797 };
        for (int i = 0; i < N; ++i) {
            baseLen[i] = base[i] * r;
            line[i].assign((size_t)(base[i] * r * kMaxSize) + 8, 0.f);
        }
        static const int ap[4] = { 142, 107, 379, 277 };
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < 4; ++k) diff[c][k].assign((size_t)((ap[k] + c * 23) * r) + 1, 0.f);
        pre[0].assign((size_t)(fs * 0.25) + 2, 0.f);
        pre[1] = pre[0];
        dirty = true;
        reset();
    }

    void reset() {
        for (int i = 0; i < N; ++i) { std::fill(line[i].begin(), line[i].end(), 0.f); pos[i] = 0; lp[i] = 0.f; }
        for (int c = 0; c < 2; ++c) {
            for (int k = 0; k < 4; ++k) { std::fill(diff[c][k].begin(), diff[c][k].end(), 0.f); dpos[c][k] = 0; }
            std::fill(pre[c].begin(), pre[c].end(), 0.f);
            for (auto* b : { &inHP[c], &inLP[c], &outHP[c], &outLP[c] }) b->reset();
        }
        prePos = 0;
        update();
        sMix.setTime(fs_, 30.0);   sMix.snap(params[mvMix] * 0.01f);
        sWidth.setTime(fs_, 30.0); sWidth.snap(params[mvWidth] * 0.01f);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        sMix.target = params[mvMix] * 0.01f;
        sWidth.target = params[mvWidth] * 0.01f;
        const size_t preLen = pre[0].size();
        const size_t preDelay = std::min(preLen - 1, (size_t)(params[mvPreDelay] * 0.001 * fs_));
        float pk = 0.f;

        for (uint32_t s = 0; s < n; ++s) {
            const float dl = inL[s], dr = inR[s];

            // pre-delay
            pre[0][prePos] = dl; pre[1][prePos] = dr;
            const size_t rp = (prePos + preLen - preDelay) % preLen;
            prePos = (prePos + 1) % preLen;
            float x[2] = { pre[0][rp], pre[1][rp] };

            // band-limit going in, then diffuse
            for (int c = 0; c < 2; ++c) {
                float v = inLP[c].process(inHP[c].process(x[c]));
                for (int k = 0; k < 4; ++k) {
                    std::vector<float>& b = diff[c][k];
                    size_t& p = dpos[c][k];
                    const float d = b[p];
                    const float w = v + 0.6f * d;     // Schroeder allpass
                    b[p] = w;
                    v = d - 0.6f * w;
                    p = (p + 1) % b.size();
                }
                x[c] = v;
            }

            // FDN: read, damp, decay
            float y[N];
            for (int i = 0; i < N; ++i) {
                const std::vector<float>& b = line[i];
                const size_t len = curLen[i];
                const float out = b[(pos[i] + b.size() - len) % b.size()];
                lp[i] += dampA * (out - lp[i]);       // high-frequency decay tracks the high cut
                y[i] = lp[i] * gain[i];
            }
            // 8x8 Hadamard mix (energy preserving)
            hadamard8(y);
            for (int i = 0; i < N; ++i) {
                const float inj = (i & 1) ? x[1] : x[0];
                std::vector<float>& b = line[i];
                b[pos[i]] = y[i] + inj * ((i & 2) ? -0.5f : 0.5f);
                pos[i] = (pos[i] + 1) % b.size();
            }

            // taps -> stereo, band-limit coming out
            float wl = 0.f, wr = 0.f;
            for (int i = 0; i < N; ++i) {
                const float t = lp[i] * ((i & 4) ? -1.f : 1.f);
                if (i & 1) wr += t; else wl += t;
            }
            wl = outLP[0].process(outHP[0].process(wl * 0.5f));
            wr = outLP[1].process(outHP[1].process(wr * 0.5f));

            // width on the wet signal only
            const float w = sWidth.next();
            const float M = 0.5f * (wl + wr), S = 0.5f * (wl - wr) * w;
            wl = M + S; wr = M - S;
            pk = std::max(pk, std::max(std::fabs(wl), std::fabs(wr)));

            // equal-power mix
            const float m = sMix.next();
            const float gd = std::cos(m * 1.5707963f), gw = std::sin(m * 1.5707963f);
            outL[s] = dl * gd + wl * gw;
            outR[s] = dr * gd + wr * gw;
        }
        meterWet = std::max(-60.f, gainToDb(pk));
    }

private:
    static constexpr double kMaxSize = 1.45;
    double fs_ = 48000.0;
    bool dirty = true;
    std::vector<float> line[N];
    size_t pos[N] = {}, curLen[N] = {};
    double baseLen[N] = {};
    float gain[N] = {}, lp[N] = {};
    float dampA = 0.5f;
    std::vector<float> diff[2][4];
    size_t dpos[2][4] = {};
    std::vector<float> pre[2];
    size_t prePos = 0;
    Biquad inHP[2], inLP[2], outHP[2], outLP[2];
    Smoother sMix, sWidth;

    static inline void hadamard8(float* v) {
        for (int h = 1; h < N; h <<= 1)
            for (int i = 0; i < N; i += h << 1)
                for (int j = i; j < i + h; ++j) { const float a = v[j], b = v[j + h]; v[j] = a + b; v[j + h] = a - b; }
        const float k = 0.35355339f;   // 1/sqrt(8)
        for (int i = 0; i < N; ++i) v[i] *= k;
    }

    void update() {
        dirty = false;
        const double rt60 = std::max(0.1f, params[mvLength]);
        // longer reverbs get a slightly bigger room
        const double size = std::min(kMaxSize, std::max(0.6, 0.55 + rt60 * 0.12));
        for (int i = 0; i < N; ++i) {
            curLen[i] = (size_t)std::max(16.0, baseLen[i] * size);
            if (curLen[i] >= line[i].size()) curLen[i] = line[i].size() - 1;
            gain[i] = (float)std::pow(10.0, -3.0 * curLen[i] / (rt60 * fs_));
        }
        const double lo = params[mvLowCut], hi = params[mvHighCut];
        for (int c = 0; c < 2; ++c) {
            setKeep(inHP[c], [&](Biquad& b) { b.highpass(fs_, lo, kSqrtHalf); });
            setKeep(inLP[c], [&](Biquad& b) { b.lowpass(fs_, hi, kSqrtHalf); });
            setKeep(outHP[c], [&](Biquad& b) { b.highpass(fs_, lo, kSqrtHalf); });
            setKeep(outLP[c], [&](Biquad& b) { b.lowpass(fs_, hi, kSqrtHalf); });
        }
        dampA = (float)(1.0 - std::exp(-2.0 * kPi * std::min(hi * 1.3, fs_ * 0.45) / fs_));
    }

    template <class F> static void setKeep(Biquad& b, F design) {
        const double z1 = b.z1, z2 = b.z2;
        design(b);
        b.z1 = z1; b.z2 = z2;
    }
};

} // namespace afx
