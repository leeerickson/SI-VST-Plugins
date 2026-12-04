// Tests for parameter smoothing and soft bypass (common/PluginExtras.hpp)
#include "../common/PluginExtras.hpp"
#include <cstdio>
#include <cmath>
#include <vector>

using namespace afx;
static const double FS = 48000.0;
static int failures = 0;
static void check(bool ok, const char* what, double v) { std::printf("[%s] %-60s %10.3f\n", ok ? "PASS" : "FAIL", what, v); if (!ok) ++failures; }

// a fake "plugin": a gain stage with a fixed latency, processing in place
struct DelayGain {
    float gain = 1.f; uint32_t lat; std::vector<float> buf[2]; uint32_t pos = 0;
    explicit DelayGain(uint32_t l) : lat(l) { buf[0].assign(l + 1, 0.f); buf[1].assign(l + 1, 0.f); }
    void process(const float** in, float** out, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i) for (int c = 0; c < 2; ++c) {
            const float x = in[c][i];
            buf[c][pos] = x;
            out[c][i] = buf[c][(pos + 1) % (lat + 1)] * gain;
            if (c == 1) pos = (pos + 1) % (lat + 1);
        }
    }
};

int main() {
    // 1) glide: a jump from 0 to 1 reaches ~1 in 25 ms * 5 and never steps by more than a small amount
    {
        ParamGlide g; g.init(1); g.setKind(0, ParamGlide::kLinear, 0.f, 1.f); g.set(0, 0.f);
        float v = 0.f; g.step(32, FS, [&](uint32_t, float x) { v = x; });
        g.set(0, 1.f);
        float maxStep = 0.f, prev = v;
        for (int k = 0; k < 300; ++k) { g.step(32, FS, [&](uint32_t, float x) { v = x; }); maxStep = std::max(maxStep, std::fabs(v - prev)); prev = v; }
        check(std::fabs(v - 1.f) < 1e-3f, "glide settles on the target", v);
        check(maxStep < 0.08f, "glide moves in small steps (largest step)", maxStep);
    }
    // 2) log glide halfway point is the geometric mean
    {
        ParamGlide g; g.init(1); g.setKind(0, ParamGlide::kLog, 20.f, 20000.f); g.set(0, 100.f);
        float v = 0.f; g.step(32, FS, [&](uint32_t, float x) { v = x; });
        g.set(0, 10000.f);
        for (int k = 0; k < 2000 && v < 999.f; ++k) g.step(1, FS, [&](uint32_t, float x) { v = x; });
        check(v > 900.f && v < 1100.f, "log glide passes 1 kHz between 100 Hz and 10 kHz", v);
    }
    // 3) jump params move at once
    {
        ParamGlide g; g.init(1); g.setKind(0, ParamGlide::kJump, 0.f, 3.f); g.set(0, 0.f);
        float v = -1.f; g.step(32, FS, [&](uint32_t, float x) { v = x; });
        g.set(0, 2.f); g.step(32, FS, [&](uint32_t, float x) { v = x; });
        check(v == 2.f, "switch/choice params jump straight to the value", v);
    }
    // 4) bypass on a latent plugin running in place: output equals input delayed by the latency (no comb filter)
    {
        const uint32_t lat = 480, N = 48000;
        DelayGain fx(lat); fx.gain = 0.25f;
        ParamGlide g; g.init(0);
        SoftBypass b; b.init(2, 4096); b.setLatency(lat); b.setOn(true); b.reset();
        std::vector<float> L(N), R(N), refL(N);
        for (uint32_t i = 0; i < N; ++i) { L[i] = std::sin(2 * M_PI * 440 * i / FS); R[i] = L[i]; refL[i] = L[i]; }
        float* io[2] = { L.data(), R.data() };
        for (uint32_t off = 0; off < N; off += 512) {
            const uint32_t n = std::min<uint32_t>(512, N - off);
            const float* in[2] = { io[0] + off, io[1] + off }; float* out[2] = { io[0] + off, io[1] + off };
            runChunked(n, FS, g, b, [](uint32_t, float) {}, in, 2, out, 2, [&](const float** i, float** o, uint32_t k) { fx.process(i, o, k); });
        }
        double err = 0;
        for (uint32_t i = lat + 1000; i < N; ++i) err = std::max(err, (double)std::fabs(L[i] - refL[i - lat]));
        check(err < 1e-5, "bypassed output = dry delayed by the latency (in place)", err);
    }
    // 5) switching bypass mid-signal is click-free: largest sample-to-sample jump stays near the signal's own slope
    {
        const uint32_t N = 48000;
        DelayGain fx(0); fx.gain = -1.f;   // worst case: processed is the inverted dry
        ParamGlide g; g.init(0);
        SoftBypass b; b.init(2, 0); b.setOn(false); b.reset();
        std::vector<float> L(N), R(N);
        for (uint32_t i = 0; i < N; ++i) { L[i] = 0.5f * std::sin(2 * M_PI * 100 * i / FS); R[i] = L[i]; }
        std::vector<float> oL(N), oR(N);
        for (uint32_t off = 0; off < N; off += 256) {
            if (off == 24064) b.setOn(true);
            const uint32_t n = std::min<uint32_t>(256, N - off);
            const float* in[2] = { L.data() + off, R.data() + off }; float* out[2] = { oL.data() + off, oR.data() + off };
            runChunked(n, FS, g, b, [](uint32_t, float) {}, in, 2, out, 2, [&](const float** i, float** o, uint32_t k) { fx.process(i, o, k); });
        }
        float maxJump = 0.f;
        for (uint32_t i = 1; i < N; ++i) maxJump = std::max(maxJump, std::fabs(oL[i] - oL[i - 1]));
        const float slope = 0.5f * 2 * (float)M_PI * 100 / (float)FS;
        check(maxJump < slope * 2.f, "bypass crossfade has no click (max jump / signal slope)", maxJump / slope);
        check(std::fabs(oL[N - 100] - L[N - 100]) < 1e-6f, "after the fade the output is the dry signal", std::fabs(oL[N - 100] - L[N - 100]));
    }
    std::printf(failures ? "%d FAILURES\n" : "ALL PASSED (0 failures)\n", failures);
    return failures ? 1 : 0;
}
