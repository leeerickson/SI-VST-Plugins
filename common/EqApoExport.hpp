// Room EQ -> Equalizer APO export
//   Equalizer APO (https://sourceforge.net/projects/equalizerapo/) applies an EQ to
//   all Windows audio before it reaches the sound card. Room EQ's 32 bands are
//   peaking filters from the same cookbook formula Equalizer APO's "PK" filter uses,
//   so writing each band as a PK line with the same frequency, gain and Q gives the
//   same correction system-wide.
#pragma once
#include "RoomEqDSP.hpp"
#include <string>

namespace afx {
namespace eqapo {

static constexpr double kEqQ = RoomEqEngine::kEqQ;   // same filters as the plugin
static constexpr const char* kDefaultFileName = "StreamingIdiot-RoomEQ.txt";
static constexpr const char* kWindowsConfigDir = "C:\\Program Files\\EqualizerAPO\\config";

// Formats a number with a '.' decimal point whatever the host's locale is
// (a German-locale host would otherwise write "3,5", which Equalizer APO rejects).
inline std::string fmt(double v, int decimals)
{
    int scale = 1;
    for (int i = 0; i < decimals; ++i) scale *= 10;
    long long n = (long long)std::llround(std::fabs(v) * scale);
    const bool neg = v < 0 && n != 0;
    std::string s = std::to_string(n / scale);
    if (decimals > 0) {
        std::string frac = std::to_string(n % scale);
        while ((int)frac.size() < decimals) frac = "0" + frac;
        s += "." + frac;
    }
    return neg ? "-" + s : s;
}

// Highest point (dB) of the combined EQ curve, checked on a fine log grid at 48 kHz
inline double peakBoostDb(const float* gains)
{
    Biquad b[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) b[k].peaking(48000.0, roomBandFreq(k), kEqQ, gains[k]);
    double peak = 0.0;
    for (int i = 0; i <= 600; ++i) {
        const double f = 20.0 * std::pow(1000.0, i / 600.0);
        double db = 0.0;
        for (int k = 0; k < kRoomBands; ++k)
            if (std::fabs(gains[k]) >= 0.05f) db += 20.0 * std::log10(b[k].magnitudeAt(48000.0, f));
        peak = std::max(peak, db);
    }
    return peak;
}

// gains: the 32 band sliders (dB). amountPct: Strength (0-100). trimDb: Output.
// The preamp lowers the level by the curve's highest boost so the boosts can't clip.
inline std::string makeConfig(const float* gains, float amountPct, float trimDb, const char* micCalName = nullptr)
{
    float g[kRoomBands];
    for (int k = 0; k < kRoomBands; ++k) g[k] = (float)(std::round(gains[k] * amountPct * 0.01f * 10.f) / 10.f);
    const double preamp = trimDb - peakBoostDb(g);

    std::string s;
    s += "# StreamingIdiot Room EQ - speaker and room correction for Equalizer APO\n";
    s += "# Made by Room EQ (https://streamingidiot.com). Strength " + fmt(amountPct, 0) + "%";
    if (micCalName && *micCalName) s += std::string(", mic calibration: ") + micCalName;
    s += "\n# Measured at one listening position. Turn it off for anything you export or record.\n";
    s += "Preamp: " + fmt(preamp, 1) + " dB\n";
    int written = 0;
    for (int k = 0; k < kRoomBands; ++k) {
        if (std::fabs(g[k]) < 0.05f) continue;
        const double f = roomBandFreq(k);
        s += "Filter " + std::to_string(++written) + ": ON PK Fc " + fmt(f, f < 100.0 ? 1 : 0) +
             " Hz Gain " + fmt(g[k], 1) + " dB Q " + fmt(kEqQ, 2) + "\n";
    }
    if (written == 0) s += "# No correction yet: every band is at 0 dB.\n";
    return s;
}

} // namespace eqapo
} // namespace afx
