// Room EQ - shared parameter table
#pragma once
#include <cstdint>
#include <cmath>
#include <cstdio>

static constexpr int kRoomBands = 32;

enum RoomParamId : uint32_t {
    rBandBase = 0,                   // 32 EQ band gains
    rMeasure = rBandBase + kRoomBands,
    rTestNoise,
    rNoiseLevel,
    rMeasureTime,
    rLowLimit,
    rHighLimit,
    rMaxBoost,
    rMaxCut,
    rAmount,
    rEqOn,
    rOutputTrim,
    // outputs
    rStatus,
    rProgress,
    rMicLevel,
    rMeasuredBase,                   // 32 measured correction values
    rDevStatus = rMeasuredBase + kRoomBands,   // mic device: 0 sidechain, 1 running, 2 failed
    rTarget,                         // target curve: 0 flat, 1 natural, 2 warm
    rBassShelf,                      // extra bass on top of the target (dB)
    rAlign,                          // delay the nearer speaker so both arrive together
    rVerify,                         // 0 -> 1 edge: measure through the correction (Check result)
    rDecay,                          // Bass decay: how far ringing room modes are shortened (%)
    rWrap,                           // Surround Wrap amount (%), 0 = off
    rWrapRear,                       // how much goes behind you (%)
    rWrapHeight,                     // how much goes above you (%)
    rSpkAngle,                       // speaker angle each side of centre (degrees)
    rSeat,                           // Surround Wrap seat: 0 focused, 1 normal, 2 wide
    kRoomParamCount
};

enum RoomStatus { kStatusIdle = 0, kStatusMeasuring = 1, kStatusDone = 2, kStatusNoMic = 3, kStatusAnalysing = 4, kStatusTooLoud = 5 };

// 32 log-spaced centres from 20 Hz to 20 kHz (~1/3.1 octave apart)
inline double roomBandFreq(int k) { return 20.0 * std::pow(1000.0, k / double(kRoomBands - 1)); }

struct RoomParamInfo {
    char name[32];
    char symbol[24];
    const char* unit;
    float min, max, def;
    bool toggle, output, integer;
};

inline void roomFreqLabel(int k, char* out, size_t n) {
    const double f = roomBandFreq(k);
    if (f < 1000.0) std::snprintf(out, n, "%.0f", f);
    else            std::snprintf(out, n, "%.1fk", f / 1000.0);
}

inline RoomParamInfo getRoomParamInfo(uint32_t i)
{
    RoomParamInfo p{};
    auto set = [&](const char* nm, const char* sym, const char* unit, float mn, float mx, float df, bool tg = false, bool out = false, bool integer = false) {
        std::snprintf(p.name, sizeof(p.name), "%s", nm); std::snprintf(p.symbol, sizeof(p.symbol), "%s", sym);
        p.unit = unit; p.min = mn; p.max = mx; p.def = df; p.toggle = tg; p.output = out; p.integer = integer;
    };
    if (i < (uint32_t)rMeasure) {
        char lbl[16]; roomFreqLabel((int)i, lbl, sizeof(lbl));
        char nm[32], sym[24];
        std::snprintf(nm, sizeof(nm), "EQ %s Hz", lbl); std::snprintf(sym, sizeof(sym), "eq%02u", i + 1);
        set(nm, sym, "dB", -24.f, 12.f, 0.f);
        return p;
    }
    if (i >= (uint32_t)rMeasuredBase && i < (uint32_t)rDevStatus) {
        const int k = (int)(i - rMeasuredBase);
        char lbl[16]; roomFreqLabel(k, lbl, sizeof(lbl));
        char nm[32], sym[24];
        // what the mic heard at the last measurement, 0 dB = the 100 Hz - 10 kHz average
        std::snprintf(nm, sizeof(nm), "Measured %s Hz", lbl); std::snprintf(sym, sizeof(sym), "meas%02d", k + 1);
        set(nm, sym, "dB", -40.f, 40.f, 0.f, false, true);
        return p;
    }
    switch (i) {
    case rMeasure:     set("Measure",      "measure",   "",     0.f,   1.f,     0.f, true); break;
    case rTestNoise:   set("Test Noise",   "testnoise", "",     0.f,   1.f,     0.f, true); break;
    case rNoiseLevel:  set("Test Level",   "noiselvl",  "dB", -40.f,  -6.f,   -20.f); break;
    case rMeasureTime: set("Sweep Length", "meastime",  "s",    3.f,  15.f,     5.f, false, false, true); break;
    case rLowLimit:    set("Low Limit",    "lowlimit",  "Hz",  20.f, 200.f,    40.f); break;
    case rHighLimit:   set("High Limit",   "highlimit", "Hz", 5000.f, 20000.f, 16000.f); break;
    case rMaxBoost:    set("Max Boost",    "maxboost",  "dB",   0.f,  12.f,     6.f); break;
    case rMaxCut:      set("Max Cut",      "maxcut",    "dB",   0.f,  24.f,    12.f); break;
    case rAmount:      set("Amount",       "amount",    "%",    0.f, 100.f,   100.f); break;
    case rEqOn:        set("EQ On",        "eqon",      "",     0.f,   1.f,     1.f, true); break;
    case rOutputTrim:  set("Output Trim",  "trim",      "dB", -12.f,  12.f,     0.f); break;
    case rStatus:      set("Status",       "status",    "",     0.f,   5.f,     0.f, false, true, true); break;
    case rProgress:    set("Progress",     "progress",  "",     0.f,   1.f,     0.f, false, true); break;
    case rMicLevel:    set("Mic Level",    "miclvl",    "dB", -90.f,   0.f,   -90.f, false, true); break;
    case rDevStatus:   set("Mic Device",   "micdev",    "",     0.f,   2.f,     0.f, false, true, true); break;
    case rTarget:      set("Target",       "target",    "",     0.f,   2.f,     0.f, false, false, true); break;
    case rBassShelf:   set("Extra Bass",   "bassshelf", "dB",   0.f,   8.f,     0.f); break;
    case rAlign:       set("Align Speakers","align",    "",     0.f,   1.f,     1.f, true); break;
    case rVerify:      set("Check Result", "verify",    "",     0.f,   1.f,     0.f, true); break;
    case rDecay:       set("Bass Decay",   "bassdecay", "%",    0.f, 100.f,    70.f); break;
    case rWrap:        set("Surround Wrap","wrap",      "%",    0.f, 100.f,     0.f); break;
    case rWrapRear:    set("Wrap Behind",  "wraprear",  "%",    0.f, 100.f,    50.f); break;
    case rWrapHeight:  set("Wrap Above",   "wrapheight","%",    0.f, 100.f,    30.f); break;
    case rSpkAngle:    set("Speaker Angle","spkangle",  "deg",  5.f,  45.f,    30.f); break;
    case rSeat:        set("Seat Width",   "seat",      "",     0.f,   2.f,     1.f, false, false, true); break;
    default:           set("?", "unknown", "", 0.f, 1.f, 0.f); break;
    }
    return p;
}
