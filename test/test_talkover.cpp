// Offline tests for SI Talkover
#include "../common/TalkoverDSP.hpp"
#include <cstdio>
#include <vector>
#include <cmath>

using namespace afx;
using namespace afx::talk;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-64s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
typedef std::vector<float> Buf;
static const double fs = 48000.0;

static uint32_t rs = 99;
static float white() { rs = rs * 1664525u + 1013904223u; return (int32_t)rs * (1.f / 2147483648.f); }

// music: pink-ish noise plus a bass note, steady
static void music(Buf& l, Buf& r, double sec, float gain) {
    const size_t n = (size_t)(fs * sec); l.resize(n); r.resize(n);
    float b0 = 0, b1 = 0, b2 = 0, c0 = 0, c1 = 0, c2 = 0;
    for (size_t i = 0; i < n; ++i) {
        const float w = white(), v = white();
        b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
        c0 = 0.99765f * c0 + v * 0.0990460f; c1 = 0.96300f * c1 + v * 0.2965164f; c2 = 0.57000f * c2 + v * 1.0526913f;
        const float bass = 0.3f * (float)std::sin(2 * M_PI * 55 * i / fs);
        l[i] = gain * (0.15f * (b0 + b1 + b2) + bass);
        r[i] = gain * (0.15f * (c0 + c1 + c2) + bass);
    }
}
// a talking voice: a 130 Hz buzz through two formants, in syllables (about 4 a second), from `from` to `to` seconds
static void voice(Buf& v, double sec, float gain, double from, double to) {
    const size_t n = (size_t)(fs * sec); v.assign(n, 0.f);
    Biquad f1, f2; f1.bandpass(fs, 700, 3); f2.bandpass(fs, 1900, 4);
    double ph = 0;
    for (size_t i = 0; i < n; ++i) {
        const double t = i / fs;
        ph += 130.0 / fs; if (ph >= 1) ph -= 1;
        const float saw = (float)(2 * ph - 1) + 0.05f * white();
        const float y = 2.5f * f1.process(saw) + 2.0f * f2.process(saw);
        const double syl = std::pow(std::max(0.0, std::sin(M_PI * 4.0 * t)), 0.6);
        v[i] = (t >= from && t < to) ? gain * (float)(y * syl) : 0.f;
    }
}
static void run(TalkEngine& e, const Buf& l, const Buf& r, const Buf& v, Buf& ol, Buf& orr, uint32_t blk = 256) {
    ol.assign(l.size(), 0.f); orr.assign(l.size(), 0.f);
    for (size_t i = 0; i < l.size(); i += blk) {
        const uint32_t n = (uint32_t)std::min<size_t>(blk, l.size() - i);
        e.process(&l[i], &r[i], &v[i], &v[i], &ol[i], &orr[i], n);
    }
}
// level of a band of a signal over a time span (dB): two octave-wide bandpasses
static double bandDb(const Buf& x, double hz, double from, double to) {
    Biquad a, b; a.bandpass(fs, hz, 0.91); b.bandpass(fs, hz, 0.91);
    double s = 0; size_t c = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        const float y = b.process(a.process(x[i]));
        const double t = i / fs;
        if (t >= from && t < to) { s += y * y; ++c; }
    }
    return 10 * std::log10(s / std::max<size_t>(1, c) + 1e-20);
}
static double rmsDb(const Buf& x, double from, double to) {
    double s = 0; size_t c = 0;
    for (size_t i = (size_t)(from * fs); i < (size_t)(to * fs) && i < x.size(); ++i) { s += x[i] * x[i]; ++c; }
    return 10 * std::log10(s / std::max<size_t>(1, c) + 1e-20);
}

int main() {
    Buf l, r, v, ol, orr;
    // 1. no voice: the music passes untouched
    {
        music(l, r, 3, 0.3f); v.assign(l.size(), 0.f);
        TalkEngine e; e.setSampleRate(fs); run(e, l, r, v, ol, orr);
        double d = 0; for (size_t i = 0; i < l.size(); ++i) d = std::max(d, (double)std::fabs(ol[i] - l[i]));
        check(d < 1e-5, "no voice: the music passes untouched (max difference)", d);
    }
    // 2. voice over music at similar levels: the words' bands step back, the bass doesn't
    music(l, r, 10, 0.3f); voice(v, 10, 0.25f, 3.0, 7.0);
    {
        TalkEngine e; e.setSampleRate(fs); e.setParam(tkDuck, 0.f); run(e, l, r, v, ol, orr);
        const double cut1k = bandDb(l, 1600, 4, 7) - bandDb(ol, 1600, 4, 7);
        const double cut800 = bandDb(l, 800, 4, 7) - bandDb(ol, 800, 4, 7);
        const double cutBass = bandDb(l, 55, 4, 7) - bandDb(ol, 55, 4, 7);
        check(cut1k > 4.0, "while talking: music at 1.6 kHz steps back (dB)", cut1k);
        check(cut800 > 4.0, "while talking: music at 800 Hz steps back (dB)", cut800);
        check(cutBass < 1.0, "...the bass under 100 Hz is left alone (dB)", cutBass);
        check(cut1k <= 9.0 + 0.5, "...never more than Amount (9 dB)", cut1k);
        const double before = bandDb(l, 1600, 1, 2.9) - bandDb(ol, 1600, 1, 2.9);
        const double after = bandDb(l, 1600, 9, 10) - bandDb(ol, 1600, 9, 10);
        check(std::fabs(before) < 0.1, "before the voice starts: no change (dB)", before);
        check(std::fabs(after) < 0.5, "two seconds after it stops: back to normal (dB)", after);
        check(e.output(oActive) < 0.5f, "...and it says nobody is talking", e.output(oActive));
    }
    // 3. just enough: a much louder voice needs no room made
    {
        Buf ml, mr; music(ml, mr, 10, 0.01f);
        TalkEngine e; e.setSampleRate(fs); e.setParam(tkDuck, 0.f); run(e, ml, mr, v, ol, orr);
        const double cut = bandDb(ml, 1600, 4, 7) - bandDb(ol, 1600, 4, 7);
        check(cut < 1.0, "voice already 25+ dB over quiet music: barely any cut (dB)", cut);
    }
    // 4. a voice under the threshold doesn't count
    {
        Buf q; voice(q, 10, 0.0005f, 3.0, 7.0);
        TalkEngine e; e.setSampleRate(fs); run(e, l, r, q, ol, orr);
        const double cut = rmsDb(l, 4, 7) - rmsDb(ol, 4, 7);
        check(cut < 0.1, "voice under Voice above (-45 dB): nothing happens (dB)", cut);
    }
    // 5. a classic duck: Amount 0, Duck 6 drops everything by 6 dB while talking
    {
        TalkEngine e; e.setSampleRate(fs); e.setParam(tkAmount, 0.f); e.setParam(tkDuck, 6.f); run(e, l, r, v, ol, orr);
        const double d = rmsDb(l, 4, 7) - rmsDb(ol, 4, 7);
        check(std::fabs(d - 6.0) < 0.5, "Duck 6 dB, Amount 0: the whole bed drops 6 dB (dB)", d);
    }
    // 6. Hear removed: what's removed plus what's left is the input
    {
        TalkEngine a, b; a.setSampleRate(fs); b.setSampleRate(fs); b.setParam(tkDelta, 1.f);
        Buf dl, dr; run(a, l, r, v, ol, orr); run(b, l, r, v, dl, dr);
        double m = 0; for (size_t i = 0; i < l.size(); ++i) m = std::max(m, (double)std::fabs(ol[i] + dl[i] - l[i]));
        check(m < 1e-5, "Hear removed + normal output = the input", m);
    }
    // 7. attack: the cut is mostly in place within 100 ms of the first word
    {
        TalkEngine e; e.setSampleRate(fs); e.setParam(tkDuck, 0.f); run(e, l, r, v, ol, orr);
        const double early = bandDb(l, 1600, 3.05, 3.15) - bandDb(ol, 1600, 3.05, 3.15);
        check(early > 3.0, "the cut arrives within 100 ms of the first word (dB)", early);
    }
    // 8. sample rates
    for (double sr : { 44100.0, 96000.0 }) {
        TalkEngine e; e.setSampleRate(sr);
        Buf z(4800, 0.f); Buf a(4800, 0.1f); e.process(a.data(), a.data(), a.data(), a.data(), z.data(), z.data(), 4800);
        bool ok = true; for (float x : z) ok = ok && std::isfinite(x);
        check(ok, sr == 44100.0 ? "stays finite at 44.1 kHz" : "stays finite at 96 kHz", 0);
    }

    std::printf(failures ? "%d FAILED\n" : "ALL PASSED (0 failures)\n", failures);
    return failures ? 1 : 0;
}
