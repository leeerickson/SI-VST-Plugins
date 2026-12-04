// Measurement-mic calibration files (Dayton Audio UMM-6 / EMM-6 / iMM-6, miniDSP UMIK, generic .txt/.frd).
//
// Supported: Dayton Audio, miniDSP UMIK, REW .cal/.txt, .frd, CSV with a header row, and files
// written with decimal commas.
// Format: optional header lines (Dayton's first line is a quoted
// "Sens Factor =-xx.xxdB, SERNO: nnnnnnn"; others use '*' or ';' comments),
// then one point per line: frequency_Hz  dB  [phase - ignored].
// Separators may be spaces, tabs, commas or semicolons.
//
// Convention (same as REW and most measurement software): the dB values are the
// MIC's own deviation from flat, so they are SUBTRACTED from what the mic hears.
#pragma once
#include <vector>
#include <string>
#include <cstdlib>
#include <cstdio>
#include <cmath>
#include <cctype>
#include <cstring>
#include <algorithm>
#include "RoomParams.hpp"
#include "RoomSweep.hpp"

namespace miccal {

struct Point { double f, db; };

inline std::vector<Point> parse(const std::string& text) {
    std::vector<Point> pts;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find_first_of("\r\n", pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        // first non-space char must start a number
        size_t i = line.find_first_not_of(" \t");
        if (i == std::string::npos) continue;
        const char c = line[i];
        if (!(std::isdigit((unsigned char)c) || c == '.' || c == '+')) continue;
        // Decimal commas (Windows set to e.g. German) vs comma separators:
        // a line with no '.' that also uses ';', tab or space between fields has decimal commas,
        // unless the comma is followed by a space ("20, -1.5" / "20, -1").
        const bool hasDot = line.find('.') != std::string::npos;
        const bool otherSep = line.find(';') != std::string::npos || line.find('\t') != std::string::npos ||
                              line.find(' ', i) != std::string::npos;
        const bool commaSpace = line.find(", ") != std::string::npos;
        const bool decimalComma = !hasDot && otherSep && !commaSpace && line.find(',') != std::string::npos;
        for (char& ch : line) {
            if (ch == ',') ch = decimalComma ? '.' : ' ';
            else if (ch == ';' || ch == '\t') ch = ' ';
        }
        const char* s = line.c_str() + i;
        char* e1 = nullptr; char* e2 = nullptr;
        const double f = std::strtod(s, &e1);
        if (e1 == s) continue;
        const double db = std::strtod(e1, &e2);
        if (e2 == e1) continue;
        if (f > 0.0 && f < 100000.0 && std::fabs(db) < 60.0) pts.push_back({ f, db });
    }
    std::sort(pts.begin(), pts.end(), [](const Point& a, const Point& b) { return a.f < b.f; });
    return pts;
}

// dB at frequency f, linear interpolation on a log-frequency axis, held flat beyond the ends
inline double at(const std::vector<Point>& p, double f) {
    if (f <= p.front().f) return p.front().db;
    if (f >= p.back().f) return p.back().db;
    auto it = std::lower_bound(p.begin(), p.end(), f, [](const Point& a, double v) { return a.f < v; });
    const Point& b = *it; const Point& a = *(it - 1);
    const double t = (std::log(f) - std::log(a.f)) / (std::log(b.f) - std::log(a.f));
    return a.db + t * (b.db - a.db);
}

// Average the curve over each of Room EQ's 32 bands. Returns false if the file isn't usable.
inline bool toBands(const std::vector<Point>& p, float* out) {
    if (p.size() < 10 || p.back().f < 5000.0 || p.front().f > 200.0) return false;
    const double halfBw = std::pow(2.0, 0.5 * std::log2(roomBandFreq(1) / roomBandFreq(0)));
    for (int k = 0; k < kRoomBands; ++k) {
        const double fc = roomBandFreq(k), lo = fc / halfBw, hi = fc * halfBw;
        double sum = 0; const int n = 16;
        for (int j = 0; j < n; ++j) sum += at(p, lo * std::pow(hi / lo, (j + 0.5) / n));
        out[k] = (float)(sum / n);
    }
    return true;
}

static constexpr int kGridN = afx::sweep::kGridN;

// The mic's error on Room EQ's 1/24-octave measurement grid (each point averaged over its cell)
inline bool toGrid(const std::vector<Point>& p, float* out) {
    if (p.size() < 10 || p.back().f < 5000.0 || p.front().f > 200.0) return false;
    for (int i = 0; i < kGridN; ++i) {
        const double fc = afx::sweep::gridFreq(i), lo = fc * std::pow(2.0, -1.0 / 48), hi = fc * std::pow(2.0, 1.0 / 48);
        double sum = 0; const int n = 8;
        for (int j = 0; j < n; ++j) sum += at(p, lo * std::pow(hi / lo, (j + 0.5) / n));
        out[i] = (float)(sum / n);
    }
    return true;
}

// State string: "<file name>|G|v1,...,v240" (grid). Older projects saved "<file name>|v1,...,v32" (bands);
// those are still read and spread onto the grid.
inline std::string encode(const std::string& name, const float* grid) {
    std::string s = name;
    for (char& ch : s) if (ch == '|') ch = '_';
    s += "|G|";
    for (int i = 0; i < kGridN; ++i) {
        if (i) s += ',';
        const long v = std::lround(grid[i] * 1000.f);
        s += (v < 0 ? "-" : "") + std::to_string(std::labs(v) / 1000) + ".";
        std::string fr = std::to_string(std::labs(v) % 1000); while (fr.size() < 3) fr = "0" + fr;
        s += fr;
    }
    return s;
}

namespace detail {
inline bool readList(const char* s, float* v, int n) {
    for (int k = 0; k < n; ++k) {
        bool neg = false; if (*s == '-') { neg = true; ++s; } else if (*s == '+') ++s;
        if (!((*s >= '0' && *s <= '9') || *s == '.')) return false;
        double x = 0; while (*s >= '0' && *s <= '9') x = x * 10 + (*s++ - '0');
        if (*s == '.') { ++s; double sc = 0.1; while (*s >= '0' && *s <= '9') { x += (*s++ - '0') * sc; sc *= 0.1; } }
        v[k] = (float)(neg ? -x : x);
        if (k + 1 < n) { if (*s != ',') return false; ++s; }
    }
    return true;
}
}

inline bool decode(const char* str, std::string& name, float* grid) {
    if (!str || !*str) return false;
    const char* bar = std::strchr(str, '|');
    if (!bar) return false;
    name.assign(str, bar - str);
    const char* s = bar + 1;
    if (s[0] == 'G' && s[1] == '|') return detail::readList(s + 2, grid, kGridN);
    float bands[kRoomBands];
    if (!detail::readList(s, bands, kRoomBands)) return false;
    for (int i = 0; i < kGridN; ++i) {   // old 32-band file: interpolate on a log axis
        const double t = std::max(0.0, std::min(kRoomBands - 1.0, (kRoomBands - 1) * std::log10(afx::sweep::gridFreq(i) / 20.0) / 3.0));
        const int k = std::min(kRoomBands - 2, (int)t);
        grid[i] = (float)(bands[k] + (t - k) * (bands[k + 1] - bands[k]));
    }
    return true;
}

inline std::string baseName(const char* path) {
    std::string p = path ? path : "";
    const size_t i = p.find_last_of("/\\");
    return i == std::string::npos ? p : p.substr(i + 1);
}

} // namespace miccal
