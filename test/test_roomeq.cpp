// Offline tests for Room EQ: simulate a lumpy speaker/room, measure, correct, re-measure
#include "../common/RoomEqDSP.hpp"
#include "../common/MicCal.hpp"
#include "../common/EqApoExport.hpp"
#include <sstream>
#include <clocale>
#include <string>
#include <cstdio>
#include <vector>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-58s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}

// Fake "speakers + room": boomy 80 Hz, dip at 2.5 kHz, rolled-off highs, 4 ms delay, mic noise
struct FakeRoom {
    Biquad boom, dip, hf, lf;
    std::vector<float> delay; size_t pos = 0;
    uint32_t s = 99;
    float gain;
    FakeRoom(float g = 0.3f) : delay(192, 0.f), gain(g) {
        boom.peaking(FS, 80, 2.0, 7.0);
        dip.peaking(FS, 2500, 1.5, -6.0);
        hf.lowpass(FS, 12000, 0.6);
        lf.highpass(FS, 35, 0.7);     // speaker can't go below ~35 Hz
    }
    float process(float x) {
        float y = lf.process(hf.process(dip.process(boom.process(x)))) * gain;
        const float d = delay[pos]; delay[pos] = y; pos = (pos + 1) % delay.size();
        s = s * 1664525u + 1013904223u;
        return d + ((s >> 9) / 4194304.f - 1.f) * 1e-4f;  // ~-80 dB mic noise
    }
};

// Runs a full measurement with the engine output fed through the room into the sidechain.
// Returns status; fills meas[] (engine's computed correction).
static int measure(RoomEqEngine& e, FakeRoom* room, float* corr) {
    e.setParam(rMeasure, 0.f); e.setParam(rMeasure, 1.f);
    const uint32_t blk = 256;
    std::vector<float> inL(blk, 0.f), inR(blk, 0.f), scL(blk, 0.f), scR(blk, 0.f), oL(blk), oR(blk);
    std::vector<float> prev(blk, 0.f);
    for (int guard = 0; guard < 100000 && e.status == kStatusMeasuring; ++guard) {
        // sidechain for this block = room response to previous block's output (one block late, like a real DAW)
        for (uint32_t i = 0; i < blk; ++i) scL[i] = room ? room->process(prev[i]) : 0.f;
        e.process(inL.data(), inR.data(), scL.data(), scR.data(), oL.data(), oR.data(), blk);
        prev = oL;
    }
    for (int k = 0; k < kRoomBands; ++k) corr[k] = e.measured[k];
    return e.status;
}

// Measure the real response of (EQ -> room) with pink noise through the main path, per band (dB, normalised)
static void verifyResponse(RoomEqEngine& e, FakeRoom& room, double* respDb) {
    PinkNoise pn; pn.s = 777;
    Biquad aIn[kRoomBands], aOut[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) { aIn[k].bandpass(FS, roomBandFreq(k), 4.48); aOut[k] = aIn[k]; }
    double eIn[kRoomBands] = {}, eOut[kRoomBands] = {};
    const uint32_t blk = 256; const int nBlocks = (int)(FS * 12 / blk);
    std::vector<float> L(blk), R(blk), oL(blk), oR(blk);
    for (int b = 0; b < nBlocks; ++b) {
        for (uint32_t i = 0; i < blk; ++i) { L[i] = R[i] = pn.next() * 0.1f; }
        e.process(L.data(), R.data(), nullptr, nullptr, oL.data(), oR.data(), blk);
        for (uint32_t i = 0; i < blk; ++i) {
            const float m = room.process(oL[i]);
            if (b > nBlocks / 10) for (int k = 0; k < kRoomBands; ++k) {
                const float x = aIn[k].process(L[i]), y = aOut[k].process(m);
                eIn[k] += x * x; eOut[k] += y * y;
            } else for (int k = 0; k < kRoomBands; ++k) { aIn[k].process(L[i]); aOut[k].process(m); }
        }
    }
    double sum = 0; int cnt = 0;
    for (int k = 0; k < kRoomBands; ++k) {
        respDb[k] = 10 * std::log10(eOut[k] / eIn[k]);
        if (roomBandFreq(k) >= 100 && roomBandFreq(k) <= 10000) { sum += respDb[k]; ++cnt; }
    }
    for (int k = 0; k < kRoomBands; ++k) respDb[k] -= sum / cnt;
}

int main() {
    // Pink noise sanity: unit RMS and -3 dB/octave
    {
        PinkNoise p; double ms = 0; const int N = 480000;
        Biquad b1k, b2k; b1k.bandpass(FS, 1000, 4.48); b2k.bandpass(FS, 2000, 4.48);
        double e1 = 0, e2 = 0;
        for (int i = 0; i < N; ++i) { const float x = p.next(); ms += x * x; const float a = b1k.process(x), b = b2k.process(x); e1 += a * a; e2 += b * b; }
        check(std::fabs(10 * std::log10(ms / N)) < 1.0, "Pink noise RMS ~0 dB", 10 * std::log10(ms / N));
        check(std::fabs(10 * std::log10(e2 / e1)) < 0.6, "Pink: equal energy per proportional band (dB diff)", 10 * std::log10(e2 / e1));
    }

    // Before correction
    double before[kRoomBands];
    { RoomEqEngine e; e.setSampleRate(FS); e.setParam(rEqOn, 0.f); FakeRoom room; verifyResponse(e, room, before); }

    // Measure
    RoomEqEngine e; e.setSampleRate(FS);
    e.setParam(rMeasureTime, 10.f);
    FakeRoom room;
    float corr[kRoomBands];
    const int st = measure(e, &room, corr);
    check(st == kStatusDone, "Measurement completes (status 2)", st);

    // Apply (what the UI does: copy measured values into the EQ band parameters)
    e.setParam(rMeasure, 0.f);
    for (int k = 0; k < kRoomBands; ++k) e.setParam(rBandBase + k, corr[k]);
    FakeRoom room2;
    double after[kRoomBands];
    verifyResponse(e, room2, after);

    double worstBefore = 0, worstAfter = 0;
    std::printf("\n  band      before   EQ set   after\n");
    for (int k = 0; k < kRoomBands; ++k) {
        const double f = roomBandFreq(k);
        std::printf("  %7.0f  %7.2f  %7.2f  %7.2f\n", f, before[k], corr[k], after[k]);
        if (f >= 50 && f <= 14000) { worstBefore = std::max(worstBefore, std::fabs(before[k])); worstAfter = std::max(worstAfter, std::fabs(after[k])); }
    }
    std::printf("\n");
    check(worstBefore > 5.0, "Room is lumpy before (max dev dB, 50-14k)", worstBefore);
    check(worstAfter < 2.0, "Flat after correction (max dev dB, 50-14k)", worstAfter);

    // Respect limits: no boost above Max Boost, nothing outside range
    float mx = -99; for (int k = 0; k < kRoomBands; ++k) mx = std::max(mx, corr[k]);
    check(mx <= e.params[rMaxBoost] + 2.5f, "Boost stays near Max Boost limit (max band dB)", mx);
    check(corr[0] == 0.f, "No correction at 20 Hz (below Low Limit)", corr[0]);

    // No mic connected
    { RoomEqEngine e2; e2.setSampleRate(FS); e2.setParam(rMeasureTime, 5.f); float c[kRoomBands];
      check(measure(e2, nullptr, c) == kStatusNoMic, "No mic -> status 'no mic signal' (3)", e2.status); }

    // Main audio passes untouched when EQ is flat
    { RoomEqEngine e3; e3.setSampleRate(FS);
      std::vector<float> L(4096), R(4096), oL(4096), oR(4096);
      for (int i = 0; i < 4096; ++i) L[i] = R[i] = std::sin(i * 0.05f) * 0.5f;
      e3.process(L.data(), R.data(), nullptr, nullptr, oL.data(), oR.data(), 4096);
      double d = 0; for (int i = 0; i < 4096; ++i) d = std::max(d, (double)std::fabs(oL[i] - L[i]));
      check(d < 1e-6, "Flat EQ = bit-transparent-ish (max diff)", d); }

    // Mic calibration: a mic that reads +5 dB hot around 10 kHz must not cause a 10 kHz cut once its cal file is loaded
    {
        Biquad micErr; micErr.peaking(FS, 10000, 0.8, 5.0);
        // build a Dayton-style file: quoted header, freq dB phase
        std::string txt = "\"Sens Factor =-19.59dB, SERNO: 1880171\"\n";
        for (int i = 0; i <= 300; ++i) {
            const double f = 10.0 * std::pow(2000.0, i / 300.0);
            char line[64]; std::snprintf(line, sizeof line, "%.4f %.4f 15.33\n", f, 20 * std::log10(micErr.magnitudeAt(FS, f)));
            txt += line;
        }
        const auto pts = miccal::parse(txt);
        float cal[kRoomBands];
        const bool ok = miccal::toBands(pts, cal);
        check(ok && pts.size() == 301, "Cal file parsed (points)", (double)pts.size());
        check(std::fabs(cal[29] - 20 * std::log10(micErr.magnitudeAt(FS, roomBandFreq(29)))) < 0.3, "Cal band value at 12.8k matches (dB)", cal[29]);
        std::string name; float back[kRoomBands] = {};
        check(miccal::decode(miccal::encode("1880171.txt", cal).c_str(), name, back) && name == "1880171.txt" && std::fabs(back[29] - cal[29]) < 0.01,
              "Cal state round-trips", back[29]);

        struct MicRoom : FakeRoom { Biquad e; float process(float x) { return FakeRoom::process(e.process(x)); } };
        auto run = [&](bool useCal, float* c) {
            RoomEqEngine e; e.setSampleRate(FS); e.setParam(rMeasureTime, 8.f);
            if (useCal) e.setMicCal(cal);
            MicRoom r; r.e = micErr;
            // measure() takes FakeRoom*, so wrap via a lambda-compatible copy of its loop
            e.setParam(rMeasure, 0.f); e.setParam(rMeasure, 1.f);
            const uint32_t blk = 256; std::vector<float> z(blk, 0.f), sc(blk), oL(blk), oR(blk), prev(blk, 0.f);
            while (e.status == kStatusMeasuring) {
                for (uint32_t i = 0; i < blk; ++i) sc[i] = r.process(prev[i]);
                e.process(z.data(), z.data(), sc.data(), nullptr, oL.data(), oR.data(), blk);
                prev = oL;
            }
            for (int k = 0; k < kRoomBands; ++k) c[k] = e.measured[k];
        };
        float without[kRoomBands], with[kRoomBands];
        run(false, without); run(true, with);
        // band 28 = 10.25 kHz. Room alone gives about +1.2 there; the hot mic pushes it toward a cut.
        // compare the EQ's combined response (bands overlap, so single slider values understate it)
        RoomEqEngine ref; ref.setSampleRate(FS);
        const double d = ref.eqResponseDb(with, 28) - ref.eqResponseDb(without, 28);
        check(std::fabs(d - cal[28]) < 1.2, "Cal removes the mic's error at 10k (EQ response change vs cal, dB)", d);
    }

    // Equalizer APO export: the PK lines rebuild the same curve the plugin applies
    {
        float g[kRoomBands] = {};
        g[3] = 4.0f; g[10] = -6.5f; g[17] = 2.2f; g[24] = -3.0f; g[29] = 5.9f; g[5] = 0.02f; // last one is "off"
        std::setlocale(LC_NUMERIC, "de_DE.UTF-8");   // a comma-decimal host must not change the file
        const std::string cfg = eqapo::makeConfig(g, 50.f, -1.f, "UMM-6 123456.txt");
        std::setlocale(LC_NUMERIC, "C");
        std::istringstream in(cfg); std::string line;
        double preamp = 99; int filters = 0; bool commas = false;
        float back[kRoomBands] = {};
        while (std::getline(in, line)) {
            if (line.rfind("Preamp:", 0) == 0) preamp = std::atof(line.c_str() + 7);
            if (line.rfind("Filter", 0) == 0) {
                ++filters;
                if (line.find(',') != std::string::npos) commas = true;
                double fc = 0, gain = 0, q = 0;
                std::sscanf(line.c_str() + line.find("Fc"), "Fc %lf Hz Gain %lf dB Q %lf", &fc, &gain, &q);
                int best = 0;
                for (int k = 1; k < kRoomBands; ++k)
                    if (std::fabs(std::log(roomBandFreq(k) / fc)) < std::fabs(std::log(roomBandFreq(best) / fc))) best = k;
                back[best] = (float)gain;
                if (std::fabs(q - RoomEqEngine::kEqQ) > 1e-6) commas = true;
            }
        }
        check(filters == 5, "APO export writes one PK filter per active band", filters);
        check(!commas, "APO export uses '.' decimals and the plugin's Q (1 = ok)", commas ? 0 : 1);
        RoomEqEngine e; e.setSampleRate(48000.0);
        float half[kRoomBands]; for (int k = 0; k < kRoomBands; ++k) half[k] = std::round(g[k] * 5.f) / 10.f;
        double worst = 0;
        for (int k = 0; k < kRoomBands; ++k) worst = std::max(worst, std::fabs(e.eqResponseDb(back, k) - e.eqResponseDb(half, k)));
        check(worst < 0.15, "APO curve matches the plugin at 50% strength (max dB error)", worst);
        const double pk = eqapo::peakBoostDb(half);
        check(std::fabs(preamp - (-1.0 - pk)) < 0.06 && preamp < -1.0, "APO preamp = trim minus the highest boost (dB)", preamp);
        check(eqapo::fmt(-0.04, 1) == "0.0" && eqapo::fmt(-2.25, 1) == "-2.3" && eqapo::fmt(80.6, 1) == "80.6",
              "APO number formatting (1 = ok)", 1);
    }

    // Multi-spot averaging, target curves, saved measurements
    {
        using namespace afx::roommeas;
        // two spots: same speaker, but a deep 100 Hz null that only exists at spot A
        Bands a{}, b{};
        for (int k = 0; k < kRoomBands; ++k) { a[k] = b[k] = 0.f; }
        const int k100 = 9;    // 95 Hz band
        a[k100] = -15.f; b[k100] = 0.f;
        const Bands avg = average({ a, b });
        // power average: the null mostly fills in (-15 and 0 dB -> about -2.7 dB before re-normalising)
        check(avg[k100] > -4.0f && avg[k100] < -1.5f, "Power average fills one spot's null (dB at 95 Hz)", avg[k100]);

        Settings st; st.maxBoost = 6; st.maxCut = 12;
        float gOne[kRoomBands], gAvg[kRoomBands];
        computeCorrection(a, st, gOne); computeCorrection(avg, st, gAvg);
        RoomEqEngine e; e.setSampleRate(48000.0);
        const double boostOne = e.eqResponseDb(gOne, k100), boostAvg = e.eqResponseDb(gAvg, k100);
        check(boostAvg < boostOne - 2.0, "Averaged spots ask for less boost into a null (dB less)", boostOne - boostAvg);

        // targets: on a flat room, Natural adds bass and tilts the highs down
        Bands flat{};
        st.target = kTargetNatural;
        float gNat[kRoomBands]; computeCorrection(flat, st, gNat);
        const int k50 = 6, k1k = 18, k12k = 29;   // 76 Hz, 1.1 kHz, 12.8 kHz
        const double lowMinusMid = e.eqResponseDb(gNat, k50) - e.eqResponseDb(gNat, k1k);
        const double highMinusMid = e.eqResponseDb(gNat, k12k) - e.eqResponseDb(gNat, k1k);
        check(lowMinusMid > 1.0 && lowMinusMid < 3.0, "Natural target: 76 Hz above mids (dB)", lowMinusMid);
        check(highMinusMid < -2.0 && highMinusMid > -4.5, "Natural target: 12.8k below mids (dB)", highMinusMid);
        st.target = kTargetWarm;
        float gWarm[kRoomBands]; computeCorrection(flat, st, gWarm);
        check(e.eqResponseDb(gWarm, k50) - e.eqResponseDb(gWarm, k1k) > lowMinusMid + 1.0, "Warm target has more bass than Natural (1 = ok)", 1);
        st.target = kTargetFlat;
        float gFlat[kRoomBands]; computeCorrection(flat, st, gFlat);
        double maxFlat = 0; for (int k = 0; k < kRoomBands; ++k) maxFlat = std::max(maxFlat, (double)std::fabs(gFlat[k]));
        check(maxFlat < 0.05, "Flat target on a flat room = no correction (max dB)", maxFlat);

        // saved measurements round-trip, under a comma-decimal locale too
        Bands c{}; for (int k = 0; k < kRoomBands; ++k) c[k] = (float)((k % 7) - 3) * 1.37f;
        std::setlocale(LC_NUMERIC, "de_DE.UTF-8");
        const std::string enc = encode({ a, c });
        const auto dec = decode(enc.c_str());
        std::setlocale(LC_NUMERIC, "C");
        double err = dec.size() == 2 ? 0.0 : 99.0;
        for (size_t i = 0; i < dec.size(); ++i)
            for (int k = 0; k < kRoomBands; ++k) err = std::max(err, (double)std::fabs(dec[i][k] - (i ? c[k] : a[k])));
        check(err <= 0.051, "Saved spots round-trip (max dB error)", err);
        check(decode("").empty() && decode("junk").empty() && decode("1|1,2").empty(), "Bad saved data is ignored (1 = ok)", 1);

        // the engine reports what the mic heard: FakeRoom's 80 Hz boom shows up as a peak
        RoomEqEngine m; m.setSampleRate(FS); m.setParam(rMeasureTime, 6.f);
        FakeRoom room; float corr[kRoomBands];
        measure(m, &room, corr);
        const int k80 = 6;   // 76 Hz band
        check(m.raw[k80] > 4.0f && m.raw[k80] < 9.0f, "Engine raw measurement shows the 80 Hz boom (dB)", m.raw[k80]);
    }

    // Calibration file formats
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

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
