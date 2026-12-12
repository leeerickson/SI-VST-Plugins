// Offline tests for Room EQ: simulated speakers in a simulated room, measured with sweeps
// through the real engine, corrected, and measured again through the correction.
#include "../common/RoomEqDSP.hpp"
#include "../common/RoomWorker.hpp"
#include "../common/MicCal.hpp"
#include "../common/EqApoExport.hpp"
#include <sstream>
#include <clocale>
#include <string>
#include <cstdio>
#include <vector>
#include <complex>
#include <chrono>

using namespace afx;
using sweep::kGridN; using sweep::gridFreq;
namespace rf = afx::roomfit;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-62s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}

// One speaker + the room, as heard at the mic: speaker voicing and a room mode (minimum-phase
// filters), then the direct sound and wall reflections (delays), then optional distortion.
struct Path {
    Biquad mode, voice, lo, hi;
    struct Tap { int d; float g; };
    std::vector<Tap> taps;
    std::vector<float> line = std::vector<float>(8192, 0.f);
    int pos = 0;
    float gain = 0.3f, cubic = 0.f;
    Path(double modeHz, double modeQ, double modeDb, int direct, float refl, int reflDelay) {
        mode.peaking(FS, modeHz, modeQ, modeDb);
        voice.peaking(FS, 3000, 1.0, -3.0);
        lo.highpass(FS, 32, 0.7);
        hi.lowpass(FS, 16000, 0.7);
        taps.push_back({ direct, 1.f });
        taps.push_back({ direct + reflDelay, refl });   // a strong wall reflection: cancels at odd multiples of 1/(2*delay)
        taps.push_back({ direct + 600, 0.25f });        // a later, weaker one
    }
    float process(float x) {
        if (cubic > 0) x = x + cubic * x * x * x;
        float y = hi.process(lo.process(voice.process(mode.process(x)))) * gain;
        line[pos] = y;
        float out = 0;
        for (const Tap& t : taps) out += t.g * line[(pos - t.d + 8192) % 8192];
        pos = (pos + 1) % 8192;
        return out;
    }
    // the true response at f (what an ideal measurement with no windowing would show)
    double trueDb(double f) const {
        const double w = 2 * M_PI * f / FS;
        std::complex<double> s(0, 0);
        for (const Tap& t : taps) s += (double)t.g * std::polar(1.0, -w * t.d);
        return 20 * std::log10(std::abs(s) * gain * mode.magnitudeAt(FS, f) * voice.magnitudeAt(FS, f) * lo.magnitudeAt(FS, f) * hi.magnitudeAt(FS, f));
    }
};

struct Room {
    Path L, R;
    float noise = 1e-4f;   // about -80 dBFS at the mic
    uint32_t s = 7;
    float micErrDb = 0;    // a hot mic around 10 kHz
    Biquad micErr;
    int latency = 300;     // the host's own delay on top of one block
    std::vector<float> lat = std::vector<float>(4096, 0.f); int lp = 0;
    Room() : L(45, 8, 9, 400, 0.7f, 134), R(52, 7, 8, 424, 0.7f, 134) {}   // right speaker 24 samples (0.5 ms) farther
    float process(float outL, float outR) {
        float m = L.process(outL) + R.process(outR);
        if (micErrDb != 0) m = micErr.process(m);
        s = s * 1664525u + 1013904223u;
        m += ((s >> 9) / 4194304.f - 1.f) * noise * 1.732f;
        lat[lp] = m; const float d = lat[(lp - latency + 4096) % 4096]; lp = (lp + 1) % 4096;
        return d;
    }
};

// A whole measurement: the engine's output goes through the room into the sidechain one block late, like a DAW
static sweep::Result runMeasure(RoomEqEngine& e, Room& room, bool verify = false) {
    const uint32_t which = verify ? rVerify : rMeasure;
    e.setParam(which, 0.f); e.setParam(which, 1.f);
    const uint32_t blk = 256;
    std::vector<float> z(blk, 0.f), sc(blk, 0.f), oL(blk), oR(blk), pL(blk, 0.f), pR(blk, 0.f);
    for (int guard = 0; guard < 200000 && e.status == kStatusMeasuring; ++guard) {
        for (uint32_t i = 0; i < blk; ++i) sc[i] = room.process(pL[i], pR[i]);
        e.process(z.data(), z.data(), sc.data(), nullptr, oL.data(), oR.data(), blk);
        pL = oL; pR = oR;
    }
    e.analyse();
    e.setParam(which, 0.f);
    sweep::Result r; e.latest(r);
    return r;
}

// truth averaged over a grid cell, like the measurement
static double cellTrue(const Path& p, double f) {
    double s = 0; const int n = 9;
    for (int j = 0; j < n; ++j) s += std::pow(10.0, p.trueDb(f * std::pow(2.0, (j - 4) / (48.0 * 4.5))) / 10.0);
    return 10 * std::log10(s / n);
}

int main() {
    // ---------------------------------------------------------------- the sweep itself
    {
        sweep::Spec s = sweep::makeSpec(FS, 5.0, -20.f);
        double ms = 0; float pk = 0;
        for (uint32_t n = 0; n < s.sweepLen; ++n) { const float v = sweep::sweepSample(s, n); ms += v * v; pk = std::max(pk, std::fabs(v)); }
        const double rmsDb = 10 * std::log10(ms / s.sweepLen);
        check(std::fabs(rmsDb - -20.0) < 0.3, "Sweep RMS matches the test level (dBFS)", rmsDb);
        check(std::fabs(sweep::sweepSample(s, 0)) < 1e-6 && std::fabs(sweep::sweepSample(s, s.sweepLen - 1)) < 0.01f, "Sweep starts and ends silently (1 = ok)", 1);
        check(s.totalLen() == s.preLen + 2 * (s.sweepLen + s.gapLen), "Sequence: silence, left, gap, right, gap (1 = ok)", 1);
    }

    // ---------------------------------------------------------------- measurement accuracy
    Room room;
    RoomEqEngine e; e.setSampleRate(FS);
    sweep::Result r = runMeasure(e, room);
    check(e.status == kStatusDone && r.problem == sweep::kOk, "Measurement completes (status 2)", (double)e.status);
    for (int c = 0; c < 2; ++c) {
        const Path& p = c ? room.R : room.L;
        double off = 0; int n = 0;   // the level reference is arbitrary (host gain), so compare shapes
        for (int i = 0; i < kGridN; ++i) if (gridFreq(i) >= 100 && gridFreq(i) <= 300) { off += r.ch[c].db[i] - cellTrue(p, gridFreq(i)); ++n; }
        off /= n;
        double worst = 0;
        for (int i = 0; i < kGridN; ++i) {
            const double f = gridFreq(i);
            if (f < 25 || f > 300) continue;
            const double t = cellTrue(p, f);
            if (t < -40) continue;   // inside the reflection's cancellation the true value is unbounded
            worst = std::max(worst, std::fabs(r.ch[c].db[i] - off - t));
        }
        check(worst < 0.75, c ? "Right: bass response within 0.75 dB of the truth, 25-300 Hz" : "Left: bass response within 0.75 dB of the truth, 25-300 Hz", worst);
    }
    {
        const double d = r.ch[1].arrivalMs - r.ch[0].arrivalMs;
        check(std::fabs(d - 0.5) < 0.03, "Right speaker arrives 0.5 ms later (ms)", d);
        check(r.ch[0].polarity == r.ch[1].polarity, "Both speakers the same polarity (1 = ok)", 1);
        check(r.ch[0].snrDb > 40 && r.ch[0].snrBassDb > 40, "Noise margin reported (dB, left)", r.ch[0].snrDb);
        check(r.ch[0].thdPct < 0.5f, "Clean speakers: distortion under 0.5% (%)", r.ch[0].thdPct);
    }

    // repeatability: a second measurement lands on the first
    {
        sweep::Result r2 = runMeasure(e, room);
        double worst = 0;
        for (int i = 0; i < kGridN; ++i) if (gridFreq(i) >= 25 && gridFreq(i) <= 16000) worst = std::max(worst, (double)std::fabs(r2.ch[0].db[i] - r.ch[0].db[i]));
        check(worst < 0.3, "Repeat measurement matches (max dB difference, 25 Hz-16 kHz)", worst);
    }

    // ---------------------------------------------------------------- problems it should notice
    {
        Room inv; inv.R.taps[0].g = -1.f; inv.R.taps[1].g = -0.7f; inv.R.taps[2].g = -0.25f;
        RoomEqEngine e2; e2.setSampleRate(FS);
        sweep::Result ri = runMeasure(e2, inv);
        check(ri.ch[0].polarity != ri.ch[1].polarity, "Speaker wired backwards is noticed (1 = ok)", 1);
    }
    {
        Room noisy; noisy.noise = 0.02f;
        RoomEqEngine e2; e2.setSampleRate(FS);
        sweep::Result rn = runMeasure(e2, noisy);
        check(std::min(rn.ch[0].snrDb, rn.ch[0].snrBassDb) < 25, "Noisy room: low noise margin reported (dB)", std::min(rn.ch[0].snrDb, rn.ch[0].snrBassDb));
    }
    {
        Room dist; dist.L.cubic = 40.f; dist.R.cubic = 40.f;
        RoomEqEngine e2; e2.setSampleRate(FS);
        sweep::Result rd = runMeasure(e2, dist);
        check(rd.ch[0].thdPct > 3.f, "Distorting speakers: distortion measured (%)", rd.ch[0].thdPct);
        // and the response is still read correctly (the harmonics land before it); the distortion
        // also raises the overall level a little, so compare shapes
        double off = 0; int n = 0;
        for (int i = 0; i < kGridN; ++i) if (gridFreq(i) >= 60 && gridFreq(i) <= 2000) { off += rd.ch[0].db[i] - r.ch[0].db[i]; ++n; }
        off /= n;
        double worst = 0;
        for (int i = 0; i < kGridN; ++i) if (gridFreq(i) >= 60 && gridFreq(i) <= 2000) worst = std::max(worst, std::fabs(rd.ch[0].db[i] - r.ch[0].db[i] - off));
        check(worst < 1.5, "...and the response is barely affected (max dB, 60 Hz-2 kHz)", worst);
    }
    {
        Room loud; loud.L.gain = loud.R.gain = 30.f;
        RoomEqEngine e2; e2.setSampleRate(FS);
        runMeasure(e2, loud);
        check(e2.status == kStatusTooLoud, "Mic clipping -> 'too loud' (status 5)", (double)e2.status);
        Room quiet; quiet.L.gain = quiet.R.gain = 1e-5f; quiet.noise = 1e-6f;
        RoomEqEngine e3; e3.setSampleRate(FS);
        runMeasure(e3, quiet);
        check(e3.status == kStatusNoMic, "Nothing heard -> 'too quiet' (status 3)", (double)e3.status);
    }

    // ---------------------------------------------------------------- mic calibration
    {
        Biquad micErr; micErr.peaking(FS, 10000, 0.8, 5.0);
        std::string txt = "\"Sens Factor =-19.59dB, SERNO: 1880171\"\n";
        for (int i = 0; i <= 300; ++i) {
            const double f = 10.0 * std::pow(2000.0, i / 300.0);
            char line[64]; std::snprintf(line, sizeof line, "%.4f %.4f 15.33\n", f, 20 * std::log10(micErr.magnitudeAt(FS, f)));
            txt += line;
        }
        const auto pts = miccal::parse(txt);
        float cal[kGridN];
        const bool ok = miccal::toGrid(pts, cal);
        const int i10k = (int)std::lround(sweep::gridPos(10000));
        check(ok && pts.size() == 301, "Cal file parsed (points)", (double)pts.size());
        check(std::fabs(cal[i10k] - 5.0) < 0.15, "Cal grid value at 10 kHz (dB)", cal[i10k]);
        std::string name; float back[kGridN] = {};
        check(miccal::decode(miccal::encode("1880171.txt", cal).c_str(), name, back) && name == "1880171.txt" && std::fabs(back[i10k] - cal[i10k]) < 0.001,
              "Cal state round-trips", back[i10k]);
        float old[kGridN];
        check(miccal::decode("old.txt|0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,2,2,1,0", name, old) && old[i10k] > 1.5f,
              "Older 32-band cal state still loads (dB at 10 kHz)", old[i10k]);

        Room hot; hot.micErrDb = 5; hot.micErr = micErr;
        RoomEqEngine a; a.setSampleRate(FS);
        RoomEqEngine b; b.setSampleRate(FS); b.setMicCal(cal);
        sweep::Result ra = runMeasure(a, hot), rb = runMeasure(b, hot);
        const double d = ra.ch[0].db[i10k] - rb.ch[0].db[i10k];
        check(std::fabs(d - 5.0) < 0.2, "Cal removes the mic's own +5 dB at 10 kHz (dB)", d);
    }

    // ---------------------------------------------------------------- the correction
    rf::Settings st; st.lowLimit = 30; st.highLimit = 14000; st.target = rf::kTargetNatural;
    std::vector<rf::Spot> spots { rf::spotFrom(r) };
    // two more spots: the mic a little to each side moves the reflection's cancellation
    for (int k = 0; k < 2; ++k) {
        Room moved; for (Path* p : { &moved.L, &moved.R }) p->taps[1].d += (k ? 12 : -12);
        RoomEqEngine e2; e2.setSampleRate(FS);
        spots.push_back(rf::spotFrom(runMeasure(e2, moved)));
    }
    rf::Analysis an = rf::analyse(spots, st);
    rf::Fit F = rf::fit(an, spots, st);
    {
        float before[2][kGridN], after[2][kGridN];
        std::memcpy(before, an.room, sizeof(before));
        rf::levelToTarget(an, before);
        rf::predicted(an, F, after);
        double devB = 0, devA = 0;
        for (int c = 0; c < 2; ++c) {
            devB = std::max(devB, (double)rf::deviation(an, before[c], c, 30, 14000));
            devA = std::max(devA, (double)rf::deviation(an, after[c], c, 30, 14000));
        }
        check(devB > 5.0, "Room is lumpy before (max dev dB, 30 Hz-14 kHz)", devB);
        check(devA < 2.0, "Harsh room, 3 spots: predicted (max dev dB, 30 Hz-14 kHz)", devA);
        check(F.n[0] > 2 && F.n[0] <= rf::kMaxFilters && F.n[1] > 2, "Each speaker gets its own filters (left count)", F.n[0]);
        bool sharpHigh = false;
        for (int c = 0; c < 2; ++c) for (int k = 0; k < F.n[c]; ++k) if (F.pk[c][k].f > 1000 && F.pk[c][k].q > 2.01f) sharpHigh = true;
        check(!sharpHigh, "Above 1 kHz only broad filters (Q <= 2) (1 = ok)", sharpHigh ? 0 : 1);
        double sharpBoost = 0;
        for (int c = 0; c < 2; ++c) for (int k = 0; k < F.n[c]; ++k) if (F.pk[c][k].g > 0) sharpBoost = std::max(sharpBoost, (double)F.pk[c][k].q);
        check(sharpBoost <= 4.001, "Boosts stay broad (highest boost Q)", sharpBoost);
        double maxB = 0;
        for (int c = 0; c < 2; ++c) for (int i = 0; i < kGridN; ++i) if (gridFreq(i) > 30) maxB = std::max(maxB, rf::fitDb(F, c, gridFreq(i)));
        check(maxB <= st.maxBoost + 0.6, "Boost stays within Max Boost (max dB)", maxB);
        // the reflection's cancellation near 179 Hz is left alone, not boosted
        bool found = false;
        for (const rf::Skipped& s : an.skipped) if (s.f > 140 && s.f < 230) found = true;
        double boostAt = -99;
        for (int c = 0; c < 2; ++c) for (double f = 160; f <= 200; f *= 1.01) boostAt = std::max(boostAt, rf::fitDb(F, c, f) - F.trimDb[c]);
        check(found, "Cancellation near 179 Hz detected and left alone (1 = ok)", found ? 1 : 0);
        check(boostAt < 1.0, "...no boost into it (max dB, 160-200 Hz)", boostAt);
        check(std::fabs(F.delayMs[0] - 0.5) < 0.03 && F.delayMs[1] == 0.f, "Left speaker delayed 0.5 ms to line up with the right (ms)", F.delayMs[0]);
        rf::Settings noAlign = st; noAlign.align = false;
        check(rf::fit(an, spots, noAlign).delayMs[0] == 0.f, "Align off: no delay (1 = ok)", 1);
    }

    // ---------------------------------------------------------------- Check result: measured through the correction
    {
        e.setFit(F);
        sweep::Result v = runMeasure(e, room, true);
        check(v.verify && v.problem == sweep::kOk, "Check result runs through the correction (1 = ok)", v.verify ? 1 : 0);
        float lv[2][kGridN];
        rf::levelVerify(an, rf::spotFrom(v), lv);
        // what the correction should give at this seat: this spot's own response + the correction
        float expect[2][kGridN];
        // (the measurement averages each 1/24-octave cell, so average the correction over the cell too)
        auto cellFit = [&](int c, double f) {
            double s = 0; for (int j = -4; j <= 4; ++j) s += std::pow(10.0, rf::fitDb(F, c, f * std::pow(2.0, j / (48.0 * 4.5))) / 10.0);
            return 10 * std::log10(s / 9);
        };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < kGridN; ++i) expect[c][i] = spots[0].db[c][i] + (float)cellFit(c, gridFreq(i));
        rf::levelToTarget(an, expect);
        double worst = 0;
        for (int c = 0; c < 2; ++c) {
            float wide[kGridN]; rf::smoothFixed(expect[c], wide, 1.0 / 3);
            for (int i = 0; i < kGridN; ++i)   // (inside a deep cancellation the exact depth isn't meaningful)
                if (gridFreq(i) >= 30 && gridFreq(i) <= 14000 && wide[i] - expect[c][i] < 6.f) {
                    const double d = std::fabs(lv[c][i] - expect[c][i]);
                    worst = std::max(worst, d);
                }
        }
        check(worst < 0.5, "Check result = seat response + correction (max dB, 30 Hz-14 kHz)", worst);
        double dev = 0;
        for (int c = 0; c < 2; ++c) dev = std::max(dev, (double)rf::deviation(an, lv[c], c, 30, 14000));
        check(dev < 3.0, "Harsh room (70% wall reflection): one check spot, at the seat (max dev dB)", dev);
        // checking from the same spots that were measured averages that seat's ripple out
        std::vector<rf::Spot> checks { rf::spotFrom(v) };
        for (int k = 0; k < 2; ++k) {
            Room moved; for (Path* p : { &moved.L, &moved.R }) p->taps[1].d += (k ? 12 : -12);
            RoomEqEngine e2; e2.setSampleRate(FS); e2.setFit(F);
            checks.push_back(rf::spotFrom(runMeasure(e2, moved, true)));
        }
        rf::levelVerify(an, rf::averageSpots(checks), lv);
        dev = 0;
        for (int c = 0; c < 2; ++c) dev = std::max(dev, (double)rf::deviation(an, lv[c], c, 30, 14000));
        check(dev < 2.0, "Harsh room: checked from the 3 measured spots (max dev dB)", dev);
        const double d = v.ch[1].arrivalMs - v.ch[0].arrivalMs;
        check(std::fabs(d) < 0.03, "Measured after: both speakers arrive together (ms)", d);
    }

    // ---------------------------------------------------------------- a more typical room, start to finish
    {
        auto mk = [](int shift) { Room rm; for (Path* p : { &rm.L, &rm.R }) { p->taps[1].g = 0.4f; p->taps[1].d += shift; } return rm; };
        std::vector<rf::Spot> sp;
        for (int shift : { 0, -12, 12, -24, 24 }) { Room rm = mk(shift); RoomEqEngine e2; e2.setSampleRate(FS); sp.push_back(rf::spotFrom(runMeasure(e2, rm))); }
        rf::Analysis a2 = rf::analyse(sp, st);
        rf::Fit F2 = rf::fit(a2, sp, st);
        float pr[2][kGridN]; rf::predicted(a2, F2, pr);
        double devP = std::max(rf::deviation(a2, pr[0], 0, 30, 14000), rf::deviation(a2, pr[1], 1, 30, 14000));
        std::vector<rf::Spot> checks;
        for (int shift : { 0, -12, 12, -24, 24 }) { Room rm = mk(shift); RoomEqEngine e2; e2.setSampleRate(FS); e2.setFit(F2); checks.push_back(rf::spotFrom(runMeasure(e2, rm, true))); }
        float lv[2][kGridN]; rf::levelVerify(a2, rf::averageSpots(checks), lv);
        double devM = std::max(rf::deviation(a2, lv[0], 0, 30, 14000), rf::deviation(a2, lv[1], 1, 30, 14000));
        check(devP < 1.1, "Typical room, 5 spots: predicted (max dev dB, 30 Hz-14 kHz)", devP);
        check(devM < 1.1, "Typical room, 5 spots: measured after, 5 check spots (max dev dB)", devM);
    }

    // ---------------------------------------------------------------- the audio path
    {
        RoomEqEngine p; p.setSampleRate(FS);
        const uint32_t n = 4096;
        std::vector<float> L(n), R(n), oL(n), oR(n);
        for (uint32_t i = 0; i < n; ++i) { L[i] = std::sin(i * 0.01f) * 0.5f; R[i] = std::cos(i * 0.013f) * 0.5f; }
        p.process(L.data(), R.data(), nullptr, nullptr, oL.data(), oR.data(), n);
        double d = 0; for (uint32_t i = 0; i < n; ++i) d = std::max(d, (double)std::fabs(oL[i] - L[i]) + std::fabs(oR[i] - R[i]));
        check(d < 1e-6, "No correction = transparent (max diff)", d);

        // a new correction crossfades in: no step in the output
        p.setFit(F);
        std::vector<float> c(n, 0.25f), co(n), cr(n);
        p.process(c.data(), c.data(), nullptr, nullptr, co.data(), cr.data(), n);
        double jump = 0; for (uint32_t i = 1; i < n; ++i) jump = std::max(jump, (double)std::fabs(co[i] - co[i - 1]));
        check(jump < 0.01, "New correction fades in without a click (max step)", jump);

        // the correction the audio applies matches the fit
        double worst = 0;
        for (int i = 0; i < kGridN; i += 4) worst = std::max(worst, std::fabs(p.correctionDb(0, gridFreq(i)) - rf::fitDb(F, 0, gridFreq(i))));
        check(worst < 1e-6, "Engine applies the fitted filters (max dB)", worst);

        p.setParam(rEqOn, 0.f);
        p.process(L.data(), R.data(), nullptr, nullptr, oL.data(), oR.data(), n);
        d = 0; for (uint32_t i = 0; i < n; ++i) d = std::max(d, (double)std::fabs(oL[i] - L[i]));
        check(d < 1e-6, "Correction off = transparent (max diff)", d);
    }

    // the worker thread picks finished recordings up by itself
    {
        RoomEqEngine w; w.setSampleRate(FS); w.setParam(rMeasureTime, 3.f);
        RoomWorker worker(&w);
        Room rm;
        w.setParam(rMeasure, 1.f);
        const uint32_t blk = 256;
        std::vector<float> z(blk, 0.f), sc(blk), oL(blk), oR(blk), pL(blk, 0.f), pR(blk, 0.f);
        while (w.status == kStatusMeasuring) {
            for (uint32_t i = 0; i < blk; ++i) sc[i] = rm.process(pL[i], pR[i]);
            w.process(z.data(), z.data(), sc.data(), nullptr, oL.data(), oR.data(), blk);
            pL = oL; pR = oR;
        }
        for (int t = 0; t < 300 && w.status == kStatusAnalysing; ++t) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        check(w.status == kStatusDone && w.resultSerial() == 1, "Worker thread analyses the recording (status)", (double)w.status);
    }

    // ---------------------------------------------------------------- saved data
    {
        auto back = rf::decodeSpots(rf::encodeSpots(spots).c_str());
        double err = back.size() == spots.size() ? 0 : 99;
        for (size_t k = 0; k < back.size(); ++k) for (int c = 0; c < 2; ++c) for (int i = 0; i < kGridN; ++i)
            err = std::max(err, (double)std::fabs(back[k].db[c][i] - spots[k].db[c][i]));
        check(err <= 0.051, "Saved spots round-trip (max dB error)", err);
        rf::Fit G;
        const bool ok = rf::decodeFit(rf::encodeFit(F).c_str(), G);
        double fe = ok && G.n[0] == F.n[0] && G.n[1] == F.n[1] ? 0 : 99;
        for (int c = 0; c < 2; ++c) for (int k = 0; k < G.n[c]; ++k) fe = std::max(fe, (double)std::fabs(G.pk[c][k].g - F.pk[c][k].g));
        check(fe < 1e-4 && std::fabs(G.delayMs[0] - F.delayMs[0]) < 1e-4, "Saved correction round-trips (max dB error)", fe);
        rf::Fit H;
        check(rf::decodeSpots("").empty() && rf::decodeSpots("1|1,2").empty() && !rf::decodeFit("junk", H) && H.empty(), "Bad saved data is ignored (1 = ok)", 1);
    }

    // ---------------------------------------------------------------- Equalizer APO export
    {
        float g[kRoomBands] = {}; g[12] = 1.5f; g[20] = -2.0f;
        std::setlocale(LC_NUMERIC, "de_DE.UTF-8");   // a comma-decimal host must not change the file
        const std::string cfg = eqapo::makeConfig(g, F, true, 80.f, -1.f, "UMM-6 123456.txt");
        std::setlocale(LC_NUMERIC, "C");
        std::istringstream in(cfg); std::string line;
        double preamp = 99; bool commas = false, delayL = false; int section = -1;
        rf::Fit back; float trims[2] = {0, 0}; std::vector<rf::Peq> both;
        while (std::getline(in, line)) {
            if (line.find(',') != std::string::npos && line[0] != '#') commas = true;
            if (line == "Channel: L") section = 0; else if (line == "Channel: R") section = 1; else if (line == "Channel: all") section = 2;
            if (line.rfind("Preamp:", 0) == 0) { const double v = std::atof(line.c_str() + 7); if (section < 0) preamp = v; else if (section < 2) trims[section] = (float)v; }
            if (line.rfind("Delay:", 0) == 0 && section == 0) delayL = std::fabs(std::atof(line.c_str() + 6) - F.delayMs[0]) < 0.001;
            if (line.rfind("Filter", 0) == 0) {
                rf::Peq q; double fc, gn, qq;
                std::sscanf(line.c_str() + line.find("Fc"), "Fc %lf Hz Gain %lf dB Q %lf", &fc, &gn, &qq);
                q.f = (float)fc; q.g = (float)gn; q.q = (float)qq;
                if (section < 2) back.pk[section][back.n[section]++] = q; else both.push_back(q);
            }
        }
        check(!commas, "APO export uses '.' decimals (1 = ok)", commas ? 0 : 1);
        check(delayL, "APO export carries the left speaker's delay (1 = ok)", delayL ? 1 : 0);
        double worst = 0;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kGridN; i += 2) {
                const double f = gridFreq(i);
                double v = trims[c];
                for (int k = 0; k < back.n[c]; ++k) v += rf::peqDb(back.pk[c][k], f);
                for (const rf::Peq& q : both) v += rf::peqDb(q, f);
                worst = std::max(worst, std::fabs(v - eqapo::totalDb(g, F, c, f, 0.8)));
            }
        check(worst < 0.25, "APO curves match the plugin per speaker at 80% (max dB error)", worst);
        const double pk = eqapo::peakBoostDb(g, F, 0.8);
        check(std::fabs(preamp - (-1.0 - pk)) < 0.06, "APO preamp = trim minus the highest boost (dB)", preamp);
        check(eqapo::fmt(-0.04, 1) == "0.0" && eqapo::fmt(-2.25, 1) == "-2.3" && eqapo::fmt(80.6, 1) == "80.6", "APO number formatting (1 = ok)", 1);
    }

    // ---------------------------------------------------------------- target curves
    {
        const double lowMinusMid = rf::targetDb(rf::kTargetNatural, 60) - rf::targetDb(rf::kTargetNatural, 1000);
        const double highMinusMid = rf::targetDb(rf::kTargetNatural, 12800) - rf::targetDb(rf::kTargetNatural, 1000);
        check(lowMinusMid > 1.0 && lowMinusMid < 3.0, "Natural target: 60 Hz above mids (dB)", lowMinusMid);
        check(highMinusMid < -2.0 && highMinusMid > -4.5, "Natural target: 12.8k below mids (dB)", highMinusMid);
        check(rf::targetDb(rf::kTargetWarm, 60) > rf::targetDb(rf::kTargetNatural, 60), "Warm has more bass than Natural (1 = ok)", 1);
        const double shelf = rf::targetDb(rf::kTargetFlat, 30, 6) - rf::targetDb(rf::kTargetFlat, 1000, 6);
        check(shelf > 5.0 && rf::targetDb(rf::kTargetFlat, 400, 6) < 0.3, "Extra bass shelf: +6 dB at 30 Hz, gone by 400 Hz (dB)", shelf);
    }

    // ---------------------------------------------------------------- calibration file formats
    {
        auto parsedOk = [](const std::string& txt, double f, double expectDb) {
            const auto pts = miccal::parse(txt);
            if (pts.size() < 3) return false;
            return std::fabs(miccal::at(pts, f) - expectDb) < 0.01;
        };
        const std::string minidsp = "\"Sens Factor =-1.379dB, SESNO: 7012345\"\n20.000\t-0.53\n1000.0\t0.00\n10000.0\t1.25\n20000.0\t2.10\n";
        const std::string rew = "* REW cal file\n* comment line\n20 -0.5\n1000 0\n10000 1.25\n";
        const std::string frd = "; frd export\n20.0 -0.5 12.0\n1000.0 0.0 3.0\n10000.0 1.25 -40.0\n";
        const std::string csv = "Frequency,Gain\n20,-0.5\n1000,0\n10000,1.25\n";
        const std::string german = "20;-0,5\n1000;0,0\n10000;1,25\n";
        const std::string germanTab = "20\t-0,5\n1000\t0\n10000\t1,25\n";
        const std::string commaSpace = "20, -0.5\n1000, 0\n10000, 1.25\n";
        check(parsedOk(minidsp, 10000, 1.25), "Cal: miniDSP UMIK file", 1);
        check(parsedOk(rew, 10000, 1.25), "Cal: REW file with * comments", 1);
        check(parsedOk(frd, 10000, 1.25), "Cal: .frd with phase column", 1);
        check(parsedOk(csv, 10000, 1.25), "Cal: CSV with a header row", 1);
        check(parsedOk(german, 10000, 1.25), "Cal: decimal commas with semicolons", 1);
        check(parsedOk(germanTab, 10000, 1.25), "Cal: decimal commas with tabs", 1);
        check(parsedOk(commaSpace, 10000, 1.25), "Cal: 'freq, dB' with a space after the comma", 1);
    }

    // ---------------------------------------------------------------- Bass decay (room modes)
    {
        // the simulated modes are resonant filters: their true ringing time comes from their poles
        auto trueT60 = [](const Biquad& b) { return 6.907755 / (-0.5 * std::log(b.a2) * FS); };
        Room room;
        RoomEqEngine e; e.setSampleRate(FS);
        std::vector<rf::Spot> spots;
        for (int k = 0; k < 3; ++k) spots.push_back(rf::spotFrom(runMeasure(e, room)));
        for (int c = 0; c < 2; ++c) {
            const Path& p = c ? room.R : room.L;
            const double fTrue = c ? 52 : 45, tTrue = trueT60(p.mode);
            double bestF = 1e9, t = 0;
            for (int k = 0; k < spots[0].nModes[c]; ++k)
                if (std::fabs(spots[0].modes[c][k].f - fTrue) < std::fabs(bestF - fTrue)) { bestF = spots[0].modes[c][k].f; t = spots[0].modes[c][k].t60; }
            check(std::fabs(bestF - fTrue) < 0.6, c ? "Right: room mode found at 52 Hz (Hz)" : "Left: room mode found at 45 Hz (Hz)", bestF);
            check(std::fabs(t / tTrue - 1) < 0.1, c ? "Right: its ringing time within 10% of the truth (s)" : "Left: its ringing time within 10% of the truth (s)", t);
        }
        rf::Settings st; st.lowLimit = 25; st.maxCut = 18; st.decay = 1.f;
        rf::Analysis a = rf::analyse(spots, st);
        check(a.modeData && a.decay.size() == 2, "Bass decay treats one mode per speaker (count)", (double)a.decay.size());
        for (const rf::DecayFix& d : a.decay)
            check(d.after < d.before * 0.6 && d.after >= rf::kDecayFloor - 1e-3, "...shortening its ringing to at least 0.2 s (s)", d.after);
        rf::Fit F = rf::fit(a, spots, st);
        rf::Fit G; rf::decodeFit(rf::encodeFit(F).c_str(), G);   // through the saved form, as the plugin gets it

        // the impulse response through the saved correction and the room, and how long each mode rings in it
        for (int c = 0; c < 2; ++c) {
            Room fresh; Path& p = c ? fresh.R : fresh.L;
            Biquad fl[rf::kMaxFilters];
            for (int k = 0; k < G.n[c]; ++k) fl[k].peaking(FS, G.pk[c][k].f, G.pk[c][k].q, G.pk[c][k].g);
            const long N = (long)(1.6 * FS);
            std::vector<double> raw(N), cor(N);
            Room fresh2; Path& p2 = c ? fresh2.R : fresh2.L;
            for (long n = 0; n < N; ++n) {
                float x = n == 0 ? 1.f : 0.f;
                raw[n] = p2.process(x);
                for (int k = 0; k < G.n[c]; ++k) x = fl[k].process(x);
                cor[n] = p.process(x);
            }
            const double fTrue = c ? 52 : 45;
            const double before = sweep::detail::decayAt(raw, 0, N, FS, fTrue), after = sweep::detail::decayAt(cor, 0, N, FS, fTrue);
            char what[96];
            std::snprintf(what, sizeof what, "%s: %.0f Hz rang %.2f s, now (s)", c ? "Right" : "Left", fTrue, before);
            check(before > 0.4 && after > 0 && after < 0.55 * before && after < 0.32, what, after);
        }

        // the steady-state response is still corrected as well as without Bass decay
        rf::Settings s0 = st; s0.decay = 0;
        rf::Analysis a0 = rf::analyse(spots, s0); rf::Fit F0 = rf::fit(a0, spots, s0);
        check(a0.decay.empty(), "Bass decay 0%: no decay filters (1 = ok)", a0.decay.empty() ? 1 : 0);
        float p1[2][kGridN], p0[2][kGridN];
        rf::predicted(a, F, p1); rf::predicted(a0, F0, p0);
        double d1 = 0, d0 = 0;
        for (int c = 0; c < 2; ++c) { d1 = std::max(d1, (double)rf::deviation(a, p1[c], c, 25, 16000)); d0 = std::max(d0, (double)rf::deviation(a0, p0[c], c, 25, 16000)); }
        std::printf("       (predicted deviation without Bass decay: %.2f dB)\n", d0);
        check(d1 < d0 + 0.5, "...and the predicted response stays as flat (dB, with decay)", d1);

        // saved measurements keep their modes; older saved measurements (no modes) still load
        const std::vector<rf::Spot> back = rf::decodeSpots(rf::encodeSpots(spots).c_str());
        bool same = back.size() == spots.size();
        for (size_t k = 0; same && k < back.size(); ++k) for (int c = 0; c < 2; ++c) {
            same = same && back[k].nModes[c] == spots[k].nModes[c];
            for (int m = 0; same && m < back[k].nModes[c]; ++m) same = std::fabs(back[k].modes[c][m].f - spots[k].modes[c][m].f) < 0.01f && std::fabs(back[k].modes[c][m].t60 - spots[k].modes[c][m].t60) < 0.001f;
        }
        check(same, "Saved measurements round-trip with their modes (1 = ok)", same ? 1 : 0);
        std::string old = rf::encodeSpots(spots);
        old[0] = '2'; old = old.substr(0, old.find(';'));   // one spot in the old format
        const std::vector<rf::Spot> o = rf::decodeSpots(old.c_str());
        check(o.size() == 1 && o[0].nModes[0] == 0 && rf::analyse(o, st).decay.empty(), "Older measurements load, without Bass decay (1 = ok)", o.size() == 1 ? 1 : 0);

        // a room with no ringing modes gets no decay filters
        Room dead; dead.L.mode.peaking(FS, 45, 1.0, 0.0); dead.R.mode.peaking(FS, 52, 1.0, 0.0);
        RoomEqEngine e2; e2.setSampleRate(FS);
        std::vector<rf::Spot> ds { rf::spotFrom(runMeasure(e2, dead)) };
        check(rf::analyse(ds, st).decay.empty(), "No ringing modes: no decay filters (count)", (double)rf::analyse(ds, st).decay.size());
    }

    // ---------------------------------------------------------------- Surround Wrap
    {
        namespace W = afx::wrap;
        auto resp = [](const std::vector<float>& h, double f) { std::complex<double> F(0, 0); const double wn = 2 * M_PI * f / FS; for (size_t n = 0; n < h.size(); ++n) F += (double)h[n] * std::polar(1.0, -wn * n); return F; };
        // with the head model the filters were made for, the ears get what each virtual pair should give them
        for (int part = 0; part < W::kParts; ++part) {
            std::vector<float> hs, hd; W::design(FS, 30, 0, part, hs, hd);
            int good = 0, all = 0;
            for (double f = 400; f <= 6000; f *= 1.03) {
                const auto S = resp(hs, f), D = resp(hd, f);
                std::complex<double> eL, eR, tS, tD; W::ears(f, 30, S + D, S - D, eL, eR);
                W::target(FS, part, f, tS, tD);
                const auto d = std::polar(1.0, -2 * M_PI * f / FS * W::kModelDelayMs * 0.001 * FS);
                const double err = 20 * std::log10(std::max(std::abs(eL - (tS + tD) * d) / std::abs((tS + tD) * d), std::abs(eR - (tS - tD) * d) / std::abs((tS - tD) * d)));
                ++all; if (err < -15) ++good;
            }
            // the rest is where the +6 dB cap holds the speakers back
            static const char* nm[3] = { "Wrap, beside: ears within -15 dB of the virtual speakers (% of 400 Hz-6 kHz)", "Wrap, behind: ears within -15 dB of the virtual speakers (% of 400 Hz-6 kHz)", "Wrap, above: ears within -15 dB of the virtual speakers (% of 400 Hz-6 kHz)" };
            check(good >= 0.8 * all, nm[part], 100.0 * good / all);
        }
        // the speakers are never driven hard: each path is capped at +6 dB, so left or right at +12 dB at most
        double peak = -99;
        for (int a = 0; a < W::kAngles; ++a) for (int st = 0; st < W::kSweets; ++st) for (int part = 0; part < W::kParts; ++part) {
            std::vector<float> hs, hd; W::design(FS, W::angleAt(a), st, part, hs, hd);
            for (double f = 50; f < 20000; f *= 1.1) peak = std::max(peak, 20 * std::log10(std::max(std::abs(resp(hs, f) + resp(hd, f)), std::abs(resp(hs, f) - resp(hd, f)))));
        }
        check(peak < 12, "Wrap: speakers never driven over +12 dB at any angle or seat (dB)", peak);

        RoomEqEngine e; e.setSampleRate(FS);
        e.setParam(rEqOn, 0.f); e.setParam(rWrap, 100.f);
        const int N = (int)FS;
        std::vector<float> inL(N), inR(N), oL(N), oR(N);
        // a centred (mono) sound comes out exactly as it went in
        for (int n = 0; n < N; ++n) inL[n] = inR[n] = 0.3f * (float)std::sin(2 * M_PI * 440 * n / FS);
        e.process(inL.data(), inR.data(), nullptr, nullptr, oL.data(), oR.data(), N);
        double dev = 0; for (int n = 0; n < N; ++n) dev = std::max(dev, (double)std::fabs(oL[n] - inL[n]) + std::fabs(oR[n] - inR[n]));
        check(dev < 1e-6, "Wrap 100%: centred sound untouched (max sample error)", dev);
        // a wide sound gets the virtual speakers, and its sum (mono) only gains the added ambience
        uint32_t sd = 3;
        for (int n = 0; n < N; ++n) { sd = sd * 1664525u + 1013904223u; inL[n] = ((sd >> 9) / 4194304.f - 1.f) * 0.3f; inR[n] = 0.f; }
        RoomEqEngine e2; e2.setSampleRate(FS); e2.setParam(rEqOn, 0.f); e2.setParam(rWrap, 100.f);
        const auto t0 = std::chrono::steady_clock::now();
        e2.process(inL.data(), inR.data(), nullptr, nullptr, oL.data(), oR.data(), N);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        double diffIn = 0, diffOut = 0;
        for (int n = N / 2; n < N; ++n) { diffIn += (double)inL[n] * inL[n]; diffOut += (double)(oL[n] - oR[n]) * (oL[n] - oR[n]) / 4; }
        check(std::fabs(10 * std::log10(diffOut / (diffIn / 4))) < 6, "Wrap 100%: side level stays within 6 dB (dB change)", 10 * std::log10(diffOut / (diffIn / 4)));
        check(ms < 250, "Wrap: one second of audio processes in under 250 ms (ms)", ms);
        // turning it on and off fades (no click): the biggest step between samples stays small
        RoomEqEngine e3; e3.setSampleRate(FS); e3.setParam(rEqOn, 0.f);
        for (int n = 0; n < N; ++n) { inL[n] = 0.3f * (float)std::sin(2 * M_PI * 200 * n / FS); inR[n] = -inL[n]; }
        double jump = 0; float lastL = 0;
        for (int b = 0; b < N / 256; ++b) {
            if (b == 40) e3.setParam(rWrap, 100.f);
            if (b == 120) e3.setParam(rWrap, 0.f);
            e3.process(inL.data() + b * 256, inR.data() + b * 256, nullptr, nullptr, oL.data(), oR.data(), 256);
            for (int n = 0; n < 256; ++n) { if (b || n) jump = std::max(jump, (double)std::fabs(oL[n] - lastL)); lastL = oL[n]; }
        }
        check(jump < 0.08, "Wrap on/off fades without a click (largest sample step)", jump);
    }

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
