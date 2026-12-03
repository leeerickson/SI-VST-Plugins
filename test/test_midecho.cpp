// Offline tests for Mid Echo
#include "../common/MidEchoDSP.hpp"
#include <cstdio>
#include <vector>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-58s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
static void run(MidEchoEngine& e, const std::vector<float>& L, const std::vector<float>& R, std::vector<float>& oL, std::vector<float>& oR) {
    oL.assign(L.size(), 0.f); oR.assign(R.size(), 0.f);
    for (size_t i = 0; i < L.size(); i += 256) {
        const uint32_t n = (uint32_t)std::min<size_t>(256, L.size() - i);
        e.process(&L[i], &R[i], &oL[i], &oR[i], n);
    }
}
// index of the largest |x| in [a,b)
static size_t peakAt(const std::vector<float>& x, size_t a, size_t b) {
    size_t k = a; for (size_t i = a; i < b; ++i) if (std::fabs(x[i]) > std::fabs(x[k])) k = i; return k;
}
static double energy(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return s; }
// a short 1 kHz burst (inside the default band) starting at sample p
static std::vector<float> burst(size_t n, size_t p, double f = 1000.0, double amp = 0.5) {
    std::vector<float> x(n, 0.f);
    for (size_t i = 0; i < 480; ++i) x[p + i] = (float)(amp * std::sin(2 * kPi * f * i / FS) * std::sin(kPi * i / 480.0));
    return x;
}

int main() {
    const size_t N = (size_t)(FS * 3);
    // 1. free time: first echo lands 375 ms after the dry burst
    {
        MidEchoEngine e; e.setSampleRate(FS); e.setParam(meSync, 0.f); e.setParam(meTime, 375.f); e.setParam(meWobble, 0.f); e.setParam(meMix, 100.f);
        auto x = burst(N, 4800); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const size_t dryPk = peakAt(x, 4800, 5400), echoPk = peakAt(oL, 4800 + 12000, 4800 + 24000);
        const double ms = (echoPk - (double)dryPk) * 1000.0 / FS;
        check(std::fabs(ms - 375.0) < 3.0, "first echo at 375 ms (ms)", ms);
    }
    // 2. sync: 1/4 at 120 BPM = 500 ms; 1/8 D at 100 BPM = 450 ms
    {
        MidEchoEngine e; e.setSampleRate(FS); e.setTempo(120.0); e.setParam(meDivision, 5.f); e.setParam(meWobble, 0.f);
        check(std::fabs(e.targetMs() - 500.0) < 0.01, "sync 1/4 @120 BPM (ms)", e.targetMs());
        e.setTempo(100.0); e.setParam(meDivision, 3.f);
        check(std::fabs(e.targetMs() - 450.0) < 0.01, "sync 1/8 dotted @100 BPM (ms)", e.targetMs());
    }
    // 3. feedback: repeats keep coming and get quieter
    {
        MidEchoEngine e; e.setSampleRate(FS); e.setParam(meSync, 0.f); e.setParam(meTime, 300.f); e.setParam(meWobble, 0.f);
        e.setParam(meFeedback, 60.f); e.setParam(meMix, 100.f);
        auto x = burst(N, 4800); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const size_t T = 14400;
        const double e1 = energy(oL, 4800 + T - 1200, 4800 + T + 1600), e2 = energy(oL, 4800 + 2 * T - 1200, 4800 + 2 * T + 1600),
                     e3 = energy(oL, 4800 + 3 * T - 1200, 4800 + 3 * T + 1600);
        check(e2 < e1 && e3 < e2 && e3 > e1 * 0.01, "repeats decay steadily (e3/e1)", e3 / e1);
    }
    // 4. ping-pong: first echo on the left, second on the right
    {
        MidEchoEngine e; e.setSampleRate(FS); e.setParam(meSync, 0.f); e.setParam(meTime, 300.f); e.setParam(meWobble, 0.f);
        e.setParam(meFeedback, 70.f); e.setParam(meMix, 100.f); e.setParam(mePingPong, 1.f);
        auto x = burst(N, 4800); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        const size_t T = 14400;
        const double l1 = energy(oL, 4800 + T - 1200, 4800 + T + 1600), r1 = energy(oR, 4800 + T - 1200, 4800 + T + 1600);
        const double l2 = energy(oL, 4800 + 2 * T - 1200, 4800 + 2 * T + 1600), r2 = energy(oR, 4800 + 2 * T - 1200, 4800 + 2 * T + 1600);
        check(l1 > 20 * r1 && r2 > 20 * l2, "ping-pong alternates L then R (L1/R1)", l1 / (r1 + 1e-12));
    }
    // 5. band: a 60 Hz burst and a 12 kHz burst barely echo, 1 kHz echoes fully
    {
        auto echoOf = [&](double f) {
            MidEchoEngine e; e.setSampleRate(FS); e.setParam(meSync, 0.f); e.setParam(meTime, 300.f); e.setParam(meWobble, 0.f);
            e.setParam(meFeedback, 0.f); e.setParam(meMix, 100.f);
            std::vector<float> x(N, 0.f);
            for (size_t i = 0; i < 9600; ++i) x[4800 + i] = (float)(0.5 * std::sin(2 * kPi * f * i / FS) * std::sin(kPi * i / 9600.0));
            std::vector<float> oL, oR; run(e, x, x, oL, oR);
            std::vector<float> wet(N); for (size_t i = 0; i < N; ++i) wet[i] = oL[i] - x[i];
            return 10 * std::log10(energy(wet, 4800 + 14400, 4800 + 14400 + 9600) / energy(x, 4800, 4800 + 9600));
        };
        const double mid = echoOf(1000), low = echoOf(60), high = echoOf(12000);
        check(mid > -1.5, "1 kHz echo at full level (dB)", mid);
        check(low < -15 && high < -15, "60 Hz echo strongly cut (dB)", low);
        check(high < -15, "12 kHz echo strongly cut (dB)", high);
    }
    // 6. ducking pulls the echo down while input continues
    {
        auto echoDuring = [&](float duck) {
            MidEchoEngine e; e.setSampleRate(FS); e.setParam(meSync, 0.f); e.setParam(meTime, 250.f); e.setParam(meWobble, 0.f);
            e.setParam(meFeedback, 50.f); e.setParam(meMix, 100.f); e.setParam(meDuck, duck);
            std::vector<float> x(N); for (size_t i = 0; i < N; ++i) x[i] = (float)(0.3 * std::sin(2 * kPi * 900 * i / FS));
            std::vector<float> oL, oR; run(e, x, x, oL, oR);
            std::vector<float> wet(N); for (size_t i = 0; i < N; ++i) wet[i] = oL[i] - x[i];
            return 10 * std::log10(energy(wet, N / 2, N) + 1e-12);
        };
        const double d = echoDuring(0.f) - echoDuring(100.f);
        check(d > 10.0, "Duck 100% lowers echoes under signal (dB)", d);
    }
    // 7. 95% feedback, ping-pong, full wobble, loud input: stays bounded
    {
        MidEchoEngine e; e.setSampleRate(FS); e.setParam(meFeedback, 95.f); e.setParam(mePingPong, 1.f); e.setParam(meWobble, 100.f); e.setParam(meMix, 100.f);
        std::vector<float> x(N * 3); for (size_t i = 0; i < x.size(); ++i) x[i] = (float)(0.9 * std::sin(2 * kPi * 700 * i / FS));
        std::vector<float> oL, oR; run(e, x, x, oL, oR);
        double pk = 0; bool fin = true; for (size_t i = 0; i < x.size(); ++i) { if (!std::isfinite(oL[i])) fin = false; pk = std::max(pk, (double)std::fabs(oL[i] - x[i])); }
        check(fin && pk < 8.0, "max feedback stays bounded (wet peak)", pk);
    }
    // 8. mix 0: dry passes untouched
    {
        MidEchoEngine e; e.setSampleRate(FS); e.setParam(meMix, 0.f);
        auto x = burst(N, 4800); std::vector<float> oL, oR; run(e, x, x, oL, oR);
        double err = 0; for (size_t i = 0; i < N; ++i) err = std::max(err, (double)std::fabs(oL[i] - x[i]));
        check(err < 1e-6, "mix 0% passes dry unchanged", err);
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
