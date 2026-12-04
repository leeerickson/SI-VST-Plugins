// Shared plugin-side helpers for every StreamingIdiot plugin:
//  - ParamGlide: host parameter changes glide (~25 ms) so automation never clicks or "zippers".
//    Log-scale parameters (frequencies, times, ratios) glide on a log scale; on/off and list
//    parameters switch at once.
//  - SoftBypass: a click-free bypass that crossfades over ~20 ms. The dry signal is delayed by
//    the plugin's latency so bypassing never shifts the audio in time.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>

namespace afx {

class ParamGlide {
public:
    enum Kind : uint8_t { kJump = 0, kLinear = 1, kLog = 2 };

    void init(uint32_t n) { target.assign(n, 0.f); cur.assign(n, 0.f); kind.assign(n, kJump); span.assign(n, 1.f); fresh = true; }
    void setKind(uint32_t i, Kind k, float lo, float hi) {
        if (i >= kind.size()) return;
        kind[i] = k; span[i] = std::max(1e-6f, std::fabs(hi - lo));
        if (k == kLog && lo <= 0.f) kind[i] = kLinear;
    }
    void set(uint32_t i, float v) { if (i < target.size()) { target[i] = v; if (fresh) cur[i] = v; } }
    float value(uint32_t i) const { return i < target.size() ? target[i] : 0.f; }
    void snap() { cur = target; }

    // advance by `frames` samples; apply(i, v) is called for each parameter that moved
    template <class F> void step(uint32_t frames, double fs, F apply) {
        if (fresh) { fresh = false; for (uint32_t i = 0; i < cur.size(); ++i) apply(i, cur[i]); return; }
        const float a = 1.f - (float)std::exp(-(double)frames / (fs * 0.025));
        for (uint32_t i = 0; i < cur.size(); ++i) {
            const float t = target[i];
            float& c = cur[i];
            if (c == t) continue;
            if (kind[i] == kJump) { c = t; apply(i, c); continue; }
            if (std::fabs(t - c) < span[i] * 2e-5f) { c = t; apply(i, c); continue; }
            if (kind[i] == kLog && c > 0.f && t > 0.f) c = std::exp(std::log(c) + a * (std::log(t) - std::log(c)));
            else c += a * (t - c);
            apply(i, c);
        }
    }

private:
    std::vector<float> target, cur, span;
    std::vector<uint8_t> kind;
    bool fresh = true;
};

class SoftBypass {
public:
    static const uint32_t kMaxBlock = 64;

    void init(int channels, uint32_t maxLatency) {
        ch = std::max(1, std::min(8, channels));
        size = maxLatency + kMaxBlock + 2;
        for (int c = 0; c < ch; ++c) { line[c].assign(size, 0.f); dry[c].assign(kMaxBlock, 0.f); }
        pos = 0;
    }
    void setLatency(uint32_t l) { lat = std::min(l, size - kMaxBlock - 1); }
    void setOn(bool b) { on = b; }
    bool isOn() const { return on; }
    void reset() { for (int c = 0; c < ch; ++c) std::fill(line[c].begin(), line[c].end(), 0.f); g = on ? 1.f : 0.f; }

    // call before processing a block (n <= kMaxBlock): keeps a latency-matched copy of the input
    // (needed because hosts may process in place and the plugin overwrites the input)
    void capture(const float* const* in, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t w = (pos + i) % size, r = (pos + i + size - lat) % size;
            for (int c = 0; c < ch; ++c) { line[c][w] = in[c][i]; dry[c][i] = line[c][r]; }
        }
        pos = (pos + n) % size;
    }
    // call after processing: crossfade between the processed output and the dry copy
    void mix(float* const* out, uint32_t n, double fs) {
        const float target = on ? 1.f : 0.f;
        if (g == 0.f && target == 0.f) return;
        const float step = (float)(1.0 / (fs * 0.02));
        for (uint32_t i = 0; i < n; ++i) {
            if (g < target) g = std::min(target, g + step); else if (g > target) g = std::max(target, g - step);
            const float wd = 0.5f - 0.5f * std::cos(g * 3.14159265f);   // smooth S-curve
            for (int c = 0; c < ch; ++c) out[c][i] = out[c][i] * (1.f - wd) + dry[c][i] * wd;
        }
    }

private:
    int ch = 2;
    uint32_t size = 0, pos = 0, lat = 0;
    std::vector<float> line[8], dry[8];
    bool on = false;
    float g = 0.f;
};

// Run a plugin's process in short chunks so parameter glides and bypass stay sample-accurate enough.
// processChunk(offset, n) does the actual work.
template <class Glide, class Bypass, class ApplyFn, class ProcFn>
inline void runChunked(uint32_t frames, double fs, Glide& glide, Bypass& bypass, ApplyFn apply,
                       const float* const* in, int inCh, float* const* out, int outCh, ProcFn processChunk) {
    const float* ip[8]; float* op[8];
    for (uint32_t off = 0; off < frames; ) {
        const uint32_t n = std::min<uint32_t>(32, frames - off);
        glide.step(n, fs, apply);
        for (int c = 0; c < inCh && c < 8; ++c) ip[c] = in[c] + off;
        for (int c = 0; c < outCh && c < 8; ++c) op[c] = out[c] + off;
        bypass.capture(ip, n);
        processChunk(ip, op, n);
        bypass.mix(op, n, fs);
        off += n;
    }
}

} // namespace afx
