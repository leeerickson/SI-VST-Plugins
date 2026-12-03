// Offline tests for Voice Studio
#include "../common/VoiceStudioDSP.hpp"
#include <cstdio>
#include <vector>
#include <random>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-58s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}

static void run(VoiceStudioEngine& e, const std::vector<float>& L, const std::vector<float>& R,
                std::vector<float>& oL, std::vector<float>& oR) {
    oL.assign(L.size(), 0.f); oR.assign(R.size(), 0.f);
    for (size_t i = 0; i < L.size(); i += 256) {
        const uint32_t n = (uint32_t)std::min<size_t>(256, L.size() - i);
        e.process(&L[i], &R[i], &oL[i], &oR[i], n);
    }
}
static std::vector<float> sine(double f, double amp, size_t n) {
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = (float)(amp * std::sin(2 * kPi * f * i / FS));
    return v;
}
static double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return 10 * std::log10(s / (b - a) + 1e-20);
}
static double corr(const std::vector<float>& a, const std::vector<float>& b, size_t from, size_t to) {
    double ab = 0, aa = 0, bb = 0;
    for (size_t i = from; i < to; ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
    return ab / std::sqrt(aa * bb + 1e-20);
}

int main() {
    const size_t N = (size_t)FS * 2;
    const int lat = VoiceStudioEngine::kLatency;

    // 1. All knobs at zero: output is the input delayed by the RNNoise frame
    {
        VoiceStudioEngine e; e.setSampleRate(FS);
        e.setParam(vCeiling, 0.f);
        auto x = sine(440, 0.3, N); std::vector<float> oL, oR;
        run(e, x, x, oL, oR);
        double err = 0; for (size_t i = 4800; i < N; ++i) err = std::max(err, (double)std::fabs(oL[i] - x[i - lat]));
        check(err < 1e-3, "neutral settings pass audio unchanged (480-sample delay)", err);
    }
    // 2. Clean removes steady noise
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vClean, 100.f);
        std::mt19937 rng(3); std::normal_distribution<float> nd(0.f, 0.03f);
        std::vector<float> x(N); for (auto& v : x) v = nd(rng);
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const double red = rmsDb(x, N / 2, N) - rmsDb(oL, N / 2, N);
        check(red > 10.0, "Clean 100% removes white noise (dB)", red);
        check(e.mNoiseRed > 6.f, "noise-removed meter reads", e.mNoiseRed);
    }
    // 3. Low cut kills rumble when Clean is on
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vClean, 10.f);
        auto x = sine(30, 0.3, N); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const double d = rmsDb(x, N / 2, N) - rmsDb(oL, N / 2, N);
        check(d > 12.0, "30 Hz rumble removed (dB)", d);
    }
    // 4. Compress reduces dynamic range
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vCompress, 80.f); e.setParam(vCeiling, 0.f);
        std::vector<float> x(N); for (size_t i = 0; i < N; ++i) x[i] = (float)((i < N / 2 ? 0.5 : 0.05) * std::sin(2 * kPi * 300 * i / FS));
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const double inRange = 20.0, outRange = rmsDb(oL, N / 4, N / 2) - rmsDb(oL, N * 3 / 4, N);
        check(outRange < inRange - 6.0, "Compress 80% shrinks 20 dB jump to (dB)", outRange);
        check(e.mCompGR >= 0.f, "comp GR meter non-negative", e.mCompGR);
    }
    // 5. De-ess cuts a loud 7 kHz tone more than a 1 kHz tone
    {
        auto meas = [&](double f) {
            VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vDeess, 100.f); e.setParam(vCeiling, 0.f);
            auto x = sine(f, 0.3, N); std::vector<float> oL, oR; run(e, x, x, oL, oR);
            return rmsDb(x, N / 2, N) - rmsDb(oL, N / 2, N);
        };
        const double s = meas(7000), v = meas(1000);
        check(s > 4.0 && v < 1.0, "De-ess cuts 7 kHz (dB), leaves 1 kHz", s);
    }
    // 6. Tone controls
    {
        auto gainAt = [&](uint32_t p, float db, double f) {
            VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(p, db); e.setParam(vCeiling, 0.f);
            auto x = sine(f, 0.1, N); std::vector<float> oL, oR; run(e, x, x, oL, oR);
            return rmsDb(oL, N / 2, N) - rmsDb(x, N / 2, N);
        };
        check(std::fabs(gainAt(vBody, 6.f, 80) - 6.0) < 1.0, "Body +6 lifts 80 Hz ~6 dB", gainAt(vBody, 6.f, 80));
        check(std::fabs(gainAt(vPresence, 6.f, 4000) - 6.0) < 0.5, "Presence +6 lifts 4 kHz ~6 dB", gainAt(vPresence, 6.f, 4000));
        check(gainAt(vAir, 6.f, 16000) > 4.5, "Air +6 lifts 16 kHz", gainAt(vAir, 6.f, 16000));
    }
    // 7. Width makes mono stereo, but the mono sum stays the same voice
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vWidth, 100.f); e.setParam(vCeiling, 0.f);
        std::mt19937 rng(5); std::normal_distribution<float> nd(0.f, 0.1f);
        std::vector<float> x(N); for (auto& v : x) v = nd(rng);
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const double c = corr(oL, oR, N / 2, N);
        std::vector<float> m(N); for (size_t i = 0; i < N; ++i) m[i] = 0.5f * (oL[i] + oR[i]);
        double err = 0; for (size_t i = N / 2; i < N; ++i) err = std::max(err, (double)std::fabs(m[i] - x[i - lat]));
        check(c < 0.8, "Width 100% decorrelates L/R (corr)", c);
        check(err < 1e-3, "Width: mono sum identical to dry", err);
    }
    // 8. Depth pushes the voice back (direct quieter, reflections present, stereo)
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vDepth, 100.f); e.setParam(vCeiling, 0.f);
        std::vector<float> x(N, 0.f); x[10000] = 1.f;
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        double tail = 0; for (size_t i = 10000 + lat + 200; i < 10000 + lat + 2400; ++i) tail += oL[i] * oL[i] + oR[i] * oR[i];
        check(std::fabs(oL[10000 + lat]) < 0.7, "Depth lowers the direct sound", oL[10000 + lat]);
        check(tail > 0.1, "Depth adds early reflections (energy)", tail);
    }
    // 9. Reverb adds a tail; limiter holds the ceiling
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vReverb, 60.f);
        std::vector<float> x(N, 0.f); for (size_t i = 10000; i < 10480; ++i) x[i] = (float)(0.5 * std::sin(2 * kPi * 1000 * i / FS));
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        check(rmsDb(oL, 30000, 40000) > -60.0, "Reverb tail present 0.4 s later (dB)", rmsDb(oL, 30000, 40000));
    }
    {
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vInput, 18.f); e.setParam(vCeiling, -1.f);
        auto x = sine(200, 0.8, N); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        double pk = 0; for (size_t i = 0; i < N; ++i) pk = std::max(pk, (double)std::fabs(oL[i]));
        check(pk <= dbToGain(-1.f) + 1e-4, "limiter holds -1 dB ceiling (peak)", pk);
    }
    // 10. Everything on with silence in: no NaNs, no blow-up
    {
        VoiceStudioEngine e; e.setSampleRate(FS);
        for (uint32_t p : { vClean, vDeess, vCompress, vWarmth, vWidth, vDepth, vReverb }) e.setParam(p, 100.f);
        std::vector<float> x = sine(150, 0.5, N); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        bool ok = true; for (float v : oL) if (!std::isfinite(v)) ok = false;
        check(ok, "full chain stays finite", 0);
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
