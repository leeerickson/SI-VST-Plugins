// Reverb, Compressor and EQ engines for the SI effect plugins.
#pragma once
#include "DspCommon.hpp"
#include "FxParams.hpp"
#include "FxModDelay.hpp"
#include <vector>

namespace afx {

// =====================================================================================
// Reverb: early reflections + diffusion + modulated 8-line feedback delay network.
// Decay is set as RT60 (seconds), the time for the tail to fall 60 dB.
// =====================================================================================
enum ReverbParam : uint32_t { rvMix = 0, rvDecay, rvPreDelay, rvSize, rvDamping, rvLowCut, rvEarly, rvDiffusion, rvWidth, rvMod, rvFreeze,
                              rvWet, kReverbCount };

class ReverbEngine {
public:
    enum { kCount = kReverbCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kReverbCount] = {
            { "Mix",       "mix",       "%",   0.f, 100.f,  25.f, 0, nullptr, 0 },
            { "Decay",     "decay",     "s",   0.2f, 20.f,   2.0f, fxLog, nullptr, 0 },
            { "Pre-delay", "predelay",  "ms",  0.f, 250.f,  20.f, 0, nullptr, 0 },
            { "Size",      "size",      "%",   0.f, 100.f,  60.f, 0, nullptr, 0 },
            { "Damping",   "damping",   "Hz", 1000.f, 20000.f, 6500.f, fxLog, nullptr, 0 },
            { "Low Cut",   "lowcut",    "Hz", 20.f, 1000.f,  80.f, fxLog, nullptr, 0 },
            { "Early",     "early",     "%",   0.f, 100.f,  40.f, 0, nullptr, 0 },
            { "Diffusion", "diffusion", "%",   0.f, 100.f,  80.f, 0, nullptr, 0 },
            { "Width",     "width",     "%",   0.f, 150.f, 100.f, 0, nullptr, 0 },
            { "Modulation","mod",       "%",   0.f, 100.f,  20.f, 0, nullptr, 0 },
            { "Freeze",    "freeze",    "",    0.f,   1.f,   0.f, fxInt | fxBool, nullptr, 0 },
            { "Wet Level", "wet_lvl",   "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kReverbCount ? i : 0];
    }
    float params[kReverbCount];
    float wetLvl = -60.f;

    ReverbEngine() { for (uint32_t i = 0; i < kReverbCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kReverbCount) { params[i] = v; dirty = true; } }
    float output(uint32_t) const { return wetLvl; }
    void setSampleRate(double fs) {
        fs_ = fs;
        pre.init((size_t)(fs * 0.3));
        er.init((size_t)(fs * 0.25));
        for (auto& l : fdn) l.init((size_t)(fs * 0.4));
        for (auto& a : ap) a.init((size_t)(fs * 0.03));
        dirty = true; reset();
    }
    void reset() {
        pre.clear(); er.clear(); for (auto& l : fdn) l.clear(); for (auto& a : ap) a.clear();
        for (int k = 0; k < 8; ++k) { lp[k] = 0.f; }
        hp.reset(); ph = 0.0; update();
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const bool freeze = params[rvFreeze] > 0.5f;
        const float m = params[rvMix] * 0.01f, gDry = std::cos(m * 1.5707963f), gWet = std::sin(m * 1.5707963f);
        const float early = params[rvEarly] * 0.01f, late = 1.f - 0.5f * early;
        const float width = params[rvWidth] * 0.01f, diff = 0.35f + 0.4f * params[rvDiffusion] * 0.01f;
        const double preD = std::max(1.0, params[rvPreDelay] * 0.001 * fs_);
        const double modDepth = params[rvMod] * 0.01 * 0.0012 * fs_, modInc = 2 * kPi * 0.7 / fs_;
        const float damp = freeze ? 1.f : dampA;
        float pk = 0.f;
        for (uint32_t i = 0; i < n; ++i) {
            const float xL = inL[i], xR = inR[i];
            const float mono = freeze ? 0.f : hp.process(0.5f * (xL + xR));
            const float pd = pre.read(preD); pre.push(mono);
            // early reflections: taps spread across left and right
            er.push(pd);
            float eL = 0.f, eR = 0.f;
            for (int t = 0; t < 12; ++t) { const float v = er.read(erTap[t]) * erGain[t]; if (t & 1) eR += v; else eL += v; }
            // diffusion: four allpasses in series
            float d = pd;
            for (int k = 0; k < 4; ++k) {
                const float dl = ap[k].read(apLen[k]);
                const float v = d + diff * dl; ap[k].push(v); d = dl - diff * v;
            }
            // late field: modulated FDN
            ph += modInc; if (ph > 2 * kPi) ph -= 2 * kPi;
            float o[8];
            for (int k = 0; k < 8; ++k) o[k] = fdn[k].read(fdnLen[k] + modDepth * std::sin(ph + k * 0.785));
            float h[8]; for (int k = 0; k < 8; ++k) h[k] = o[k];
            for (int len = 1; len < 8; len <<= 1)
                for (int a = 0; a < 8; a += len * 2)
                    for (int b = a; b < a + len; ++b) { const float u = h[b], v = h[b + len]; h[b] = u + v; h[b + len] = u - v; }
            for (int k = 0; k < 8; ++k) {
                lp[k] += damp * (h[k] * 0.35355339f * (freeze ? 1.f : g[k]) - lp[k]);
                fdn[k].push(lp[k] + d * ((k & 1) ? -0.35f : 0.35f));
            }
            const float lL = (o[0] + o[2] + o[4] + o[6]) * 0.5f, lR = (o[1] + o[3] + o[5] + o[7]) * 0.5f;
            float wL = eL * early * 0.8f + lL * late, wR = eR * early * 0.8f + lR * late;
            const float mid = 0.5f * (wL + wR), side = 0.5f * (wL - wR) * width;
            wL = mid + side; wR = mid - side;
            outL[i] = xL * gDry + wL * gWet; outR[i] = xR * gDry + wR * gWet;
            pk = std::max(pk, std::max(std::fabs(wL), std::fabs(wR)));
        }
        wetLvl = std::max(-60.f, gainToDb(pk * gWet));
    }
private:
    double fs_ = 48000.0, ph = 0.0;
    bool dirty = true;
    FracLine pre, er, fdn[8], ap[4];
    double erTap[12] = {}, fdnLen[8] = {}, apLen[4] = {};
    float erGain[12] = {}, g[8] = {}, lp[8] = {}, dampA = 0.5f;
    Biquad hp;
    void update() {
        dirty = false;
        const double z1 = hp.z1, z2 = hp.z2; hp.highpass(fs_, params[rvLowCut], kSqrtHalf); hp.z1 = z1; hp.z2 = z2;
        const double size = 0.35 + 1.3 * params[rvSize] * 0.01;
        static const double erMs[12] = { 4.3, 7.1, 9.7, 13.9, 17.3, 21.1, 26.9, 31.3, 38.9, 44.7, 53.3, 61.1 };
        for (int t = 0; t < 12; ++t) { erTap[t] = erMs[t] * size * 0.001 * fs_; erGain[t] = (float)(0.75 * std::pow(0.86, t)); }
        static const double base[8] = { 0.0297, 0.0371, 0.0411, 0.0437, 0.0533, 0.0591, 0.0677, 0.0731 };
        const double rt = std::max(0.1, (double)params[rvDecay]);
        for (int k = 0; k < 8; ++k) {
            fdnLen[k] = base[k] * size * fs_;
            g[k] = (float)std::pow(10.0, -3.0 * fdnLen[k] / (fs_ * rt));
        }
        static const double apMs[4] = { 4.77, 3.59, 12.73, 9.31 };
        for (int k = 0; k < 4; ++k) apLen[k] = apMs[k] * 0.001 * fs_;
        dampA = 1.f - (float)std::exp(-2 * kPi * std::min((double)params[rvDamping], fs_ * 0.45) / fs_);
    }
};

// =====================================================================================
// Compressor: soft-knee feed-forward compressor with peak or RMS detection,
// sidechain high-pass, auto make-up and parallel mix.
// =====================================================================================
enum CompParam : uint32_t { cpThreshold = 0, cpRatio, cpAttack, cpRelease, cpKnee, cpMakeup, cpAuto, cpMix, cpScHpf, cpDetect,
                            cpInLvl, cpOutLvl, cpGR, cpDetLvl, kCompCount };
static const char* const kCompDetectNames[2] = { "Peak", "RMS" };

// static curve: gain reduction (dB, <= 0) for a detector level (dB)
inline float compCurve(float lvl, float thr, float ratio, float knee) {
    const float slope = 1.f / ratio - 1.f, over = lvl - thr;
    if (knee <= 0.01f) return over > 0.f ? slope * over : 0.f;
    if (2.f * over < -knee) return 0.f;
    if (2.f * std::fabs(over) <= knee) { const float t = over + knee * 0.5f; return slope * t * t / (2.f * knee); }
    return slope * over;
}

class CompEngine {
public:
    enum { kCount = kCompCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kCompCount] = {
            { "Threshold", "threshold", "dB", -60.f,  0.f, -18.f, 0, nullptr, 0 },
            { "Ratio",     "ratio",     ":1",  1.f,  20.f,   4.f, fxLog, nullptr, 0 },
            { "Attack",    "attack",    "ms",  0.1f, 200.f, 10.f, fxLog, nullptr, 0 },
            { "Release",   "release",   "ms", 10.f, 2000.f, 120.f, fxLog, nullptr, 0 },
            { "Knee",      "knee",      "dB",  0.f,  24.f,   6.f, 0, nullptr, 0 },
            { "Makeup",    "makeup",    "dB", -12.f, 24.f,   0.f, 0, nullptr, 0 },
            { "Auto Makeup","automakeup","",   0.f,   1.f,   0.f, fxInt | fxBool, nullptr, 0 },
            { "Mix",       "mix",       "%",   0.f, 100.f, 100.f, 0, nullptr, 0 },
            { "Sidechain HPF","schpf",  "Hz", 20.f, 500.f,  20.f, fxLog, nullptr, 0 },
            { "Detector",  "detector",  "",    0.f,   1.f,   0.f, fxInt, kCompDetectNames, 2 },
            { "Input Level","in_lvl",   "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
            { "Output Level","out_lvl", "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
            { "Gain Reduction","gr",    "dB",  0.f,  40.f,   0.f, fxOut, nullptr, 0 },
            { "Detector Level","det_lvl","dB", -60.f, 6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kCompCount ? i : 0];
    }
    float params[kCompCount];
    float mIn = -60.f, mOut = -60.f, mGR = 0.f, mDet = -60.f;

    CompEngine() { for (uint32_t i = 0; i < kCompCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kCompCount) { params[i] = v; dirty = true; } }
    float output(uint32_t i) const { return i == cpInLvl ? mIn : i == cpOutLvl ? mOut : i == cpGR ? mGR : mDet; }
    void setSampleRate(double fs) { fs_ = fs; dirty = true; reset(); }
    void reset() { sc[0].reset(); sc[1].reset(); env = 0.f; gr = 0.f; ms = 0.f; update(); }
    float autoMakeup() const { return -compCurve(-18.f, params[cpThreshold], params[cpRatio], params[cpKnee]) * 0.6f; }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const float thr = params[cpThreshold], ratio = std::max(1.f, params[cpRatio]), knee = params[cpKnee];
        const float aA = (float)std::exp(-1.0 / (fs_ * params[cpAttack] * 0.001));
        const float aR = (float)std::exp(-1.0 / (fs_ * params[cpRelease] * 0.001));
        const float rmsA = (float)std::exp(-1.0 / (fs_ * 0.01));
        const bool rms = params[cpDetect] > 0.5f;
        const float make = params[cpMakeup] + (params[cpAuto] > 0.5f ? autoMakeup() : 0.f);
        const float mix = params[cpMix] * 0.01f;
        float pIn = 0, pOut = 0, mxGR = 0, mxDet = -120.f;
        for (uint32_t i = 0; i < n; ++i) {
            const float xL = inL[i], xR = inR[i];
            const float sL = sc[0].process(xL), sR = sc[1].process(xR);
            float lvl;
            if (rms) { ms = rmsA * ms + (1 - rmsA) * 0.5f * (sL * sL + sR * sR); lvl = 10.f * std::log10(ms + 1e-12f); }
            else lvl = gainToDb(std::max(std::fabs(sL), std::fabs(sR)) + 1e-9f);
            const float target = compCurve(lvl, thr, ratio, knee);       // <= 0
            gr = target < gr ? aA * gr + (1 - aA) * target : aR * gr + (1 - aR) * target;
            const float g = dbToGain(gr + make);
            const float yL = xL * (1.f - mix) + xL * g * mix;
            const float yR = xR * (1.f - mix) + xR * g * mix;
            outL[i] = yL; outR[i] = yR;
            pIn = std::max(pIn, std::max(std::fabs(xL), std::fabs(xR)));
            pOut = std::max(pOut, std::max(std::fabs(yL), std::fabs(yR)));
            mxGR = std::max(mxGR, -gr); mxDet = std::max(mxDet, lvl);
        }
        mIn = std::max(-60.f, gainToDb(pIn)); mOut = std::max(-60.f, gainToDb(pOut)); mGR = mxGR; mDet = std::max(-60.f, mxDet);
    }
private:
    double fs_ = 48000.0;
    bool dirty = true;
    Biquad sc[2];
    float env = 0, gr = 0, ms = 0;
    void update() {
        dirty = false;
        for (auto& b : sc) { const double z1 = b.z1, z2 = b.z2; b.highpass(fs_, params[cpScHpf], kSqrtHalf); b.z1 = z1; b.z2 = z2; }
    }
};

// =====================================================================================
// EQ: high-pass, low shelf, three bells, high shelf, low-pass (12/24/48 dB/oct cuts)
// =====================================================================================
enum EqParam : uint32_t { eqHpOn = 0, eqHpFreq, eqHpSlope, eqLsFreq, eqLsGain, eqP1Freq, eqP1Gain, eqP1Q, eqP2Freq, eqP2Gain, eqP2Q,
                          eqP3Freq, eqP3Gain, eqP3Q, eqHsFreq, eqHsGain, eqLpOn, eqLpFreq, eqLpSlope, eqOutput, eqOutLvl, kEqCount };
static const char* const kEqSlopeNames[3] = { "12 dB", "24 dB", "48 dB" };

class EqEngine {
public:
    enum { kCount = kEqCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kEqCount] = {
            { "HP On",       "hp_on",    "",    0.f, 1.f, 0.f, fxInt | fxBool, nullptr, 0 },
            { "HP Freq",     "hp_freq",  "Hz", 20.f, 1000.f, 30.f, fxLog, nullptr, 0 },
            { "HP Slope",    "hp_slope", "",    0.f, 2.f, 1.f, fxInt, kEqSlopeNames, 3 },
            { "Low Shelf Freq","ls_freq","Hz", 20.f, 1000.f, 100.f, fxLog, nullptr, 0 },
            { "Low Shelf Gain","ls_gain","dB", -18.f, 18.f, 0.f, 0, nullptr, 0 },
            { "Bell 1 Freq", "p1_freq",  "Hz", 20.f, 20000.f, 250.f, fxLog, nullptr, 0 },
            { "Bell 1 Gain", "p1_gain",  "dB", -18.f, 18.f, 0.f, 0, nullptr, 0 },
            { "Bell 1 Q",    "p1_q",     "",    0.1f, 18.f, 1.f, fxLog, nullptr, 0 },
            { "Bell 2 Freq", "p2_freq",  "Hz", 20.f, 20000.f, 1000.f, fxLog, nullptr, 0 },
            { "Bell 2 Gain", "p2_gain",  "dB", -18.f, 18.f, 0.f, 0, nullptr, 0 },
            { "Bell 2 Q",    "p2_q",     "",    0.1f, 18.f, 1.f, fxLog, nullptr, 0 },
            { "Bell 3 Freq", "p3_freq",  "Hz", 20.f, 20000.f, 4000.f, fxLog, nullptr, 0 },
            { "Bell 3 Gain", "p3_gain",  "dB", -18.f, 18.f, 0.f, 0, nullptr, 0 },
            { "Bell 3 Q",    "p3_q",     "",    0.1f, 18.f, 1.f, fxLog, nullptr, 0 },
            { "High Shelf Freq","hs_freq","Hz", 1000.f, 20000.f, 10000.f, fxLog, nullptr, 0 },
            { "High Shelf Gain","hs_gain","dB", -18.f, 18.f, 0.f, 0, nullptr, 0 },
            { "LP On",       "lp_on",    "",    0.f, 1.f, 0.f, fxInt | fxBool, nullptr, 0 },
            { "LP Freq",     "lp_freq",  "Hz", 1000.f, 20000.f, 18000.f, fxLog, nullptr, 0 },
            { "LP Slope",    "lp_slope", "",    0.f, 2.f, 1.f, fxInt, kEqSlopeNames, 3 },
            { "Output",      "output",   "dB", -18.f, 18.f, 0.f, 0, nullptr, 0 },
            { "Output Level","out_lvl",  "dB", -60.f, 6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kEqCount ? i : 0];
    }
    float params[kEqCount];
    float outLvl = -60.f;

    EqEngine() { for (uint32_t i = 0; i < kEqCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kEqCount) { params[i] = v; dirty = true; } }
    float output(uint32_t) const { return outLvl; }
    void setSampleRate(double fs) { fs_ = fs; dirty = true; reset(); }
    void reset() { for (auto& c : st) for (auto& b : c) b.reset(); update(); }

    // Builds the filter chain for a parameter set. Used by the engine and by the UI's curve.
    static int design(const float* p, double fs, Biquad* out /* up to 13 */) {
        int n = 0;
        static const double q2[1] = { 0.70710678 }, q4[2] = { 0.54119610, 1.30656296 }, q8[4] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };
        auto cut = [&](bool hp, double f, int slope) {
            const double* q = slope == 0 ? q2 : slope == 1 ? q4 : q8;
            const int k = slope == 0 ? 1 : slope == 1 ? 2 : 4;
            for (int i = 0; i < k; ++i) { if (hp) out[n].highpass(fs, f, q[i]); else out[n].lowpass(fs, std::min(f, fs * 0.45), q[i]); ++n; }
        };
        if (p[eqHpOn] > 0.5f) cut(true, p[eqHpFreq], (int)std::lround(p[eqHpSlope]));
        if (std::fabs(p[eqLsGain]) > 0.01f) { out[n++].lowShelf(fs, p[eqLsFreq], p[eqLsGain]); }
        const uint32_t bf[3] = { eqP1Freq, eqP2Freq, eqP3Freq };
        for (int b = 0; b < 3; ++b)
            if (std::fabs(p[bf[b] + 1]) > 0.01f) out[n++].peaking(fs, std::min((double)p[bf[b]], fs * 0.45), p[bf[b] + 2], p[bf[b] + 1]);
        if (std::fabs(p[eqHsGain]) > 0.01f) { out[n++].highShelf(fs, std::min((double)p[eqHsFreq], fs * 0.45), p[eqHsGain]); }
        if (p[eqLpOn] > 0.5f) cut(false, p[eqLpFreq], (int)std::lround(p[eqLpSlope]));
        return n;
    }
    static double responseDb(const float* p, double fs, double f) {
        Biquad b[16]; const int n = design(p, fs, b);
        double db = p[eqOutput];
        for (int i = 0; i < n; ++i) db += 20.0 * std::log10(std::max(1e-9, b[i].magnitudeAt(fs, f)));
        return db;
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const float g = dbToGain(params[eqOutput]);
        float pk = 0.f;
        for (uint32_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            for (int k = 0; k < nf; ++k) { l = st[0][k].process(l); r = st[1][k].process(r); }
            l *= g; r *= g;
            outL[i] = l; outR[i] = r;
            pk = std::max(pk, std::max(std::fabs(l), std::fabs(r)));
        }
        outLvl = std::max(-60.f, gainToDb(pk));
    }
private:
    double fs_ = 48000.0;
    bool dirty = true;
    Biquad st[2][16];
    int nf = 0;
    void update() {
        dirty = false;
        Biquad d[16];
        const int n = design(params, fs_, d);
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < n; ++k) {
                // keep the filter state when only the coefficients change (no clicks while sweeping)
                const double z1 = k < nf ? st[c][k].z1 : 0.0, z2 = k < nf ? st[c][k].z2 : 0.0;
                st[c][k] = d[k]; st[c][k].z1 = z1; st[c][k].z2 = z2;
            }
        nf = n;
    }
};

} // namespace afx
