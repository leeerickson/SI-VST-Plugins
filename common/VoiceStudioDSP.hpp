// Voice Studio: a complete vocal chain.
//
//  in -> input gain -> Clean (rumble cut, pop control, RNNoise noise removal)
//     -> De-ess -> Compress -> Warmth -> Tone (body / presence / air)
//     -> Width (mono-safe doubler) -> Depth (early reflections, distance)
//     -> Reverb (band-limited room) -> output gain -> limiter
//
// RNNoise works on 10 ms frames (480 samples), so the whole plugin runs 480 samples
// late and reports that latency; everything else is zero-latency.
#pragma once
#include "DspCommon.hpp"
#include "MidVerbDSP.hpp"
#include <vector>

extern "C" {
#include "rnnoise.h"
}

enum VoiceParam : uint32_t {
    vInput = 0,
    vClean, vDeess, vCompress, vWarmth,
    vBody, vPresence, vAir,
    vWidth, vDepth, vReverb,
    vOutput,
    // detailed
    vLowCut, vCompAttack, vCompRelease, vDeessFreq, vRevLength, vRevPreDelay, vCeiling,
    vAutoAir,   // 1.6: harmonics added only when the voice is dull (after the bitwize-music polish stage, CC0)
    // meters
    vNoiseRed, vVoice, vCompGR, vDeessGR, vPopGR, vInLvl, vOutLvl,
    kVoiceParamCount
};

struct VoiceParamInfo { const char* name; const char* symbol; const char* unit; float min, max, def; bool log, output; };

inline VoiceParamInfo getVoiceParamInfo(uint32_t i) {
    switch (i) {
    case vInput:       return { "Input",       "input",    "dB", -24.f,  24.f,    0.f, false, false };
    case vClean:       return { "Clean",       "clean",    "%",    0.f, 100.f,    0.f, false, false };
    case vDeess:       return { "De-ess",      "deess",    "%",    0.f, 100.f,    0.f, false, false };
    case vCompress:    return { "Compress",    "compress", "%",    0.f, 100.f,    0.f, false, false };
    case vWarmth:      return { "Warmth",      "warmth",   "%",    0.f, 100.f,    0.f, false, false };
    case vBody:        return { "Body",        "body",     "dB",  -6.f,   6.f,    0.f, false, false };
    case vPresence:    return { "Presence",    "presence", "dB",  -6.f,   6.f,    0.f, false, false };
    case vAir:         return { "Air",         "air",      "dB",  -6.f,   6.f,    0.f, false, false };
    case vWidth:       return { "Width",       "width",    "%",    0.f, 100.f,    0.f, false, false };
    case vDepth:       return { "Depth",       "depth",    "%",    0.f, 100.f,    0.f, false, false };
    case vReverb:      return { "Reverb",      "reverb",   "%",    0.f, 100.f,    0.f, false, false };
    case vOutput:      return { "Output",      "output",   "dB", -24.f,  24.f,    0.f, false, false };
    case vLowCut:      return { "Low Cut",     "lowcut",   "Hz",  40.f, 300.f,   90.f, true,  false };
    case vCompAttack:  return { "Attack",      "attack",   "ms",   1.f,  50.f,    8.f, true,  false };
    case vCompRelease: return { "Release",     "release",  "ms",  30.f, 600.f,  140.f, true,  false };
    case vDeessFreq:   return { "S Sounds At", "deessf",   "Hz", 3000.f, 10000.f, 6500.f, true, false };
    case vRevLength:   return { "Reverb Length","revlen",  "s",   0.3f,   5.f,   1.2f, true,  false };
    case vRevPreDelay: return { "Reverb Pre-delay","revpre","ms",  0.f, 120.f,   25.f, false, false };
    case vCeiling:     return { "Ceiling",     "ceiling",  "dB",  -6.f,   0.f,   -1.f, false, false };
    case vAutoAir:     return { "Auto Air",    "autoair",  "%",    0.f, 100.f,    0.f, false, false };
    case vNoiseRed:    return { "Noise Removed","nr",      "dB",   0.f,  40.f,    0.f, false, true };
    case vVoice:       return { "Voice",       "vad",      "",     0.f,   1.f,    0.f, false, true };
    case vCompGR:      return { "Compress GR", "comp_gr",  "dB",   0.f,  30.f,    0.f, false, true };
    case vDeessGR:     return { "De-ess GR",   "deess_gr", "dB",   0.f,  24.f,    0.f, false, true };
    case vPopGR:       return { "Pop GR",      "pop_gr",   "dB",   0.f,  24.f,    0.f, false, true };
    case vInLvl:       return { "Input Level", "in_lvl",   "dB", -60.f,   6.f,  -60.f, false, true };
    case vOutLvl:      return { "Output Level","out_lvl",  "dB", -60.f,   6.f,  -60.f, false, true };
    }
    return { "?", "unknown", "", 0.f, 1.f, 0.f, false, false };
}

namespace afx {

class VoiceStudioEngine {
public:
    static constexpr int kFrame = 480;          // RNNoise frame
    static constexpr int kLatency = kFrame;

    float params[kVoiceParamCount] = {};
    float mNoiseRed = 0.f, mVoice = 0.f, mCompGR = 0.f, mDeessGR = 0.f, mPopGR = 0.f, mIn = -60.f, mOut = -60.f;

    VoiceStudioEngine() {
        for (uint32_t i = 0; i < kVoiceParamCount; ++i) params[i] = getVoiceParamInfo(i).def;
        for (int c = 0; c < 2; ++c) rn[c] = rnnoise_create(nullptr);
        setSampleRate(48000.0);
    }
    ~VoiceStudioEngine() { for (int c = 0; c < 2; ++c) if (rn[c]) rnnoise_destroy(rn[c]); }
    VoiceStudioEngine(const VoiceStudioEngine&) = delete;
    VoiceStudioEngine& operator=(const VoiceStudioEngine&) = delete;

    void setParam(uint32_t i, float v) { if (i < kVoiceParamCount) { params[i] = v; dirty = true; } }

    void setSampleRate(double fs) {
        fs_ = fs;
        for (int c = 0; c < 2; ++c) {
            dly[c].assign((size_t)(fs * 0.06) + 4, 0.f);     // width doubler + early reflections share a 60 ms line
        }
        verb.setSampleRate(fs);
        dirty = true;
        reset();
    }

    void reset() {
        for (int c = 0; c < 2; ++c) {
            if (rn[c]) { rnnoise_destroy(rn[c]); rn[c] = rnnoise_create(nullptr); }
            for (int i = 0; i < kFrame; ++i) { inBuf[c][i] = 0.f; outBuf[c][i] = 0.f; dryBuf[c][i] = 0.f; }
            lc[c].reset(); popLP[c].reset(); popHP[c].reset(); deLP[c].reset(); deHP[c].reset();
            body[c].reset(); pres[c].reset(); air[c].reset(); warmDC[c].reset(); depthLP[c].reset(); aaHP[c].reset(); aaHPs[c].reset(); aaBpH[c].reset(); aaBpL[c].reset();
            std::fill(dly[c].begin(), dly[c].end(), 0.f);
        }
        popDetLo.reset(); popDetHi.reset(); deDet.reset(); aaHi.reset(); aaMidHP.reset(); aaMidLP.reset(); aaEnvHi = aaEnvMid = 0; aaGain = 0; aaLvl = 0;
        framePos = 0; dpos = 0;
        popEnvLo = popEnvHi = 0.f; popGr = 0.f;
        deEnvHF = deEnvFull = 0.f; deGr = 0.f;
        compEnv = 0.f; compGr = 0.f; limGain = 1.f;
        lfoPh = 0.0; frameVad = 0.f; gateGain = gateTgt = 1.f; frameEin = frameEout = 0.0; nrSmooth = 0.f;
        update();
        verb.reset();
        sIn.setTime(fs_, 20.0);  sIn.snap(dbToGain(params[vInput]));
        sOut.setTime(fs_, 20.0); sOut.snap(dbToGain(params[vOutput]));
        sClean.setTime(fs_, 30.0); sClean.snap(params[vClean] * 0.01f);
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        sIn.target = dbToGain(params[vInput]);
        sOut.target = dbToGain(params[vOutput]);
        sClean.target = params[vClean] * 0.01f;

        const float clean = params[vClean] * 0.01f;
        const float lcMix = std::min(1.f, clean * 10.f);
        const float deAmt = params[vDeess] * 0.01f, deMix = std::min(1.f, deAmt * 20.f);
        const float comp = params[vCompress] * 0.01f;
        const float ratio = 1.f + 5.f * comp, thr = -10.f - 35.f * comp;
        const float slope = 1.f / ratio - 1.f;
        // make-up: give back most of what a typical -18 dB voice loses
        const float typ = -20.f, makeup = comp > 0.f ? 0.7f * std::max(0.f, -(typ - thr) * slope) : 0.f;
        const float cAtt = (float)std::exp(-1.0 / (fs_ * params[vCompAttack] * 0.001));
        const float cRel = (float)std::exp(-1.0 / (fs_ * params[vCompRelease] * 0.001));
        const float detAtt = (float)std::exp(-1.0 / (fs_ * 0.001)), detRel = (float)std::exp(-1.0 / (fs_ * 0.080));
        const float warm = params[vWarmth] * 0.01f;
        const float autoAir = params[vAutoAir] * 0.01f;
        const float aaCoef = (float)(1.0 - std::exp(-1.0 / (fs_ * 1.5))), aaSlew = (float)(1.0 - std::exp(-1.0 / (fs_ * 0.5)));
        const float width = params[vWidth] * 0.01f;
        const float depth = params[vDepth] * 0.01f;
        const float ceiling = dbToGain(params[vCeiling]);
        const float limRel = (float)std::exp(-1.0 / (fs_ * 0.08));
        const float envA = (float)std::exp(-1.0 / (fs_ * 0.0005)), envR = (float)std::exp(-1.0 / (fs_ * 0.050));
        const float grA = (float)std::exp(-1.0 / (fs_ * 0.001)), grR = (float)std::exp(-1.0 / (fs_ * 0.060));
        const float popA = (float)std::exp(-1.0 / (fs_ * 0.002)), popR = (float)std::exp(-1.0 / (fs_ * 0.080));
        const size_t D = dly[0].size();
        gateA = (float)std::exp(-1.0 / (fs_ * 0.003)); gateR = (float)std::exp(-1.0 / (fs_ * 0.180));
        const double lfoInc = 2 * kPi / fs_;

        float pkIn = 0, pkOut = 0, maxComp = 0, maxDe = 0, maxPop = 0;

        for (uint32_t i = 0; i < n; ++i) {
            const float gi = sIn.next();
            float x[2] = { inL[i] * gi, inR[i] * gi };
            pkIn = std::max(pkIn, std::max(std::fabs(x[0]), std::fabs(x[1])));

            // ---- Clean 1: rumble cut ----
            for (int c = 0; c < 2; ++c) { const float h = lc[c].process(x[c]); x[c] += lcMix * (h - x[c]); }

            // ---- Clean 2: pop control (dynamic cut below 150 Hz when a plosive burst hits) ----
            if (clean > 0.f) {
                const float mono = 0.5f * (x[0] + x[1]);
                const float lo = std::fabs(popDetLo.process(mono)), hi = std::fabs(popDetHi.process(mono));
                popEnvLo = lo > popEnvLo ? popA * popEnvLo + (1 - popA) * lo : popR * popEnvLo + (1 - popR) * lo;
                popEnvHi = hi > popEnvHi ? popA * popEnvHi + (1 - popA) * hi : popR * popEnvHi + (1 - popR) * hi;
                const float excess = gainToDb(popEnvLo + 1e-9f) - gainToDb(popEnvHi + 1e-9f) - 6.f;   // lows 6 dB above the rest
                const float tgt = (popEnvLo > 0.01f && excess > 0.f) ? std::min(18.f, excess * 1.5f) * clean : 0.f;
                popGr = tgt > popGr ? grA * popGr + (1 - grA) * tgt : grR * popGr + (1 - grR) * tgt;
                const float g = dbToGain(-popGr);
                for (int c = 0; c < 2; ++c) x[c] = popLP[c].process(x[c]) * g + popHP[c].process(x[c]);
                maxPop = std::max(maxPop, popGr);
            } else popGr = 0.f;

            // ---- Clean 3: RNNoise, framed (output is one frame late) ----
            const float cm = sClean.next();
            // voice-gated residual: between words, push what is left down further
            gateGain = gateTgt > gateGain ? gateTgt + (gateGain - gateTgt) * gateA : gateTgt + (gateGain - gateTgt) * gateR;
            for (int c = 0; c < 2; ++c) {
                inBuf[c][framePos] = x[c];
                const float wet = outBuf[c][framePos] * gateGain, dry = dryBuf[c][framePos];
                x[c] = dry + cm * (wet - dry);
            }
            if (++framePos == kFrame) { runFrames(clean > 0.f); framePos = 0; }

            // ---- De-ess (split band, ratio-based detection) ----
            if (deMix > 0.f) {
                const float mono = 0.5f * (x[0] + x[1]);
                const float hf = std::fabs(deDet.process(mono)), full = std::fabs(mono);
                deEnvHF   = hf   > deEnvHF   ? envA * deEnvHF   + (1 - envA) * hf   : envR * deEnvHF   + (1 - envR) * hf;
                deEnvFull = full > deEnvFull ? envA * deEnvFull + (1 - envA) * full : envR * deEnvFull + (1 - envR) * full;
                const float rel = gainToDb(deEnvHF + 1e-9f) - gainToDb(deEnvFull + 1e-9f);
                const float tgt = deEnvHF > 0.003f ? std::max(0.f, std::min(14.f, (rel + 10.f) * 2.2f)) * deAmt : 0.f;
                deGr = tgt > deGr ? grA * deGr + (1 - grA) * tgt : grR * deGr + (1 - grR) * tgt;
                const float g = dbToGain(-deGr);
                for (int c = 0; c < 2; ++c) { const float sp = deLP[c].process(x[c]) + deHP[c].process(x[c]) * g; x[c] += deMix * (sp - x[c]); }
                maxDe = std::max(maxDe, deGr);
            } else deGr = 0.f;

            // ---- Compress (smooth vocal leveler, stereo-linked) ----
            if (comp > 0.f) {
                const float a = std::max(std::fabs(x[0]), std::fabs(x[1]));
                compEnv = a > compEnv ? detAtt * compEnv + (1 - detAtt) * a : detRel * compEnv + (1 - detRel) * a;
                const float lvl = gainToDb(compEnv + 1e-9f), over = lvl - thr, knee = 8.f;
                float gr;
                if (2.f * over < -knee) gr = 0.f;
                else if (2.f * std::fabs(over) <= knee) { const float t = over + knee * 0.5f; gr = slope * t * t / (2.f * knee); }
                else gr = slope * over;
                compGr = gr < compGr ? cAtt * compGr + (1 - cAtt) * gr : cRel * compGr + (1 - cRel) * gr;
                const float g = dbToGain(compGr + makeup);
                x[0] *= g; x[1] *= g;
                maxComp = std::max(maxComp, -compGr);
            } else compGr = 0.f;

            // ---- Warmth (asymmetric tube-style saturation, level matched) ----
            if (warm > 0.f) {
                const float drive = 1.f + 5.f * warm, bias = 0.18f * warm;
                for (int c = 0; c < 2; ++c) {
                    const float sat = (std::tanh(drive * x[c] + bias) - std::tanh(bias)) / drive;
                    x[c] = warmDC[c].process(x[c] + warm * 0.9f * (sat - x[c] / (1.f + 0.6f * warm)) );
                }
            }

            // ---- Tone ----
            for (int c = 0; c < 2; ++c) x[c] = air[c].process(pres[c].process(body[c].process(x[c])));
            if (autoAir > 0.f) {
                const float m = 0.5f * (x[0] + x[1]);
                const float hi = aaHi.process(m), mid = aaMidLP.process(aaMidHP.process(m));
                if (std::fabs(m) > 3e-3f) {   // voiced, not room noise
                    aaEnvHi += (hi * hi - aaEnvHi) * aaCoef; aaEnvMid += (mid * mid - aaEnvMid) * aaCoef;
                }
                // a typical clear vocal sits near -14 dB here; 8 dB duller gets the full amount
                const float dull = std::fmin(1.f, std::fmax(0.f, (-14.f - brightnessDb()) / 8.f));
                aaGain += (autoAir * dull * 2.0f - aaGain) * aaSlew;
                // the upper mids (1.8-4.5 kHz) are driven into a soft, slightly uneven saturator; its new
                // harmonics land at 4-14 kHz, where a dull voice has little. The drive follows that band's
                // level, so quiet and loud voices get the same amount.
                float band[2];
                for (int c = 0; c < 2; ++c) band[c] = aaBpL[c].process(aaBpH[c].process(x[c]));
                aaLvl += (0.5f * (band[0] * band[0] + band[1] * band[1]) - aaLvl) * aaCoef;
                const float drive = 1.2f / std::sqrt(aaLvl + 1e-9f);
                for (int c = 0; c < 2; ++c) {
                    const float sat = (std::tanh(drive * band[c] + 0.3f) - std::tanh(0.3f)) / drive;
                    const float add = aaHP[c].process(aaHPs[c].process(sat - band[c]));
                    x[c] += aaGain * add;
                }
            }

            // ---- Width (mono-safe doubler) and Depth (early reflections, distance) ----
            {
                const float mono = 0.5f * (x[0] + x[1]);
                dly[0][dpos] = mono;
                if (width > 0.f || depth > 0.f) {
                    lfoPh += lfoInc;
                    if (lfoPh > 2 * kPi * 1000.0) lfoPh -= 2 * kPi * 1000.0;
                    float side = 0.f;
                    if (width > 0.f) {
                        // two slowly moving short delays; their difference is added as side signal,
                        // which cancels in a mono sum so the voice never gets phasey in mono
                        const float d1 = readFrac(0, fs_ * (0.011 + 0.0007 * std::sin(lfoPh * 0.31)));
                        const float d2 = readFrac(0, fs_ * (0.017 + 0.0007 * std::sin(lfoPh * 0.43 + 1.3)));
                        side = (d1 - d2) * 0.75f * width;
                    }
                    float erL = 0.f, erR = 0.f;
                    if (depth > 0.f) {
                        static const float tap[6] = { 0.0071f, 0.0113f, 0.0167f, 0.0229f, 0.0311f, 0.0433f };
                        static const float gn[6]  = { 0.55f, 0.48f, 0.40f, 0.33f, 0.26f, 0.20f };
                        for (int k = 0; k < 6; ++k) {
                            const float v = dly[0][(dpos + D - (size_t)(tap[k] * fs_)) % D] * gn[k];
                            if (k & 1) erR += v; else erL += v;
                        }
                    }
                    // distance: direct sound gets a little darker and quieter, reflections come up
                    const float dGain = 1.f - 0.45f * depth;
                    for (int c = 0; c < 2; ++c) {
                        const float dark = depthLP[c].process(x[c]);
                        x[c] = (x[c] + depth * 0.6f * (dark - x[c])) * dGain;
                    }
                    x[0] += side + depth * 0.9f * erL;
                    x[1] += -side + depth * 0.9f * erR;
                }
                dpos = (dpos + 1) % D;
            }

            outL[i] = x[0]; outR[i] = x[1];
        }

        // ---- Reverb (band-limited room), block-wise in place ----
        if (params[vReverb] > 0.05f) {
            verb.setParam(mvMix, params[vReverb] * 0.5f);   // 100% knob = equal dry/wet
            verb.setParam(mvLength, params[vRevLength]);
            verb.setParam(mvPreDelay, params[vRevPreDelay]);
            verb.process(outL, outR, outL, outR, n);
            verbActive = true;
        } else if (verbActive) { verb.reset(); verbActive = false; }

        // ---- output + limiter ----
        for (uint32_t i = 0; i < n; ++i) {
            const float go = sOut.next();
            float oL = outL[i] * go, oR = outR[i] * go;
            const float pk = std::max(std::fabs(oL), std::fabs(oR));
            const float tgt = pk > ceiling ? ceiling / pk : 1.f;
            limGain = tgt < limGain ? tgt : tgt + (limGain - tgt) * limRel;
            oL = std::min(ceiling, std::max(-ceiling, oL * limGain));
            oR = std::min(ceiling, std::max(-ceiling, oR * limGain));
            outL[i] = oL; outR[i] = oR;
            pkOut = std::max(pkOut, std::max(std::fabs(oL), std::fabs(oR)));
        }

        mIn = std::max(-60.f, gainToDb(pkIn)); mOut = std::max(-60.f, gainToDb(pkOut));
        mCompGR = maxComp; mDeessGR = maxDe; mPopGR = maxPop;
        mVoice = frameVad; mNoiseRed = nrSmooth;
    }

private:
    double fs_ = 48000.0;
    bool dirty = true, verbActive = false;
    DenoiseState* rn[2] = { nullptr, nullptr };
    float inBuf[2][kFrame] = {}, outBuf[2][kFrame] = {}, dryBuf[2][kFrame] = {};
    int framePos = 0;
    float frameVad = 0.f, nrSmooth = 0.f, gateGain = 1.f, gateTgt = 1.f, gateA = 0.f, gateR = 0.f;
    double frameEin = 0, frameEout = 0;

    Biquad lc[2], popLP[2], popHP[2], popDetLo, popDetHi;
    float popEnvLo = 0, popEnvHi = 0, popGr = 0;
    Biquad deDet; LR4 deLP[2], deHP[2];
    float deEnvHF = 0, deEnvFull = 0, deGr = 0;
    float compEnv = 0, compGr = 0, limGain = 1.f;
    Biquad warmDC[2], body[2], pres[2], air[2], depthLP[2];
    // Auto Air: a brightness meter (energy above 4 kHz against 300 Hz-4 kHz, voiced parts only) and an
    // exciter: saturate, high-pass both the saturated and the clean voice at 3 kHz, add the difference
    // (only the new upper harmonics). The amount follows how much duller than a typical voice it is.
    Biquad aaHi, aaMidHP, aaMidLP, aaHP[2], aaHPs[2], aaBpH[2], aaBpL[2];
    float aaEnvHi = 0, aaEnvMid = 0, aaGain = 0, aaLvl = 0;
  public:
    float brightnessDb() const { return 10.f * std::log10((aaEnvHi + 1e-12f) / (aaEnvMid + 1e-12f)); }
    float autoAirGain() const { return aaGain; }
  private:
    std::vector<float> dly[2];
    size_t dpos = 0;
    double lfoPh = 0;
    MidVerbEngine verb;
    Smoother sIn, sOut, sClean;

    // fractional read from the mono delay line (linear interpolation)
    float readFrac(int c, double back) const {
        const std::vector<float>& b = dly[c];
        const size_t D = b.size();
        const double p = (double)dpos - back + D * 4;
        const size_t i0 = (size_t)p % D, i1 = (i0 + 1) % D;
        const float f = (float)(p - std::floor(p));
        return b[i0] + (b[i1] - b[i0]) * f;
    }

    void runFrames(bool on) {
        float vad = 0.f;
        double ein = 0, eout = 0;
        for (int c = 0; c < 2; ++c) {
            float tmp[kFrame];
            for (int k = 0; k < kFrame; ++k) { dryBuf[c][k] = inBuf[c][k]; tmp[k] = inBuf[c][k] * 32768.f; }
            if (on && rn[c]) {
                float o[kFrame];
                vad += rnnoise_process_frame(rn[c], o, tmp) * 0.5f;
                for (int k = 0; k < kFrame; ++k) {
                    outBuf[c][k] = o[k] * (1.f / 32768.f);
                    ein += (double)inBuf[c][k] * inBuf[c][k]; eout += (double)outBuf[c][k] * outBuf[c][k];
                }
            } else {
                for (int k = 0; k < kFrame; ++k) outBuf[c][k] = inBuf[c][k];
            }
        }
        frameVad = frameVad * 0.6f + vad * 0.4f;
        // gate: open with voice, close to -24 dB x amount when there is none
        const float open = std::max(0.f, std::min(1.f, (vad - 0.15f) / 0.35f));
        const float amt = params[vClean] * 0.01f;
        gateTgt = on ? 1.f - amt * (1.f - 0.063f) * (1.f - open) : 1.f;
        eout *= (double)gateTgt * gateTgt;
        const float nr = (on && ein > 1e-10) ? (float)(10.0 * std::log10((ein + 1e-12) / (eout + 1e-12))) : 0.f;
        nrSmooth = nrSmooth * 0.7f + std::max(0.f, std::min(40.f, nr)) * 0.3f;
    }

    void update() {
        dirty = false;
        keep(aaHi, [&](Biquad& b) { b.highpass(fs_, 4000.0, kSqrtHalf); });
        keep(aaMidHP, [&](Biquad& b) { b.highpass(fs_, 300.0, kSqrtHalf); });
        keep(aaMidLP, [&](Biquad& b) { b.lowpass(fs_, 4000.0, kSqrtHalf); });
        for (int c = 0; c < 2; ++c) {
            keep(lc[c], [&](Biquad& b) { b.highpass(fs_, params[vLowCut], kSqrtHalf); });
            keep(popLP[c], [&](Biquad& b) { b.lowpass(fs_, 150.0, 0.5); });     // Q 0.5 pair sums flat-ish
            keep(popHP[c], [&](Biquad& b) { b.highpass(fs_, 150.0, 0.5); });
            const double deF = std::min((double)params[vDeessFreq], fs_ * 0.4) * 0.7;
            deLP[c].updLowpass(fs_, deF); deHP[c].updHighpass(fs_, deF);
            keep(body[c], [&](Biquad& b) { b.lowShelf(fs_, 220.0, params[vBody]); });
            keep(pres[c], [&](Biquad& b) { b.peaking(fs_, 4000.0, 0.9, params[vPresence]); });
            keep(air[c],  [&](Biquad& b) { b.highShelf(fs_, 11000.0, params[vAir]); });
            keep(aaHP[c], [&](Biquad& b) { b.highpass(fs_, 4200.0, kSqrtHalf); });
            keep(aaHPs[c], [&](Biquad& b) { b.highpass(fs_, 4200.0, kSqrtHalf); });
            keep(aaBpH[c], [&](Biquad& b) { b.highpass(fs_, 1800.0, kSqrtHalf); });
            keep(aaBpL[c], [&](Biquad& b) { b.lowpass(fs_, 4500.0, kSqrtHalf); });
            keep(warmDC[c], [&](Biquad& b) { b.highpass(fs_, 12.0, kSqrtHalf); });
            keep(depthLP[c], [&](Biquad& b) { b.lowpass(fs_, 5500.0, kSqrtHalf); });
        }
        keep(popDetLo, [&](Biquad& b) { b.lowpass(fs_, 120.0, kSqrtHalf); });
        keep(popDetHi, [&](Biquad& b) { b.highpass(fs_, 300.0, kSqrtHalf); });
        keep(deDet, [&](Biquad& b) { b.highpass(fs_, std::min((double)params[vDeessFreq], fs_ * 0.4), kSqrtHalf); });
        verb.setParam(mvLowCut, 250.f);
        verb.setParam(mvHighCut, 7000.f);
        verb.setParam(mvWidth, 110.f);
    }

    template <class F> static void keep(Biquad& b, F design) { const double z1 = b.z1, z2 = b.z2; design(b); b.z1 = z1; b.z2 = z2; }
};

} // namespace afx
