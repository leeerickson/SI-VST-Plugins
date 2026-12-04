// Offline tests for SI Limiter and SI Leveler
#include "../common/FxLoudness.hpp"
#include <cstdio>
#include <vector>
#include <cmath>
#include <functional>

using namespace afx;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-64s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
typedef std::vector<float> Buf;

// Reference true peak, independent of the plugin's detector: 16x windowed-sinc, 64 taps per phase
static double refTruePeakDb(const Buf& a, const Buf& b) {
    const int P = 16, T = 64, N = P * T;
    static std::vector<double> h;
    if (h.empty()) {
        h.resize(N);
        for (int n = 0; n < N; ++n) {
            const double t = (n - 0.5 * (N - 1)) / P, s = std::fabs(t) < 1e-12 ? 1 : std::sin(M_PI * t) / (M_PI * t);
            const double w = 0.42 - 0.5 * std::cos(2 * M_PI * n / (N - 1)) + 0.08 * std::cos(4 * M_PI * n / (N - 1));
            h[n] = s * w;
        }
    }
    double pk = 0;
    for (const Buf* x : { &a, &b })
        for (size_t i = T; i + T < x->size(); ++i)
            for (int p = 0; p < P; ++p) {
                double s = 0;
                for (int k = 0; k < T; ++k) s += (*x)[i + T / 2 - k] * h[p + k * P];
                pk = std::max(pk, std::fabs(s));
            }
    return 20 * std::log10(pk + 1e-12);
}
static double samplePeakDb(const Buf& a, const Buf& b) {
    double pk = 0; for (size_t i = 0; i < a.size(); ++i) pk = std::max(pk, (double)std::max(std::fabs(a[i]), std::fabs(b[i])));
    return 20 * std::log10(pk + 1e-12);
}

template <class E> static void run(E& e, const Buf& l, const Buf& r, Buf& ol, Buf& orr, uint32_t blk = 256) {
    ol.assign(l.size(), 0.f); orr.assign(l.size(), 0.f);
    for (size_t i = 0; i < l.size(); i += blk) {
        const uint32_t n = (uint32_t)std::min<size_t>(blk, l.size() - i);
        e.process(&l[i], &r[i], &ol[i], &orr[i], n);
    }
}

// music-like test material: pink-ish noise with a beat, drum hits and a tone that makes inter-sample peaks
static uint32_t rs = 12345;
static float white() { rs = rs * 1664525u + 1013904223u; return (int32_t)rs * (1.f / 2147483648.f); }
static void music(Buf& l, Buf& r, double fs, double sec, float gain) {
    const size_t n = (size_t)(fs * sec);
    l.resize(n); r.resize(n);
    float b0 = 0, b1 = 0, b2 = 0, c0 = 0, c1 = 0, c2 = 0;
    Biquad bl[4]; for (int k = 0; k < 4; ++k) bl[k].lowpass(fs, 20000.0, k % 2 ? 1.3065630 : 0.5411961);   // like a real master: nothing above 20 kHz
    for (size_t i = 0; i < n; ++i) {
        const double t = i / fs;
        float w = white(), v = white();
        b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
        c0 = 0.99765f * c0 + v * 0.0990460f; c1 = 0.96300f * c1 + v * 0.2965164f; c2 = 0.57000f * c2 + v * 1.0526913f;
        const double beat = std::fmod(t, 0.5);
        const double kick = std::exp(-beat * 18) * std::sin(2 * M_PI * 55 * beat * (1 + 2 * std::exp(-beat * 30)));
        const double env = 0.55 + 0.45 * std::sin(2 * M_PI * 0.3 * t);
        const double hf = 0.25 * std::sin(2 * M_PI * (fs / 4) * t + M_PI / 4);   // samples land 3 dB under its true peak
        const float nl = bl[1].process(bl[0].process(b0 + b1 + b2 + w * 0.1848f));
        const float nr = bl[3].process(bl[2].process(c0 + c1 + c2 + v * 0.1848f));
        l[i] = gain * (float)(0.12 * nl * env + 0.9 * kick + hf * env);
        r[i] = gain * (float)(0.12 * nr * env + 0.9 * kick + hf * env);
    }
}
// ungated loudness over a span: the mean of its 100 ms blocks, K-weighted
static double lufsOf(const Buf& l, const Buf& r, double fs, size_t from = 0, size_t to = 0) {
    if (!to) to = l.size();
    KMeter k; k.setSampleRate(fs);
    double acc = 0; size_t cnt = 0;
    for (size_t i = from; i < to; ++i) if (k.process(l[i], r[i]) && k.blocksSeen() >= 1) {
        acc += std::pow(10.0, (k.momentary() + 0.691) / 10.0); ++cnt;   // rolling 400 ms, sampled every 100 ms
    }
    return cnt ? -0.691 + 10 * std::log10(acc / cnt) : -120;
}
static void scaleTo(Buf& l, Buf& r, double fs, double lufs) {
    const double now = lufsOf(l, r, fs);
    const float g = (float)std::pow(10.0, (lufs - now) / 20.0);
    for (size_t i = 0; i < l.size(); ++i) { l[i] *= g; r[i] *= g; }
}

int main() {
    const double FS = 48000.0;

    // ================================================================ loudness meter
    for (double fs : { 48000.0, 44100.0 }) {
        for (double lvl : { -23.0, -33.0 }) {
            KMeter m; m.setSampleRate(fs);
            const float a = (float)std::pow(10.0, lvl / 20.0);
            for (size_t i = 0; i < (size_t)(fs * 4); ++i) { const float s = a * (float)std::sin(2 * M_PI * 1000 * i / fs); m.process(s, s); }
            char b[96]; std::snprintf(b, sizeof b, "EBU 3341: stereo 1 kHz at %.0f dBFS reads %.0f LUFS (%.1f kHz)", lvl, lvl, fs / 1000);
            check(std::fabs(m.shortTerm() - lvl) < 0.1, b, m.shortTerm());
        }
    }

    // ================================================================ limiter
    {
        LimEngine e; e.setSampleRate(FS);
        const int lat = (int)e.latency();
        check(lat == (int)std::lround(0.002 * FS) + TruePeak::kDelay, "Limiter latency = 2 ms lookahead + detector (samples)", lat);
        // quiet material passes untouched, just delayed
        Buf l, r, ol, orr; music(l, r, FS, 2.0, 0.2f);
        run(e, l, r, ol, orr);
        double d = 0; for (size_t i = lat; i < l.size(); ++i) d = std::max(d, (double)std::fabs(ol[i] - l[i - lat]) + std::fabs(orr[i] - r[i - lat]));
        check(d < 1e-6, "Below the ceiling: untouched, delayed by the reported latency", d);
        check(e.mGR < 1e-4, "...and no gain reduction (dB)", e.mGR);
    }
    for (float ceil : { -1.f, -0.1f, -6.f }) {
        LimEngine e; e.setSampleRate(FS);
        e.setParam(lmCeiling, ceil); e.setParam(lmDrive, 12.f);
        Buf l, r, ol, orr; music(l, r, FS, 3.0, 0.5f);
        run(e, l, r, ol, orr);
        const double sp = samplePeakDb(ol, orr), tp = refTruePeakDb(ol, orr), tin = refTruePeakDb(l, r) + 12;
        char b[96];
        std::snprintf(b, sizeof b, "Driven %.0f dB into a %.1f dBTP ceiling: sample peak (dBFS)", tin - ceil, ceil);
        check(sp <= ceil + 1e-4, b, sp);
        std::snprintf(b, sizeof b, "...true peak at 16x oversampling stays at the ceiling (dBTP)");
        check(tp <= ceil + 0.05, b, tp);
    }
    {   // the classic inter-sample peak: a tone at fs/4, phase 45 deg, samples 3 dB under the real peak
        LimEngine e; e.setSampleRate(FS); e.setParam(lmCeiling, -1.f);
        Buf l((size_t)FS), r((size_t)FS), ol, orr;
        for (size_t i = 0; i < l.size(); ++i) l[i] = r[i] = 0.891f * (float)std::sin(M_PI / 2 * i + M_PI / 4);   // samples at -1 dBFS -> true peak +2 dB
        run(e, l, r, ol, orr);
        const double tp = refTruePeakDb(ol, orr);
        check(tp <= -1.0 + 0.05, "fs/4 tone with +3 dB hidden peaks: true peak held at -1 dBTP", tp);
        const double sp = samplePeakDb(l, r);
        check(sp < -0.99, "...(a sample-peak limiter would have let this through: input sample peak)", sp);
    }
    {   // release: after a loud burst, gain comes back at the Release setting
        LimEngine e; e.setSampleRate(FS);
        e.setParam(lmCeiling, -1.f); e.setParam(lmRelease, 50.f); e.setParam(lmAuto, 0.f);
        Buf l((size_t)FS), r((size_t)FS), ol, orr;
        for (size_t i = 0; i < l.size(); ++i) { const float a = i < FS * 0.3 ? 2.f : 0.1f; l[i] = r[i] = a * (float)std::sin(2 * M_PI * 200 * i / FS); }
        // measure GR shortly after the burst ends
        ol.assign(l.size(), 0.f); orr.assign(l.size(), 0.f);
        std::vector<float> grAt;
        for (size_t i = 0; i < l.size(); i += 240) { e.process(&l[i], &r[i], &ol[i], &orr[i], 240); grAt.push_back(e.mGR); }
        const size_t endIdx = (size_t)(0.3 * FS / 240);
        check(grAt[endIdx - 2] > 6.f, "Loud burst: limiting (dB)", grAt[endIdx - 2]);
        const float after = grAt[endIdx + (size_t)(0.3 * FS / 240)];   // 300 ms = 6 x release later
        check(after < 0.5f, "Release 50 ms: gain back within 300 ms (dB left)", after);
    }
    {   // stereo link
        auto test = [&](float link) {
            LimEngine e; e.setSampleRate(FS); e.setParam(lmCeiling, -6.f); e.setParam(lmLink, link);
            Buf l((size_t)FS), r((size_t)FS), ol, orr;
            for (size_t i = 0; i < l.size(); ++i) { l[i] = 0.9f * (float)std::sin(2 * M_PI * 100 * i / FS); r[i] = 0.1f * (float)std::sin(2 * M_PI * 150 * i / FS); }
            run(e, l, r, ol, orr);
            double a = 0, b = 0;
            for (size_t i = l.size() / 2; i < l.size(); ++i) { a = std::max(a, (double)std::fabs(orr[i])); b = std::max(b, (double)std::fabs(r[i])); }
            return 20 * std::log10(a / b);
        };
        const double linked = test(100.f), free = test(0.f);
        check(linked < -3.0, "Link 100%: the quiet side dips with the loud side (dB)", linked);
        check(std::fabs(free) < 0.05, "Link 0%: the quiet side is left alone (dB)", free);
    }
    {   // listen to removed: output + removed = input
        LimEngine a, b; a.setSampleRate(FS); b.setSampleRate(FS);
        for (LimEngine* e : { &a, &b }) { e->setParam(lmDrive, 9.f); }
        b.setParam(lmDelta, 1.f);
        Buf l, r, oa, ora, ob, orb; music(l, r, FS, 1.0, 0.5f);
        run(a, l, r, oa, ora); run(b, l, r, ob, orb);
        const int lat = (int)a.latency(); const float drv = dbToGain(9.f);
        double d = 0; for (size_t i = lat; i < l.size(); ++i) d = std::max(d, (double)std::fabs(oa[i] + ob[i] - l[i - lat] * drv));
        check(d < 1e-5, "Listen to Removed: limited + removed = the driven input", d);
    }
    {   // abuse: huge input, silence, denormals
        LimEngine e; e.setSampleRate(FS);
        Buf l(4800, 1e6f), r(4800, -1e6f), ol, orr;
        for (size_t i = 2400; i < l.size(); ++i) { l[i] = 1e-38f; r[i] = 0; }
        run(e, l, r, ol, orr);
        bool finite = true; for (size_t i = 0; i < l.size(); ++i) if (!std::isfinite(ol[i]) || std::fabs(ol[i]) > 0.9f) finite = false;
        check(finite, "Absurd input stays finite and under the ceiling (1 = ok)", finite ? 1 : 0);
    }

    // ================================================================ leveler
    auto playlist = [&](std::vector<std::pair<double, double>> parts, LevEngine& e, Buf& l, Buf& r, Buf& ol, Buf& orr, std::vector<float>* gainTrace) {
        l.clear(); r.clear();
        for (auto& p : parts) {   // (seconds, LUFS); LUFS <= -100 = silence
            Buf a, b; music(a, b, FS, p.first, 1.f);
            if (p.second <= -100) { std::fill(a.begin(), a.end(), 0.f); std::fill(b.begin(), b.end(), 0.f); }
            else scaleTo(a, b, FS, p.second);
            l.insert(l.end(), a.begin(), a.end()); r.insert(r.end(), b.begin(), b.end());
        }
        ol.assign(l.size(), 0.f); orr.assign(l.size(), 0.f);
        const uint32_t blk = 480;
        for (size_t i = 0; i < l.size(); i += blk) {
            const uint32_t n = (uint32_t)std::min<size_t>(blk, l.size() - i);
            e.process(&l[i], &r[i], &ol[i], &orr[i], n);
            if (gainTrace) gainTrace->push_back(e.gain());
        }
    };
    const size_t S = (size_t)FS;
    {   // a quiet song then a loud one: both end up at the target
        LevEngine e; e.setSampleRate(FS);
        Buf l, r, ol, orr; std::vector<float> g;
        playlist({ { 40, -27 }, { 40, -9 } }, e, l, r, ol, orr, &g);
        const double a = lufsOf(ol, orr, FS, 30 * S, 40 * S), b = lufsOf(ol, orr, FS, 70 * S, 80 * S);
        check(std::fabs(a - -16) < 1.0, "Quiet song (-27 LUFS) brought to the -16 target (LUFS)", a);
        check(std::fabs(b - -16) < 1.0, "Loud song (-9 LUFS) brought to the -16 target (LUFS)", b);
        // the loud song's first moments: how long is the output more than 3 LU over target?
        KMeter m; m.setSampleRate(FS); double over = 0;
        for (size_t i = 40 * S - 2 * S; i < 48 * S; ++i) if (m.process(ol[i], orr[i]) && i > 40 * S && m.momentary() > -16 + 3) over += 0.1;
        check(over <= 1.5, "Loud song starts: over target by 3+ LU for at most 1.5 s (s)", over);
        const double tp = refTruePeakDb(Buf(ol.begin() + 40 * S, ol.begin() + 43 * S), Buf(orr.begin() + 40 * S, orr.begin() + 43 * S));
        check(tp <= -1.0 + 0.05, "...and peak protection keeps it under -1 dBTP (dBTP)", tp);
    }
    {   // silence between tracks: the gain waits instead of rising
        LevEngine e; e.setSampleRate(FS);
        Buf l, r, ol, orr; std::vector<float> g;
        playlist({ { 25, -22 }, { 10, -200 }, { 5, -22 } }, e, l, r, ol, orr, &g);
        const size_t perSec = (size_t)(FS / 480);
        const float before = g[25 * perSec - 1], after = g[35 * perSec - 1];
        check(std::fabs(after - before) < 0.5f, "10 s of silence between tracks: gain holds (dB change)", after - before);
        check(e.isHolding() == false, "...and leveling resumes when the music does (1 = ok)", e.isHolding() ? 0 : 1);
    }
    {   // a fade-out is not pumped back up
        LevEngine e; e.setSampleRate(FS);
        Buf l, r, ol, orr; music(l, r, FS, 40, 1.f); scaleTo(l, r, FS, -16);
        for (size_t i = 25 * S; i < l.size(); ++i) { const float f = std::max(0.f, 1.f - (float)(i - 25 * S) / (12.f * S)); l[i] *= f * f; r[i] *= f * f; }
        std::vector<float> g; ol.assign(l.size(), 0); orr.assign(l.size(), 0);
        for (size_t i = 0; i < l.size(); i += 480) { e.process(&l[i], &r[i], &ol[i], &orr[i], 480); g.push_back(e.gain()); }
        const size_t perSec = (size_t)(FS / 480);
        float rise = 0; for (size_t k = 25 * perSec; k < g.size(); ++k) rise = std::max(rise, g[k] - g[25 * perSec]);
        check(rise < 3.f, "12 s fade-out: gain rises by under 3 dB (dB)", rise);
    }
    {   // max boost is respected
        LevEngine e; e.setSampleRate(FS); e.setParam(lvMaxBoost, 6.f);
        Buf l, r, ol, orr; std::vector<float> g;
        playlist({ { 40, -30 } }, e, l, r, ol, orr, &g);
        float mx = -99; for (float v : g) mx = std::max(mx, v);
        check(mx <= 6.05f, "Max Boost 6 dB: never boosts more (dB)", mx);
    }
    {   // latency, and protection off keeps the same timing
        for (int prot = 0; prot <= 1; ++prot) {
            LevEngine e; e.setSampleRate(FS); e.setParam(lvProtect, (float)prot);
            Buf l(S, 0.f), r(S, 0.f), ol, orr; l[1000] = r[1000] = 0.01f;
            run(e, l, r, ol, orr);
            int at = -1; for (size_t i = 0; i < ol.size(); ++i) if (std::fabs(ol[i]) > 1e-4f) { at = (int)i; break; }
            check(at - 1000 == (int)e.latency(), prot ? "Leveler delay = reported latency (protection on)" : "Leveler delay = reported latency (protection off)", at - 1000);
        }
    }

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
