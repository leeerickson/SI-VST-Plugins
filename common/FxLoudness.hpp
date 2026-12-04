// SI Leveler and SI Limiter engines, plus the pieces they share:
//   TruePeak     8x oversampled peak detector (finds the peaks between samples that a DAC
//                or an MP3/AAC encoder will produce, as ITU-R BS.1770 describes)
//   LimiterCore  lookahead brickwall limiter driven by true peak
//   KMeter       ITU-R BS.1770 / EBU R128 loudness (K-weighting, 400 ms and 3 s windows)
#pragma once
#include "DspCommon.hpp"
#include "FxParams.hpp"
#include <vector>
#include <cmath>
#include <algorithm>

namespace afx {

// =====================================================================================
// True peak: 8x polyphase interpolation (Kaiser-windowed sinc, 32 taps per phase)
// =====================================================================================
class TruePeak {
public:
    static constexpr int kPhases = 8, kTaps = 32;
    static constexpr int kDelay = kTaps / 2;   // detection lags the input by this many samples
    TruePeak() {
        const int N = kPhases * kTaps;
        const double beta = 6.0, c = 0.5 * (N - 1);
        auto i0 = [](double x) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (x / (2 * k)) * (x / (2 * k)); s += t; } return s; };
        for (int n = 0; n < N; ++n) {
            const double fc = 0.5;   // within 0.02 dB on tones up to 21 kHz at 48 kHz
            const double t = (n - c) / kPhases;                       // time in input samples
            const double sinc = std::fabs(t) < 1e-12 ? 1.0 : std::sin(2 * fc * M_PI * t) / (2 * fc * M_PI * t);
            const double r = (n - c) / c;
            const double w = i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta);
            h[n % kPhases][n / kPhases] = (float)(sinc * w);
        }
        for (int p = 0; p < kPhases; ++p) {   // each phase passes DC at exactly 1
            double s = 0; for (int k = 0; k < kTaps; ++k) s += h[p][k];
            for (int k = 0; k < kTaps; ++k) h[p][k] = (float)(h[p][k] / s);
        }
        reset();
    }
    void reset() { std::fill(buf, buf + 2 * kTaps, 0.f); pos = 0; }
    // push one sample; returns the largest |value| among the 8 interpolated points
    inline float process(float x) {
        buf[pos] = buf[pos + kTaps] = x;
        pos = (pos + 1) % kTaps;
        const float* b = buf + pos;   // oldest .. newest
        float pk = 0.f;
        for (int p = 0; p < kPhases; ++p) {
            float s = 0.f;
            for (int k = 0; k < kTaps; ++k) s += b[k] * h[p][kTaps - 1 - k];
            pk = std::max(pk, std::fabs(s));
        }
        return pk;
    }
private:
    float h[kPhases][kTaps];
    float buf[2 * kTaps];
    int pos = 0;
};

// =====================================================================================
// Lookahead limiter. Per channel: required gain -> minimum over the lookahead window ->
// release -> moving average over the lookahead (so the gain is already down when the
// peak arrives, and changes smoothly) -> audio delayed by the same amount -> hard safety
// clip at the ceiling as a last resort.
// =====================================================================================
class LimiterCore {
public:
    static constexpr double kLookaheadMs = 2.0;

    void setSampleRate(double fs) {
        fs_ = fs;
        L = std::max(8, (int)std::lround(kLookaheadMs * 0.001 * fs));
        W = L + 3;
        delay = L + TruePeak::kDelay;
        for (int c = 0; c < 2; ++c) {
            aud[c].assign(delay + 1, 0.f);
            box[c].assign(L, 0.f);
            mq[c].assign(W + 2, 0); mv[c].assign(W + 2, 0.f);
        }
        hist.assign(W + 2, 0.f);
        reset();
    }
    uint32_t latency() const { return (uint32_t)delay; }

    // 0.08 dB under the ceiling: covers what an 8-point look between samples can miss
    void setCeiling(float dbtp) { ceil = dbToGain(dbtp); target = dbToGain(dbtp - 0.08f); }
    void setRelease(float ms) { relMs = std::max(1.f, ms); }
    void setAuto(bool a) { autoRel = a; }
    void setLink(float l) { link = std::max(0.f, std::min(1.f, l)); }

    void reset() {
        for (int c = 0; c < 2; ++c) {
            tp[c].reset(); std::fill(aud[c].begin(), aud[c].end(), 0.f); std::fill(box[c].begin(), box[c].end(), 0.f);
            boxSum[c] = 0; relDb[c] = 0; qh[c] = qt[c] = 0;
        }
        apos = 0; bpos = 0; t = 0; avgGr = 0;
        grDb = 0;
    }

    // processes one stereo sample in place; returns nothing, grDb holds this sample's reduction
    inline void process(float& l, float& r) {
        float* x[2] = { &l, &r };
        float need[2];
        for (int c = 0; c < 2; ++c) {
            const float pk = std::max(tp[c].process(*x[c]), std::fabs(delayed(c, TruePeak::kDelay)));
            need[c] = pk > target ? gainToDb(target / pk) : 0.f;
        }
        const float linked = std::min(need[0], need[1]);
        // auto release: longer while the limiter has been working hard (less pumping on dense music)
        float rel = relMs;
        if (autoRel) rel *= 1.f + std::min(5.f, avgGr / 2.f);
        const float aRel = (float)std::exp(-1.0 / (fs_ * rel * 0.001));
        float gmin = 0.f;
        for (int c = 0; c < 2; ++c) {
            const float req = need[c] + (linked - need[c]) * link;   // dB, <= 0
            const float held = slideMin(c, req);
            relDb[c] = held < relDb[c] ? held : aRel * relDb[c] + (1 - aRel) * held;
            boxSum[c] += relDb[c] - box[c][bpos];
            box[c][bpos] = relDb[c];
            const float g = dbToGain((float)(boxSum[c] / L));
            float y = delayed(c, delay) * g;
            y = std::max(-ceil, std::min(ceil, y));   // never above the ceiling, whatever happens
            aud[c][apos] = *x[c];
            *x[c] = y;
            gmin = std::min(gmin, (float)(boxSum[c] / L));
        }
        apos = (apos + 1) % (int)aud[0].size();
        bpos = (bpos + 1) % L;
        ++t;
        grDb = -gmin;
        avgGr += (grDb - avgGr) * (float)(1.0 / (fs_ * 0.4));
        if ((t & 4095) == 0) for (int c = 0; c < 2; ++c) {   // re-sum to stop float drift
            double s = 0; for (float v : box[c]) s += v; boxSum[c] = s;
        }
    }
    // after process(): the input that lines up with the sample just produced (Listen to Removed)
    inline float dry(int c) const { return delayed(c, delay + 1); }
    // the input as it was `d` samples ago (d <= delay)
    inline float delayed(int c, int d) const {
        const int n = (int)aud[c].size();
        return aud[c][(apos - d + n) % n];
    }

    float grDb = 0;   // current gain reduction (positive dB)

private:
    double fs_ = 48000.0;
    int L = 96, W = 99, delay = 104;
    float ceil = 1.f, target = 1.f, relMs = 80.f, link = 1.f;
    bool autoRel = true;
    TruePeak tp[2];
    std::vector<float> aud[2], box[2];
    double boxSum[2] = {0, 0};
    float relDb[2] = {0, 0};
    int apos = 0, bpos = 0;
    uint64_t t = 0;
    float avgGr = 0;
    // sliding minimum (monotonic queue) over the last W values
    std::vector<uint64_t> mq[2];
    std::vector<float> mv[2];
    int qh[2] = {0, 0}, qt[2] = {0, 0};
    std::vector<float> hist;
    inline float slideMin(int c, float v) {
        const int cap = (int)mq[c].size();
        while (qt[c] != qh[c]) {   // drop larger values from the back
            const int b = (qt[c] - 1 + cap) % cap;
            if (mv[c][b] >= v) qt[c] = b; else break;
        }
        mq[c][qt[c]] = t; mv[c][qt[c]] = v; qt[c] = (qt[c] + 1) % cap;
        while (mq[c][qh[c]] + (uint64_t)W <= t) qh[c] = (qh[c] + 1) % cap;   // expire old
        return mv[c][qh[c]];
    }
};

// =====================================================================================
// Loudness (ITU-R BS.1770-4): K-weighting, mean square of L+R in 100 ms blocks,
// momentary = last 400 ms, short-term = last 3 s, in LUFS.
// =====================================================================================
class KMeter {
public:
    void setSampleRate(double fs) {
        fs_ = fs;
        // pre-filter (high shelf) and RLB high-pass, derived for any sample rate
        {
            const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
            const double K = std::tan(M_PI * f0 / fs), Vh = std::pow(10.0, G / 20.0), Vb = std::pow(Vh, 0.4996667741545416);
            const double a0 = 1.0 + K / Q + K * K;
            for (Biquad* b : { &pre[0], &pre[1] }) {
                b->b0 = (float)((Vh + Vb * K / Q + K * K) / a0); b->b1 = (float)(2.0 * (K * K - Vh) / a0);
                b->b2 = (float)((Vh - Vb * K / Q + K * K) / a0); b->a1 = (float)(2.0 * (K * K - 1.0) / a0);
                b->a2 = (float)((1.0 - K / Q + K * K) / a0);
            }
        }
        {
            const double f0 = 38.13547087602444, Q = 0.5003270373238773;
            const double K = std::tan(M_PI * f0 / fs), a0 = 1.0 + K / Q + K * K;
            for (Biquad* b : { &rlb[0], &rlb[1] }) {
                b->b0 = 1.f; b->b1 = -2.f; b->b2 = 1.f;
                b->a1 = (float)(2.0 * (K * K - 1.0) / a0); b->a2 = (float)((1.0 - K / Q + K * K) / a0);
            }
        }
        blockLen = std::max<uint32_t>(1, (uint32_t)std::lround(fs * 0.1));
        reset();
    }
    void reset() {
        for (int c = 0; c < 2; ++c) { pre[c].reset(); rlb[c].reset(); }
        acc = 0; inBlock = 0; nBlocks = 0; head = 0;
        std::fill(blocks, blocks + 30, 0.0);
    }
    // returns true when a 100 ms block has just completed
    inline bool process(float l, float r) {
        const double a = rlb[0].process(pre[0].process(l)), b = rlb[1].process(pre[1].process(r));
        acc += a * a + b * b;
        if (++inBlock < blockLen) return false;
        blocks[head] = acc / blockLen; head = (head + 1) % 30;
        if (nBlocks < 30) ++nBlocks;
        acc = 0; inBlock = 0;
        return true;
    }
    double momentary() const { return over(4); }
    double shortTerm() const { return over(30); }
    int blocksSeen() const { return nBlocks; }
private:
    double fs_ = 48000.0;
    Biquad pre[2], rlb[2];
    uint32_t blockLen = 4800, inBlock = 0;
    double acc = 0, blocks[30] = {};
    int nBlocks = 0, head = 0;
    double over(int n) const {
        n = std::min(n, nBlocks);
        if (n <= 0) return -120.0;
        double s = 0; for (int k = 1; k <= n; ++k) s += blocks[(head - k + 30) % 30];
        return -0.691 + 10.0 * std::log10(s / n + 1e-20);
    }
};

// =====================================================================================
// SI Limiter
// =====================================================================================
enum LimParam : uint32_t { lmCeiling = 0, lmDrive, lmRelease, lmAuto, lmLink, lmDelta,
                           lmGR, lmInPeak, lmOutTP, kLimCount };

class LimEngine {
public:
    enum { kCount = kLimCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kLimCount] = {
            { "Ceiling",       "ceiling", "dBTP", -12.f,  0.f,  -1.f, 0, nullptr, 0 },
            { "Drive",         "drive",   "dB",     0.f, 24.f,   0.f, 0, nullptr, 0 },
            { "Release",       "release", "ms",     1.f, 1000.f, 80.f, fxLog, nullptr, 0 },
            { "Auto Release",  "autorel", "",       0.f,  1.f,   1.f, fxInt | fxBool, nullptr, 0 },
            { "Stereo Link",   "link",    "%",      0.f, 100.f, 100.f, 0, nullptr, 0 },
            { "Listen to Removed","delta","",       0.f,  1.f,   0.f, fxInt | fxBool, nullptr, 0 },
            { "Gain Reduction","gr",      "dB",     0.f, 30.f,   0.f, fxOut, nullptr, 0 },
            { "Input Peak",    "in_peak", "dB",   -60.f, 24.f, -60.f, fxOut, nullptr, 0 },
            { "Output True Peak","out_tp","dB",   -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kLimCount ? i : 0];
    }
    float params[kLimCount];
    float mGR = 0, mIn = -60, mOut = -60;

    LimEngine() { for (uint32_t i = 0; i < kLimCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kLimCount) params[i] = v; }
    float output(uint32_t i) const { return i == lmGR ? mGR : i == lmInPeak ? mIn : mOut; }
    void setSampleRate(double fs) { fs_ = fs; core.setSampleRate(fs); reset(); }
    void reset() { core.reset(); otp[0].reset(); otp[1].reset(); }
    uint32_t latency() const { return core.latency(); }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        core.setCeiling(params[lmCeiling]);
        core.setRelease(params[lmRelease]);
        core.setAuto(params[lmAuto] > 0.5f);
        core.setLink(params[lmLink] * 0.01f);
        const float drive = dbToGain(params[lmDrive]);
        const bool delta = params[lmDelta] > 0.5f;
        float pIn = 0, pOut = 0, gr = 0;
        for (uint32_t i = 0; i < n; ++i) {
            float l = inL[i] * drive, r = inR[i] * drive;
            pIn = std::max(pIn, std::max(std::fabs(l), std::fabs(r)));
            core.process(l, r);
            gr = std::max(gr, core.grDb);
            pOut = std::max(pOut, std::max(otp[0].process(l), otp[1].process(r)));
            if (delta) {   // what the limiter took away
                l = core.dry(0) - l;
                r = core.dry(1) - r;
            }
            outL[i] = l; outR[i] = r;
        }
        mGR = gr; mIn = std::max(-60.f, gainToDb(pIn + 1e-9f)); mOut = std::max(-60.f, gainToDb(pOut + 1e-9f));
    }
private:
    double fs_ = 48000.0;
    LimiterCore core;
    TruePeak otp[2];
};

// =====================================================================================
// SI Leveler: brings every song or clip to the same loudness, slowly and musically.
//   Measures short-term loudness (3 s, BS.1770) and moves a gain toward Target:
//   boosts at the Speed setting, cuts four times faster, and a sudden loud start is
//   pulled down within about half a second. Quiet passages, fade-outs and the silence
//   between tracks freeze the gain instead of being pumped up. A true-peak limiter at
//   the end catches anything the gain change pushes over the ceiling.
// =====================================================================================
enum LevParam : uint32_t { lvTarget = 0, lvSpeed, lvMaxBoost, lvMaxCut, lvFreeze, lvProtect, lvCeiling,
                           lvInLufs, lvOutLufs, lvGain, lvHolding, lvLimGR, kLevCount };

class LevEngine {
public:
    enum { kCount = kLevCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kLevCount] = {
            { "Target",        "target",   "LUFS", -30.f, -8.f, -16.f, 0, nullptr, 0 },
            { "Speed",         "speed",    "s",      2.f, 30.f,   8.f, fxLog, nullptr, 0 },
            { "Max Boost",     "maxboost", "dB",     0.f, 18.f,  12.f, 0, nullptr, 0 },
            { "Max Cut",       "maxcut",   "dB",     0.f, 24.f,  18.f, 0, nullptr, 0 },
            { "Hold Below",    "freeze",   "dB",     6.f, 40.f,  20.f, 0, nullptr, 0 },
            { "Peak Protection","protect", "",       0.f,  1.f,   1.f, fxInt | fxBool, nullptr, 0 },
            { "Ceiling",       "ceiling",  "dBTP",  -6.f,  0.f,  -1.f, 0, nullptr, 0 },
            { "Input Loudness","in_lufs",  "LUFS", -70.f,  0.f, -70.f, fxOut, nullptr, 0 },
            { "Output Loudness","out_lufs","LUFS", -70.f,  0.f, -70.f, fxOut, nullptr, 0 },
            { "Gain",          "gain",     "dB",   -24.f, 18.f,   0.f, fxOut, nullptr, 0 },
            { "Holding",       "holding",  "",       0.f,  1.f,   0.f, fxOut, nullptr, 0 },
            { "Limiter",       "lim_gr",   "dB",     0.f, 30.f,   0.f, fxOut, nullptr, 0 },
        };
        return P[i < kLevCount ? i : 0];
    }
    float params[kLevCount];
    float mIn = -70, mOut = -70, mHold = 0, mLim = 0;

    LevEngine() { for (uint32_t i = 0; i < kLevCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kLevCount) params[i] = v; }
    float output(uint32_t i) const {
        switch (i) { case lvInLufs: return mIn; case lvOutLufs: return mOut; case lvGain: return gainDb; case lvHolding: return mHold; default: return mLim; }
    }
    void setSampleRate(double fs) { fs_ = fs; inM.setSampleRate(fs); outM.setSampleRate(fs); core.setSampleRate(fs); reset(); }
    void reset() { inM.reset(); outM.reset(); core.reset(); gainDb = 0; blockGain = 0; started = false; holding = true; }
    uint32_t latency() const { return core.latency(); }
    float gain() const { return gainDb; }
    bool isHolding() const { return holding; }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        core.setCeiling(params[lvCeiling]);
        core.setRelease(60.f); core.setAuto(true); core.setLink(1.f);
        const bool protect = params[lvProtect] > 0.5f;
        const float smoothA = (float)std::exp(-1.0 / (fs_ * 0.08));   // per-sample glide between block decisions
        float lim = 0;
        for (uint32_t i = 0; i < n; ++i) {
            const float xl = inL[i], xr = inR[i];
            if (inM.process(xl, xr)) decide();
            gainDb = smoothA * gainDb + (1 - smoothA) * blockGain;
            const float g = dbToGain(gainDb);
            float l = xl * g, r = xr * g;
            if (protect) { core.process(l, r); lim = std::max(lim, core.grDb); }
            else {   // same delay either way, so switching protection never shifts the timing
                float dl = l, dr = r; core.process(dl, dr);
                l = core.dry(0); r = core.dry(1);
            }
            outM.process(l, r);
            outL[i] = l; outR[i] = r;
        }
        mLim = lim;
        mIn = (float)std::max(-70.0, inM.shortTerm());
        mOut = (float)std::max(-70.0, outM.shortTerm());
        mHold = holding ? 1.f : 0.f;
    }

private:
    double fs_ = 48000.0;
    KMeter inM, outM;
    LimiterCore core;
    float gainDb = 0, blockGain = 0;
    bool started = false, holding = true;
    double stHist[32] = {}; int stPos = 0, stCount = 0;   // short-term loudness, one per 100 ms

    // every 100 ms: where should the gain be heading?
    void decide() {
        const double st = inM.shortTerm(), mom = inM.momentary();
        const float target = params[lvTarget];
        const float lo = -params[lvMaxCut], hi = params[lvMaxBoost];
        const double dt = 0.1;
        stHist[stPos] = st; stPos = (stPos + 1) % 32; if (stCount < 32) ++stCount;
        const double st2sAgo = stCount > 20 ? stHist[(stPos - 21 + 64) % 32] : st;
        // too quiet to judge (silence, a pause), or fading away: hold the gain where it is.
        // The 400 ms reading catches a stop at once; the 3 s one would take seconds to notice.
        const float floorL = target - params[lvFreeze];
        const bool quiet = st < -70.0 || st < floorL || mom < floorL || inM.blocksSeen() < 4;
        const bool fading = st - st2sAgo < -1.2;   // falling steadily, more than 0.6 LU a second
        // a sudden loud start: the last 400 ms is well over target even with the current gain
        const bool surge = mom + blockGain > target + 3.0 && mom > -70.0;
        holding = (quiet || fading) && !surge;
        if (holding) return;
        float want, tau;
        if (surge) {
            want = (float)std::max<double>(lo, std::min<double>(hi, target - mom));
            want = std::min(want, blockGain);
            tau = 0.4f;
        } else {
            want = (float)std::max<double>(lo, std::min<double>(hi, target - st));
            tau = want < blockGain ? params[lvSpeed] * 0.25f : params[lvSpeed];
        }
        if (!started) { started = true; }
        blockGain += (want - blockGain) * (float)(1.0 - std::exp(-dt / tau));
    }
};

} // namespace afx
