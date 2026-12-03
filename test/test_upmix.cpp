// Offline tests for Upmixer
#include "../common/UpmixDSP.hpp"
#include <cstdio>
#include <vector>
#include <random>
#include <memory>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-58s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
enum { L, R, C, LFE, LS, RS };
struct Out { std::vector<float> ch[6]; };
static Out run(UpmixEngine& e, const std::vector<float>& inL, const std::vector<float>& inR) {
    const size_t N = inL.size();
    Out o; for (auto& c : o.ch) c.assign(N, 0.f);
    std::vector<float> z(N, 0.f);
    for (size_t i = 0; i < N; i += 256) {
        const uint32_t n = (uint32_t)std::min<size_t>(256, N - i);
        const float* in[6] = { &inL[i], &inR[i], &z[i], &z[i], &z[i], &z[i] };
        float* out[6]; for (int c = 0; c < 6; ++c) out[c] = &o.ch[c][i];
        e.process(in, out, n);
    }
    return o;
}
static double eDb(const std::vector<float>& x, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return 10 * std::log10(s / (b - a) + 1e-20); }
static std::vector<float> sine(double f, double a, size_t n) { std::vector<float> v(n); for (size_t i = 0; i < n; ++i) v[i] = (float)(a * std::sin(2 * kPi * f * i / FS)); return v; }
static std::unique_ptr<UpmixEngine> make(float room = 0.f) {
    auto e = std::make_unique<UpmixEngine>(); e->setSampleRate(FS); e->setParam(umRoom, room); return e;
}

int main() {
    const size_t N = (size_t)FS * 2, A = N / 2;
    // 1. a centred (mono) source goes to the centre speaker
    {
        auto e = make(); e->setParam(umCenter, 100.f);
        auto x = sine(1000, 0.3, N); Out o = run(*e, x, x);
        const double c = eDb(o.ch[C], A, N), l = eDb(o.ch[L], A, N);
        check(c - l > 12.0, "mono source: centre louder than L by (dB)", c - l);
        // total power kept: C^2 + L^2 + R^2 ~ input L^2 + R^2
        const double pin = 2 * std::pow(10, eDb(x, A, N) / 10), pout = std::pow(10, c / 10) + 2 * std::pow(10, l / 10);
        check(std::fabs(10 * std::log10(pout / pin)) < 1.0, "centre extraction keeps total power (dB)", 10 * std::log10(pout / pin));
    }
    // 2. a hard-left source stays left
    {
        auto e = make(); e->setParam(umCenter, 100.f);
        auto x = sine(1000, 0.3, N); std::vector<float> z(N, 0.f); Out o = run(*e, x, z);
        const double c = eDb(o.ch[C], A, N), l = eDb(o.ch[L], A, N);
        check(l - c > 20.0, "hard-left source: stays in L, not C (dB)", l - c);
    }
    // 3. uncorrelated ambience reaches the surrounds; a mono source does not
    {
        std::mt19937 rng(1); std::normal_distribution<float> nd(0.f, 0.1f);
        std::vector<float> a(N), b(N); for (size_t i = 0; i < N; ++i) { a[i] = nd(rng); b[i] = nd(rng); }
        auto e = make(); e->setParam(umSurround, 100.f); Out o = run(*e, a, b);
        const double ls = eDb(o.ch[LS], A, N), li = eDb(a, A, N);
        check(ls > li - 6.0, "uncorrelated ambience fills Ls (dB rel input)", ls - li);
        auto e2 = make(); e2->setParam(umSurround, 100.f); auto x = sine(700, 0.3, N); Out o2 = run(*e2, x, x);
        const double ls2 = eDb(o2.ch[LS], A, N) - eDb(x, A, N);
        check(ls2 < -25.0, "mono source stays out of the surrounds (dB)", ls2);
    }
    // 4. LFE carries bass only
    {
        auto e = make(); auto lo = sine(50, 0.3, N); Out o = run(*e, lo, lo);
        auto e2 = make(); auto hi = sine(1000, 0.3, N); Out o2 = run(*e2, hi, hi);
        const double l1 = eDb(o.ch[LFE], A, N) - eDb(lo, A, N), l2 = eDb(o2.ch[LFE], A, N) - eDb(hi, A, N);
        check(l1 > -6.0 && l2 < -40.0, "LFE: 50 Hz passes, 1 kHz blocked (50 Hz dB)", l1);
    }
    // 5. latency: with nothing to extract, L comes out exactly kLatency late, unchanged
    {
        auto e = make(); e->setParam(umCenter, 0.f); e->setParam(umSurround, 0.f); e->setParam(umLfe, 0.f);
        std::mt19937 rng(2); std::normal_distribution<float> nd(0.f, 0.2f);
        std::vector<float> a(N), b(N); for (size_t i = 0; i < N; ++i) { a[i] = nd(rng); b[i] = nd(rng); }
        Out o = run(*e, a, b);
        double err = 0; for (size_t i = 8192; i < N; ++i) err = std::max(err, (double)std::fabs(o.ch[L][i] - a[i - UpmixEngine::kLatency]));
        check(err < 1e-3, "transparent at 0%: L = input delayed by latency", err);
    }
    // 6. environments put reflections in every speaker; Church rings far longer than Open Field
    {
        std::vector<float> x(N, 0.f); for (int i = 0; i < 480; ++i) x[10000 + i] = (float)(0.5 * std::sin(2 * kPi * 800 * i / FS) * std::sin(kPi * i / 480));
        auto e = make(100.f); e->setParam(umEnv, 4.f); e->setParam(umCenter, 0.f); e->setParam(umSurround, 0.f); Out o = run(*e, x, x);
        const size_t s0 = 10000 + UpmixEngine::kLatency;
        const double rs = eDb(o.ch[RS], s0, s0 + 9600), ls = eDb(o.ch[LS], s0, s0 + 9600);
        check(rs > -60 && ls > -60, "Concert Hall reflections reach the surrounds (Rs dB)", rs);
        auto ch = make(100.f); ch->setParam(umEnv, 6.f); Out oc = run(*ch, x, x);
        auto of = make(100.f); of->setParam(umEnv, 7.f); Out oo = run(*of, x, x);
        const double tc = eDb(oc.ch[LS], s0 + 48000, s0 + 60000), to = eDb(oo.ch[LS], s0 + 48000, s0 + 60000);
        check(tc > to + 30.0, "Church tail at 1 s vs Open Field (dB)", tc - to);
    }
    // 7. moving back in the room raises reflections relative to the direct sound
    {
        auto refl = [&](float d) {
            std::vector<float> x(N, 0.f); for (int i = 0; i < 480; ++i) x[10000 + i] = (float)(0.5 * std::sin(2 * kPi * 800 * i / FS) * std::sin(kPi * i / 480));
            auto e = make(100.f); e->setParam(umEnv, 3.f); e->setParam(umDistance, d); e->setParam(umCenter, 0.f); e->setParam(umSurround, 0.f);
            Out o = run(*e, x, x);
            const size_t s0 = 10000 + UpmixEngine::kLatency;
            return eDb(o.ch[LS], s0, s0 + 24000) + eDb(o.ch[RS], s0, s0 + 24000);
        };
        const double nearR = refl(0.f), farR = refl(100.f);
        check(farR > nearR, "further back = more room in the surrounds (dB diff)", farR - nearR);
    }
    // 8. downmix check folds everything to L/R
    {
        auto e = make(60.f); e->setParam(umDownmix, 1.f); auto x = sine(300, 0.3, N); Out o = run(*e, x, x);
        double other = 0; for (int c = 2; c < 6; ++c) for (size_t i = 0; i < N; ++i) other = std::max(other, (double)std::fabs(o.ch[c][i]));
        check(other == 0.0 && eDb(o.ch[L], A, N) > -20.0, "Hear as Stereo: only L/R carry sound", other);
    }
    // 9. every environment, loud noise, all knobs up: finite and bounded
    {
        bool ok = true; double pk = 0;
        std::mt19937 rng(3); std::normal_distribution<float> nd(0.f, 0.3f);
        std::vector<float> a(N), b(N); for (size_t i = 0; i < N; ++i) { a[i] = nd(rng); b[i] = nd(rng); }
        for (int env = 0; env < kEnvCount; ++env) {
            auto e = make(100.f); e->setParam(umEnv, (float)env); e->setParam(umSurround, 100.f); e->setParam(umLfe, 100.f); e->setParam(umDistance, 100.f);
            Out o = run(*e, a, b);
            for (int c = 0; c < 6; ++c) for (float v : o.ch[c]) { if (!std::isfinite(v)) ok = false; pk = std::max(pk, (double)std::fabs(v)); }
        }
        check(ok && pk < 6.0, "all 13 environments stay bounded (peak)", pk);
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
