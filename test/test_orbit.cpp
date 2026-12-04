// Offline tests for SI Orbit
#include "../common/FxOrbit.hpp"
#include <cstdio>
#include <vector>
#include <random>
#include <memory>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) { std::printf("[%s] %-60s %10.3f\n", ok ? "PASS" : "FAIL", what, v); if (!ok) ++failures; }
static void run(OrbitEngine& e, const std::vector<float>& L, const std::vector<float>& R, std::vector<float>& oL, std::vector<float>& oR) {
    oL.assign(L.size(), 0.f); oR.assign(R.size(), 0.f);
    for (size_t i = 0; i < L.size(); i += 512) { const uint32_t n = (uint32_t)std::min<size_t>(512, L.size() - i); e.process(&L[i], &R[i], &oL[i], &oR[i], n); }
}
static std::vector<float> noise(size_t n, float a, unsigned seed) { std::mt19937 r(seed); std::normal_distribution<float> d(0.f, a); std::vector<float> v(n); for (auto& x : v) x = d(r); return v; }
static double eDb(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return 10 * std::log10(s / (b - a) + 1e-20); }
static std::unique_ptr<OrbitEngine> make() { std::unique_ptr<OrbitEngine> e(new OrbitEngine()); e->setSampleRate(FS); return e; }

int main() {
    const size_t N = (size_t)(FS * 8);
    auto x = noise(N, 0.1f, 1);
    // 1. mix 0 = dry
    {
        auto e = make(); e->setParam(obMix, 0.f); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
        double err = 0; for (size_t i = 0; i < N; ++i) err = std::max(err, (double)std::fabs(oL[i] - x[i]));
        check(err < 1e-5, "mix 0% passes dry", err);
    }
    // 2. the orbit moves the sound: left/right balance swings over time on a circle
    {
        auto e = make(); e->setParam(obMix, 100.f); e->setParam(obSpeed, 0.25f); e->setParam(obReverb, 0.f); e->setParam(obFlange, 0.f); e->setParam(obDouble, 0.f); e->setParam(obChaos, 0.f);
        std::vector<float> oL, oR; run(*e, x, x, oL, oR);
        double lo = 1e9, hi = -1e9;
        for (size_t s = FS; s + 4800 < N; s += 4800) { const double d = eDb(oL, s, s + 4800) - eDb(oR, s, s + 4800); lo = std::min(lo, d); hi = std::max(hi, d); }
        check(hi - lo > 8.0 && hi - lo < 40.0, "orbit swings the L/R balance, within a real head's range (dB)", hi - lo);
    }
    // 3. behind cues: with the source held behind, 4 kHz drops relative to 1 kHz
    {
        auto band = [&](float behind, double f) {
            auto e = make(); e->setParam(obMix, 100.f); e->setParam(obPath, 2.f); e->setParam(obSpeed, 0.01f);  // front-back path, nearly still
            e->setParam(obReverb, 0.f); e->setParam(obFlange, 0.f); e->setParam(obDouble, 0.f); e->setParam(obChaos, 0.f); e->setParam(obBehind, behind); e->setParam(obDistance, 0.f);
            // run until the path has swung behind (half a cycle at 0.01 Hz = 50 s); instead jump the phase by running fast first
            e->setParam(obSpeed, 2.f);
            std::vector<float> pre(size_t(FS * 0.25), 0.f), a, b; run(*e, pre, pre, a, b);   // 0.5 cycle at 2 Hz -> behind
            e->setParam(obSpeed, 0.01f);
            std::vector<float> s(size_t(FS), 0.f); for (size_t i = 0; i < s.size(); ++i) s[i] = (float)(0.1 * std::sin(2 * kPi * f * i / FS));
            std::vector<float> oL, oR; run(*e, s, s, oL, oR);
            return std::max(eDb(oL, s.size() / 2, s.size()), eDb(oR, s.size() / 2, s.size()));
        };
        const double tilt0 = band(0.f, 4000) - band(0.f, 1000), tilt1 = band(100.f, 4000) - band(100.f, 1000);
        check(tilt0 - tilt1 > 6.0, "Behind 100%: 4 kHz drops vs 1 kHz when behind (dB)", tilt0 - tilt1);
    }
    // 4. doubled doubled: left and right voices differ. Compare the best match across small
    //    time offsets (the orbit adds an ear-to-ear delay) with doubling off vs full.
    {
        auto bestCorr = [&](float dbl) {
            auto e = make(); e->setParam(obMix, 100.f); e->setParam(obDouble, dbl); e->setParam(obReverb, 0.f); e->setParam(obFlange, 0.f);
            e->setParam(obSpeed, 0.01f); e->setParam(obChaos, 0.f); e->setParam(obBehind, 0.f);
            // band-limited noise (below ~2 kHz), so the ear-to-ear delay doesn't hide the match
            std::vector<float> bx(x); Biquad lp1, lp2; lp1.lowpass(FS, 2000.0, kSqrtHalf); lp2.lowpass(FS, 2000.0, kSqrtHalf);
            for (auto& v : bx) v = lp2.process(lp1.process(v));
            std::vector<float> oL, oR; run(*e, bx, bx, oL, oR);
            double best = 0;
            for (int lag = -48; lag <= 48; ++lag) {
                double ab = 0, aa = 0, bb = 0;
                for (size_t i = N / 2; i < N - 64; ++i) { const float a2 = oL[i], b2 = oR[i + lag]; ab += a2 * b2; aa += a2 * a2; bb += b2 * b2; }
                best = std::max(best, ab / std::sqrt(aa * bb));
            }
            return best;
        };
        const double off = bestCorr(0.f), full = bestCorr(100.f);
        std::printf("       (best corr with doubling off: %.3f)\n", off);
        check(off > 0.7 && full < off - 0.3, "doublers make L and R different (best corr, full)", full);
    }
    // 5. the two rooms differ: left and right tails decay at different rates
    {
        auto e = make(); e->setParam(obMix, 100.f); e->setParam(obReverb, 70.f); e->setParam(obSkew, 100.f); e->setParam(obFlange, 0.f); e->setParam(obDouble, 0.f);
        e->setParam(obSpeed, 0.01f); e->setParam(obChaos, 0.f); e->setParam(obBehind, 0.f);
        std::vector<float> imp(N, 0.f); for (int i = 0; i < 480; ++i) imp[4800 + i] = (float)(0.5 * std::sin(2 * kPi * 900 * i / FS));
        std::vector<float> oL, oR; run(*e, imp, imp, oL, oR);
        const size_t a = size_t(FS * 0.5), b = size_t(FS * 1.2);
        const double rateL = eDb(oL, a, a + 9600) - eDb(oL, b, b + 9600), rateR = eDb(oR, a, a + 9600) - eDb(oR, b, b + 9600);
        check(std::fabs(rateL - rateR) > 6.0, "L and R reverbs decay differently (dB/s diff)", rateL - rateR);
    }
    // 6. Hear in Mono: both channels identical
    {
        auto e = make(); e->setParam(obMono, 1.f); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
        double d = 0; for (size_t i = 0; i < N; ++i) d = std::max(d, (double)std::fabs(oL[i] - oR[i]));
        check(d == 0.0, "Hear in Mono: L == R", d);
    }
    // 7. everything maxed, every path, full chaos, loud input: finite and bounded
    {
        auto loud = noise(N, 0.5f, 7); bool ok = true; double pk = 0;
        for (int p = 0; p < 5; ++p) {
            auto e = make();
            for (uint32_t i = 0; i < kOrbitCount; ++i) if (!(OrbitEngine::info(i).flags & fxOut) && i != obMono) e->setParam(i, OrbitEngine::info(i).max);
            e->setParam(obPath, (float)p);
            std::vector<float> oL, oR; run(*e, loud, loud, oL, oR);
            for (size_t i = 0; i < N; ++i) { if (!std::isfinite(oL[i]) || !std::isfinite(oR[i])) ok = false; pk = std::max(pk, (double)std::max(std::fabs(oL[i]), std::fabs(oR[i]))); }
        }
        check(ok && pk <= 4.0, "all paths, all knobs maxed: finite, within limits (peak)", pk);
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
