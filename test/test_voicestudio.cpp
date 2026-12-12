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

// a talking voice for the Polish tests: a 130 Hz buzz through two formants (voiced, no noise)
static std::vector<float> buzz(size_t n, double amp, uint32_t seed = 1) {
    std::vector<float> v(n); Biquad f1, f2; f1.bandpass(FS, 700, 3); f2.bandpass(FS, 1900, 4);
    double ph = 0;
    for (size_t i = 0; i < n; ++i) {
        ph += 130.0 / FS; if (ph >= 1) ph -= 1;
        const float saw = (float)(2 * ph - 1);
        const float in = std::min(1.f, (float)(i / (0.02 * FS)));   // a real voice starts over ~20 ms
        v[i] = (float)amp * in * (2.5f * f1.process(saw) + 2.0f * f2.process(saw));
    }
    (void)seed; return v;
}
static double hfDb(const std::vector<float>& x, size_t a, size_t b) {   // energy above 3 kHz
    Biquad h1, h2; h1.highpass(FS, 3000, kSqrtHalf); h2.highpass(FS, 3000, kSqrtHalf);
    double s = 0; for (size_t i = 0; i < b && i < x.size(); ++i) { const float y = h2.process(h1.process(x[i])); if (i >= a) s += (double)y * y; }
    return 10 * std::log10(s / (b - a) + 1e-20);
}
static void scaleRms(std::vector<float>& x, double db) {
    const double now = rmsDb(x, 0, x.size()); const float g = (float)std::pow(10.0, (db - now) / 20.0);
    for (auto& v : x) v *= g;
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
    // 11. Auto Air: brightens a dull voice, leaves a clear one alone
    {
        auto voice = [&](double fmax, double tiltDbOct) {   // harmonic voice at 180 Hz with a vowel-like tilt
            std::vector<float> x(N);
            for (int k = 1; k * 180.0 < fmax; ++k) {
                const double a = 0.05 * std::pow(10.0, tiltDbOct * std::log2(k) / 20.0);
                for (size_t i = 0; i < N; ++i) x[i] += (float)(a * std::sin(2 * M_PI * 180.0 * k * i / FS + k));
            }
            return x;
        };
        auto hfDb = [&](const std::vector<float>& x) {
            Biquad hp, hp2; hp.highpass(FS, 6000.0, 0.7071); hp2 = hp; double s = 0;
            for (size_t i = 0; i < x.size(); ++i) { const float y = hp2.process(hp.process(x[i])); if (i > N / 2) s += y * y; }
            return 10 * std::log10(s + 1e-20);
        };
        auto with = [&](const std::vector<float>& x, float amt, float& bright) {
            VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vAutoAir, amt);
            std::vector<float> oL, oR; run(e, x, x, oL, oR); bright = e.brightnessDb(); return hfDb(oL);
        };
        float bd, bb, tmp;
        const auto dark = voice(3500, -9.0), clear = voice(12000, -4.0);
        const double darkLift = with(dark, 100.f, bd) - with(dark, 0.f, tmp);
        const double clearLift = with(clear, 100.f, bb) - with(clear, 0.f, tmp);
        std::printf("    brightness: dull %.1f dB, clear %.1f dB\n", bd, bb);
        check(darkLift > 6.0, "Auto Air adds upper harmonics to a dull voice (dB above 6 kHz)", darkLift);
        check(clearLift < 1.0, "...and leaves a clear voice alone (dB)", clearLift);
        {   // the overall level barely moves: it adds air, not volume
            VoiceStudioEngine a, b2; a.setSampleRate(FS); b2.setSampleRate(FS); a.setParam(vAutoAir, 100.f);
            std::vector<float> o1, o2, r1, r2; run(a, dark, dark, o1, r1); run(b2, dark, dark, o2, r2);
            const double dl = rmsDb(o1, N / 2, N) - rmsDb(o2, N / 2, N);
            check(std::fabs(dl) < 0.5, "Auto Air keeps the overall level (dB change)", dl);
        }
        float z; const double off = with(dark, 0.f, z) - hfDb(dark);
        check(std::fabs(off) < 0.2, "Auto Air at 0% changes nothing (dB)", off);
    }
    // 10. Everything on with silence in: no NaNs, no blow-up
    {
        VoiceStudioEngine e; e.setSampleRate(FS);
        for (uint32_t p : { vClean, vDeess, vCompress, vWarmth, vWidth, vDepth, vReverb }) e.setParam(p, 100.f);
        std::vector<float> x = sine(150, 0.5, N); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        bool ok = true; for (float v : oL) if (!std::isfinite(v)) ok = false;
        check(ok, "full chain stays finite", 0);
    }

    // ---- Polish (1.10) ----
    // Mouth: short clicks over a voice lose their highs; the voice and a long S sound don't
    {
        const size_t n = (size_t)FS * 3;
        auto v = buzz(n, 0.08);
        std::vector<float> x = v;
        std::mt19937 rng(5); std::uniform_real_distribution<float> ud(-1.f, 1.f);
        std::vector<size_t> at;
        for (size_t c = (size_t)(0.3 * FS); c + 200 < (size_t)(2.2 * FS); c += (size_t)(0.27 * FS)) {
            at.push_back(c);
            for (int k = 0; k < 24; ++k) x[c + k] += 0.35f * ud(rng) * (1.f - k / 24.f);   // a 0.5 ms lip smack
        }
        const size_t s0 = (size_t)(2.4 * FS), s1 = s0 + (size_t)(0.12 * FS);                 // a 120 ms "s"
        Biquad sh; sh.highpass(FS, 5000, kSqrtHalf);
        for (size_t i = s0; i < s1; ++i) x[i] += 0.12f * sh.process(ud(rng));
        VoiceStudioEngine off, on; off.setSampleRate(FS); on.setSampleRate(FS); off.setParam(vCeiling, 0.f); on.setParam(vCeiling, 0.f);
        on.setParam(vMouth, 100.f);
        std::vector<float> a, b, oL, oR; run(off, x, x, a, oR); run(on, x, x, b, oL);
        double worst = 99;
        for (size_t c : at) worst = std::min(worst, hfDb(a, c + lat, c + lat + 48) - hfDb(b, c + lat, c + lat + 48));
        check(worst > 10.0, "Mouth 100%: every click's highs drop by at least (dB)", worst);
        check(std::fabs(on.mClicks - (float)at.size()) <= 1.f, "Mouth counts the clicks it removed", on.mClicks);
        const double voiceHf = hfDb(a, at[2] + lat + 3000, at[2] + lat + 9000) - hfDb(b, at[2] + lat + 3000, at[2] + lat + 9000);
        check(std::fabs(voiceHf) < 0.5, "...the voice between clicks is untouched (dB)", voiceHf);
        const double sDb = hfDb(a, s0 + lat + 960, s1 + lat) - hfDb(b, s0 + lat + 960, s1 + lat);
        check(std::fabs(sDb) < 1.0, "...a long S sound is not mistaken for a click (dB)", sDb);
    }
    // Breath: a breath between phrases drops; the phrases don't
    {
        const size_t ph = (size_t)FS, br = (size_t)(0.4 * FS), n = ph * 2 + br;
        auto x = buzz(n, 0.1);
        std::mt19937 rng(9); std::normal_distribution<float> nd(0.f, 1.f);
        Biquad b1, b2; b1.highpass(FS, 500, kSqrtHalf); b2.lowpass(FS, 3000, kSqrtHalf);
        const double vDb = rmsDb(x, 0, ph);
        std::vector<float> breathN(br);
        for (size_t i = 0; i < br; ++i) breathN[i] = b2.process(b1.process(nd(rng))) * (float)std::sin(kPi * i / br);
        scaleRms(breathN, vDb - 22.0);
        for (size_t i = 0; i < br; ++i) x[ph + i] = breathN[i];
        VoiceStudioEngine off, on; off.setSampleRate(FS); on.setSampleRate(FS); off.setParam(vCeiling, 0.f); on.setParam(vCeiling, 0.f);
        on.setParam(vBreath, 100.f);
        std::vector<float> a, b, oR; run(off, x, x, a, oR); run(on, x, x, b, oR);
        const size_t m0 = ph + lat + br / 4, m1 = ph + lat + br * 3 / 4;
        const double brDrop = rmsDb(a, m0, m1) - rmsDb(b, m0, m1);
        check(brDrop > 12.0, "Breath 100%: the breath between phrases drops (dB)", brDrop);
        const double v1 = rmsDb(a, lat + 4800, ph) - rmsDb(b, lat + 4800, ph);
        const double v2 = rmsDb(a, ph + br + lat + 2400, n) - rmsDb(b, ph + br + lat + 2400, n);
        check(std::fabs(v1) < 0.5 && std::fabs(v2) < 0.5, "...the phrases either side are untouched (worst dB)", std::max(std::fabs(v1), std::fabs(v2)));
        check(on.mBreathGR >= 0.f, "breath meter reads", on.mBreathGR);
    }
    // Ride: a quiet passage and a loud one both come out near -20 dB; pauses don't get pumped up
    {
        const size_t sec = (size_t)FS, n = sec * 8;
        auto q = buzz(sec * 3, 1.0); scaleRms(q, -32.0);
        auto l = buzz(sec * 3, 1.0); scaleRms(l, -12.0);
        std::vector<float> x(n, 0.f);
        for (size_t i = 0; i < sec * 3; ++i) { x[i] = q[i]; x[sec * 3 + i] = l[i]; }
        std::mt19937 rng(2); std::normal_distribution<float> nd(0.f, 0.0005f);
        for (size_t i = sec * 6; i < n; ++i) x[i] = nd(rng);   // two seconds of room tone after
        VoiceStudioEngine e; e.setSampleRate(FS); e.setParam(vCeiling, 0.f); e.setParam(vRide, 100.f);
        std::vector<float> o, oR; run(e, x, x, o, oR);
        const double qOut = rmsDb(o, sec * 2 + lat, sec * 3), lOut = rmsDb(o, sec * 5 + lat, sec * 6);
        check(std::fabs(qOut + 20.0) < 2.0, "Ride 100%: a -32 dB passage comes out near -20 (dB)", qOut);
        check(std::fabs(lOut + 20.0) < 2.0, "...and a -12 dB passage too (dB)", lOut);
        const double room = rmsDb(o, sec * 7, n) - rmsDb(x, sec * 7 - lat, n - lat);
        check(room < -6.0, "...room tone after it isn't boosted (holds the last gain, dB)", room);
        VoiceStudioEngine h; h.setSampleRate(FS); h.setParam(vCeiling, 0.f); h.setParam(vRide, 50.f);
        run(h, x, x, o, oR);
        const double qHalf = rmsDb(o, sec * 2 + lat, sec * 3);
        check(std::fabs(qHalf + 26.0) < 2.0, "Ride 50% makes half the correction (dB)", qHalf);
    }
    // all three at once on noise stay finite, and at 0% they change nothing (test 1 covers zero)
    {
        VoiceStudioEngine e; e.setSampleRate(96000.0); e.setParam(vMouth, 100.f); e.setParam(vBreath, 100.f); e.setParam(vRide, 100.f);
        std::mt19937 rng(4); std::normal_distribution<float> nd(0.f, 0.2f);
        std::vector<float> x(96000); for (auto& v : x) v = nd(rng);
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        bool ok = true; for (float v : oL) ok = ok && std::isfinite(v);
        check(ok, "Polish at 96 kHz stays finite", 0);
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
