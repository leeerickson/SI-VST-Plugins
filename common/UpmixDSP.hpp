// Upmixer: stereo in, 5.1 out (channel order L R C LFE Ls Rs).
//
//  1. STFT analysis of L/R. Per frequency bin, sound that is the same in both channels
//     (high similarity) is moved to the centre; the uncorrelated part (low coherence)
//     is copied to the surrounds as ambience.
//  2. LFE: low-passed mono bass.
//  3. Environment: reflections computed from the space's geometry (image sources for rooms,
//     ground / buildings / trees / rock walls outdoors), each panned to the five speakers
//     from the direction it arrives from, plus a decorrelated 4-output reverb tail.
//  The STFT adds kFrame samples of latency; every other path is delayed to match.
#pragma once
#include "DspCommon.hpp"
#include <vector>
#include <complex>

enum UpmixParam : uint32_t {
    umEnv = 0, umCenter, umSurround, umLfe, umRoom, umWidth, umDistance, umDownmix, umLfeFreq, umSurDelay,
    umLvlL, umLvlR, umLvlC, umLvlLfe, umLvlLs, umLvlRs,
    kUpmixParamCount
};

static const int kEnvCount = 13;
static const char* const kEnvNames[kEnvCount] = {
    "Small Room", "Studio", "Living Room", "Club", "Concert Hall", "Arena", "Church",
    "Open Field", "Park", "City Street", "Forest", "Stadium", "Canyon" };
static const char* const kEnvAbout[kEnvCount] = {
    "close, boxy walls", "tight and controlled", "soft furnishings", "low ceiling, lively",
    "rich, long, warm", "huge and echoing", "stone, very long tail",
    "just the ground", "a few trees around", "buildings either side", "scattered, soft echoes",
    "the bowl answers back", "distant rock walls" };

struct UpmixParamInfo { const char* name; const char* symbol; const char* unit; float min, max, def; bool log, output, integer, boolean; };

inline UpmixParamInfo getUpmixParamInfo(uint32_t i) {
    switch (i) {
    case umEnv:      return { "Environment", "env",      "",    0.f, (float)(kEnvCount - 1), 2.f, false, false, true,  false };
    case umCenter:   return { "Center",      "center",   "%",   0.f, 100.f,  60.f, false, false, false, false };
    case umSurround: return { "Surround",    "surround", "%",   0.f, 100.f,  50.f, false, false, false, false };
    case umLfe:      return { "LFE",         "lfe",      "%",   0.f, 100.f,  50.f, false, false, false, false };
    case umRoom:     return { "Room",        "room",     "%",   0.f, 100.f,  40.f, false, false, false, false };
    case umWidth:    return { "Width",       "width",    "%",   0.f, 150.f, 100.f, false, false, false, false };
    case umDistance: return { "Distance",    "distance", "%",   0.f, 100.f,  35.f, false, false, false, false };
    case umDownmix:  return { "Hear as Stereo","downmix","",    0.f,   1.f,   0.f, false, false, true,  true  };
    case umLfeFreq:  return { "LFE Crossover","lfefreq", "Hz", 60.f, 150.f, 100.f, true,  false, false, false };
    case umSurDelay: return { "Surround Delay","surdelay","ms",  0.f,  30.f,  12.f, false, false, false, false };
    case umLvlL:     return { "Level L",   "lvl_l",   "dB", -60.f, 6.f, -60.f, false, true, false, false };
    case umLvlR:     return { "Level R",   "lvl_r",   "dB", -60.f, 6.f, -60.f, false, true, false, false };
    case umLvlC:     return { "Level C",   "lvl_c",   "dB", -60.f, 6.f, -60.f, false, true, false, false };
    case umLvlLfe:   return { "Level LFE", "lvl_lfe", "dB", -60.f, 6.f, -60.f, false, true, false, false };
    case umLvlLs:    return { "Level Ls",  "lvl_ls",  "dB", -60.f, 6.f, -60.f, false, true, false, false };
    case umLvlRs:    return { "Level Rs",  "lvl_rs",  "dB", -60.f, 6.f, -60.f, false, true, false, false };
    }
    return { "?", "unknown", "", 0.f, 1.f, 0.f, false, false, false, false };
}

namespace afx {

// in-place radix-2 complex FFT (n a power of two). inverse is unscaled.
inline void fftInPlace(std::complex<float>* a, int n, bool inverse) {
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = 2 * kPi / len * (inverse ? 1 : -1);
        const std::complex<float> wl((float)std::cos(ang), (float)std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<float> w(1.f, 0.f);
            for (int k = 0; k < len / 2; ++k) {
                const std::complex<float> u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v; a[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Speaker angles (degrees, 0 = front, positive = right): L -30, C 0, R +30, Rs +110, Ls -110
// Pairwise constant-power panning around the circle. Output order L R C Ls Rs (no LFE).
inline void panAngle(float deg, float g[5]) {
    static const float ang[5] = { -30.f, 0.f, 30.f, 110.f, 250.f };   // L C R Rs Ls (going clockwise)
    static const int   idx[5] = { 0, 2, 1, 4, 3 };                     // -> output slot L R C Ls Rs
    float a = std::fmod(deg + 360.f + 30.f, 360.f) - 30.f;             // range -30 .. 330
    for (int i = 0; i < 5; ++i) g[i] = 0.f;
    for (int i = 0; i < 5; ++i) {
        const float a0 = ang[i], a1 = i == 4 ? 330.f : ang[i + 1];
        if (a >= a0 && a <= a1) {
            const float t = (a - a0) / (a1 - a0);
            g[idx[i]] = std::cos(t * 1.5707963f);
            g[idx[i == 4 ? 0 : i + 1]] = std::sin(t * 1.5707963f);
            return;
        }
    }
    g[0] = 1.f;
}

class UpmixEngine {
public:
    static constexpr int kFrame = 1024, kHop = 256, kBins = kFrame / 2 + 1;
    static constexpr int kLatency = kFrame;
    static constexpr int kMaxTaps = 48;

    float params[kUpmixParamCount] = {};
    float meter[6] = { -60, -60, -60, -60, -60, -60 };

    UpmixEngine() {
        for (uint32_t i = 0; i < kUpmixParamCount; ++i) params[i] = getUpmixParamInfo(i).def;
        for (int i = 0; i < kFrame; ++i) win[i] = (float)std::sqrt(0.5 - 0.5 * std::cos(2 * kPi * i / kFrame));   // sqrt-Hann (periodic)
        setSampleRate(48000.0);
    }

    void setParam(uint32_t i, float v) {
        if (i >= kUpmixParamCount) return;
        if ((i == umEnv || i == umDistance) && params[i] != v) geoDirty = true;
        params[i] = v; dirty = true;
    }

    void setSampleRate(double fs) {
        fs_ = fs;
        const size_t lat = kLatency + 4;
        for (int c = 0; c < 6; ++c) latBuf[c].assign(lat, 0.f);
        const size_t er = (size_t)(fs * 2.6) + 8;
        for (int c = 0; c < 2; ++c) erBuf[c].assign(er, 0.f);
        for (int c = 0; c < 2; ++c) surBuf[c].assign((size_t)(fs * 0.04) + 8, 0.f);
        for (int k = 0; k < 8; ++k) fdn[k].assign((size_t)(fs * 0.35) + 8, 0.f);
        for (int k = 0; k < 6; ++k) apBuf[k].assign((size_t)(fs * 0.02) + 8, 0.f);
        dirty = geoDirty = true;
        reset();
    }

    void reset() {
        for (int c = 0; c < 6; ++c) std::fill(latBuf[c].begin(), latBuf[c].end(), 0.f);
        for (auto& b : erBuf) std::fill(b.begin(), b.end(), 0.f);
        for (auto& b : surBuf) std::fill(b.begin(), b.end(), 0.f);
        for (auto& b : fdn) std::fill(b.begin(), b.end(), 0.f);
        for (auto& b : apBuf) std::fill(b.begin(), b.end(), 0.f);
        for (int c = 0; c < 2; ++c) for (int i = 0; i < kFrame; ++i) inFifo[c][i] = 0.f;
        for (int o = 0; o < 5; ++o) for (int i = 0; i < 2 * kFrame; ++i) ola[o][i] = 0.f;
        for (int k = 0; k < kBins; ++k) { sll[k] = srr[k] = 1e-9f; slr[k] = 0.f; }
        for (int k = 0; k < 8; ++k) { fdnLp[k] = 0.f; }
        lfeLP.reset(); lfeLP2.reset(); for (auto& b : surLP) b.reset(); for (auto& b : reflLP) b.reset();
        fifoPos = 0; latPos = 0; erPos = 0; surPos = 0; fdnPos = 0; apPos = 0; olaPos = 0;
        update();
    }

    // in[0..5], out[0..5]: L R C LFE Ls Rs. Only L/R are analysed; anything already on
    // C / LFE / Ls / Rs (a real 5.1 clip) is passed through, delayed to stay aligned.
    void process(const float* const* in, float* const* out, uint32_t n) {
        if (dirty) update();
        const float center = params[umCenter] * 0.01f, sur = params[umSurround] * 0.01f, lfe = params[umLfe] * 0.01f;
        const float room = params[umRoom] * 0.01f, width = params[umWidth] * 0.01f;
        const bool downmix = params[umDownmix] > 0.5f;
        const size_t LB = latBuf[0].size(), EB = erBuf[0].size(), SB = surBuf[0].size();
        const int surD = std::max(1, (int)(params[umSurDelay] * 0.001 * fs_));
        float pk[6] = {};
        const float roomG = room * 1.2f, tailG = room * tailLevel;

        for (uint32_t i = 0; i < n; ++i) {
            const float xL = in[0][i], xR = in[1][i];

            // ---- STFT input / output ----
            inFifo[0][fifoPos] = xL; inFifo[1][fifoPos] = xR;
            float y[5];   // L' R' C ambL ambR, kFrame samples late
            for (int o = 0; o < 5; ++o) y[o] = ola[o][olaPos];
            for (int o = 0; o < 5; ++o) ola[o][olaPos] = 0.f;
            olaPos = (olaPos + 1) % (2 * kFrame);
            fifoPos = (fifoPos + 1) % kFrame;
            if (++hopCount == kHop) { hopCount = 0; runFrame(center); }

            // ---- latency-matched raw input for the time-domain paths ----
            float d[6];
            for (int c = 0; c < 6; ++c) { latBuf[c][latPos] = in[c][i]; d[c] = latBuf[c][(latPos + LB - kLatency) % LB]; }
            latPos = (latPos + 1) % LB;
            const float dL = d[0], dR = d[1], dM = 0.5f * (dL + dR);

            // ---- LFE ----
            const float lfeOut = lfeLP2.process(lfeLP.process(dM)) * lfe * 1.4f + d[3];

            // ---- front stage width (mid/side on what's left after the centre came out) ----
            const float m = 0.5f * (y[0] + y[1]), s = 0.5f * (y[0] - y[1]) * width;
            float oL = m + s, oR = m - s, oC = y[2] * 1.41421356f + d[2];

            // ---- surrounds: delayed, decorrelated, softened ambience ----
            surBuf[0][surPos] = y[3]; surBuf[1][surPos] = y[4];
            float aL = surBuf[0][(surPos + SB - surD) % SB], aR = surBuf[1][(surPos + SB - surD) % SB];
            surPos = (surPos + 1) % SB;
            aL = surLP[0].process(allpassChain(0, aL)) * sur * 1.6f;
            aR = surLP[1].process(allpassChain(3, aR)) * sur * 1.6f;
            if (++apPos >= (int)apBuf[0].size()) apPos = 0;
            float oLs = aL + d[4], oRs = aR + d[5];

            // ---- environment: geometric reflections ----
            erBuf[0][erPos] = dL; erBuf[1][erPos] = dR;
            float rf[5] = { 0, 0, 0, 0, 0 };
            if (roomG > 0.f) {
                for (int t = 0; t < nTaps; ++t) {
                    const Tap& tp = taps[t];
                    const float v = erBuf[tp.src][(erPos + EB - tp.delay) % EB] * tp.gain;
                    for (int k = 0; k < 5; ++k) rf[k] += v * tp.pan[k];
                }
                for (int k = 0; k < 5; ++k) rf[k] = reflLP[k].process(rf[k]) * roomG;
            }
            // ---- reverb tail: 8-line FDN, four decorrelated outputs ----
            float tL = 0, tR = 0, tLs = 0, tRs = 0;
            if (tailG > 0.f && rt60 > 0.05f) {
                const size_t FB = fdn[0].size();
                const float pre = erBuf[0][(erPos + EB - tailPre) % EB] + erBuf[1][(erPos + EB - tailPre) % EB];
                float o[8];
                for (int k = 0; k < 8; ++k) o[k] = fdn[k][(fdnPos + FB - fdnLen[k]) % FB];
                // Hadamard 8
                float h[8];
                for (int k = 0; k < 8; ++k) h[k] = o[k];
                for (int len = 1; len < 8; len <<= 1)
                    for (int a = 0; a < 8; a += len * 2)
                        for (int b = a; b < a + len; ++b) { const float u = h[b], v = h[b + len]; h[b] = u + v; h[b + len] = u - v; }
                for (int k = 0; k < 8; ++k) {
                    fdnLp[k] += fdnDampA * (h[k] * 0.35355339f * fdnG[k] - fdnLp[k]);
                    fdn[k][fdnPos] = fdnLp[k] + pre * 0.25f * ((k & 1) ? -1.f : 1.f);
                }
                fdnPos = (fdnPos + 1) % FB;
                tL = (o[0] - o[1]) * tailG; tR = (o[2] - o[3]) * tailG;
                tLs = (o[4] + o[5]) * tailG * 1.2f; tRs = (o[6] + o[7]) * tailG * 1.2f;
            }
            erPos = (erPos + 1) % EB;

            oL += rf[0] + tL; oR += rf[1] + tR; oC += rf[2] * 0.7f;
            oLs += rf[3] + tLs; oRs += rf[4] + tRs;

            float o6[6] = { oL, oR, oC, lfeOut, oLs, oRs };
            if (downmix) {   // ITU-style fold-down so you can check it still works on stereo
                const float k = 0.70710678f;
                o6[0] = oL + k * oC + k * oLs; o6[1] = oR + k * oC + k * oRs;
                o6[2] = o6[3] = o6[4] = o6[5] = 0.f;
            }
            for (int c = 0; c < 6; ++c) { out[c][i] = o6[c]; pk[c] = std::max(pk[c], std::fabs(o6[c])); }
        }
        static const int order[6] = { 0, 1, 2, 3, 4, 5 };
        for (int c = 0; c < 6; ++c) meter[order[c]] = std::max(-60.f, gainToDb(pk[c]));
    }

    // for the UI: the reflections currently in use (positions are not needed, angles are)
    int tapCount() const { return nTaps; }

private:
    struct Tap { int src; size_t delay; float gain; float pan[5]; };
    double fs_ = 48000.0;
    bool dirty = true, geoDirty = true;

    // STFT
    float win[kFrame];
    float inFifo[2][kFrame] = {};
    float ola[5][2 * kFrame] = {};
    int fifoPos = 0, olaPos = 0, hopCount = 0;
    float sll[kBins], srr[kBins];
    std::complex<float> slr[kBins];
    float specA = 0.9f;

    std::vector<float> latBuf[6];
    size_t latPos = 0;
    Biquad lfeLP, lfeLP2, surLP[2], reflLP[5];
    std::vector<float> surBuf[2];
    size_t surPos = 0;
    std::vector<float> apBuf[6];
    int apLen[6] = {}, apPos = 0;

    std::vector<float> erBuf[2];
    size_t erPos = 0;
    Tap taps[2 * kMaxTaps];
    int nTaps = 0;

    std::vector<float> fdn[8];
    size_t fdnPos = 0, fdnLen[8] = {}, tailPre = 1;
    float fdnG[8] = {}, fdnLp[8] = {}, fdnDampA = 0.5f, rt60 = 0.f, tailLevel = 0.f;

    float allpassChain(int first, float x) {
        for (int k = first; k < first + 3; ++k) {
            std::vector<float>& b = apBuf[k];
            const size_t B = b.size();
            const float dl = b[((size_t)apPos + B - apLen[k]) % B];
            const float v = x + 0.55f * dl;
            b[apPos] = v;
            x = dl - 0.55f * v;
        }
        return x;
    }

    std::complex<float> L[kFrame], R[kFrame], Y[5][kFrame];   // scratch, kept off the audio thread's stack

    void runFrame(float centerAmt) {
        for (int i = 0; i < kFrame; ++i) {
            const int p = (fifoPos + i) % kFrame;   // oldest first
            L[i] = std::complex<float>(inFifo[0][p] * win[i], 0.f);
            R[i] = std::complex<float>(inFifo[1][p] * win[i], 0.f);
        }
        fftInPlace(L, kFrame, false); fftInPlace(R, kFrame, false);

        const float sur = params[umSurround] > 0.05f ? 1.f : 0.f;
        for (int k = 0; k < kBins; ++k) {
            const std::complex<float> l = L[k], r = R[k];
            sll[k] = specA * sll[k] + (1 - specA) * std::norm(l);
            srr[k] = specA * srr[k] + (1 - specA) * std::norm(r);
            slr[k] = specA * slr[k] + (1 - specA) * (l * std::conj(r));
            const float cross = std::abs(slr[k]);
            const float psi = std::min(1.f, 2.f * cross / (sll[k] + srr[k] + 1e-12f));        // similarity
            const float phi = std::min(1.f, cross / std::sqrt(sll[k] * srr[k] + 1e-20f));     // coherence
            const float gc = centerAmt * psi * psi * psi;
            const std::complex<float> c = gc * 0.5f * (l + r);
            const std::complex<float> lp = l - c, rp = r - c;
            const float ga = sur * std::sqrt(std::max(0.f, 1.f - phi));
            Y[0][k] = lp; Y[1][k] = rp; Y[2][k] = c; Y[3][k] = lp * ga; Y[4][k] = rp * ga;
        }
        // Hermitian mirror, inverse, window, overlap-add
        const float norm = 1.f / (kFrame * 2.f);     // sqrt-Hann squared = Hann, which sums to 2 at 75% overlap
        for (int o = 0; o < 5; ++o) {
            for (int k = 1; k < kFrame / 2; ++k) Y[o][kFrame - k] = std::conj(Y[o][k]);
            Y[o][0] = std::complex<float>(Y[o][0].real(), 0.f);
            Y[o][kFrame / 2] = std::complex<float>(Y[o][kFrame / 2].real(), 0.f);
            fftInPlace(Y[o], kFrame, true);
            for (int i = 0; i < kFrame; ++i) {
                // this frame's first sample lines up kFrame - kHop samples ahead of "now" + hop
                const int p = (olaPos + i) % (2 * kFrame);
                ola[o][p] += Y[o][i].real() * win[i] * norm;
            }
        }
    }

    void update() {
        dirty = false;
        specA = (float)std::exp(-(double)kHop / (fs_ * 0.06));
        lfeLP.lowpass(fs_, params[umLfeFreq], kSqrtHalf);
        lfeLP2.lowpass(fs_, params[umLfeFreq], kSqrtHalf);
        for (auto& b : surLP) b.lowpass(fs_, 9000.0, 0.6);
        static const float apMs[6] = { 4.7f, 7.3f, 11.1f, 5.3f, 8.9f, 12.7f };
        for (int k = 0; k < 6; ++k) apLen[k] = std::max(1, (int)(apMs[k] * 0.001 * fs_));
        if (geoDirty) { geoDirty = false; buildEnvironment(); }
    }

    // ---------- environments ----------
    struct Env { float W, D, H, refl, rt60, tail, damp, air; int kind; };   // kind 0 room, 1 field, 2 park, 3 street, 4 forest, 5 stadium, 6 canyon
    static Env envDef(int e) {
        static const Env E[kEnvCount] = {
            {  4.f,  5.f,  2.5f, 0.70f, 0.40f, 0.22f, 6000.f, 14000.f, 0 },  // Small Room
            {  6.f,  7.f,  3.0f, 0.55f, 0.30f, 0.14f, 8000.f, 16000.f, 0 },  // Studio
            {  5.f,  7.f,  2.6f, 0.62f, 0.50f, 0.20f, 5000.f, 13000.f, 0 },  // Living Room
            { 12.f, 18.f,  4.0f, 0.68f, 1.00f, 0.30f, 4500.f, 12000.f, 0 },  // Club
            { 25.f, 40.f, 15.0f, 0.80f, 2.20f, 0.42f, 5000.f, 11000.f, 0 },  // Concert Hall
            { 60.f, 80.f, 25.0f, 0.75f, 3.50f, 0.46f, 3500.f,  8000.f, 0 },  // Arena
            { 18.f, 45.f, 20.0f, 0.88f, 4.50f, 0.55f, 4000.f,  9000.f, 0 },  // Church
            {  0.f,  0.f,  0.0f, 0.60f, 0.00f, 0.00f, 9000.f, 12000.f, 1 },  // Open Field
            {  0.f,  0.f,  0.0f, 0.45f, 0.40f, 0.08f, 6000.f, 11000.f, 2 },  // Park
            { 14.f,  0.f,  0.0f, 0.72f, 1.20f, 0.18f, 4000.f, 10000.f, 3 },  // City Street
            {  0.f,  0.f,  0.0f, 0.30f, 1.00f, 0.12f, 2500.f,  8000.f, 4 },  // Forest
            {160.f,  0.f,  0.0f, 0.55f, 2.50f, 0.30f, 3500.f,  7000.f, 5 },  // Stadium
            {  0.f,  0.f,  0.0f, 0.70f, 3.00f, 0.10f, 3000.f,  6000.f, 6 },  // Canyon
        };
        return E[std::max(0, std::min(kEnvCount - 1, e))];
    }

    void addTap(int src, float sx, float sy, float lx, float ly, float extraPath, float gain, float direct) {
        if (nTaps >= 2 * kMaxTaps) return;
        const float dx = sx - lx, dy = sy - ly;
        const float dist = std::sqrt(dx * dx + dy * dy) + extraPath;
        const float rel = dist - direct;   // arrives this much later than the direct sound
        if (rel < 0.5f) return;
        Tap& t = taps[nTaps++];
        t.src = src;
        t.delay = std::min(erBuf[0].size() - 2, (size_t)(dist / 343.f * fs_));
        t.gain = gain * std::min(1.f, direct / std::max(dist, 0.3f));
        // listener faces -y (towards the stage); angle 0 = front, positive = right
        panAngle(std::atan2(dx, -dy) * 57.29578f, t.pan);
    }

    void buildEnvironment() {
        nTaps = 0;
        const int e = (int)std::lround(params[umEnv]);
        const Env E = envDef(e);
        const float dist01 = params[umDistance] * 0.01f;
        rt60 = E.rt60; tailLevel = E.tail;

        if (E.kind == 0) {
            // shoebox: stage along the front wall (y = 0), listener on the centre line
            const float W = E.W, D = E.D, H = E.H;
            const float ly = D * (0.18f + 0.70f * dist01), lx = 0.f, zh = 1.2f;
            const float srcY = std::min(1.5f, D * 0.2f);
            for (int s = 0; s < 2; ++s) {
                const float sx = (s ? 1.f : -1.f) * W * 0.22f, sy = srcY;
                const float direct = std::sqrt((sx - lx) * (sx - lx) + (sy - ly) * (sy - ly));
                const float a = E.refl;
                // first order: side walls, front, back
                addTap(s, -W - sx, sy, lx, ly, 0, a, direct);           // left wall  (x = -W/2)
                addTap(s,  W - sx, sy, lx, ly, 0, a, direct);           // right wall (x = +W/2)
                addTap(s, sx, -sy, lx, ly, 0, a, direct);               // front wall (y = 0)
                addTap(s, sx, 2 * D - sy, lx, ly, 0, a, direct);        // back wall  (y = D)
                // floor and ceiling: same direction, longer path
                const float hz = std::sqrt(direct * direct + (2 * zh) * (2 * zh)) - direct;
                const float hc = std::sqrt(direct * direct + (2 * (H - zh)) * (2 * (H - zh))) - direct;
                addTap(s, sx, sy, lx, ly, hz, a * 0.9f, direct);
                addTap(s, sx, sy, lx, ly, hc, a * 0.8f, direct);
                // second order: wall pairs
                const float a2 = a * a;
                addTap(s, -W - sx, -sy, lx, ly, 0, a2, direct);
                addTap(s,  W - sx, -sy, lx, ly, 0, a2, direct);
                addTap(s, -W - sx, 2 * D - sy, lx, ly, 0, a2, direct);
                addTap(s,  W - sx, 2 * D - sy, lx, ly, 0, a2, direct);
                addTap(s, 2 * W + sx, sy, lx, ly, 0, a2, direct);     // left then right
                addTap(s, -2 * W + sx, sy, lx, ly, 0, a2, direct);
                addTap(s, sx, 2 * D + sy, lx, ly, 0, a2, direct);     // back then front
                addTap(s, sx, -2 * D + sy, lx, ly, 0, a2, direct);
            }
        } else {
            // outdoors: the stage is in front of you, further away as Distance goes up
            const float sd = 3.f + 30.f * dist01;
            uint32_t seed = 12345u + (uint32_t)e * 7919u;
            auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.f; };
            for (int s = 0; s < 2; ++s) {
                const float sx = (s ? 1.f : -1.f) * 2.5f, sy = -sd;   // listener at origin
                const float direct = std::sqrt(sx * sx + sy * sy);
                const float ground = std::sqrt(direct * direct + 3.4f * 3.4f) - direct;   // both ~1.7 m up
                addTap(s, sx, sy, 0, 0, ground, E.refl, direct);
                if (E.kind == 2 || E.kind == 4) {   // park / forest: trees scattered around
                    const int trees = E.kind == 2 ? 7 : 22;
                    for (int t = 0; t < trees; ++t) {
                        const float ang = rnd() * 6.2831853f, r = (E.kind == 2 ? 8.f : 3.f) + rnd() * (E.kind == 2 ? 22.f : 26.f);
                        const float tx = r * std::sin(ang), ty = -r * std::cos(ang);
                        // path: source -> tree -> listener; arrives from the tree's direction
                        const float toTree = std::sqrt((tx - sx) * (tx - sx) + (ty - sy) * (ty - sy));
                        const float extra = toTree + r - std::sqrt(tx * tx + ty * ty);
                        addTap(s, tx, ty, 0, 0, extra - 0.f, E.refl * (0.5f + 0.5f * rnd()), direct);
                    }
                } else if (E.kind == 3) {   // street: buildings at x = +-W/2, repeating flutter
                    const float W = E.W;
                    float g = E.refl;
                    for (int k = 1; k <= 6; ++k) {
                        const float ix = (k & 1) ? (k * W - sx) : (k * W + sx);
                        addTap(s,  ix, sy, 0, 0, 0, g, direct);
                        addTap(s, -ix, sy, 0, 0, 0, g, direct);
                        g *= E.refl;
                    }
                } else if (E.kind == 5) {   // stadium: the stands all around answer back
                    const float R = E.W * 0.5f;
                    for (int t = 0; t < 10; ++t) {
                        const float ang = (t / 10.f) * 6.2831853f + 0.3f;
                        const float tx = R * std::sin(ang), ty = -R * std::cos(ang);
                        const float toS = std::sqrt((tx - sx) * (tx - sx) + (ty - sy) * (ty - sy));
                        addTap(s, tx, ty, 0, 0, toS + R - R, E.refl * (0.7f + 0.3f * rnd()), direct);
                    }
                } else if (E.kind == 6) {   // canyon: rock walls 60 m left, 95 m right, echoing between
                    const float wl = 60.f, wr = 95.f;
                    float g = E.refl;
                    for (int k = 0; k < 4; ++k) {
                        const float off = k * (wl + wr) * 2.f;
                        addTap(s, -2 * wl - sx - off, sy, 0, 0, 0, g, direct);
                        addTap(s,  2 * wr - sx + off, sy, 0, 0, 0, g * 0.9f, direct);
                        g *= E.refl * 0.8f;
                    }
                }
            }
        }

        // reflection colour: high frequencies fade with distance and soft surfaces
        for (auto& b : reflLP) b.lowpass(fs_, E.air, 0.6);

        // tail: line lengths scale with the size of the space
        const float size = E.kind == 0 ? std::cbrt(E.W * E.D * E.H) : (E.kind == 6 ? 40.f : E.kind == 5 ? 50.f : 15.f);
        static const float base[8] = { 0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0591f, 0.0677f, 0.0731f };
        const float scale = std::max(0.25f, std::min(3.5f, size / 12.f));
        const size_t FB = fdn[0].size();
        for (int k = 0; k < 8; ++k) {
            fdnLen[k] = std::min(FB - 2, (size_t)(base[k] * scale * fs_));
            fdnG[k] = rt60 > 0.05f ? (float)std::pow(10.0, -3.0 * fdnLen[k] / (fs_ * rt60)) : 0.f;
        }
        fdnDampA = 1.f - (float)std::exp(-2 * kPi * E.damp / fs_);
        // tail starts around when the first reflections are dying down
        const float preMs = E.kind == 0 ? std::min(80.f, 6.f + size * 2.f) : 30.f;
        tailPre = std::max<size_t>(1, (size_t)(preMs * 0.001 * fs_));
    }
};

} // namespace afx
