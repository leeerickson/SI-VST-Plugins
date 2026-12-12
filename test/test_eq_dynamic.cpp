// Offline tests for SI EQ's dynamic bells and spectrum (1.10)
#include "../common/FxSpaceDyn.hpp"
#include <cstdio>
#include <vector>
#include <memory>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-62s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
static std::vector<float> sine(double f, double amp, size_t n, double fs = FS) {
    std::vector<float> v(n); for (size_t i = 0; i < n; ++i) v[i] = (float)(amp * std::sin(2 * kPi * f * i / fs)); return v;
}
static double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return 10 * std::log10(s / (b - a) + 1e-20);
}
static std::vector<float> run(EqEngine& e, const std::vector<float>& x, const std::vector<float>* key = nullptr) {
    std::vector<float> l(x.size()), r(x.size());
    for (size_t i = 0; i < x.size(); i += 32) {
        const uint32_t n = (uint32_t)std::min<size_t>(32, x.size() - i);
        if (key) e.setKey(&(*key)[i], n, 1);
        e.process(&x[i], &x[i], &l[i], &r[i], n);
    }
    return l;
}
static std::unique_ptr<EqEngine> dynBell(float range, float thr = -30.f) {
    std::unique_ptr<EqEngine> e(new EqEngine()); e->setSampleRate(FS);
    e->setParam(eqP2Freq, 3000.f); e->setParam(eqP2Gain, 0.f); e->setParam(eqP2Q, 2.f);
    e->setParam(eqD2Range, range); e->setParam(eqD2Thr, thr);
    return e;
}

int main() {
    const size_t N = (size_t)FS;
    // 1. New settings at their defaults: exactly the old static EQ
    {
        EqEngine e; e.setSampleRate(FS);
        e.setParam(eqP1Freq, 200.f); e.setParam(eqP1Gain, -4.f); e.setParam(eqP3Freq, 5000.f); e.setParam(eqP3Gain, 5.f); e.setParam(eqHpOn, 1.f);
        std::vector<float> x(N); uint32_t s = 7; for (float& v : x) { s = s * 1664525u + 1013904223u; v = ((s >> 9) & 0xFFFF) / 65535.f - 0.5f; }
        auto y = run(e, x);
        Biquad c[16]; const int n = EqEngine::design(e.params, FS, c);
        double err = 0;
        for (size_t i = 0; i < N; ++i) { float v = x[i]; for (int k = 0; k < n; ++k) v = c[k].process(v); err = std::max(err, (double)std::fabs(v - y[i])); }
        check(err == 0.0, "dynamics off: bit-exact to the static EQ (older sessions)", err);
    }
    // 2. A dynamic cut at 3 kHz: loud enough, the full range
    {
        auto e = dynBell(-9.f); auto x = sine(3000, 0.316, N); auto y = run(*e, x);
        const double d = rmsDb(y, N / 2, N) - rmsDb(x, N / 2, N);
        check(std::fabs(d + 9.0) < 0.5, "dynamic bell: a loud 3 kHz tone is cut by its range (dB)", d);
        check(std::fabs(e->output(eqD2Now) + 9.f) < 0.3f, "...and the bell's meter shows it (dB)", e->output(eqD2Now));
    }
    // 3. Quiet: untouched
    {
        auto e = dynBell(-9.f); auto x = sine(3000, 0.00316, N); auto y = run(*e, x);
        const double d = rmsDb(y, N / 2, N) - rmsDb(x, N / 2, N);
        check(std::fabs(d) < 0.1, "...a quiet one (below threshold) is left alone (dB)", d);
    }
    // 4. 6 dB over the threshold: about half way
    {
        auto e = dynBell(-9.f); auto x = sine(3000, std::pow(10.0, -24 / 20.0), N); auto y = run(*e, x);
        const double d = rmsDb(y, N / 2, N) - rmsDb(x, N / 2, N);
        check(std::fabs(d + 4.5) < 1.0, "...6 dB over the threshold: about half the range (dB)", d);
    }
    // 5. Only its own band: a loud 300 Hz tone doesn't trigger the 3 kHz bell
    {
        auto e = dynBell(-9.f); auto x = sine(300, 0.316, N); auto y = run(*e, x);
        check(std::fabs(e->output(eqD2Now)) < 0.5f, "...a loud 300 Hz tone doesn't move the 3 kHz bell (dB)", e->output(eqD2Now));
    }
    // 6. Upward: a positive range lifts the band when it's loud
    {
        auto e = dynBell(+6.f); auto x = sine(3000, 0.2, N); auto y = run(*e, x);
        const double d = rmsDb(y, N / 2, N) - rmsDb(x, N / 2, N);
        check(std::fabs(d - 6.0) < 0.5, "positive range lifts a loud band (dB)", d);
    }
    // 7. Listening to another track (an SI Chord Sender): the key decides
    {
        auto e = dynBell(-9.f); e->setParam(eqDynKey, 1.f);
        auto x = sine(3000, 0.01, N), k = sine(3000, 0.316, N);
        auto y = run(*e, x, &k);
        const double d = rmsDb(y, N / 2, N) - rmsDb(x, N / 2, N);
        check(std::fabs(d + 9.0) < 0.5, "key from another track: its loud 3 kHz cuts this one (dB)", d);
        auto e2 = dynBell(-9.f); e2->setParam(eqDynKey, 1.f);
        auto k2 = sine(3000, 0.0001, N);
        auto x2 = sine(3000, 0.316, N); auto y2 = run(*e2, x2, &k2);
        check(std::fabs(rmsDb(y2, N / 2, N) - rmsDb(x2, N / 2, N)) < 0.1, "...and a quiet key leaves a loud track alone (dB)", rmsDb(y2, N / 2, N) - rmsDb(x2, N / 2, N));
        auto e3 = dynBell(-9.f); e3->setParam(eqDynKey, 1.f);
        auto y3 = run(*e3, x2);   // no sender found: falls back to the track itself
        check(std::fabs(rmsDb(y3, N / 2, N) - rmsDb(x2, N / 2, N) + 9.0) < 0.5, "...no sender: it listens to the track itself (dB)", rmsDb(y3, N / 2, N) - rmsDb(x2, N / 2, N));
    }
    // 8. Release: after the loud part, it lets go
    {
        auto e = dynBell(-9.f); e->setParam(eqDynRelease, 150.f);
        std::vector<float> x = sine(3000, 0.316, N); x.resize(2 * N, 0.f);
        run(*e, x);
        check(std::fabs(e->output(eqD2Now)) < 0.3f, "after the loud part stops it lets go within a second (dB)", e->output(eqD2Now));
    }
    // 9. Spectrum: a 1 kHz sine shows in the 1 kHz band; a +12 dB bell shows after
    {
        EqEngine e; e.setSampleRate(FS); e.setParam(eqP2Freq, 1000.f); e.setParam(eqP2Gain, 12.f);
        auto x = sine(1000, 0.5, N); run(e, x);
        const float pre = e.output(eqSpecPre0 + 17), post = e.output(eqSpecPost0 + 17), side = e.output(eqSpecPre0 + 11);
        check(std::fabs(pre + 6.02f) < 1.0f, "spectrum: a -6 dBFS 1 kHz sine reads -6 in the 1 kHz band (dB)", pre);
        check(std::fabs(post - pre - 12.f) < 0.5f, "...after the EQ: 12 dB more with a +12 dB bell (dB)", post - pre);
        check(side < pre - 40.f, "...and 250 Hz shows nothing like it (dB)", side);
        EqEngine z; z.setSampleRate(FS); std::vector<float> s(N, 0.f); run(z, s);
        check(z.output(eqSpecPre0 + 17) <= -100.f, "silence reads as silence (dB)", z.output(eqSpecPre0 + 17));
    }
    // 10. 96 kHz, everything moving: finite
    {
        EqEngine e; e.setSampleRate(96000.0);
        for (uint32_t b : { 0u, 1u, 2u }) { e.setParam(eqD1Range + 2 * b, b == 1 ? 9.f : -12.f); e.setParam(eqD1Thr + 2 * b, -40.f); }
        auto x = sine(440, 0.9, 96000, 96000.0); auto y = run(e, x);
        bool ok = true; for (float v : y) ok &= std::isfinite(v);
        check(ok, "96 kHz, all three bells dynamic: finite", 0);
    }
    if (failures) std::printf("%d FAILED\n", failures); else std::printf("ALL PASSED (0 failures)\n");
    return failures ? 1 : 0;
}
