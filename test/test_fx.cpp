// Offline tests for the six SI effect engines
#include "../common/FxSpaceDyn.hpp"
#include <cstdio>
#include <vector>
#include <random>
#include <memory>
#include <functional>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) { std::printf("[%s] %-60s %10.3f\n", ok ? "PASS" : "FAIL", what, v); if (!ok) ++failures; }
template <class E> static void run(E& e, const std::vector<float>& L, const std::vector<float>& R, std::vector<float>& oL, std::vector<float>& oR) {
    oL.assign(L.size(), 0.f); oR.assign(R.size(), 0.f);
    for (size_t i = 0; i < L.size(); i += 256) { const uint32_t n = (uint32_t)std::min<size_t>(256, L.size() - i); e.process(&L[i], &R[i], &oL[i], &oR[i], n); }
}
static std::vector<float> sine(double f, double a, size_t n) { std::vector<float> v(n); for (size_t i = 0; i < n; ++i) v[i] = (float)(a * std::sin(2 * kPi * f * i / FS)); return v; }
static std::vector<float> noise(size_t n, float a, unsigned seed) { std::mt19937 r(seed); std::normal_distribution<float> d(0.f, a); std::vector<float> v(n); for (auto& x : v) x = d(r); return v; }
static double rmsDb(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return 10 * std::log10(s / (b - a) + 1e-20); }
static double corr(const std::vector<float>& a, const std::vector<float>& b, size_t f, size_t t) { double ab = 0, aa = 0, bb = 0; for (size_t i = f; i < t; ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; } return ab / std::sqrt(aa * bb + 1e-20); }
static bool finiteBounded(const std::vector<float>& x, double lim) { for (float v : x) if (!std::isfinite(v) || std::fabs(v) > lim) return false; return true; }

int main() {
    const size_t N = (size_t)FS * 2, A = N / 2;
    // ---------------- Chorus ----------------
    {
        auto e = std::unique_ptr<ChorusEngine>(new ChorusEngine()); e->setSampleRate(FS); e->setParam(chMix, 0.f);
        auto x = noise(N, 0.2f, 1); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
        double err = 0; for (size_t i = 0; i < N; ++i) err = std::max(err, (double)std::fabs(oL[i] - x[i]));
        check(err < 1e-5, "Chorus: mix 0 passes dry", err);
        auto e2 = std::unique_ptr<ChorusEngine>(new ChorusEngine()); e2->setSampleRate(FS); e2->setParam(chMix, 100.f); e2->setParam(chWidth, 100.f);
        run(*e2, x, x, oL, oR);
        const double c = corr(oL, oR, A, N);
        check(c < 0.9, "Chorus: mono in comes out wide (L/R corr)", c);
        auto e3 = std::unique_ptr<ChorusEngine>(new ChorusEngine()); e3->setSampleRate(FS); run(*e3, x, x, oL, oR);   // default 50% mix
        check(std::fabs(rmsDb(oL, A, N) - rmsDb(x, A, N)) < 3.0, "Chorus: level stays near input at 50% (dB)", rmsDb(oL, A, N) - rmsDb(x, A, N));
    }
    // ---------------- Flanger ----------------
    {
        // static flanger (depth 0): 1 ms delay mixed 50/50 notches at 500 Hz, peaks at 1 kHz
        auto meas = [&](double f) {
            auto e = std::unique_ptr<FlangerEngine>(new FlangerEngine()); e->setSampleRate(FS);
            e->setParam(flDepth, 0.f); e->setParam(flManual, 1.f); e->setParam(flFeedback, 0.f); e->setParam(flMix, 100.f);
            auto x = sine(f, 0.3, N); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
            return rmsDb(oL, A, N) - rmsDb(x, A, N);
        };
        const double notch = meas(500), peak = meas(1000);
        check(notch < -20.0 && std::fabs(peak) < 1.0, "Flanger: 1 ms comb notches at 500 Hz (dB)", notch);
        auto e = std::unique_ptr<FlangerEngine>(new FlangerEngine()); e->setSampleRate(FS); e->setParam(flFeedback, 95.f); e->setParam(flDepth, 100.f);
        auto x = noise(N * 2, 0.5f, 2); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
        check(finiteBounded(oL, 10.0), "Flanger: 95% feedback stays bounded", 0);
        auto t = std::unique_ptr<FlangerEngine>(new FlangerEngine()); t->setSampleRate(FS); t->setParam(flThru, 1.f); run(*t, x, x, oL, oR);
        check(finiteBounded(oL, 10.0), "Flanger: through-zero runs clean", 0);
    }
    // ---------------- Delay ----------------
    {
        auto e = std::unique_ptr<DelayEngine>(new DelayEngine()); e->setSampleRate(FS); e->setParam(dlSync, 0.f); e->setParam(dlTime, 120.f);
        e->setParam(dlFeedback, 0.f); e->setParam(dlMix, 100.f); e->setParam(dlLowCut, 20.f); e->setParam(dlHighCut, 20000.f);
        std::vector<float> x(N, 0.f); x[4800] = 1.f; std::vector<float> oL, oR; run(*e, x, x, oL, oR);
        size_t k = 4810; for (size_t i = 4810; i < 4800 + 12000; ++i) if (std::fabs(oL[i]) > std::fabs(oL[k])) k = i;
        check(std::fabs((k - 4800.0) / FS * 1000.0 - 120.0) < 0.5, "Delay: slapback lands at 120 ms (ms)", (k - 4800.0) / FS * 1000.0);
        auto s = std::unique_ptr<DelayEngine>(new DelayEngine()); s->setSampleRate(FS); s->setTempo(100.0); s->setParam(dlDivision, 6.f);
        check(std::fabs(s->targetMs() - 450.0) < 0.01, "Delay: 1/8 dotted at 100 BPM (ms)", s->targetMs());
        auto p = std::unique_ptr<DelayEngine>(new DelayEngine()); p->setSampleRate(FS); p->setParam(dlSync, 0.f); p->setParam(dlTime, 200.f);
        p->setParam(dlMode, 1.f); p->setParam(dlFeedback, 70.f); p->setParam(dlMix, 100.f);
        run(*p, x, x, oL, oR);
        const size_t T = 9600;
        const double l1 = rmsDb(oL, 4800 + T - 200, 4800 + T + 600), r1 = rmsDb(oR, 4800 + T - 200, 4800 + T + 600);
        const double l2 = rmsDb(oL, 4800 + 2 * T - 200, 4800 + 2 * T + 600), r2 = rmsDb(oR, 4800 + 2 * T - 200, 4800 + 2 * T + 600);
        check(l1 > r1 + 20 && r2 > l2 + 20, "Delay: ping-pong goes L then R (dB)", l1 - r1);
        auto h = std::unique_ptr<DelayEngine>(new DelayEngine()); h->setSampleRate(FS); h->setParam(dlFeedback, 95.f); h->setParam(dlDrive, 100.f);
        auto nz = noise(N * 2, 0.5f, 3); run(*h, nz, nz, oL, oR);
        check(finiteBounded(oL, 20.0), "Delay: 95% feedback + drive stays bounded", 0);
    }
    // ---------------- Reverb ----------------
    {
        auto decayRate = [&](float rt) {   // measured dB/s in the tail
            auto e = std::unique_ptr<ReverbEngine>(new ReverbEngine()); e->setSampleRate(FS); e->setParam(rvDecay, rt); e->setParam(rvMix, 100.f);
            e->setParam(rvDamping, 20000.f); e->setParam(rvMod, 0.f); e->setParam(rvLowCut, 20.f);
            const size_t M = (size_t)(FS * 6); std::vector<float> x(M, 0.f); for (int i = 0; i < 480; ++i) x[4800 + i] = 0.5f;
            std::vector<float> oL, oR; run(*e, x, x, oL, oR);
            const size_t a = (size_t)(FS * 0.6), b = (size_t)(FS * 1.2);
            return (rmsDb(oL, a, a + 4800) - rmsDb(oL, b, b + 4800)) / 0.6;
        };
        const double r2 = decayRate(2.0), r1 = decayRate(1.0);
        check(std::fabs(60.0 / r2 - 2.0) < 0.5, "Reverb: RT60 2 s measures (s)", 60.0 / r2);
        check(std::fabs(60.0 / r1 - 1.0) < 0.3, "Reverb: RT60 1 s measures (s)", 60.0 / r1);
        std::vector<float> x(N, 0.f); for (int i = 0; i < 4800; ++i) x[4800 + i] = (float)(0.3 * std::sin(i * 0.05));
        std::vector<float> oL(N, 0.f), oR(N, 0.f);
        auto g = std::unique_ptr<ReverbEngine>(new ReverbEngine()); g->setSampleRate(FS); g->setParam(rvMix, 100.f); g->setParam(rvDecay, 0.5f);
        for (size_t i = 0; i < N; i += 256) { if (i >= 9728) g->setParam(rvFreeze, 1.f); const uint32_t n = (uint32_t)std::min<size_t>(256, N - i); g->process(&x[i], &x[i], &oL[i], &oR[i], n); }
        const double held = rmsDb(oL, 14400, 19200) - rmsDb(oL, N - 4800, N);
        check(std::fabs(held) < 3.0 && rmsDb(oL, N - 4800, N) > -40.0, "Reverb: Freeze holds the tail for 1.5 s (dB change)", held);
        auto nz = noise(N, 0.5f, 4); auto h = std::unique_ptr<ReverbEngine>(new ReverbEngine()); h->setSampleRate(FS); h->setParam(rvDecay, 20.f); h->setParam(rvMix, 100.f);
        run(*h, nz, nz, oL, oR); check(finiteBounded(oL, 20.0), "Reverb: 20 s decay stays bounded", 0);
    }
    // ---------------- Compressor ----------------
    {
        auto gainAt = [&](float inDb, float thr, float ratio) {
            auto e = std::unique_ptr<CompEngine>(new CompEngine()); e->setSampleRate(FS);
            e->setParam(cpThreshold, thr); e->setParam(cpRatio, ratio); e->setParam(cpKnee, 0.f); e->setParam(cpAttack, 1.f); e->setParam(cpRelease, 50.f); e->setParam(cpDetect, 1.f);
            auto x = sine(1000, dbToGain(inDb) * 1.41421356, N); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
            return rmsDb(oL, A, N) - rmsDb(x, A, N);
        };
        const double g = gainAt(-6.f, -18.f, 4.f);   // 12 dB over, 4:1 -> 9 dB reduction
        check(std::fabs(g + 9.0) < 1.0, "Compressor: 12 dB over at 4:1 gives -9 dB (RMS)", g);
        const double u = gainAt(-30.f, -18.f, 4.f);
        check(std::fabs(u) < 0.1, "Compressor: below threshold untouched (dB)", u);
        auto p = std::unique_ptr<CompEngine>(new CompEngine()); p->setSampleRate(FS); p->setParam(cpRatio, 20.f); p->setParam(cpThreshold, -40.f); p->setParam(cpMix, 50.f);
        auto x = sine(500, 0.5, N); std::vector<float> oL, oR; run(*p, x, x, oL, oR);
        check(rmsDb(oL, A, N) - rmsDb(x, A, N) > -7.0, "Compressor: 50% parallel keeps body (dB)", rmsDb(oL, A, N) - rmsDb(x, A, N));
    }
    // ---------------- EQ ----------------
    {
        auto at = [&](std::function<void(EqEngine&)> set, double f) {
            auto e = std::unique_ptr<EqEngine>(new EqEngine()); e->setSampleRate(FS); set(*e);
            auto x = sine(f, 0.1, N); std::vector<float> oL, oR; run(*e, x, x, oL, oR);
            return rmsDb(oL, A, N) - rmsDb(x, A, N);
        };
        const double flat = at([](EqEngine&) {}, 1000);
        check(std::fabs(flat) < 0.01, "EQ: flat by default (dB)", flat);
        const double b = at([](EqEngine& e) { e.setParam(eqP2Freq, 1000.f); e.setParam(eqP2Gain, 6.f); }, 1000);
        check(std::fabs(b - 6.0) < 0.2, "EQ: bell +6 dB at its centre (dB)", b);
        auto tel = [](EqEngine& e) { e.setParam(eqHpOn, 1.f); e.setParam(eqHpFreq, 300.f); e.setParam(eqHpSlope, 2.f); e.setParam(eqLpOn, 1.f); e.setParam(eqLpFreq, 3400.f); e.setParam(eqLpSlope, 2.f); };
        const double t100 = at(tel, 100), t1k = at(tel, 1000), t8k = at(tel, 8000);
        check(t100 < -30 && std::fabs(t1k) < 1.0 && t8k < -30, "EQ: telephone band 300 Hz-3.4 kHz (100 Hz dB)", t100);
        float p[kEqCount]; for (uint32_t i = 0; i < kEqCount; ++i) p[i] = EqEngine::info(i).def;
        p[eqP2Gain] = 6.f;
        check(std::fabs(EqEngine::responseDb(p, FS, 1000) - 6.0) < 0.01, "EQ: UI curve matches the filter (dB)", EqEngine::responseDb(p, FS, 1000));
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
