// Offline tests for Mid Verb
#include "../common/MidVerbDSP.hpp"
#include <cstdio>
#include <vector>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-58s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}

static void run(MidVerbEngine& e, std::vector<float>& L, std::vector<float>& R, std::vector<float>& oL, std::vector<float>& oR) {
    oL.resize(L.size()); oR.resize(R.size());
    for (size_t i = 0; i < L.size(); i += 256) {
        const uint32_t n = (uint32_t)std::min<size_t>(256, L.size() - i);
        e.process(&L[i], &R[i], &oL[i], &oR[i], n);
    }
}

// average power spectral density around f (Hann-windowed DFT bins spread over +-8%)
static double psd(const std::vector<float>& x, size_t from, size_t to, double f) {
    const size_t n = std::min(to, x.size()) - from;
    double sum = 0; const int K = 15;
    for (int k = 0; k < K; ++k) {
        const double fk = f * (0.92 + 0.16 * k / (K - 1));
        double re = 0, im = 0;
        for (size_t i = 0; i < n; ++i) {
            const double w = 0.5 - 0.5 * std::cos(2 * kPi * i / (n - 1));
            const double ph = 2 * kPi * fk * i / FS;
            re += x[from + i] * w * std::cos(ph); im -= x[from + i] * w * std::sin(ph);
        }
        sum += re * re + im * im;
    }
    return sum / K;
}

// energy of a signal in a 1/3-octave band
static double bandEnergy(const std::vector<float>& x, size_t from, size_t to, double f) {
    Biquad b; b.bandpass(FS, f, 4.3);
    double e = 0;
    for (size_t i = 0; i < to && i < x.size(); ++i) { const float y = b.process(x[i]); if (i >= from) e += (double)y * y; }
    return e;
}

int main() {
    // 1) Mix 0% = dry signal untouched
    {
        MidVerbEngine e; e.setSampleRate(FS); e.setParam(mvMix, 0.f); e.reset();
        std::vector<float> L(9600), R(9600), oL, oR;
        for (size_t i = 0; i < L.size(); ++i) { L[i] = std::sin(i * 0.03f) * 0.5f; R[i] = std::cos(i * 0.05f) * 0.4f; }
        run(e, L, R, oL, oR);
        double d = 0; for (size_t i = 0; i < L.size(); ++i) d = std::max(d, (double)std::max(std::fabs(oL[i] - L[i]), std::fabs(oR[i] - R[i])));
        check(d < 1e-6, "Mix 0%: dry passes untouched (max diff)", d);
    }

    // impulse response, 100% wet
    MidVerbEngine e; e.setSampleRate(FS); e.setParam(mvMix, 100.f); e.setParam(mvLength, 2.0f); e.setParam(mvPreDelay, 0.f); e.reset();
    const size_t N = (size_t)(FS * 4);
    std::vector<float> L(N, 0.f), R(N, 0.f), oL, oR; L[0] = R[0] = 1.f;
    run(e, L, R, oL, oR);

    // 2) Decay time: energy in 1 kHz band should drop ~30 dB between 0.2 s and 1.2 s for RT60 = 2 s
    {
        auto seg = [&](double t0, double t1) { return bandEnergy(oL, (size_t)(t0 * FS), (size_t)(t1 * FS), 1000) / ((t1 - t0) * FS); };
        const double drop = 10 * std::log10(seg(0.2, 0.3) / seg(1.2, 1.3));
        check(drop > 22 && drop < 38, "Length 2 s: 1 kHz decays ~30 dB per second (dB)", drop);
    }

    // 3) Band-limited: tail at 80 Hz and 12 kHz far below 1 kHz (defaults 300 Hz / 5 kHz)
    {
        const size_t a = 2400, b = (size_t)(FS * 1.5);
        const double p1k = psd(oL, a, b, 1000);
        const double lo = 10 * std::log10(psd(oL, a, b, 80) / p1k);
        const double hi = 10 * std::log10(psd(oL, a, b, 12000) / p1k);
        check(lo < -30, "Lows rolled off: 80 Hz vs 1 kHz, spectral density (dB)", lo);
        check(hi < -30, "Highs rolled off: 12 kHz vs 1 kHz, spectral density (dB)", hi);
        const double mid = 10 * std::log10(psd(oL, a, b, 2000) / p1k);
        check(std::fabs(mid) < 6, "Middle stays even: 2 kHz vs 1 kHz (dB)", mid);
    }

    // 4) Stereo: the two sides are decorrelated
    {
        double sLL = 0, sRR = 0, sLR = 0;
        for (size_t i = 4800; i < N; ++i) { sLL += oL[i] * oL[i]; sRR += oR[i] * oR[i]; sLR += oL[i] * oR[i]; }
        const double c = sLR / std::sqrt(sLL * sRR);
        check(std::fabs(c) < 0.5, "Stereo tail is decorrelated (correlation)", c);
    }

    // 5) Longest setting stays stable, silence returns to silence
    {
        MidVerbEngine e2; e2.setSampleRate(44100.0); e2.setParam(mvMix, 100.f); e2.setParam(mvLength, 10.f);
        e2.setParam(mvLowCut, 100.f); e2.setParam(mvHighCut, 12000.f); e2.setParam(mvWidth, 150.f); e2.reset();
        std::vector<float> a(44100 * 2), b, oa, ob; uint32_t s = 7;
        for (auto& v : a) { s = s * 1664525u + 1013904223u; v = ((s >> 9) / 4194304.f - 1.f) * 0.8f; }
        b = a;
        run(e2, a, b, oa, ob);
        bool finite = true; double pk = 0;
        for (size_t i = 0; i < oa.size(); ++i) { finite &= std::isfinite(oa[i]) && std::isfinite(ob[i]); pk = std::max(pk, (double)std::fabs(oa[i])); }
        check(finite && pk < 4.0, "10 s length, loud noise: stable (peak)", pk);
        std::vector<float> z(44100 * 40, 0.f), z2 = z;
        run(e2, z, z2, oa, ob);
        double tail = 0; for (size_t i = oa.size() - 4410; i < oa.size(); ++i) tail = std::max(tail, (double)std::fabs(oa[i]));
        check(tail < 1e-3, "Tail dies away after 40 s of silence (peak)", tail);
    }

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
