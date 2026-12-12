// StreamingIdiot app module: one plugin's DSP as a small WebAssembly module, so apps (the Recital Show Player)
// run exactly the same processing as the VST3/CLAP plugin and can take new versions without an app update.
//
// The interface is plain C (see README.md, "Module interface"). Each module holds one instance of its effect.
// Parameters are the plugin's own: same numbers, ranges and defaults. They glide like the plugin's (ParamGlide)
// and bypass crossfades like the plugin's (SoftBypass), because this uses the same helpers.
#pragma once
#include <cstdlib>
#include <cstdint>
#include "Version.hpp"
#include "PluginExtras.hpp"

// No exceptions in the module: plain allocation, abort if memory runs out.
void* operator new(size_t n) { void* p = std::malloc(n ? n : 1); if (!p) std::abort(); return p; }
void* operator new[](size_t n) { return operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }
void operator delete[](void* p, size_t) noexcept { std::free(p); }

#define SI_STR2(x) #x
#define SI_STR(x) SI_STR2(x)
#define SI_EXPORT(name) extern "C" __attribute__((export_name(#name)))

// Interface version. An app refuses a module whose major interface version it doesn't know.
static const int kSiAbi = 1;
static const uint32_t kSiMaxBlock = 1024;

// Flags of si_param_flags
enum : uint32_t { kSiLog = 1, kSiToggle = 2, kSiOutput = 4, kSiInteger = 8 };

// What each module provides (defined in its own .cpp):
//   const char* moduleId(); const char* moduleName(); uint32_t paramCount();
//   ParamDesc paramDesc(uint32_t); float meter(uint32_t i, bool& isMeter);
//   void engineSetRate(double); void engineSet(uint32_t, float); void engineReset();
//   void engineProcess(const float* inL, const float* inR, float* outL, float* outR, uint32_t n);
struct ParamDesc { const char* name; const char* symbol; const char* unit; float min, max, def; uint32_t flags; };
const char* moduleId();
const char* moduleName();
uint32_t paramCount();
ParamDesc paramDesc(uint32_t i);
float meterValue(uint32_t i, bool& isMeter);
void engineSetRate(double fs);
void engineSet(uint32_t i, float v);
void engineReset();
void engineProcess(const float* inL, const float* inR, float* outL, float* outR, uint32_t n);

namespace simod {
static float inBuf[2][kSiMaxBlock], outBuf[2][kSiMaxBlock];
static afx::ParamGlide glide;
static afx::SoftBypass bypass;
static double rate = 48000.0;
static bool ready = false;
static uint32_t noise = 22222u;

static void setup() {
    if (ready) return;
    ready = true;
    const uint32_t n = paramCount();
    glide.init(n);
    for (uint32_t i = 0; i < n; ++i) {
        const ParamDesc d = paramDesc(i);
        glide.set(i, d.def);
        const bool jump = (d.flags & (kSiOutput | kSiToggle | kSiInteger)) != 0;
        glide.setKind(i, jump ? afx::ParamGlide::kJump : (d.flags & kSiLog) ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, d.min, d.max);
    }
    bypass.init(2, 0);
}
static ParamDesc descOr(uint32_t i) { return i < paramCount() ? paramDesc(i) : ParamDesc{ "", "", "", 0.f, 0.f, 0.f, 0 }; }
}

SI_EXPORT(si_abi) int si_abi() { return kSiAbi; }
SI_EXPORT(si_id) const char* si_id() { return moduleId(); }
SI_EXPORT(si_name) const char* si_name() { return moduleName(); }
SI_EXPORT(si_version) const char* si_version() { return SI_STR(SI_VERSION_MAJOR) "." SI_STR(SI_VERSION_MINOR) "." SI_STR(SI_VERSION_PATCH); }
SI_EXPORT(si_max_block) uint32_t si_max_block() { return kSiMaxBlock; }
SI_EXPORT(si_latency) uint32_t si_latency() { return 0; }

SI_EXPORT(si_param_count) uint32_t si_param_count() { return paramCount(); }
SI_EXPORT(si_param_name) const char* si_param_name(uint32_t i) { return simod::descOr(i).name; }
SI_EXPORT(si_param_symbol) const char* si_param_symbol(uint32_t i) { return simod::descOr(i).symbol; }
SI_EXPORT(si_param_unit) const char* si_param_unit(uint32_t i) { return simod::descOr(i).unit; }
SI_EXPORT(si_param_min) float si_param_min(uint32_t i) { return simod::descOr(i).min; }
SI_EXPORT(si_param_max) float si_param_max(uint32_t i) { return simod::descOr(i).max; }
SI_EXPORT(si_param_def) float si_param_def(uint32_t i) { return simod::descOr(i).def; }
SI_EXPORT(si_param_flags) uint32_t si_param_flags(uint32_t i) { return simod::descOr(i).flags; }

// Start (or restart) at a sample rate. Parameters keep their values.
SI_EXPORT(si_init) void si_init(double fs) {
    simod::setup();
    simod::rate = fs > 1000.0 ? fs : 48000.0;
    engineSetRate(simod::rate);
    simod::glide.snap();
    for (uint32_t i = 0; i < paramCount(); ++i) engineSet(i, simod::glide.value(i));
    engineReset();
    simod::bypass.reset();
}
// Set a parameter (it glides there over about 25 ms, like the plugin). Values are clamped to the range.
SI_EXPORT(si_set) void si_set(uint32_t i, float v) {
    simod::setup();
    if (i >= paramCount()) return;
    const ParamDesc d = paramDesc(i);
    if (d.flags & kSiOutput) return;
    if (!(v == v)) v = d.def;   // NaN
    simod::glide.set(i, v < d.min ? d.min : v > d.max ? d.max : v);
}
// A parameter's value, or for a meter its latest reading.
SI_EXPORT(si_get) float si_get(uint32_t i) {
    simod::setup();
    bool isMeter = false;
    const float m = meterValue(i, isMeter);
    return isMeter ? m : simod::glide.value(i);
}
// Click-free bypass (20 ms crossfade), like the plugin's bypass button.
SI_EXPORT(si_bypass) void si_bypass(int on) { simod::setup(); simod::bypass.setOn(on != 0); }
SI_EXPORT(si_reset) void si_reset() { engineReset(); simod::bypass.reset(); }
// Audio buffers: write n samples per channel into si_in(0..1), call si_process(n), read si_out(0..1).
SI_EXPORT(si_in) float* si_in(int c) { return simod::inBuf[c ? 1 : 0]; }
SI_EXPORT(si_out) float* si_out(int c) { return simod::outBuf[c ? 1 : 0]; }
SI_EXPORT(si_process) void si_process(uint32_t n) {
    simod::setup();
    if (n > kSiMaxBlock) n = kSiMaxBlock;
    // WebAssembly can't flush denormals to zero like the plugins do (FTZ), and filters ringing down to
    // denormal values get very slow. A hiss far below hearing (about -360 dB) keeps every state normal.
    for (int c = 0; c < 2; ++c)
        for (uint32_t i = 0; i < n; ++i) { simod::noise = simod::noise * 1664525u + 1013904223u; simod::inBuf[c][i] += (float)(int32_t)simod::noise * 4.6e-28f; }
    const float* in[2] = { simod::inBuf[0], simod::inBuf[1] };
    float* out[2] = { simod::outBuf[0], simod::outBuf[1] };
    afx::runChunked(n, simod::rate, simod::glide, simod::bypass, [](uint32_t i, float v) { engineSet(i, v); },
        in, 2, out, 2, [](const float** a, float** b, uint32_t k) { engineProcess(a[0], a[1], b[0], b[1], k); });
}
