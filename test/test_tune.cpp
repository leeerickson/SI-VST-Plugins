// Offline tests for SI Tune
#include "../common/TuneDSP.hpp"
#include <cstdio>
#include <vector>
#include <random>
#include <functional>

using namespace afx;
using namespace afx::tune;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-60s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}

// a voice-like tone: a sawtooth at f(t) through two formant resonances
static std::vector<float> voice(double fs, size_t n, std::function<double(double)> f, double amp = 0.1) {
    std::vector<float> x(n);
    Biquad f1, f2; f1.bandpass(fs, 700, 3); f2.bandpass(fs, 1900, 4);
    double ph = 0;
    for (size_t i = 0; i < n; ++i) {
        ph += f(i / fs) / fs; ph -= std::floor(ph);
        const float saw = (float)(2 * ph - 1);
        x[i] = (float)(amp * std::min(1.0, i / (0.01 * fs)) * (2.5 * f1.process(saw) + 2.0 * f2.process(saw)));
    }
    return x;
}
static double hzOf(double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }
static double cents(double a, double b) { return 1200.0 * std::log2(a / b); }

// pitch of a stretch of audio (NSDF, first strong peak, parabolic)
static double pitch(const std::vector<float>& x, size_t a, size_t b, double fs) {
    const int tmin = (int)(fs / 1100), tmax = (int)(fs / 70);
    const size_t W = b - a - tmax;
    std::vector<double> r(tmax + 2, 0.0);
    for (int tau = tmin - 1; tau <= tmax + 1; ++tau) {
        double ac = 0, e = 0;
        for (size_t i = a; i < a + W; ++i) { ac += x[i] * x[i + tau]; e += x[i] * x[i] + x[i + tau] * x[i + tau]; }
        r[tau] = e > 0 ? 2 * ac / e : 0;
    }
    double mx = 0; for (int tau = tmin; tau <= tmax; ++tau) mx = std::max(mx, r[tau]);
    for (int tau = tmin; tau < tmax; ++tau)
        if (r[tau] > 0.9 * mx && r[tau] >= r[tau - 1] && r[tau] >= r[tau + 1]) {
            const double den = r[tau - 1] - 2 * r[tau] + r[tau + 1];
            const double tf = std::fabs(den) > 1e-12 ? tau + 0.5 * (r[tau - 1] - r[tau + 1]) / den : tau;
            return fs / tf;
        }
    return 0;
}
static double rmsDb(const std::vector<float>& x, size_t a, size_t b) {
    double s = 0; for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return 10 * std::log10(s / (b - a) + 1e-20);
}

struct Run { std::vector<float> L, R; };
static Run run(TuneEngine& e, const std::vector<float>& l, const std::vector<float>& r,
               const std::vector<float>* sc = nullptr, std::function<void(size_t)> each = nullptr) {
    Run o; o.L.assign(l.size(), 0.f); o.R.assign(l.size(), 0.f);
    for (size_t i = 0; i < l.size(); i += 256) {
        const uint32_t n = (uint32_t)std::min<size_t>(256, l.size() - i);
        if (each) each(i);
        e.process(&l[i], &r[i], sc ? &(*sc)[i] : nullptr, sc ? &(*sc)[i] : nullptr, &o.L[i], &o.R[i], n);
    }
    return o;
}
static TuneEngine* make(double fs, int key, int scale, float speed = 0.f, float vib = 0.f) {
    TuneEngine* e = new TuneEngine(); e->setSampleRate(fs);
    e->setParam(tKey, (float)key); e->setParam(tScale, (float)scale); e->setParam(tSpeed, speed); e->setParam(tVibrato, vib);
    return e;
}

int main() {
    const double FS = 48000.0;
    const size_t N = (size_t)(FS * 2);
    {
        TuneEngine e; e.setSampleRate(FS);
        check(e.latency() > 0 && e.latency() < 0.06 * FS, "latency reported, under 60 ms (ms)", e.latency() * 1000.0 / FS);
    }
    const size_t lat = TuneEngine().latency();
    auto steady = [&](const Run& o) { return pitch(o.L, (size_t)(1.0 * FS) + lat, (size_t)(1.6 * FS) + lat, FS); };

    // 1. A4 38 cents sharp, C major, hard: lands on A4
    {
        auto x = voice(FS, N, [](double) { return 449.8; });
        TuneEngine* e = make(FS, 1, scMajor);
        Run o = run(*e, x, x);
        const double p = steady(o);
        check(std::fabs(cents(p, 440.0)) < 3.0, "A4 +38 cents in C major comes out on A4 (cents off)", cents(p, 440.0));
        check(std::fabs(e->output(oCents) + 38.0) < 4.0, "...and the correction meter reads about -38 ct", e->output(oCents));
        check((int)e->output(oTarget) == 69, "...target note A4", e->output(oTarget));
        delete e;
    }
    // 2. Chromatic: E4 30 cents flat
    {
        const double f = hzOf(64 - 0.30);
        auto x = voice(FS, N, [f](double) { return f; });
        TuneEngine* e = make(FS, 1, scChromatic);
        Run o = run(*e, x, x);
        check(std::fabs(cents(steady(o), hzOf(64))) < 3.0, "Chromatic: E4 -30 cents comes out on E4 (cents off)", cents(steady(o), hzOf(64)));
        delete e;
    }
    // 3. Amount 50%: half the correction
    {
        auto x = voice(FS, N, [](double) { return 449.8; });
        TuneEngine* e = make(FS, 1, scMajor); e->setParam(tAmount, 50.f);
        Run o = run(*e, x, x);
        const double c = cents(steady(o), 440.0);
        check(std::fabs(c - 19.0) < 4.0, "Amount 50%: half way (cents above A4)", c);
        delete e;
    }
    // 4. Mix 0: exactly the dry voice, delayed by the latency
    {
        auto x = voice(FS, N, [](double) { return 449.8; });
        TuneEngine* e = make(FS, 1, scMajor); e->setParam(tMix, 0.f);
        Run o = run(*e, x, x);
        double err = 0; for (size_t i = lat; i < N; ++i) err = std::max(err, (double)std::fabs(o.L[i] - x[i - lat]));
        check(err < 1e-7, "Mix 0%: bit-exact dry, delayed by the latency", err);
        delete e;
    }
    // 5. A note already in tune goes through clean: same pitch, same level, no gaps
    {
        auto x = voice(FS, N, [](double) { return 440.0; });
        TuneEngine* e = make(FS, 1, scMajor);
        Run o = run(*e, x, x);
        check(std::fabs(cents(steady(o), 440.0)) < 2.0, "in-tune A4 stays A4 (cents)", cents(steady(o), 440.0));
        const double d = rmsDb(o.L, (size_t)(0.5 * FS) + lat, (size_t)(1.9 * FS)) - rmsDb(x, (size_t)(0.5 * FS), (size_t)(1.9 * FS) - lat);
        check(std::fabs(d) < 0.5, "...level unchanged (dB)", d);
        double worst = 0;   // 10 ms windows: no dropouts or bumps
        for (size_t a = (size_t)(0.3 * FS) + lat; a + 480 < N; a += 480) worst = std::max(worst, std::fabs(rmsDb(o.L, a, a + 480) - rmsDb(x, a - lat, a - lat + 480)));
        check(worst < 1.5, "...no dropouts: every 10 ms within (dB)", worst);
        delete e;
    }
    // 6. Scale: F#4 +10 cents in C major goes to the nearest note in the key (G4)
    {
        const double f = hzOf(66.1);
        auto x = voice(FS, N, [f](double) { return f; });
        TuneEngine* e = make(FS, 1, scMajor);
        Run o = run(*e, x, x);
        check(std::fabs(cents(steady(o), hzOf(67))) < 3.0, "F#4+10c in C major snaps to G4 (cents off)", cents(steady(o), hzOf(67)));
        delete e;
        TuneEngine* e2 = make(FS, 1, scCustom);
        for (int k = 0; k < 12; ++k) e2->setParam(tNote0 + k, (k == 5) ? 1.f : 0.f);   // only F
        Run o2 = run(*e2, x, x);
        check(std::fabs(cents(steady(o2), hzOf(65))) < 3.0, "Custom notes (F only): goes to F4 (cents off)", cents(steady(o2), hzOf(65)));
        delete e2;
    }
    // 7. Speed: 200 ms eases in, 0 ms is instant (read off the correction meter as it plays)
    {
        auto x = voice(FS, N, [](double) { return 449.8; });
        for (float sp : { 200.f, 0.f }) {
            TuneEngine* e = make(FS, 1, scMajor, sp);
            std::vector<float> track;   // the meter after each 256-sample block
            Run o; o.L.assign(N, 0.f); o.R.assign(N, 0.f);
            for (size_t i = 0; i < N; i += 256) { e->process(&x[i], &x[i], nullptr, nullptr, &o.L[i], &o.R[i], 256); track.push_back(e->output(oVoiced) > 0.5f ? e->output(oCents) : 1e9f); }
            size_t on = 0; while (on < track.size() && track[on] > 1e8f) ++on;
            const double early = track[std::min(track.size() - 1, on + 6)];   // ~30 ms after the note starts
            const double late = track.back();
            if (sp > 0) check(std::fabs(early) < 0.4 * std::fabs(late) && std::fabs(late + 38.9) < 3.0, "Speed 200 ms: 30 ms into the note, under 40% corrected (ct)", early);
            else check(std::fabs(early + 38.9) < 4.0, "Speed 0: fully corrected 30 ms in (ct)", early);
            delete e;
        }
    }
    // 7b. A change of note is followed quickly: A4 to C5 (both a bit flat), hard tune
    {
        auto x = voice(FS, N, [](double s) { return s < 1.0 ? hzOf(68.8) : hzOf(71.8); });
        TuneEngine* e = make(FS, 1, scMajor);
        Run o = run(*e, x, x);
        const size_t at = (size_t)(1.0 * FS) + lat + (size_t)(0.045 * FS);   // 45 ms after the change
        const double p = pitch(o.L, at, at + 1200, FS);
        check(std::fabs(cents(p, hzOf(72))) < 10.0, "a new note (A4 to C5) is on C5 within 45 ms (cents off)", cents(p, hzOf(72)));
        delete e;
    }
    // 8. Keep Vibrato: the centre moves to the note, the wobble stays (100%) or goes (0%)
    {
        const size_t n = (size_t)(FS * 3);
        auto x = voice(FS, n, [](double s) { return 449.8 * std::pow(2.0, 0.40 / 12.0 * std::sin(2 * M_PI * 5.5 * s)); });
        for (float vib : { 100.f, 0.f }) {
            TuneEngine* e = make(FS, 1, scMajor, 0.f, vib);
            Run o = run(*e, x, x);
            double lo = 1e9, hi = -1e9, sum = 0; int cnt = 0;
            for (size_t a = (size_t)(1.0 * FS) + lat; a + 1600 < (size_t)(2.8 * FS); a += 240) {
                const double p = pitch(o.L, a, a + 1600, FS); if (p <= 0) continue;
                const double c = cents(p, 440.0); lo = std::min(lo, c); hi = std::max(hi, c); sum += c; ++cnt;
            }
            const double depth = (hi - lo) / 2, centre = sum / std::max(1, cnt);
            if (vib > 50) {
                check(std::fabs(centre) < 6.0, "Keep Vibrato 100%: the vibrato's centre is on A4 (ct)", centre);
                check(depth > 25.0, "...and the vibrato is still there (depth ct)", depth);
            } else check(depth < 15.0, "Keep Vibrato 0%, Speed 0: held on the note (depth ct)", depth);
            delete e;
        }
    }
    // 9. MIDI notes: holding D4, a C#4 +20c goes to D4
    {
        const double f = hzOf(61.2);
        auto x = voice(FS, N, [f](double) { return f; });
        TuneEngine* e = make(FS, 1, scMajor); e->setParam(tFollow, (float)fMidi);
        e->midiNote(true, 62);
        Run o = run(*e, x, x);
        check(std::fabs(cents(steady(o), hzOf(62))) < 3.0, "MIDI: holding D4, C#4+20c comes out on D4 (cents off)", cents(steady(o), hzOf(62)));
        delete e;
    }
    // 10. Chords from a music track: over D major, F#4 -40c goes to F# (not to F or G of C major)
    {
        const size_t n = (size_t)(FS * 4);
        std::vector<float> mus(n);
        for (size_t i = 0; i < n; ++i) { double s = 0; for (int m : { 50, 54, 57, 62 }) s += std::sin(2 * M_PI * hzOf(m) * i / FS); mus[i] = (float)(0.08 * s); }
        const double f = hzOf(65.6);
        auto x = voice(FS, n, [f](double) { return f; });
        TuneEngine* e = make(FS, 1, scMajor); e->setParam(tFollow, (float)fChords);
        Run o = run(*e, x, x, &mus);
        const double p = pitch(o.L, (size_t)(3.0 * FS) + lat, (size_t)(3.6 * FS) + lat, FS);
        check(std::fabs(cents(p, hzOf(66))) < 4.0, "Chords: over D major, F#4-40c goes to F#4 (cents off)", cents(p, hzOf(66)));
        check((int)e->output(oChordRoot) == 2, "...chord root shown as D", e->output(oChordRoot));
        delete e;
    }
    // 11. Key Auto from the singing: an A minor tune
    {
        const int mel[] = { 69, 72, 76, 74, 72, 71, 69, 64, 69, 72, 71, 69, 76, 74, 72, 69 };
        const double noteLen = 0.5;
        const size_t n = (size_t)(FS * noteLen * 16);
        auto x = voice(FS, n, [&](double s) { int k = std::min(15, (int)(s / noteLen)); return hzOf(mel[k] + 0.15); });
        TuneEngine* e = make(FS, 0, scMinor);
        run(*e, x, x);
        check((int)e->output(oKey) == 21, "Key Auto from the voice: A minor tune found (key 21 = A minor)", e->output(oKey));
        delete e;
    }
    // 12. Key Auto from the music: G major chords
    {
        const size_t n = (size_t)(FS * 8);
        std::vector<float> mus(n);
        const int ch[4][3] = { {55, 59, 62}, {60, 64, 67}, {62, 66, 69}, {55, 59, 62} };   // G C D G
        for (size_t i = 0; i < n; ++i) { const int c = (int)(i / (2 * FS)) % 4; double s = 0; for (int m : ch[c]) s += std::sin(2 * M_PI * hzOf(m) * i / FS); mus[i] = (float)(0.08 * s); }
        auto x = voice(FS, n, [](double) { return hzOf(71.2); });
        TuneEngine* e = make(FS, 0, scMajor);
        run(*e, x, x, &mus);
        check((int)e->output(oKey) == 7, "Key Auto from the music: G major (key 7)", e->output(oKey));
        delete e;
    }
    // 13. Unvoiced sounds pass through untouched
    {
        std::mt19937 rng(3); std::uniform_real_distribution<float> ud(-0.1f, 0.1f);
        std::vector<float> x(N); for (float& v : x) v = ud(rng);
        TuneEngine* e = make(FS, 1, scMajor);
        Run o = run(*e, x, x);
        double err = 0; for (size_t i = lat + 4800; i < N; ++i) err = std::max(err, (double)std::fabs(o.L[i] - x[i - lat]));
        check(err < 1e-6, "noise (an S sound) passes through untouched", err);
        delete e;
    }
    // 14. Stereo kept: L and R at different levels stay that way
    {
        auto x = voice(FS, N, [](double) { return 449.8; });
        std::vector<float> r(x); for (float& v : r) v *= 0.5f;
        TuneEngine* e = make(FS, 1, scMajor);
        Run o = run(*e, x, r);
        const double d = rmsDb(o.L, FS, 1.8 * FS) - rmsDb(o.R, FS, 1.8 * FS);
        check(std::fabs(d - 6.02) < 0.2, "stereo: R stays 6 dB under L (dB)", d);
        delete e;
    }
    // 15. Other rates; silence
    for (double fs : { 44100.0, 96000.0 }) {
        const size_t n = (size_t)(fs * 2);
        auto x = voice(fs, n, [](double) { return 449.8; });
        TuneEngine* e = make(fs, 1, scMajor);
        Run o = run(*e, x, x);
        const size_t l = e->latency();
        const double p = pitch(o.L, (size_t)(1.0 * fs) + l, (size_t)(1.6 * fs) + l, fs);
        char what[80]; std::snprintf(what, sizeof what, "at %.1f kHz: A4+38c lands on A4 (cents off)", fs / 1000);
        check(std::fabs(cents(p, 440.0)) < 3.0, what, cents(p, 440.0));
        delete e;
    }
    {
        std::vector<float> z(N, 0.f);
        TuneEngine* e = make(FS, 0, scMajor);
        Run o = run(*e, z, z);
        double mx = 0; for (float v : o.L) mx = std::max(mx, (double)std::fabs(v));
        check(mx == 0.0, "silence in, silence out", mx);
        delete e;
    }
    if (failures) std::printf("%d FAILED\n", failures); else std::printf("ALL PASSED (0 failures)\n");
    return failures ? 1 : 0;
}
