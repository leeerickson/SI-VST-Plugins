// Mono-fold checks: the stereo-widening plugins must still sound right when a phone, a club PA or
// a smart speaker folds them to mono. Two measures on a music-like test signal:
//   - loudness drop of (L+R)/2 against the stereo mix (BS.1770 K-weighted). Uncorrelated stereo
//     loses 3 dB; much more than that means parts cancel.
//   - the worst 1/3-octave band drop (100 Hz - 8 kHz), which catches comb-filter notches.
// After the mono_fold checks in bitwize-music (CC0).
#include "../common/FxModDelay.hpp"
#include "../common/FxSpaceDyn.hpp"
#include "../common/FxOrbit.hpp"
#include "../common/FxLoudness.hpp"
#include "../common/HarmonyDSP.hpp"
#include <cstdio>
#include <vector>
#include <cmath>
#include <functional>

using namespace afx;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-62s %8.2f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
typedef std::vector<float> Buf;
static const double FS = 48000.0;

// a music-like mono source: a chord of harmonic tones with a slow melody, plus soft noise hits
static Buf source(double sec) {
    const size_t n = (size_t)(FS * sec);
    Buf x(n, 0.f);
    const double notes[4] = { 130.81, 164.81, 196.0, 261.63 };
    uint32_t r = 7;
    for (size_t i = 0; i < n; ++i) {
        const double t = i / FS;
        double s = 0;
        for (double f : notes) for (int k = 1; k <= 8; ++k) s += std::sin(2 * M_PI * f * k * t + k) / (k * 1.4);
        const double mel = 392.0 * std::pow(2.0, ((int)(t * 2) % 5) / 12.0);
        for (int k = 1; k <= 6; ++k) s += 1.5 * std::sin(2 * M_PI * mel * k * t) / k;
        r = r * 1664525u + 1013904223u;
        const double hit = std::fmod(t, 0.5) < 0.04 ? ((int32_t)r / 2147483648.0) * 2.0 : 0.0;
        x[i] = (float)(0.025 * s + 0.05 * hit);
    }
    return x;
}

static double kLevel(const Buf& l, const Buf& r, size_t a) {
    KMeter m; m.setSampleRate(FS);
    double acc = 0; int nb = 0;
    for (size_t i = a; i < l.size(); ++i) if (m.process(l[i], r[i])) { acc += std::pow(10.0, (m.momentary() + 0.691) / 10.0); ++nb; }
    return 10 * std::log10(acc / std::max(1, nb)) - 0.691;
}

static double worstBandDrop(const Buf& l, const Buf& r, size_t a) {
    harm::RealFFT f; const int N = 8192; f.init(N);
    std::vector<double> st(30, 1e-20), mo(30, 1e-20);
    for (size_t s = a; s + N < l.size(); s += N / 2) {
        for (int pass = 0; pass < 3; ++pass) {
            for (int i = 0; i < N; ++i) {
                const float w = (float)(0.5 - 0.5 * std::cos(2 * M_PI * i / (N - 1)));
                const float v = pass == 0 ? l[s + i] : pass == 1 ? r[s + i] : 0.5f * (l[s + i] + r[s + i]);
                f.re[i] = v * w; f.im[i] = 0.f;
            }
            f.run();
            for (int k = 1; k < N / 2; ++k) {
                const double hz = k * FS / N; if (hz < 100 || hz > 8000) continue;
                const int b = (int)(3 * std::log2(hz / 100.0)); if (b < 0 || b >= 30) continue;
                const double e = (double)f.re[k] * f.re[k] + (double)f.im[k] * f.im[k];
                if (pass < 2) st[b] += 0.5 * e; else mo[b] += e;
            }
        }
    }
    double worst = 0;
    for (int b = 0; b < 30; ++b) if (st[b] > 1e-9) worst = std::max(worst, 10 * std::log10(st[b] / mo[b]));
    return worst;
}

static void fold(const char* name, std::function<void(const float*, float*, float*, uint32_t)> proc, double maxDrop, double maxBand) {
    const Buf x = source(8.0);
    Buf l(x.size()), r(x.size());
    for (size_t i = 0; i < x.size(); i += 256) {
        const uint32_t m = (uint32_t)std::min<size_t>(256, x.size() - i);
        proc(&x[i], &l[i], &r[i], m);
    }
    Buf mono(x.size()); for (size_t i = 0; i < x.size(); ++i) mono[i] = 0.5f * (l[i] + r[i]);
    const size_t a = (size_t)(FS * 2.0);
    const double drop = kLevel(l, r, a) - kLevel(mono, mono, a);
    const double band = worstBandDrop(l, r, a);
    char b1[96], b2[96];
    std::snprintf(b1, sizeof b1, "%s: mono loudness drop (dB)", name);
    std::snprintf(b2, sizeof b2, "%s: worst 1/3-octave band drop in mono (dB)", name);
    check(drop < maxDrop, b1, drop);
    check(band < maxBand, b2, band);
}

int main() {
    {   // SI Chorus at full width
        ChorusEngine* e = new ChorusEngine(); e->setSampleRate(FS); e->setParam(chWidth, 100.f); e->setParam(chVoices, 4.f);
        fold("SI Chorus (4 voices, width 100%)", [e](const float* x, float* l, float* r, uint32_t n) { e->process(x, x, l, r, n); }, 3.5, 9.0);
        delete e;
    }
    {   // SI Reverb, widest
        ReverbEngine* e = new ReverbEngine(); e->setSampleRate(FS); e->setParam(rvWidth, 100.f); e->setParam(rvMix, 50.f);
        fold("SI Reverb (width 100%, mix 50%)", [e](const float* x, float* l, float* r, uint32_t n) { e->process(x, x, l, r, n); }, 3.5, 9.0);
        delete e;
    }
    {   // SI Orbit default
        OrbitEngine* e = new OrbitEngine(); e->setSampleRate(FS);
        fold("SI Orbit (defaults)", [e](const float* x, float* l, float* r, uint32_t n) { e->process(x, x, l, r, n); }, 4.5, 12.0);
        delete e;
    }
    {   // SI Harmony, a wide five-voice choir: harmonies only, so the lead doesn't hide anything
        harm::HarmonyEngine* e = new harm::HarmonyEngine(); e->setSampleRate(FS);
        e->setParam(harm::hVoices, 5.f); e->setParam(harm::hThickness, 100.f); e->setParam(harm::hLeadLevel, -60.f);
        fold("SI Harmony (5 voices, thickness 100%, harmonies only)", [e](const float* x, float* l, float* r, uint32_t n) { e->process(x, x, nullptr, nullptr, l, r, n); }, 3.5, 9.0);
        delete e;
    }
    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
