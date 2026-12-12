// Room EQ -> Equalizer APO export
//   Equalizer APO (https://sourceforge.net/projects/equalizerapo/) applies an EQ to
//   all Windows audio before it reaches the sound card. Room EQ's filters are peaking
//   filters from the same cookbook formula Equalizer APO's "PK" filter uses, so writing
//   each one as a PK line with the same frequency, gain and Q gives the same correction
//   system-wide: each speaker's own filters, level trim and delay under "Channel: L" /
//   "Channel: R", then the 32-band adjustments on both.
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

// Combined correction (dB) of one speaker at f: fitted filters + trim + the 32 bands, Strength applied
inline double totalDb(const float* gains, const roomfit::Fit& F, int ch, double f, double amount)
{
    double db = roomfit::fitDb(F, ch, f, amount);
    for (int k = 0; k < kRoomBands; ++k) {
        const double g = gains[k] * amount;
        if (std::fabs(g) < 0.05) continue;
        Biquad b; b.peaking(48000.0, roomBandFreq(k), kEqQ, g);
        db += 20.0 * std::log10(b.magnitudeAt(48000.0, f));
    }
    return db;
}

// Highest point (dB) of either speaker's correction, on a fine log grid
inline double peakBoostDb(const float* gains, const roomfit::Fit& F, double amount)
{
    double peak = 0.0;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i <= 600; ++i)
            peak = std::max(peak, totalDb(gains, F, ch, 20.0 * std::pow(1000.0, i / 600.0), amount));
    return peak;
}

// gains: the 32 band sliders (dB). F: the fitted correction. amountPct: Strength. trimDb: Output.
// The preamp lowers the level by the highest boost so nothing can clip.
inline std::string makeConfig(const float* gains, const roomfit::Fit& F, bool align, float amountPct, float trimDb,
                              const char* micCalName = nullptr)
{
    const double amt = amountPct * 0.01;
    const double preamp = trimDb - peakBoostDb(gains, F, amt);
    auto pk = [](int& idx, double f, double g, double q) {
        return "Filter " + std::to_string(++idx) + ": ON PK Fc " + fmt(f, f < 1000.0 ? 2 : 0) +   // Bass decay filters need 0.01 Hz
               " Hz Gain " + fmt(g, 2) + " dB Q " + fmt(q, 3) + "\n";
    };

    std::string s;
    s += "# StreamingIdiot Room EQ - speaker and room correction for Equalizer APO\n";
    s += "# Made by Room EQ (https://streamingidiot.com). Strength " + fmt(amountPct, 0) + "%";
    if (micCalName && *micCalName) s += std::string(", mic calibration: ") + micCalName;
    s += "\n# Measured at your listening position. Turn it off for anything you export or record.\n";
    s += "Preamp: " + fmt(preamp, 1) + " dB\n";
    int idx = 0;
    static const char* names[2] = { "L", "R" };
    for (int ch = 0; ch < 2; ++ch) {
        const double trim = std::round(F.trimDb[ch] * amt * 100.0) / 100.0;
        const bool delay = align && F.delayMs[ch] > 0.0005f;
        if (F.n[ch] == 0 && std::fabs(trim) < 0.005 && !delay) continue;
        s += std::string("Channel: ") + names[ch] + "\n";
        if (std::fabs(trim) >= 0.005) s += "Preamp: " + fmt(trim, 2) + " dB\n";
        if (delay) s += "Delay: " + fmt(F.delayMs[ch], 3) + " ms\n";
        for (int k = 0; k < F.n[ch]; ++k) {
            const roomfit::Peq& p = F.pk[ch][k];
            const double g = p.g * amt;
            if (std::fabs(g) >= 0.005) s += pk(idx, p.f, g, p.q);
        }
    }
    bool bands = false;
    for (int k = 0; k < kRoomBands; ++k) {
        const double g = std::round(gains[k] * amt * 10.0) / 10.0;
        if (std::fabs(g) < 0.05) continue;
        if (!bands) { s += "Channel: all\n# Your own adjustments (both speakers)\n"; bands = true; }
        s += pk(idx, roomBandFreq(k), g, kEqQ);
    }
    if (idx == 0) s += "# No correction yet.\n";
    return s;
}

} // namespace eqapo
} // namespace afx
