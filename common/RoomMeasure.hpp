// Room EQ - measurements, averaging, target curves and the correction fit.
//   A "measurement" is what the mic heard per band, in dB relative to the noise
//   sent, normalised so the 100 Hz - 10 kHz average is 0 dB. Several spots are
//   power-averaged (so one spot's deep null doesn't dominate), then the correction
//   is fitted so speakers + room + EQ land on the chosen target curve.
#pragma once
#include "DspCommon.hpp"
#include "RoomParams.hpp"
#include <cstdlib>
#include <string>
#include <vector>
#include <array>

namespace afx {
namespace roommeas {

using Bands = std::array<float, kRoomBands>;
static constexpr int kMaxSpots = 5;
static constexpr double kEqQ = 3.0;   // graphic EQ filter Q (RoomEqEngine::kEqQ refers here)

enum Target { kTargetFlat = 0, kTargetNatural = 1, kTargetWarm = 2 };

// Target response (dB) at f. Natural: a little extra bass and a gentle treble slope,
// close to what speakers measured flat in a room are usually preferred with.
// Warm: more of both. The 100 Hz - 10 kHz average is removed later, so these are shapes.
inline double targetDb(int target, double f)
{
    double bassDb = 0, bassF = 120, tiltDb = 0, tiltF = 1000;
    if (target == kTargetNatural) { bassDb = 2.0; tiltDb = 0.8; }
    else if (target == kTargetWarm) { bassDb = 4.0; tiltDb = 1.3; tiltF = 800; }
    else return 0.0;
    const double r = f / bassF;
    const double bass = bassDb / (1.0 + r * r);                          // smooth low shelf
    const double tilt = f > tiltF ? -tiltDb * std::log2(f / tiltF) : 0.0; // dB per octave down
    return bass + tilt;
}

inline double refAverage(const double* v, double lo = 100.0, double hi = 10000.0)
{
    double sum = 0; int n = 0;
    for (int k = 0; k < kRoomBands; ++k) {
        const double f = roomBandFreq(k);
        if (f >= lo && f <= hi) { sum += v[k]; ++n; }
    }
    return n ? sum / n : 0.0;
}

// Shift a raw mic/noise ratio (dB per band) so its 100 Hz - 10 kHz average is 0 dB
inline void normalise(const double* raw, float* out)
{
    const double avg = refAverage(raw);
    for (int k = 0; k < kRoomBands; ++k) out[k] = (float)(raw[k] - avg);
}

// Power average across spots, re-normalised
inline Bands average(const std::vector<Bands>& spots)
{
    Bands out{};
    if (spots.empty()) return out;
    double p[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) {
        double s = 0;
        for (const Bands& b : spots) s += std::pow(10.0, b[k] / 10.0);
        p[k] = 10.0 * std::log10(s / spots.size());
    }
    normalise(p, out.data());
    return out;
}

struct Settings {
    double lowLimit = 40, highLimit = 16000;
    float maxBoost = 6, maxCut = 12;
    int target = kTargetFlat;
};

inline double eqResponseDb(const float* gains, double f, double fs = 48000.0)
{
    double db = 0;
    for (int j = 0; j < kRoomBands; ++j) {
        if (std::fabs(gains[j]) < 1e-3f) continue;
        Biquad b; b.peaking(fs, roomBandFreq(j), kEqQ, gains[j]);
        db += 20.0 * std::log10(b.magnitudeAt(fs, f));
    }
    return db;
}

// The correction curve the EQ should make (dB per band) before fitting the filters
inline void correctionTarget(const double* measDb, const Settings& s, double* tgt)
{
    const double lo = s.lowLimit, hi = s.highLimit;
    const double refLo = std::max(lo, 100.0), refHi = std::min(hi, 10000.0);
    const double avg = refAverage(measDb, refLo, refHi);
    double t[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) t[k] = targetDb(s.target, roomBandFreq(k));
    const double tAvg = refAverage(t, refLo, refHi);

    double raw[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) raw[k] = (t[k] - tAvg) - (measDb[k] - avg);
    for (int k = 0; k < kRoomBands; ++k) {
        const double a = raw[std::max(0, k - 1)], b = raw[k], c = raw[std::min(kRoomBands - 1, k + 1)];
        double v = 0.15 * a + 0.7 * b + 0.15 * c;   // smooth across neighbours
        const double f = roomBandFreq(k);
        if (f < lo || f > hi) v = 0.0;               // outside the speakers' range: leave alone
        tgt[k] = std::min<double>(std::max<double>(v, -s.maxCut), s.maxBoost);
    }
}

// Fit graphic-EQ gains so the *combined* filter response hits the correction target
inline void computeCorrection(const double* measDb, const Settings& s, float* outGains, double fs = 48000.0)
{
    double tgt[kRoomBands];
    correctionTarget(measDb, s, tgt);
    float g[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) g[k] = (float)tgt[k];
    for (int it = 0; it < 12; ++it) {
        float ng[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k) {
            const double err = tgt[k] - eqResponseDb(g, roomBandFreq(k), fs);
            ng[k] = (float)std::min<double>(std::max<double>(g[k] + 0.6 * err, -24.0), 12.0);
        }
        std::memcpy(g, ng, sizeof(g));
    }
    for (int k = 0; k < kRoomBands; ++k) outGains[k] = std::round(g[k] * 10.f) / 10.f;
}

inline void computeCorrection(const Bands& meas, const Settings& s, float* outGains)
{
    double m[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) m[k] = meas[k];
    computeCorrection(m, s, outGains);
}

// ---- saved with the project: "1|v,v,...;v,v,..." (version, then one list per spot) ----
// Written and read without the C library's locale-dependent number functions.
inline std::string encode(const std::vector<Bands>& spots)
{
    std::string s = "1|";
    for (size_t i = 0; i < spots.size(); ++i) {
        if (i) s += ';';
        for (int k = 0; k < kRoomBands; ++k) {
            if (k) s += ',';
            const long v = std::lround(spots[i][k] * 10.f);
            s += (v < 0 ? "-" : "") + std::to_string(std::labs(v) / 10) + "." + std::to_string(std::labs(v) % 10);
        }
    }
    return s;
}

inline bool parseNum(const char*& p, float& out)
{
    bool neg = false; if (*p == '-') { neg = true; ++p; }
    if (*p < '0' || *p > '9') return false;
    double v = 0; while (*p >= '0' && *p <= '9') v = v * 10 + (*p++ - '0');
    if (*p == '.') { ++p; double sc = 0.1; while (*p >= '0' && *p <= '9') { v += (*p++ - '0') * sc; sc *= 0.1; } }
    out = (float)(neg ? -v : v);
    return true;
}

inline std::vector<Bands> decode(const char* s)
{
    std::vector<Bands> spots;
    if (!s || s[0] != '1' || s[1] != '|') return spots;
    const char* p = s + 2;
    while (*p && (int)spots.size() < kMaxSpots) {
        Bands b{};
        for (int k = 0; k < kRoomBands; ++k) {
            if (k && *p++ != ',') return spots;
            if (!parseNum(p, b[k]) || std::fabs(b[k]) > 60.f) return spots;
        }
        spots.push_back(b);
        if (*p == ';') ++p; else break;
    }
    return spots;
}

} // namespace roommeas
} // namespace afx
