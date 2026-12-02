// Room EQ DSP engine
//   Measure: plays pink noise (main input muted, EQ bypassed), analyses the
//   measurement mic on the sidechain against the noise that was sent, in 32
//   bands, then computes an EQ curve that flattens the speakers + room.
//   Apply:   32-band graphic EQ (peaking filters) on the main signal.
#pragma once
#include "DspCommon.hpp"
#include "RoomParams.hpp"

namespace afx {

// Paul Kellet's refined pink-noise filter on a fast xorshift white source
struct PinkNoise {
    uint32_t s = 0x12345678u;
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    inline float white() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (int32_t)s * (1.0f / 2147483648.0f); }
    inline float next() {
        const float w = white();
        b0 = 0.99886f * b0 + w * 0.0555179f;
        b1 = 0.99332f * b1 + w * 0.0750759f;
        b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f;
        b4 = 0.55000f * b4 + w * 0.5329522f;
        b5 = -0.7616f * b5 - w * 0.0168980f;
        const float p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
        b6 = w * 0.115926f;
        return p * kRmsNorm;   // ~unit RMS
    }
    static constexpr float kRmsNorm = 1.0f / 1.767f; // raw filter output RMS, measured in tests
};

class RoomEqEngine {
public:
    float params[kRoomParamCount] = {};
    // outputs
    int   status = kStatusIdle;
    float progress = 0.f;
    float micLevelDb = -90.f;
    float measured[kRoomBands] = {};

    // measurement-mic calibration per band (dB the mic reads too hot); subtracted from measurements
    float micCal[kRoomBands] = {};
    void setMicCal(const float* v) { for (int k = 0; k < kRoomBands; ++k) micCal[k] = v ? v[k] : 0.f; }

    static constexpr double kAnalyzerQ = 4.48;  // ~1/3.1 octave bands
    static constexpr double kEqQ = 3.0;         // a little wider for a smooth sum

    RoomEqEngine() {
        for (uint32_t i = 0; i < kRoomParamCount; ++i) params[i] = getRoomParamInfo(i).def;
        setSampleRate(48000.0);
    }

    void setParam(uint32_t i, float v) {
        if (i >= kRoomParamCount) return;
        const float old = params[i];
        params[i] = v;
        if (i < (uint32_t)rMeasure || i == rAmount) eqDirty = true;
        if (i == rMeasure && v > 0.5f && old <= 0.5f) startMeasure();
        if (i == rMeasure && v <= 0.5f && status == kStatusMeasuring) { status = kStatusIdle; progress = 0.f; } // cancel
    }

    void setSampleRate(double fs) {
        fs_ = fs;
        for (int k = 0; k < kRoomBands; ++k) {
            anaMic[k].bandpass(fs_, roomBandFreq(k), kAnalyzerQ);
            anaRef[k] = anaMic[k];
        }
        eqDirty = true;
        reset();
    }

    void reset() {
        for (int k = 0; k < kRoomBands; ++k) { anaMic[k].reset(); anaRef[k].reset(); eqL[k].reset(); eqR[k].reset(); }
        updateEq();
        sTrim.setTime(fs_, 20.0); sTrim.snap(dbToGain(params[rOutputTrim]));
        sNoise.setTime(fs_, 30.0); sNoise.snap(0.f);
        if (status == kStatusMeasuring) status = kStatusIdle;
    }

    // main in/out stereo, sidechain (mic) stereo; sc pointers may be null
    void process(const float* inL, const float* inR, const float* scL, const float* scR,
                 float* outL, float* outR, uint32_t n)
    {
        if (eqDirty) updateEq();
        const bool measuring = status == kStatusMeasuring;
        const bool testNoise = params[rTestNoise] > 0.5f;
        const bool eqOn = params[rEqOn] > 0.5f;
        const float noiseAmp = dbToGain(params[rNoiseLevel]);
        sTrim.target  = dbToGain(params[rOutputTrim]);
        // noise fades in/out to avoid clicks
        sNoise.target = (measuring || testNoise) ? 1.f : 0.f;
        const float micDecay = (float)std::exp(-1.0 / (fs_ * 0.3));

        for (uint32_t i = 0; i < n; ++i) {
            const float nz = noise.next() * noiseAmp;
            const float nGain = sNoise.next();
            const float mic = (scL ? scL[i] : 0.f) + (scR ? scR[i] : 0.f);
            micMs = micDecay * micMs + (1 - micDecay) * mic * mic;

            float L, R;
            if (measuring) {
                // raw system measurement: no music, no EQ
                L = R = nz * nGain;
                if (sampleCount >= settleSamples) {
                    for (int k = 0; k < kRoomBands; ++k) {
                        const float m = anaMic[k].process(mic);
                        const float r = anaRef[k].process(nz);
                        micE[k] += (double)m * m;
                        refE[k] += (double)r * r;
                    }
                    micTotal += (double)mic * mic;
                } else {
                    // keep filters running so they are settled when accumulation starts
                    for (int k = 0; k < kRoomBands; ++k) { anaMic[k].process(mic); anaRef[k].process(nz); }
                }
                ++sampleCount;
            } else {
                L = inL[i] + nz * nGain;   // test noise is mixed in and goes through the EQ
                R = inR[i] + nz * nGain;
                if (eqOn) {
                    for (int k = 0; k < kRoomBands; ++k) {
                        if (eqActive[k]) { L = eqL[k].process(L); R = eqR[k].process(R); }
                    }
                }
                const float t = sTrim.next();
                L *= t; R *= t;
            }
            outL[i] = L; outR[i] = R;
        }

        micLevelDb = std::max(-90.f, 10.f * std::log10((float)micMs + 1e-12f));

        if (measuring) {
            progress = std::min(1.f, (float)sampleCount / (float)totalSamples);
            if (sampleCount >= totalSamples) finishMeasure();
        }
    }

    // Composite response (dB) of the EQ with given gains, at band k's centre
    double eqResponseDb(const float* gains, int k) const {
        double db = 0;
        for (int j = 0; j < kRoomBands; ++j) {
            if (std::fabs(gains[j]) < 1e-3f) continue;
            Biquad b; b.peaking(fs_, roomBandFreq(j), kEqQ, gains[j]);
            db += 20.0 * std::log10(b.magnitudeAt(fs_, roomBandFreq(k)));
        }
        return db;
    }

    // Turn a raw measurement (dB per band, mic relative to sent noise) into EQ gains.
    // Public so it can be unit-tested.
    void computeCorrection(const double* measDb, float* outGains) const {
        const double lo = params[rLowLimit], hi = params[rHighLimit];
        const float maxBoost = params[rMaxBoost], maxCut = params[rMaxCut];

        // normalise to the average level in the main listening range
        const double refLo = std::max(lo, 100.0), refHi = std::min(hi, 10000.0);
        double sum = 0; int cnt = 0;
        for (int k = 0; k < kRoomBands; ++k) {
            const double f = roomBandFreq(k);
            if (f >= refLo && f <= refHi) { sum += measDb[k]; ++cnt; }
        }
        const double avg = cnt ? sum / cnt : 0.0;

        // target correction = inverse of deviation, smoothed across neighbours
        double raw[kRoomBands], tgt[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k) raw[k] = -(measDb[k] - avg);
        for (int k = 0; k < kRoomBands; ++k) {
            const double a = raw[std::max(0, k - 1)], b = raw[k], c = raw[std::min(kRoomBands - 1, k + 1)];
            tgt[k] = 0.15 * a + 0.7 * b + 0.15 * c;
            const double f = roomBandFreq(k);
            if (f < lo || f > hi) tgt[k] = 0.0;   // outside the speaker's range: leave alone
            tgt[k] = std::min<double>(std::max<double>(tgt[k], -maxCut), maxBoost);
        }

        // fit graphic-EQ gains so the *combined* filter response hits the target
        float g[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k) g[k] = (float)tgt[k];
        for (int it = 0; it < 12; ++it) {
            float ng[kRoomBands];
            for (int k = 0; k < kRoomBands; ++k) {
                const double err = tgt[k] - eqResponseDb(g, k);
                ng[k] = (float)std::min<double>(std::max<double>(g[k] + 0.6 * err, -24.0), 12.0);
            }
            std::memcpy(g, ng, sizeof(g));
        }
        for (int k = 0; k < kRoomBands; ++k) outGains[k] = std::round(g[k] * 10.f) / 10.f;
    }

private:
    double fs_ = 48000.0;
    PinkNoise noise;
    Biquad anaMic[kRoomBands], anaRef[kRoomBands];
    Biquad eqL[kRoomBands], eqR[kRoomBands];
    bool eqActive[kRoomBands] = {};
    bool eqDirty = true;
    double micE[kRoomBands] = {}, refE[kRoomBands] = {}, micTotal = 0;
    uint64_t sampleCount = 0, settleSamples = 0, totalSamples = 1;
    double micMs = 0;
    Smoother sTrim, sNoise;

    void startMeasure() {
        for (int k = 0; k < kRoomBands; ++k) { micE[k] = refE[k] = 0; anaMic[k].reset(); anaRef[k].reset(); }
        micTotal = 0;
        sampleCount = 0;
        settleSamples = (uint64_t)(fs_ * 1.0);     // let the room + filters settle
        totalSamples = settleSamples + (uint64_t)(fs_ * std::max(5.f, params[rMeasureTime]));
        progress = 0.f;
        status = kStatusMeasuring;
    }

    void finishMeasure() {
        const double accN = (double)(sampleCount - settleSamples);
        const double micRmsDb = 10.0 * std::log10(micTotal / std::max(1.0, accN) + 1e-20);
        if (micRmsDb < -70.0) { status = kStatusNoMic; progress = 0.f; return; }

        double measDb[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k)
            measDb[k] = 10.0 * std::log10((micE[k] + 1e-20) / (refE[k] + 1e-20)) - micCal[k];
        computeCorrection(measDb, measured);
        status = kStatusDone;
        progress = 1.f;
    }

    void updateEq() {
        eqDirty = false;
        const float amt = params[rAmount] * 0.01f;
        for (int k = 0; k < kRoomBands; ++k) {
            const float g = params[rBandBase + k] * amt;
            eqActive[k] = std::fabs(g) >= 0.05f;
            Biquad t; t.peaking(fs_, roomBandFreq(k), kEqQ, g);
            for (Biquad* b : { &eqL[k], &eqR[k] }) { b->b0 = t.b0; b->b1 = t.b1; b->b2 = t.b2; b->a1 = t.a1; b->a2 = t.a2; }
        }
    }
};

} // namespace afx
