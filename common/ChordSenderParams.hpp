// SI Chord Sender: parameters shared by the plugin and its screen
#pragma once
#include "FxParams.hpp"
#include "ChordBus.hpp"

namespace afx {
namespace cs {

enum CsParam : uint32_t { csName = 0, oRoot, oQual, oKey, oLevel, oStatus, kCsCount };
// oStatus: 0 bus unavailable, 1 sending (nobody listening yet), 2 heard by SI Harmony

inline const FxParam& info(uint32_t i) {
    static FxParam P[kCsCount];
    static bool built = false;
    if (!built) {
        built = true;
        P[csName]  = { "Send As",     "name",    "",   0.f, (float)(afx::bus::kLabels - 1), 0.f, fxInt, afx::bus::kLabelNames, afx::bus::kLabels };
        P[oRoot]   = { "Chord Root",  "out_root","",  -1.f, 11.f, -1.f, fxOut, nullptr, 0 };
        P[oQual]   = { "Chord Type",  "out_qual","",   0.f,  4.f,  0.f, fxOut, nullptr, 0 };
        P[oKey]    = { "Key",         "out_key", "",  -1.f, 23.f, -1.f, fxOut, nullptr, 0 };
        P[oLevel]  = { "Level",       "out_lvl", "dB", -90.f, 6.f, -90.f, fxOut, nullptr, 0 };
        P[oStatus] = { "Status",      "out_st",  "",   0.f,  2.f,  0.f, fxOut, nullptr, 0 };
    }
    return P[i < kCsCount ? i : 0];
}

} // namespace cs
} // namespace afx
