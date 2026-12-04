// Chorus, Flanger and Delay engines for the SI effect plugins.
#pragma once
#include "DspCommon.hpp"
#include "FxParams.hpp"
#include <vector>

namespace afx {

// a stereo-capable fractional delay line with cubic interpolation
struct FracLine {
    std::vector<float> b; size_t w = 0;
    void init(size_t n) { b.assign(n + 4, 0.f); w = 0; }
    void clear() { std::fill(b.begin(), b.end(), 0.f); w = 0; }
    void push(float x) { b[w] = x; w = (w + 1) % b.size(); }
    // sample written `d` samples ago (d >= 1)
    float read(double d) const {
        const size_t N = b.size();
        if (d < 1.0) d = 1.0;
        if (d > N - 3.0) d = N - 3.0;
        const double p = (double)w - d + (double)N * 2.0;
        const size_t i1 = (size_t)p % N;
        const float f = (float)(p - std::floor(p));
        const float y0 = b[(i1 + N - 1) % N], y1 = b[i1], y2 = b[(i1 + 1) % N], y3 = b[(i1 + 2) % N];
        const float c1 = 0.5f * (y2 - y0), c2 = y0 - 2.5f * y1 + 2.f * y2 - 0.5f * y3, c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }
};

// =====================================================================================
// Chorus: up to four modulated voices spread across the stereo field
// =====================================================================================
enum ChorusParam : uint32_t { chMix = 0, chRate, chDepth, chVoices, chDelay, chWidth, chFeedback, chTone, chLfo, chOut, kChorusCount };

class ChorusEngine {
public:
    enum { kCount = kChorusCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kChorusCount] = {
            { "Mix",      "mix",      "%",   0.f, 100.f,  50.f, 0, nullptr, 0 },
            { "Rate",     "rate",     "Hz",  0.05f, 5.f,  0.6f, fxLog, nullptr, 0 },
            { "Depth",    "depth",    "%",   0.f, 100.f,  50.f, 0, nullptr, 0 },
            { "Voices",   "voices",   "",    1.f,   4.f,   2.f, fxInt, nullptr, 0 },
            { "Delay",    "delay",    "ms",  4.f,  30.f,  12.f, 0, nullptr, 0 },
            { "Width",    "width",    "%",   0.f, 100.f,  80.f, 0, nullptr, 0 },
            { "Feedback", "feedback", "%",   0.f,  70.f,   0.f, 0, nullptr, 0 },
            { "Tone",     "tone",     "Hz", 2000.f, 20000.f, 12000.f, fxLog, nullptr, 0 },
            { "LFO",      "lfo",      "",    0.f,   1.f,   0.f, fxOut, nullptr, 0 },
            { "Output",   "out_lvl",  "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kChorusCount ? i : 0];
    }
    float params[kChorusCount];
    float lfoOut = 0.f, outLvl = -60.f;

    ChorusEngine() { for (uint32_t i = 0; i < kChorusCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kChorusCount) { params[i] = v; dirty = true; } }
    float output(uint32_t i) const { return i == chLfo ? lfoOut : outLvl; }
    void setSampleRate(double fs) { fs_ = fs; for (auto& l : line) l.init((size_t)(fs * 0.08)); dirty = true; reset(); }
    void reset() { for (auto& l : line) l.clear(); ph = 0.0; fbL = fbR = 0.f; tone[0].reset(); tone[1].reset(); update(); }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const int V = std::max(1, std::min(4, (int)std::lround(params[chVoices])));
        const double base = params[chDelay] * 0.001 * fs_;
        const double depth = params[chDepth] * 0.01 * std::min(params[chDelay] * 0.85, 8.0) * 0.001 * fs_;
        const float width = params[chWidth] * 0.01f, fb = params[chFeedback] * 0.01f;
        const float m = params[chMix] * 0.01f, gDry = std::cos(m * 1.5707963f), gWet = std::sin(m * 1.5707963f);
        const double inc = params[chRate] / fs_;
        const float norm = 1.f / std::sqrt((float)V);
        float pk = 0.f;
        for (uint32_t i = 0; i < n; ++i) {
            const float xL = inL[i], xR = inR[i];
            line[0].push(xL + fbL * fb); line[1].push(xR + fbR * fb);
            float wL = 0.f, wR = 0.f;
            for (int v = 0; v < V; ++v) {
                const double p = ph + (double)v / V;
                const double dL = base + depth * std::sin(2 * kPi * p);
                const double dR = base + depth * std::sin(2 * kPi * (p + 0.25 * width));
                const float a = line[0].read(dL), b = line[1].read(dR);
                // spread voices: odd voices lean left, even lean right, by Width
                const float pan = V == 1 ? 0.f : ((v & 1) ? -1.f : 1.f) * width * 0.5f;
                wL += a * (1.f - std::max(0.f, pan));
                wR += b * (1.f + std::min(0.f, pan));
            }
            wL = tone[0].process(wL * norm); wR = tone[1].process(wR * norm);
            fbL = wL; fbR = wR;
            outL[i] = xL * gDry + wL * gWet; outR[i] = xR * gDry + wR * gWet;
            pk = std::max(pk, std::max(std::fabs(outL[i]), std::fabs(outR[i])));
            ph += inc; if (ph >= 1.0) ph -= 1.0;
        }
        lfoOut = (float)ph; outLvl = std::max(-60.f, gainToDb(pk));
    }
private:
    double fs_ = 48000.0, ph = 0.0;
    bool dirty = true;
    FracLine line[2];
    float fbL = 0, fbR = 0;
    Biquad tone[2];
    void update() { dirty = false; for (auto& t : tone) { const double z1 = t.z1, z2 = t.z2; t.lowpass(fs_, params[chTone], kSqrtHalf); t.z1 = z1; t.z2 = z2; } }
};

// =====================================================================================
// Flanger: a short swept delay mixed with the dry signal; optional through-zero
// =====================================================================================
enum FlangerParam : uint32_t { flMix = 0, flRate, flDepth, flManual, flFeedback, flPhase, flThru, flTone, flDelayNow, flOut, kFlangerCount };

class FlangerEngine {
public:
    enum { kCount = kFlangerCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kFlangerCount] = {
            { "Mix",          "mix",      "%",   0.f, 100.f,  50.f, 0, nullptr, 0 },
            { "Rate",         "rate",     "Hz",  0.02f, 5.f,  0.25f, fxLog, nullptr, 0 },
            { "Depth",        "depth",    "%",   0.f, 100.f,  70.f, 0, nullptr, 0 },
            { "Manual",       "manual",   "ms",  0.1f, 10.f,  1.5f, fxLog, nullptr, 0 },
            { "Feedback",     "feedback", "%", -95.f,  95.f,  50.f, 0, nullptr, 0 },
            { "Stereo Phase", "phase",    "deg", 0.f, 180.f,  90.f, 0, nullptr, 0 },
            { "Through-Zero", "thru",     "",    0.f,   1.f,   0.f, fxInt | fxBool, nullptr, 0 },
            { "Tone",         "tone",     "Hz", 1000.f, 20000.f, 20000.f, fxLog, nullptr, 0 },
            { "Delay Now",    "delay_now","ms",  0.f,  20.f,   1.5f, fxOut, nullptr, 0 },
            { "Output",       "out_lvl",  "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kFlangerCount ? i : 0];
    }
    float params[kFlangerCount];
    float delayNow = 1.5f, outLvl = -60.f;

    FlangerEngine() { for (uint32_t i = 0; i < kFlangerCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kFlangerCount) { params[i] = v; dirty = true; } }
    float output(uint32_t i) const { return i == flDelayNow ? delayNow : outLvl; }
    void setSampleRate(double fs) { fs_ = fs; for (auto& l : line) l.init((size_t)(fs * 0.06)); for (auto& l : dryLine) l.init((size_t)(fs * 0.03)); dirty = true; reset(); }
    void reset() { for (auto& l : line) l.clear(); for (auto& l : dryLine) l.clear(); ph = 0.0; fb[0] = fb[1] = 0.f; tone[0].reset(); tone[1].reset(); update(); }

    // Through-zero: the dry path is delayed by a fixed 10.5 ms (reported as latency) and the wet
    // sweeps around that point, so it can pass through the dry without the delay ever going negative.
    static constexpr double kTzDryMs = 10.5;
    uint32_t latency() const { return params[flThru] > 0.5f ? (uint32_t)std::lround(kTzDryMs * 0.001 * fs_) : 0u; }

    // the delay (ms) the sweep is at for an LFO value in -1..1
    static double sweepMs(double manual, double depth01, double lfo) {
        return std::max(0.05, manual * std::pow(2.0, 2.5 * depth01 * lfo));
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const double man = params[flManual], dep = params[flDepth] * 0.01;
        const float fbk = params[flFeedback] * 0.01f, m = params[flMix] * 0.01f;
        const bool thru = params[flThru] > 0.5f;
        const double inc = params[flRate] / fs_, off = params[flPhase] / 360.0;
        const double dryD = kTzDryMs * 0.001 * fs_;
        float pk = 0.f; double dNow = man;
        for (uint32_t i = 0; i < n; ++i) {
            const float x[2] = { inL[i], inR[i] };
            float y[2];
            for (int c = 0; c < 2; ++c) {
                // triangle-ish LFO (sine shaped), right channel offset by Stereo Phase
                const double lfo = std::sin(2 * kPi * (ph + (c ? off : 0.0)));
                double dms;
                double wetMs;
                if (thru) { dms = man * (1.0 + 0.98 * dep * lfo); wetMs = std::max(0.05, kTzDryMs + dms - man); }   // crosses the dry's 10.5 ms
                else { dms = sweepMs(man, dep, lfo); wetMs = dms; }
                if (c == 0) dNow = dms;
                const float wet = line[c].read(wetMs * 0.001 * fs_);
                line[c].push(x[c] + std::tanh(fb[c] * fbk * 1.05f) / 1.05f);
                fb[c] = tone[c].process(wet);
                const float dTZ = dryLine[c].read(dryD);
                dryLine[c].push(x[c]);
                const float dry = thru ? dTZ : x[c];
                // 50/50 at full mix gives the deepest notches
                // negative feedback and through-zero both subtract the swept copy (hollow / deep notch)
                const float sign = (thru || fbk < 0.f) ? -1.f : 1.f;
                y[c] = dry * (1.f - 0.5f * m) + fb[c] * (0.5f * m) * sign;
            }
            outL[i] = y[0]; outR[i] = y[1];
            pk = std::max(pk, std::max(std::fabs(y[0]), std::fabs(y[1])));
            ph += inc; if (ph >= 1.0) ph -= 1.0;
        }
        delayNow = (float)dNow; outLvl = std::max(-60.f, gainToDb(pk));
    }
private:
    double fs_ = 48000.0, ph = 0.0;
    bool dirty = true;
    FracLine line[2], dryLine[2];
    float fb[2] = { 0, 0 };
    Biquad tone[2];
    void update() { dirty = false; for (auto& t : tone) { const double z1 = t.z1, z2 = t.z2; t.lowpass(fs_, std::min((double)params[flTone], fs_ * 0.45), kSqrtHalf); t.z1 = z1; t.z2 = z2; } }
};

// =====================================================================================
// Delay: full-range stereo delay with tempo sync, ping-pong, wide offset, tape drive, ducking
// =====================================================================================
enum DelayParam : uint32_t { dlMix = 0, dlSync, dlDivision, dlTime, dlFeedback, dlMode, dlOffset, dlLowCut, dlHighCut, dlDuck, dlDrive,
                             dlEcho, dlDuckGR, dlTempo, kDelayCount };
static const int kDlDivCount = 12;
static const char* const kDlDivNames[kDlDivCount] = { "1/32", "1/16 T", "1/16", "1/16 D", "1/8 T", "1/8", "1/8 D", "1/4 T", "1/4", "1/4 D", "1/2", "1 bar" };
static const double kDlDivBeats[kDlDivCount] = { 0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 2.0, 4.0 };
static const char* const kDlModeNames[3] = { "Stereo", "Ping-Pong", "Mono" };

class DelayEngine {
public:
    enum { kCount = kDelayCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kDelayCount] = {
            { "Mix",       "mix",      "%",   0.f, 100.f,  30.f, 0, nullptr, 0 },
            { "Sync",      "sync",     "",    0.f,   1.f,   1.f, fxInt | fxBool, nullptr, 0 },
            { "Division",  "division", "",    0.f,  11.f,   8.f, fxInt, kDlDivNames, kDlDivCount },
            { "Time",      "time",     "ms",  1.f, 2500.f, 375.f, fxLog, nullptr, 0 },
            { "Feedback",  "feedback", "%",   0.f,  95.f,  35.f, 0, nullptr, 0 },
            { "Mode",      "mode",     "",    0.f,   2.f,   0.f, fxInt, kDlModeNames, 3 },
            { "R Offset",  "offset",   "%", -50.f,  50.f,   0.f, 0, nullptr, 0 },
            { "Low Cut",   "lowcut",   "Hz", 20.f, 2000.f, 80.f, fxLog, nullptr, 0 },
            { "High Cut",  "highcut",  "Hz", 1000.f, 20000.f, 9000.f, fxLog, nullptr, 0 },
            { "Duck",      "duck",     "%",   0.f, 100.f,   0.f, 0, nullptr, 0 },
            { "Drive",     "drive",    "%",   0.f, 100.f,   0.f, 0, nullptr, 0 },
            { "Echo Level","echo_lvl", "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
            { "Duck GR",   "duck_gr",  "dB",  0.f,  24.f,   0.f, fxOut, nullptr, 0 },
            { "Host Tempo","tempo",    "BPM", 20.f, 400.f, 120.f, fxOut, nullptr, 0 },
        };
        return P[i < kDelayCount ? i : 0];
    }
    float params[kDelayCount];
    float echoLvl = -60.f, duckLvl = 0.f;

    DelayEngine() { for (uint32_t i = 0; i < kDelayCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kDelayCount) { params[i] = v; dirty = true; } }
    void setTempo(double bpm) { if (bpm > 20.0 && bpm < 400.0) bpm_ = bpm; }
    double tempo() const { return bpm_; }
    float output(uint32_t i) const { return i == dlEcho ? echoLvl : i == dlDuckGR ? duckLvl : (float)bpm_; }
    double targetMs() const {
        if (params[dlSync] > 0.5f) {
            const int d = std::max(0, std::min(kDlDivCount - 1, (int)std::lround(params[dlDivision])));
            return std::min(5000.0, kDlDivBeats[d] * 60000.0 / bpm_);
        }
        return params[dlTime];
    }
    void setSampleRate(double fs) { fs_ = fs; for (auto& l : line) l.init((size_t)(fs * 7.6)); dirty = true; reset(); }
    void reset() {
        for (auto& l : line) l.clear();
        for (int c = 0; c < 2; ++c) { hp[c].reset(); lp[c].reset(); fbS[c] = 0.f; }
        duckEnv = duckGr = 0.f; update();
        fresh = true;   // the first block jumps straight to the set time; later changes glide
    }
    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const int mode = std::max(0, std::min(2, (int)std::lround(params[dlMode])));
        const double T = targetMs() * 0.001 * fs_;
        const double tgt[2] = { T, std::max(1.0, T * (1.0 + params[dlOffset] * 0.01)) };
        const float fb = params[dlFeedback] * 0.01f, m = params[dlMix] * 0.01f, duck = params[dlDuck] * 0.01f;
        const float drive = 1.f + params[dlDrive] * 0.04f;
        const double glide = 1.0 - std::exp(-1.0 / (fs_ * 0.05));
        if (fresh) { cur[0] = tgt[0]; cur[1] = tgt[1]; fresh = false; }
        const float dA = (float)std::exp(-1.0 / (fs_ * 0.005)), dR = (float)std::exp(-1.0 / (fs_ * 0.25));
        const float gA = (float)std::exp(-1.0 / (fs_ * 0.01)), gR = (float)std::exp(-1.0 / (fs_ * 0.3));
        float pk = 0.f, mxD = 0.f;
        for (uint32_t i = 0; i < n; ++i) {
            const float xL = inL[i], xR = inR[i];
            float rd[2];
            for (int c = 0; c < 2; ++c) { cur[c] += (tgt[c] - cur[c]) * glide; rd[c] = line[c].read(cur[c]); }
            float in[2];
            if (mode == 1) { in[0] = 0.5f * (xL + xR); in[1] = 0.f; }
            else if (mode == 2) { in[0] = in[1] = 0.5f * (xL + xR); }
            else { in[0] = xL; in[1] = xR; }
            for (int c = 0; c < 2; ++c) {
                const float src = mode == 1 ? rd[1 - c] : rd[c];
                const float f = lp[c].process(hp[c].process(src));
                fbS[c] = drive > 1.001f ? std::tanh(f * drive) / drive : std::max(-4.f, std::min(4.f, f));
                line[c].push(in[c] + fbS[c] * fb);
            }
            float g = 1.f;
            if (duck > 0.f) {
                const float a = std::max(std::fabs(xL), std::fabs(xR));
                duckEnv = a > duckEnv ? dA * duckEnv + (1 - dA) * a : dR * duckEnv + (1 - dR) * a;
                const float t = std::max(0.f, std::min(1.f, (gainToDb(duckEnv + 1e-9f) + 45.f) / 30.f)) * 20.f * duck;
                duckGr = t > duckGr ? gA * duckGr + (1 - gA) * t : gR * duckGr + (1 - gR) * t;
                g = dbToGain(-duckGr); mxD = std::max(mxD, duckGr);
            } else duckGr = 0.f;
            const float wL = rd[0] * g * m, wR = rd[1] * g * m;
            outL[i] = xL + wL; outR[i] = xR + wR;
            pk = std::max(pk, std::max(std::fabs(wL), std::fabs(wR)));
        }
        echoLvl = std::max(-60.f, gainToDb(pk)); duckLvl = mxD;
    }
private:
    double fs_ = 48000.0, bpm_ = 120.0, cur[2] = { 0, 0 };
    bool dirty = true, fresh = true;
    FracLine line[2];
    Biquad hp[2], lp[2];
    float fbS[2] = { 0, 0 }, duckEnv = 0, duckGr = 0;
    void update() {
        dirty = false;
        for (int c = 0; c < 2; ++c) {
            double z1 = hp[c].z1, z2 = hp[c].z2; hp[c].highpass(fs_, params[dlLowCut], kSqrtHalf); hp[c].z1 = z1; hp[c].z2 = z2;
            z1 = lp[c].z1; z2 = lp[c].z2; lp[c].lowpass(fs_, std::min((double)params[dlHighCut], fs_ * 0.45), kSqrtHalf); lp[c].z1 = z1; lp[c].z2 = z2;
        }
    }
};

} // namespace afx
