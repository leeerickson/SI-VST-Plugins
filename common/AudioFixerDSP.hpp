// Audio Fixer DSP engine
//   input gain -> + sub octave (octave down) + air octave (octave up)
//   -> 4-band Linkwitz-Riley split -> per-band compressor + stereo width
//   -> sum -> output gain -> peak limiter
#pragma once
#include "DspCommon.hpp"
#include "Params.hpp"

namespace afx {

// 90-degree phase-difference network (Olli Niemitalo). Two allpass chains whose
// outputs differ by ~90 degrees across nearly the whole band: an IIR Hilbert pair.
struct HilbertPair {
    struct Sec { double c = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        inline double proc(double x) { const double y = c * (x + y2) - x2; x2 = x1; x1 = x; y2 = y1; y1 = y; return y; } };
    Sec a[4], b[4];
    double aDelay = 0;
    HilbertPair() {
        static const double ca[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
        static const double cb[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };
        for (int i = 0; i < 4; ++i) { a[i].c = ca[i] * ca[i]; b[i].c = cb[i] * cb[i]; }
    }
    void reset() { for (int i = 0; i < 4; ++i) { a[i].x1 = a[i].x2 = a[i].y1 = a[i].y2 = 0; b[i].x1 = b[i].x2 = b[i].y1 = b[i].y2 = 0; } aDelay = 0; }
    inline void process(double x, double& I, double& Q) {
        double ya = x, yb = x;
        for (int i = 0; i < 4; ++i) { ya = a[i].proc(ya); yb = b[i].proc(yb); }
        I = aDelay; aDelay = ya; Q = yb;   // path A delayed one sample -> 90 deg vs path B
    }
};

class AudioFixerEngine {
public:
    float params[kParamCount] = {};
    // meters (read after process)
    float meterGR[4] = { 0, 0, 0, 0 };  // dB of gain reduction (positive)
    float meterIn = -60.f, meterOut = -60.f;
    float meterBand[4] = { -60.f, -60.f, -60.f, -60.f };   // band output peak, dB

    AudioFixerEngine() {
        for (uint32_t i = 0; i < kParamCount; ++i) params[i] = getParamInfo(i).def;
        setSampleRate(48000.0);
    }

    void setParam(uint32_t i, float v) {
        if (i >= kParamCount) return;
        params[i] = v;
        if (i == pSubFreq || i == pAirFreq || i == pXover1 || i == pXover2 || i == pXover3) fFiltersDirty = true;
    }

    void setSampleRate(double fs) {
        fs_ = fs;
        updateFilters(true);
        reset();
    }

    void reset() {
        for (int c = 0; c < 2; ++c) {
            ch[c] = Channel{};
            ch[c].hil.reset();
        }
        updateFilters(true);
        subSign = 1.f; subArmed = false; subEnv = 0.f;
        subSrcLP.reset(); subSrcHP.reset(); subOutLP.reset(); subOutHP.reset();
        for (int b = 0; b < 4; ++b) { bandEnvDb[b] = 0.f; bandDet[b] = 0.f; }
        limGain = 1.f;
        // snap smoothers to current values
        const double sm = 20.0;
        sIn.setTime(fs_, sm);   sIn.snap(dbToGain(params[pInputGain]));
        sOut.setTime(fs_, sm);  sOut.snap(dbToGain(params[pOutputGain]));
        sSub.setTime(fs_, sm);  sSub.snap(subGainFromParam());
        sAir.setTime(fs_, sm);  sAir.snap(airGainFromParam());
        for (int b = 0; b < 4; ++b) {
            sBandGain[b].setTime(fs_, sm);  sBandGain[b].snap(params[bandParam(b, bGain)] + (b == 0 ? -4.f : b == 1 ? -1.5f : b == 2 ? 1.5f : 4.f) * params[pTone] * 0.01f);
            sWidth[b].setTime(fs_, sm);     sWidth[b].snap(params[bandParam(b, bWidth)] * 0.01f);
        }
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (fFiltersDirty) updateFilters(false);

        sIn.target  = dbToGain(params[pInputGain]);
        sOut.target = dbToGain(params[pOutputGain]);
        sSub.target = subGainFromParam();
        sAir.target = airGainFromParam();
        float thr[4], slope[4], attC[4], relC[4];
        // simple-mode macros
        const float glueK = std::min(2.f, std::max(0.f, params[pGlue] / 50.f));   // 0..2, 1 = as set
        const float widthK = std::max(0.f, params[pWidthAll] * 0.01f);
        static const float kTilt[4] = { -4.f, -1.5f, 1.5f, 4.f };
        const float tone = params[pTone] * 0.01f;
        for (int b = 0; b < 4; ++b) {
            sBandGain[b].target = params[bandParam(b, bGain)] + kTilt[b] * tone;
            const float w = params[bandParam(b, bWidth)] * 0.01f;
            sWidth[b].target = (b == 0) ? w * std::min(1.f, widthK) : std::min(2.5f, w * widthK);
            const float ratio = 1.f + (std::max(1.0f, params[bandParam(b, bRatio)]) - 1.f) * glueK;
            thr[b]   = params[bandParam(b, bThresh)] + (1.f - glueK) * 6.f;
            slope[b] = 1.0f / ratio - 1.0f;
            attC[b]  = (float)std::exp(-1.0 / (fs_ * std::max(0.05f, params[bandParam(b, bAttack)]) * 0.001));
            relC[b]  = (float)std::exp(-1.0 / (fs_ * std::max(1.0f, params[bandParam(b, bRelease)]) * 0.001));
        }
        float detRel[4];
        static const float kDetMs[4] = { 30.f, 12.f, 5.f, 2.f };
        for (int b = 0; b < 4; ++b) detRel[b] = (float)std::exp(-1.0 / (fs_ * kDetMs[b] * 0.001));
        const bool  limOn   = params[pLimiterOn] > 0.5f;
        const float ceiling = dbToGain(params[pCeiling]);
        const float limRel  = (float)std::exp(-1.0 / (fs_ * 0.080));
        const float envAtt  = (float)std::exp(-1.0 / (fs_ * 0.002));
        const float envRel  = (float)std::exp(-1.0 / (fs_ * 0.050));
        const float knee = 6.0f;

        float peakIn = 0.f, peakOut = 0.f, maxGR[4] = { 0, 0, 0, 0 }, bandPk[4] = { 0, 0, 0, 0 };

        for (uint32_t i = 0; i < n; ++i) {
            const float gIn = sIn.next();
            float x[2] = { inL[i] * gIn, inR[i] * gIn };
            peakIn = std::max(peakIn, std::max(std::fabs(x[0]), std::fabs(x[1])));

            // ---------- Sub octave (octave down, mono) ----------
            const float gSub = sSub.next();
            float sub = 0.f;
            {
                const float src = subSrcLP.process(subSrcHP.process(0.5f * (x[0] + x[1])));
                const float a = std::fabs(src);
                subEnv = a > subEnv ? envAtt * subEnv + (1 - envAtt) * a : envRel * subEnv + (1 - envRel) * a;
                const float h = std::max(subEnv * 0.05f, 1e-6f);
                // flip-flop divider: toggle on every positive-going zero crossing (with hysteresis)
                if (src < -h) subArmed = true;
                else if (subArmed && src > h) { subSign = -subSign; subArmed = false; }
                sub = subOutHP.process(subOutLP.process(src * subSign)) * gSub;
            }

            // ---------- Air octave (octave up, per channel) ----------
            const float gAir = sAir.next();
            float y[2];
            for (int c = 0; c < 2; ++c) {
                Channel& C = ch[c];
                const float src = C.airSrcLP.process(C.airSrcHP.process(x[c]));
                double I, Q;
                C.hil.process(src, I, Q);
                // analytic signal squared, re-normalised: doubles every frequency, keeps amplitude
                const double mag = std::sqrt(I * I + Q * Q) + 1e-12;
                const float up = (float)((I * I - Q * Q) / mag);
                const float air = C.airOutHP.process(up) * gAir;
                y[c] = x[c] + sub + air;
            }

            // ---------- 4-band split ----------
            float band[4][2];
            for (int c = 0; c < 2; ++c) {
                Channel& C = ch[c];
                float lo = C.x2lp.process(y[c]);
                float hi = C.x2hp.process(y[c]);
                lo = C.ap3.process(lo);
                hi = C.ap1.process(hi);
                band[0][c] = C.x1lp.process(lo);
                band[1][c] = C.x1hp.process(lo);
                band[2][c] = C.x3lp.process(hi);
                band[3][c] = C.x3hp.process(hi);
            }

            // ---------- per-band compression + width ----------
            float sumL = 0.f, sumR = 0.f;
            for (int b = 0; b < 4; ++b) {
                // peak-hold level detector (instant attack, short per-band release), then log-domain smoothing
                const float raw = std::max(std::fabs(band[b][0]), std::fabs(band[b][1]));
                float& det = bandDet[b];
                det = raw > det ? raw : det * detRel[b];
                const float lvlDb = gainToDb(det);
                const float over = lvlDb - thr[b];
                float gr;
                if (2.f * over < -knee) gr = 0.f;
                else if (2.f * std::fabs(over) <= knee) { const float t = over + knee * 0.5f; gr = slope[b] * t * t / (2.f * knee); }
                else gr = slope[b] * over;
                float& env = bandEnvDb[b];
                env = (gr < env) ? attC[b] * env + (1 - attC[b]) * gr : relC[b] * env + (1 - relC[b]) * gr;
                maxGR[b] = std::max(maxGR[b], -env);

                const float g = dbToGain(env + sBandGain[b].next());
                const float w = sWidth[b].next();
                const float L = band[b][0] * g, R = band[b][1] * g;
                bandPk[b] = std::max(bandPk[b], std::max(std::fabs(L), std::fabs(R)));
                const float M = 0.5f * (L + R), S = 0.5f * (L - R) * w;
                sumL += M + S;
                sumR += M - S;
            }

            // ---------- output + limiter ----------
            const float gOut = sOut.next();
            float oL = sumL * gOut, oR = sumR * gOut;
            if (limOn) {
                const float pk = std::max(std::fabs(oL), std::fabs(oR));
                const float target = pk > ceiling ? ceiling / pk : 1.f;
                limGain = (target < limGain) ? target : target + (limGain - target) * limRel;
                oL *= limGain; oR *= limGain;
                oL = std::min(std::max(oL, -ceiling), ceiling);
                oR = std::min(std::max(oR, -ceiling), ceiling);
            }
            outL[i] = oL; outR[i] = oR;
            peakOut = std::max(peakOut, std::max(std::fabs(oL), std::fabs(oR)));
        }

        for (int b = 0; b < 4; ++b) { meterGR[b] = maxGR[b]; meterBand[b] = std::max(-60.f, gainToDb(bandPk[b])); }
        meterIn  = std::max(-60.f, gainToDb(peakIn));
        meterOut = std::max(-60.f, gainToDb(peakOut));
    }

private:
    struct Channel {
        LR4 x2lp, x2hp, x1lp, x1hp, x3lp, x3hp;
        Biquad ap1, ap3;
        LR4 airSrcHP, airSrcLP, airOutHP;
        HilbertPair hil;
    };

    double fs_ = 48000.0;
    bool fFiltersDirty = true;
    Channel ch[2];
    LR4 subSrcLP, subOutLP;
    Biquad subSrcHP, subOutHP;
    float subSign = 1.f, subEnv = 0.f;
    bool subArmed = false;
    float bandEnvDb[4] = { 0, 0, 0, 0 };
    float bandDet[4]   = { 0, 0, 0, 0 };
    float limGain = 1.f;
    Smoother sIn, sOut, sSub, sAir, sBandGain[4], sWidth[4];

    float subGainFromParam() const { return params[pSubAmount] * 0.01f * 1.5f; }
    float airGainFromParam() const { return params[pAirAmount] * 0.01f; }

    void updateFilters(bool hard) {
        fFiltersDirty = false;
        float x2 = params[pXover2];
        float x1 = std::min(params[pXover1], x2 * 0.8f);
        float x3 = std::max(params[pXover3], x2 * 1.25f);
        x3 = std::min(x3, (float)(fs_ * 0.45));
        const double airF = std::min((double)params[pAirFreq], fs_ * 0.2);
        const double airTop = std::min(fs_ * 0.23, 20000.0);
        const double subF = params[pSubFreq];

        for (int c = 0; c < 2; ++c) {
            Channel& C = ch[c];
            if (hard) {
                C.x1lp.setLowpass(fs_, x1); C.x1hp.setHighpass(fs_, x1);
                C.x2lp.setLowpass(fs_, x2); C.x2hp.setHighpass(fs_, x2);
                C.x3lp.setLowpass(fs_, x3); C.x3hp.setHighpass(fs_, x3);
                C.airSrcHP.setHighpass(fs_, airF);
                C.airSrcLP.setLowpass(fs_, std::max(airTop, airF * 1.5));
                C.airOutHP.setHighpass(fs_, std::min(airF * 1.6, fs_ * 0.45));
            } else {
                C.x1lp.updLowpass(fs_, x1); C.x1hp.updHighpass(fs_, x1);
                C.x2lp.updLowpass(fs_, x2); C.x2hp.updHighpass(fs_, x2);
                C.x3lp.updLowpass(fs_, x3); C.x3hp.updHighpass(fs_, x3);
                C.airSrcHP.updHighpass(fs_, airF);
                C.airSrcLP.updLowpass(fs_, std::max(airTop, airF * 1.5));
                C.airOutHP.updHighpass(fs_, std::min(airF * 1.6, fs_ * 0.45));
            }
            setAllpassKeepState(C.ap1, x1);
            setAllpassKeepState(C.ap3, x3);
        }
        if (hard) { subSrcLP.setLowpass(fs_, subF); subOutLP.setLowpass(fs_, subF * 0.6); }
        else      { subSrcLP.updLowpass(fs_, subF); subOutLP.updLowpass(fs_, subF * 0.6); }
        setHP2KeepState(subSrcHP, 30.0);
        setHP2KeepState(subOutHP, 20.0);
    }

    void setAllpassKeepState(Biquad& bq, double f) { const double z1 = bq.z1, z2 = bq.z2; bq.allpass(fs_, f, kSqrtHalf); bq.z1 = z1; bq.z2 = z2; }
    void setHP2KeepState(Biquad& bq, double f)     { const double z1 = bq.z1, z2 = bq.z2; bq.highpass(fs_, f, kSqrtHalf); bq.z1 = z1; bq.z2 = z2; }
};

} // namespace afx
