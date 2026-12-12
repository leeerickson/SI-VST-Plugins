// Offline tests for SI Meter, using the EBU's own test signals:
//   EBU Tech 3341 (loudness metering: momentary, short-term, integrated)
//   EBU Tech 3342 (loudness range)
#include "../common/FxMeter.hpp"
#include <cstdio>
#include <vector>
#include <cmath>

using namespace afx;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-64s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
typedef std::vector<float> Buf;

// a 1 kHz sine in both channels: a list of (level dBFS, seconds)
static void tones(Buf& l, Buf& r, double fs, std::initializer_list<std::pair<double, double>> parts, double hz = 1000.0) {
    l.clear(); size_t i = 0;
    for (auto& p : parts) {
        const double a = std::pow(10.0, p.first / 20.0);
        const size_t n = (size_t)(p.second * fs);
        for (size_t k = 0; k < n; ++k, ++i) l.push_back((float)(a * std::sin(2 * M_PI * hz * i / fs)));
    }
    r = l;
}
static void run(MeterEngine& e, const Buf& l, const Buf& r, Buf* ol = nullptr, Buf* orr = nullptr, uint32_t blk = 512) {
    Buf a(blk), b(blk);
    for (size_t i = 0; i < l.size(); i += blk) {
        const uint32_t n = (uint32_t)std::min<size_t>(blk, l.size() - i);
        e.process(&l[i], &r[i], a.data(), b.data(), n);
        if (ol) for (uint32_t k = 0; k < n; ++k) { (*ol)[i + k] = a[k]; (*orr)[i + k] = b[k]; }
    }
}
static double measureI(double fs, std::initializer_list<std::pair<double, double>> parts) {
    MeterEngine e; e.setSampleRate(fs); Buf l, r; tones(l, r, fs, parts); run(e, l, r); return e.integrated();
}
static double measureLRA(double fs, std::initializer_list<std::pair<double, double>> parts) {
    MeterEngine e; e.setSampleRate(fs); Buf l, r; tones(l, r, fs, parts); run(e, l, r); return e.range();
}

int main() {
    for (double fs : { 44100.0, 48000.0, 96000.0 }) {
        std::printf("--- %.0f Hz ---\n", fs);
        char w[96];
        double v;
        // EBU Tech 3341 test cases 1 to 4: integrated within +-0.1 LU
        v = measureI(fs, { { -23, 20 } });
        std::snprintf(w, sizeof w, "3341 case 1: -23 dBFS sine reads -23.0 LUFS");               check(std::fabs(v + 23) <= 0.1, w, v);
        v = measureI(fs, { { -33, 20 } });
        std::snprintf(w, sizeof w, "3341 case 2: -33 dBFS sine reads -33.0 LUFS");               check(std::fabs(v + 33) <= 0.1, w, v);
        v = measureI(fs, { { -36, 10 }, { -23, 60 }, { -36, 10 } });
        std::snprintf(w, sizeof w, "3341 case 3: -36/-23/-36 reads -23.0 (relative gate)");       check(std::fabs(v + 23) <= 0.1, w, v);
        v = measureI(fs, { { -72, 10 }, { -36, 10 }, { -23, 60 }, { -36, 10 }, { -72, 10 } });
        std::snprintf(w, sizeof w, "3341 case 4: -72/-36/-23/-36/-72 reads -23.0 (both gates)"); check(std::fabs(v + 23) <= 0.1, w, v);
        // EBU Tech 3342 test cases 1 to 4: loudness range within +-1 LU
        v = measureLRA(fs, { { -20, 20 }, { -30, 20 } });
        std::snprintf(w, sizeof w, "3342 case 1: -20/-30 dBFS gives LRA 10");                     check(std::fabs(v - 10) <= 1, w, v);
        v = measureLRA(fs, { { -20, 20 }, { -15, 20 } });
        std::snprintf(w, sizeof w, "3342 case 2: -20/-15 dBFS gives LRA 5");                      check(std::fabs(v - 5) <= 1, w, v);
        v = measureLRA(fs, { { -40, 20 }, { -20, 20 } });
        std::snprintf(w, sizeof w, "3342 case 3: -40/-20 dBFS gives LRA 20");                     check(std::fabs(v - 20) <= 1, w, v);
        v = measureLRA(fs, { { -50, 20 }, { -35, 20 }, { -20, 20 }, { -35, 20 }, { -50, 20 } });
        std::snprintf(w, sizeof w, "3342 case 4: -50/-35/-20/-35/-50 gives LRA 15");              check(std::fabs(v - 15) <= 1, w, v);
    }

    const double fs = 48000.0;
    // momentary and short-term of a steady -23 dBFS tone (3341 cases 5 and 6 use steady tones too)
    {
        MeterEngine e; e.setSampleRate(fs); Buf l, r; tones(l, r, fs, { { -23, 5 } }); run(e, l, r);
        check(std::fabs(e.output(mtMom) + 23) <= 0.1, "momentary of a steady -23 dBFS tone", e.output(mtMom));
        check(std::fabs(e.output(mtShort) + 23) <= 0.1, "short-term of a steady -23 dBFS tone", e.output(mtShort));
    }
    // true peak: a tone at fs/4, 45 degrees off, whose samples sit 3 dB under its real peak
    {
        Buf l((size_t)fs), r;
        for (size_t i = 0; i < l.size(); ++i) l[i] = (float)(0.5 * std::sin(2 * M_PI * 0.25 * i + M_PI / 4));
        r = l;
        MeterEngine e; e.setSampleRate(fs); run(e, l, r);
        check(std::fabs(e.output(mtTPMax) + 6.02) <= 0.2, "true peak finds the peak between samples (-6.0 dBTP)", e.output(mtTPMax));
    }
    // the audio passes through untouched
    {
        Buf l, r; tones(l, r, fs, { { -6, 1 } }); for (size_t i = 0; i < r.size(); ++i) r[i] *= -0.5f;
        Buf ol(l.size()), orr(l.size());
        MeterEngine e; e.setSampleRate(fs); run(e, l, r, &ol, &orr);
        double d = 0; for (size_t i = 0; i < l.size(); ++i) d = std::max(d, (double)std::max(std::fabs(ol[i] - l[i]), std::fabs(orr[i] - r[i])));
        check(d == 0.0, "audio passes through bit for bit", d);
    }
    // correlation: the same in both = +1, one side flipped = -1, unrelated noise = about 0
    {
        Buf l, r; tones(l, r, fs, { { -12, 2 } });
        MeterEngine e; e.setSampleRate(fs); run(e, l, r);
        check(e.output(mtCorr) > 0.99f, "correlation of identical channels is +1", e.output(mtCorr));
        for (auto& x : r) x = -x;
        MeterEngine e2; e2.setSampleRate(fs); run(e2, l, r);
        check(e2.output(mtCorr) < -0.99f, "correlation with one side flipped is -1", e2.output(mtCorr));
        uint32_t s = 7; auto wn = [&s]() { s = s * 1664525u + 1013904223u; return (int32_t)s * (1.f / 2147483648.f); };
        for (size_t i = 0; i < l.size(); ++i) { l[i] = 0.3f * wn(); r[i] = 0.3f * wn(); }
        MeterEngine e3; e3.setSampleRate(fs); run(e3, l, r);
        check(std::fabs(e3.output(mtCorr)) < 0.1f, "correlation of unrelated noise is about 0", e3.output(mtCorr));
    }
    // spectrum: a -6 dBFS 1 kHz tone lights the 1 kHz band at about -6 dB and leaves 250 Hz dark
    {
        Buf l, r; tones(l, r, fs, { { -6, 2 } });
        MeterEngine e; e.setSampleRate(fs); run(e, l, r);
        const float b1k = e.output(mtBand0 + 17), b250 = e.output(mtBand0 + 11);
        check(std::fabs(b1k + 6) <= 1.0, "1 kHz band reads the tone's level (dB)", b1k);
        check(b250 < b1k - 30, "250 Hz band stays 30 dB lower", b250);
    }
    // reset and restart on play
    {
        MeterEngine e; e.setSampleRate(fs); Buf l, r; tones(l, r, fs, { { -23, 10 } }); run(e, l, r);
        e.setParam(mtReset, 1.f);
        Buf l2, r2; tones(l2, r2, fs, { { -33, 10 } }); run(e, l2, r2);
        check(std::fabs(e.integrated() + 33) <= 0.1, "Reset starts the integrated reading over", e.integrated());
        e.setPlaying(false); e.setPlaying(true); run(e, l, r);
        check(std::fabs(e.integrated() + 23) <= 0.1, "starting playback starts it over (Restart on Play)", e.integrated());
        e.setParam(mtAutoReset, 0.f); e.setPlaying(false); e.setPlaying(true); run(e, l2, r2);
        check(e.integrated() > -26.f && e.integrated() < -23.f, "...and doesn't when Restart on Play is off", e.integrated());
        check(std::fabs(e.output(mtTime) - 20.f) < 0.1f, "measured time counts since the last restart (s)", e.output(mtTime));
    }
    // silence never counts
    {
        MeterEngine e; e.setSampleRate(fs); Buf l((size_t)(fs * 5), 0.f), r = l; run(e, l, r);
        check(e.integrated() <= -70.f, "silence reads as no programme yet", e.integrated());
    }

    std::printf(failures ? "%d FAILED\n" : "ALL PASSED (0 failures)\n", failures);
    return failures ? 1 : 0;
}
