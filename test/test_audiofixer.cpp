// Offline tests for the Audio Fixer DSP engine
#include "../common/AudioFixerDSP.hpp"
#include <cstdio>
#include <vector>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;

static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-58s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}

// Goertzel amplitude of a frequency in a buffer
static double toneAmp(const std::vector<float>& x, size_t start, double f) {
    const size_t n = x.size() - start;
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i) {
        const double w = 2 * kPi * f * i / FS;
        // Hann window
        const double win = 0.5 - 0.5 * std::cos(2 * kPi * i / (n - 1));
        re += x[start + i] * std::cos(w) * win;
        im -= x[start + i] * std::sin(w) * win;
    }
    return 2.0 * std::sqrt(re * re + im * im) / (n * 0.5);
}

static void neutral(AudioFixerEngine& e) {
    for (int b = 0; b < 4; ++b) {
        e.setParam(bandParam(b, bThresh), 0.f);
        e.setParam(bandParam(b, bRatio), 1.f);
        e.setParam(bandParam(b, bWidth), 100.f);
        e.setParam(bandParam(b, bGain), 0.f);
    }
    e.setParam(pSubAmount, 0.f); e.setParam(pAirAmount, 0.f);
    e.setParam(pLimiterOn, 0.f);
}

static void run(AudioFixerEngine& e, std::vector<float>& L, std::vector<float>& R, std::vector<float>& oL, std::vector<float>& oR) {
    oL.resize(L.size()); oR.resize(R.size());
    const uint32_t blk = 256;
    for (size_t i = 0; i < L.size(); i += blk) {
        const uint32_t n = (uint32_t)std::min<size_t>(blk, L.size() - i);
        e.process(&L[i], &R[i], &oL[i], &oR[i], n);
    }
}

static std::vector<float> sine(double f, double amp, size_t n) {
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = (float)(amp * std::sin(2 * kPi * f * i / FS));
    return v;
}

int main() {
    // 1) Neutral: crossover sum must be flat (allpass)
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e); e.reset();
        const size_t N = 1 << 16;
        std::vector<float> L(N, 0.f), R, oL, oR; L[0] = 1.f; R = L;
        run(e, L, R, oL, oR);
        double worst = 0;
        for (double f : { 30.0, 60.0, 100.0, 120.0, 300.0, 1000.0, 3000.0, 6000.0, 10000.0, 16000.0 }) {
            double re = 0, im = 0;
            for (size_t i = 0; i < N; ++i) { const double w = 2 * kPi * f * i / FS; re += oL[i] * std::cos(w); im -= oL[i] * std::sin(w); }
            worst = std::max(worst, std::fabs(20 * std::log10(std::sqrt(re * re + im * im))));
        }
        check(worst < 0.05, "Crossover sum flat (max deviation dB)", worst);
    }
    // 2) Octave up: 7 kHz in -> 14 kHz generated
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e); e.setParam(pAirAmount, 100.f); e.setParam(pAirFreq, 5000.f); e.reset();
        auto L = sine(7000, 0.25, 48000), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
        const double a14 = toneAmp(oL, 8000, 14000), a7 = toneAmp(oL, 8000, 7000);
        check(a14 > 0.15, "Air: 14 kHz octave present (amp, input 0.25)", a14);
        check(a7 > 0.28 && a7 < 0.5, "Air: lifts the existing top end (7 kHz amp, input 0.25)", a7);
    }
    // 3) Octave down: 100 Hz in -> 50 Hz generated
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e); e.setParam(pSubAmount, 100.f); e.setParam(pSubFreq, 150.f); e.reset();
        auto L = sine(100, 0.25, 96000), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
        const double a50 = toneAmp(oL, 24000, 50), a100 = toneAmp(oL, 24000, 100);
        check(a50 > 0.1, "Sub: 50 Hz octave present (amp, input 0.25)", a50);
        check(a100 > 0.2, "Sub: original 100 Hz preserved (amp)", a100);
        // the audible part of Weight: 2nd and 3rd harmonics of the bass
        const double h2 = toneAmp(oL, 24000, 200), h3 = toneAmp(oL, 24000, 300);
        check(h2 > 0.03 && h3 > 0.01, "Weight: adds bass harmonics at 200/300 Hz (amp of 2nd)", h2);
        AudioFixerEngine e2; e2.setSampleRate(FS); neutral(e2); e2.reset();
        std::vector<float> o2L, o2R; run(e2, L, R, o2L, o2R);
        check(toneAmp(o2L, 24000, 50) < 0.001, "Sub off: no 50 Hz", toneAmp(o2L, 24000, 50));
    }
    // 4) Compression: 1 kHz at -6 dBFS, LowMid thr -20, ratio 4 -> ~10.5 dB GR
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e);
        for (int b = 0; b < 4; ++b) {   // same settings on all bands so crossover leakage is compressed too
            e.setParam(bandParam(b, bThresh), -20.f); e.setParam(bandParam(b, bRatio), 4.f);
            e.setParam(bandParam(b, bAttack), 5.f); e.setParam(bandParam(b, bRelease), 200.f); }
        e.reset();
        auto L = sine(346, 0.5, 96000), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
        const double outDb = 20 * std::log10(toneAmp(oL, 48000, 346) / 0.5);
        // peak detector + 50% ripple tolerance: expect roughly -10.5 dB
        check(outDb < -9.5 && outDb > -11.5, "Comp: gain change (dB, expect ~-10.5)", outDb);
        check(std::fabs(e.meterGR[1] - 10.5) < 1.5, "Comp: GR meter (dB)", e.meterGR[1]);
    }
    // 5) Width: 0% collapses to mono, 200% doubles side
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e);
        for (int b = 0; b < 4; ++b) e.setParam(bandParam(b, bWidth), 0.f);
        e.reset();
        auto L = sine(1000, 0.3, 48000); std::vector<float> R(L.size(), 0.f), oL, oR; run(e, L, R, oL, oR);
        double diff = 0; for (size_t i = 4800; i < oL.size(); ++i) diff = std::max(diff, (double)std::fabs(oL[i] - oR[i]));
        check(diff < 1e-4, "Width 0%: L == R (max diff)", diff);
        AudioFixerEngine e2; e2.setSampleRate(FS); neutral(e2);
        for (int b = 0; b < 4; ++b) e2.setParam(bandParam(b, bWidth), 200.f);
        e2.reset();
        auto L2 = sine(1000, 0.3, 48000); std::vector<float> R2(L2.size()); for (size_t i = 0; i < R2.size(); ++i) R2[i] = -L2[i];
        run(e2, L2, R2, oL, oR);
        check(std::fabs(toneAmp(oL, 4800, 1000) - 0.6) < 0.02, "Width 200%: pure side doubled (amp, expect 0.6)", toneAmp(oL, 4800, 1000));
    }
    // 6) Limiter: hot input never exceeds ceiling
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e);
        e.setParam(pLimiterOn, 1.f); e.setParam(pCeiling, -1.f); e.setParam(pInputGain, 12.f);
        e.setParam(pSubAmount, 100.f); e.setParam(pAirAmount, 100.f); e.reset();
        std::vector<float> L(48000), R(48000), oL, oR; uint32_t s = 1;
        for (size_t i = 0; i < L.size(); ++i) { s = s * 1664525u + 1013904223u; L[i] = ((s >> 9) / 4194304.f - 1.f) * 0.9f; R[i] = -L[i] * 0.5f; }
        run(e, L, R, oL, oR);
        double pk = 0; bool finite = true;
        for (size_t i = 0; i < oL.size(); ++i) { pk = std::max(pk, (double)std::max(std::fabs(oL[i]), std::fabs(oR[i]))); finite &= std::isfinite(oL[i]) && std::isfinite(oR[i]); }
        check(pk <= dbToGain(-1.f) + 1e-6, "Limiter: peak <= -1 dBFS (linear)", pk);
        check(finite, "No NaN/Inf with everything maxed", finite ? 1 : 0);
    }
    // 7) Silence in -> silence out (no self-noise from generators)
    {
        AudioFixerEngine e; e.setSampleRate(FS); e.setParam(pSubAmount, 100.f); e.setParam(pAirAmount, 100.f); e.reset();
        std::vector<float> L(48000, 0.f), R = L, oL, oR; run(e, L, R, oL, oR);
        double pk = 0; for (float v : oL) pk = std::max(pk, (double)std::fabs(v));
        check(pk < 1e-6, "Silence in -> silence out (peak)", pk);
    }
    // 8) Defaults on 44.1k with music-like signal: stable
    {
        AudioFixerEngine e; e.setSampleRate(44100.0); e.reset();
        std::vector<float> L(44100 * 2), R(L.size()), oL, oR;
        for (size_t i = 0; i < L.size(); ++i) { const double t = i / 44100.0; L[i] = (float)(0.3 * std::sin(2 * kPi * 55 * t) + 0.1 * std::sin(2 * kPi * 3000 * t)); R[i] = (float)(0.3 * std::sin(2 * kPi * 55 * t) + 0.1 * std::sin(2 * kPi * 4400 * t)); }
        run(e, L, R, oL, oR);
        bool finite = true; for (float v : oL) finite &= std::isfinite(v);
        check(finite, "Defaults @44.1k stable", finite ? 1 : 0);
    }
    // 9) Macros: Glue 0 = no compression, Tone tilts, Width macro never widens bass
    {
        AudioFixerEngine e; e.setSampleRate(FS); e.setParam(pGlue, 0.f); e.setParam(pLimiterOn, 0.f); e.reset();
        auto L = sine(346, 0.5, 48000), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
        check(e.meterGR[1] < 0.01f, "Glue 0%: no gain reduction (dB)", e.meterGR[1]);
        AudioFixerEngine t; t.setSampleRate(FS); neutral(t); t.setParam(pTone, 100.f); t.reset();
        auto H = sine(12000, 0.1, 48000), H2 = H; run(t, H, H2, oL, oR);
        const double hiDb = 20 * std::log10(toneAmp(oL, 9600, 12000) / 0.1);
        check(std::fabs(hiDb - 4.0) < 0.3, "Tone +100: high band +4 dB", hiDb);
        AudioFixerEngine w; w.setSampleRate(FS); neutral(w);
        for (int b = 0; b < 4; ++b) w.setParam(bandParam(b, bWidth), 100.f);
        w.setParam(pWidthAll, 200.f); w.reset();
        auto B = sine(50, 0.3, 48000); std::vector<float> B2(B.size()); for (size_t i = 0; i < B.size(); ++i) B2[i] = -B[i];
        run(w, B, B2, oL, oR);
        check(std::fabs(toneAmp(oL, 9600, 50) - 0.3) < 0.02, "Width 200%: bass side NOT widened (amp, expect 0.3)", toneAmp(oL, 9600, 50));
    }
    // 10) Clean: low cut, hum removal, gate
    {
        auto runTone = [&](float clean, float hum, float lowcut, double f, double amp, size_t n) {
            AudioFixerEngine e; e.setSampleRate(FS); neutral(e);
            e.setParam(pClean, clean); e.setParam(pHumFreq, hum); e.setParam(pLowCutFreq, lowcut);
            e.setParam(pGateThresh, -80.f); e.reset();
            auto L = sine(f, amp, n), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
            return 20 * std::log10(toneAmp(oL, n / 2, f) / amp);
        };
        check(runTone(50.f, 0.f, 80.f, 30.0, 0.3, 96000) < -10.0, "Clean: low cut removes 30 Hz rumble (dB)", runTone(50.f, 0.f, 80.f, 30.0, 0.3, 96000));
        check(std::fabs(runTone(50.f, 0.f, 80.f, 1000.0, 0.3, 48000)) < 0.3, "Clean: 1 kHz untouched (dB)", runTone(50.f, 0.f, 80.f, 1000.0, 0.3, 48000));
        check(runTone(100.f, 2.f, 20.f, 60.0, 0.3, 96000) < -20.0, "Clean: 60 Hz hum removed (dB)", runTone(100.f, 2.f, 20.f, 60.0, 0.3, 96000));
        check(runTone(100.f, 2.f, 20.f, 180.0, 0.3, 96000) < -20.0, "Clean: 180 Hz hum harmonic removed (dB)", runTone(100.f, 2.f, 20.f, 180.0, 0.3, 96000));
        check(std::fabs(runTone(100.f, 2.f, 20.f, 440.0, 0.3, 48000)) < 0.5, "Clean: 440 Hz note untouched by hum notches (dB)", runTone(100.f, 2.f, 20.f, 440.0, 0.3, 48000));

        // gate: quiet noise floor is pushed down, a loud note passes
        AudioFixerEngine g; g.setSampleRate(FS); neutral(g); g.setParam(pClean, 100.f); g.setParam(pHumFreq, 0.f); g.setParam(pGateThresh, -45.f); g.reset();
        auto q = sine(1000, 0.002, 48000), q2 = q; std::vector<float> oL, oR; run(g, q, q2, oL, oR);   // -54 dBFS
        const double qdb = 20 * std::log10(toneAmp(oL, 24000, 1000) / 0.002);
        check(qdb < -25.0, "Clean: gate pushes a -54 dB noise floor down (dB)", qdb);
        auto lo = sine(1000, 0.3, 48000), lo2 = lo; run(g, lo, lo2, oL, oR);
        const double ldb = 20 * std::log10(toneAmp(oL, 24000, 1000) / 0.3);
        check(std::fabs(ldb) < 0.5, "Clean: gate leaves a loud note alone (dB)", ldb);
    }
    // 11) Smooth: de-esser reduces sibilant bursts, not the body of the voice
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e); e.setParam(pSmooth, 100.f); e.reset();
        const size_t n = 48000;
        std::vector<float> L(n), R, oL, oR;
        for (size_t i = 0; i < n; ++i) L[i] = (float)(0.2 * std::sin(2 * kPi * 200 * i / FS) + 0.25 * std::sin(2 * kPi * 7500 * i / FS));
        R = L; run(e, L, R, oL, oR);
        const double s7 = 20 * std::log10(toneAmp(oL, n / 2, 7500) / 0.25), s2 = 20 * std::log10(toneAmp(oL, n / 2, 200) / 0.2);
        check(s7 < -6.0, "Smooth: harsh 7.5 kHz 's' energy reduced (dB)", s7);
        check(std::fabs(s2) < 0.5, "Smooth: 200 Hz voice body untouched (dB)", s2);
        AudioFixerEngine d; d.setSampleRate(FS); neutral(d); d.setParam(pSmooth, 100.f); d.reset();
        auto v = sine(300, 0.3, n), v2 = v; run(d, v, v2, oL, oR);
        check(d.meterDeessGR < 0.1f, "Smooth: no action on a voice without 's' sounds (GR dB)", d.meterDeessGR);
    }
    // 12) Level: loudness readout and rider
    {
        // readout: 1 kHz sine at -20 dBFS in both channels reads about -20 LUFS
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e); e.reset();
        auto L = sine(997, 0.1, 48000 * 4), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
        check(std::fabs(e.meterLufs + 20.0f) < 0.6f, "Loudness readout: -20 dBFS sine reads -20 LUFS", e.meterLufs);

        // rider: noise at about -26 LUFS, target -16, full range -> output near -16
        AudioFixerEngine r; r.setSampleRate(FS); neutral(r);
        r.setParam(pLevel, 100.f); r.setParam(pLevelTarget, 1.f); r.setParam(pLevelSpeed, 2.f); r.reset();
        std::vector<float> a(48000 * 20), b; uint32_t sd = 3; float pz = 0;
        for (auto& v : a) { sd = sd * 1664525u + 1013904223u; const float w = ((sd >> 9) / 4194304.f - 1.f); pz = 0.95f * pz + w * 0.06f; v = pz * 0.35f + w * 0.02f; }
        b = a;
        AudioFixerEngine ref; ref.setSampleRate(FS); neutral(ref); ref.reset();
        run(ref, a, b, oL, oR);
        const float inLufs = ref.meterLufs;
        run(r, a, b, oL, oR);
        std::printf("    rider input %.1f LUFS -> output %.1f LUFS (gain %+.1f dB)\n", inLufs, r.meterLufs, r.meterRider);
        check(std::fabs(r.meterLufs - std::min(-16.f, inLufs + 12.f)) < 1.5f, "Level: rider brings output to the -16 LUFS target", r.meterLufs);
        // silence afterwards must not make it crank the gain up
        std::vector<float> z(48000 * 5, 0.f), z2 = z; const float before = r.meterRider; run(r, z, z2, oL, oR);
        check(std::fabs(r.meterRider - before) < 0.5f, "Level: holds its gain through silence (dB change)", r.meterRider - before);
    }

    // 13) Depth: bass harmonics on their own (no octave below); 0% changes nothing
    {
        AudioFixerEngine e; e.setSampleRate(FS); neutral(e); e.setParam(pDepth, 60.f); e.setParam(pSubFreq, 150.f); e.reset();
        auto L = sine(100, 0.25, 96000), R = L; std::vector<float> oL, oR; run(e, L, R, oL, oR);
        const double h2 = toneAmp(oL, 24000, 200), a50 = toneAmp(oL, 24000, 50);
        check(h2 > 0.03, "Depth: adds the 200 Hz harmonic (amp)", h2);
        check(a50 < 0.003, "Depth: no octave below (50 Hz amp)", a50);
        AudioFixerEngine z; z.setSampleRate(FS); neutral(z); z.setParam(pSubFreq, 150.f); z.reset();
        std::vector<float> zL, zR; run(z, L, R, zL, zR);
        check(toneAmp(zL, 24000, 200) < 0.002, "Depth 0%: no harmonics (200 Hz amp)", toneAmp(zL, 24000, 200));
    }

    // 14) Strength: Weight and Air as strong as in the Recital Show Player, which runs this code as a module.
    //     At 30% the octave is a few dB under the note (not 15 dB under): keep this when retuning them.
    {
        auto db = [](double a, double b) { return 20.0 * std::log10((a + 1e-12) / (b + 1e-12)); };
        AudioFixerEngine w; w.setSampleRate(FS); neutral(w); w.setParam(pSubAmount, 30.f); w.reset();
        auto L = sine(80, 0.25, 96000), R = L; std::vector<float> oL, oR; run(w, L, R, oL, oR);
        const double sub = db(toneAmp(oL, 24000, 40), toneAmp(oL, 24000, 80));
        check(sub > -6.0 && sub < 2.0, "Strength: Weight 30% sub note vs the bass (dB, about -2)", sub);
        AudioFixerEngine a; a.setSampleRate(FS); neutral(a); a.setParam(pAirAmount, 30.f); a.reset();
        auto H = sine(6000, 0.25, 96000), H2 = H; run(a, H, H2, oL, oR);
        const double air = db(toneAmp(oL, 24000, 12000), toneAmp(oL, 24000, 6000));
        check(air > -7.0 && air < 2.0, "Strength: Air 30% octave vs the highs (dB, about -2)", air);
    }

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
