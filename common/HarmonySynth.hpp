// SI Harmony - Synth: turns each harmony voice into a synth that sings your words.
//
//   Every voice's synth plays that voice's harmony note (so it follows the same chords as the
//   harmonies), through four engines that run side by side, each with its own level:
//
//   Vocoder   16 bands, 110 Hz to 7.6 kHz: each band follows the voice's level there and shapes
//             the synth with it. Formant slides the bands up or down (a smaller or bigger voice).
//   Talkbox   a linear-prediction model of the mouth (the voice's vocal tract, refitted every
//             5 ms) with the synth played through it, like a synth piped into your mouth through a
//             tube. Mouth sets how detailed that mouth is: low is muffled and hollow, high is clear.
//   Robot     a coarse 8-band vocoder on a buzzy pulse that jumps between notes (no glide), with
//             its levels stepping every 12 ms. Crunch lowers the sample rate and bit depth.
//   Vowel     the synth through three formants of a vowel (a, e, i, o, u: Vowel morphs between
//             them), following the voice's loudness, with Breath noise through the same mouth.
//
//   The synth sound (the carrier the engines shape) is picked per voice:
//             Warm:          two soft detuned saws and a sub an octave down, rolled off.
//             Bright Brass:  saws and a pulse through a filter that opens with a "blat" on each
//                            new note and settles, like a brass section.
//             Wide Swirling: three detuned saws per side, each side through a slow phaser, the
//                            two sides moving against each other (it adds stereo width).
//
//   Each engine is level-matched to the voice, so the levels mix engines rather than set loudness.
//   SynthFx is the effects rack on the summed synth: Drive, Filter, Ring, Chop, Chorus, Delay.
#pragma once
#include "DspCommon.hpp"
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include <vector>

namespace afx {
namespace harm {

enum SynthType { syWarm = 0, syBrass, sySwirl, kSynthTypes };
enum SynthEngine { enVocoder = 0, enTalkbox, enRobot, enVowel, kEngines };
static const char* const kSynthNames[] = { "Warm", "Bright Brass", "Wide Swirling" };
static const char* const kSynthOnNames[] = { "Off", "On" };
static const char* const kChopNames[] = { "1/8", "1/16", "1/32" };

struct SynthSettings {
    float level[kEngines] = { 1.f, 0.f, 0.f, 0.f };
    float formant = 0.f;      // semitones, -12..12
    float mouth = 0.6f;       // 0..1
    float crunch = 0.4f;      // 0..1
    float vowel = 0.f;        // 0..4: a e i o u
    float breath = 0.2f;      // 0..1
};

// a float biquad (the engines run dozens of them per voice)
struct FBq {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    void set(const Biquad& d) { b0 = (float)d.b0; b1 = (float)d.b1; b2 = (float)d.b2; a1 = (float)d.a1; a2 = (float)d.a2; }
    inline float process(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

// the five vowels' first three formants (Hz) and their levels
static const float kVowelF[5][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 290, 2250, 3000 }, { 570, 840, 2410 }, { 320, 870, 2240 } };
static const float kVowelG[3] = { 1.f, 0.55f, 0.3f };

class SynthVoice {
public:
    static constexpr int kB = 16, kRB = 8, kP = 32, kWin = 1024, kHop = 240;

    void setSampleRate(double fs) {
        fs_ = fs;
        for (int b = 0; b < kB; ++b) {
            fc[b] = (float)(110.0 * std::pow(7600.0 / 110.0, b / (double)(kB - 1)));
            Biquad d; d.bandpass(fs, fc[b], 3.5);
            for (int c = 0; c < 3; ++c) bp[c][b].set(d);
            atk[b] = coef(std::max(0.0015, 0.5 / fc[b]));
            rel[b] = coef(std::max(0.012, 2.5 / fc[b]));
            // a saw's energy in a band of constant width falls 3 dB an octave: lift it back
            const float comp = std::sqrt(fc[b] / 1000.f);
            const float oct = std::log2(fc[b] / 1000.f);
            // Warm: darker above 1.5 kHz. Brass: a bright bite at 1.2-3.5 kHz. Swirl: even.
            wt[syWarm][b]  = comp * dbToGain(fc[b] > 1500.f ? -4.f * std::log2(fc[b] / 1500.f) : 1.f);
            wt[syBrass][b] = comp * dbToGain(fc[b] > 1100.f && fc[b] < 3600.f ? 4.f : (oct > 2.f ? -2.f : 0.f));
            wt[sySwirl][b] = comp;
            noisy[b] = fc[b] > 3500.f;
        }
        for (int j = 0; j < kRB; ++j) {   // the robot's 8 bands sit between pairs of the vocoder's
            const float f = std::sqrt(fc[2 * j] * fc[2 * j + 1]);
            Biquad d; d.bandpass(fs, f, 1.8);
            rbp[j].set(d);
            rwt[j] = std::sqrt(f / 1000.f);
        }
        kPow = coef(0.08); kGain = coef(0.03);
        vAtk = coef(0.004); vRel = coef(0.04);
        warmLp.lowpass(fs, 3200.0, 0.7071);
        robotHold = std::max(1, (int)std::lround(0.012 * fs));
        for (int i = 0; i < kWin; ++i) win[i] = (float)(0.5 - 0.5 * std::cos(2 * M_PI * (i + 0.5) / kWin));
        reset();
    }

    void reset() {
        for (int c = 0; c < 3; ++c) for (int b = 0; b < kB; ++b) bp[c][b].reset();
        for (int j = 0; j < kRB; ++j) { rbp[j].reset(); renv[j] = 0.f; }
        for (float& e : env) e = 0.f;
        for (int k = 0; k < 8; ++k) ph[k] = 0.137f * k;   // the oscillators start apart, so the detuned ones don't phase in step
        rph = 0.f; rinc = 0.f;
        pitch = 0.f; lastNote = -100.f; tick = 0; pm = 0.f;
        for (int e = 0; e < kEngines; ++e) { pv[e] = 0.f; g[e] = 1.f; }
        swellT = 10.f; swell = 0.55f; quietFor = 1.f;
        warmLp.reset(); brassLp.reset();
        for (int c = 0; c < 2; ++c) { for (int k = 0; k < 4; ++k) apz[c][k] = 0.f; fb[c] = 0.f; }
        lfo = 0.f; rng = 0x9E3779B9u;
        std::fill(tbuf, tbuf + kWin, 0.f); tpos = 0; tsince = 0; preX = 0.f; preC = 0.f; deEm = 0.f;
        for (int m = 0; m <= kP; ++m) { kCur[m] = kOld[m] = kNew[m] = 0.f; bl[m] = 0.f; }
        gOld = gNew = gCur = 0.f; interp = 1.f;
        rHoldN = 0; crushN = 0; crushV = 0.f;
        for (int k = 0; k < 3; ++k) { fv[k].reset(); fn[k].reset(); }
        vEnv = 0.f; vowelFor = -1.f;
    }

    // One sample. x: the harmony voice (it shapes the synth). note: the MIDI note it sings
    // (0 or less: keep playing the last one). Returns the synth (mono part); side gets its
    // stereo part (Wide Swirling only).
    inline float process(float x, float note, int type, const SynthSettings& s, float& side) {
        side = 0.f;
        if ((tick++ & 15) == 0) control(note, type, s);
        float carrier[2] = { 0.f, 0.f };
        oscillate(type, carrier);
        const float n = noise();
        const int nc = type == sySwirl ? 2 : 1;
        const bool useV = s.level[enVocoder] > 1e-3f, useT = s.level[enTalkbox] > 1e-3f, useR = s.level[enRobot] > 1e-3f, useW = s.level[enVowel] > 1e-3f;

        // ---- the voice's level in each band (the vocoder and the robot use it)
        float modPow = 0.f;
        for (int b = 0; b < kB; ++b) {
            const float r = std::fabs(bp[0][b].process(x));
            env[b] += (r - env[b]) * (r > env[b] ? atk[b] : rel[b]);
            modPow += env[b];
        }
        // brass: notice a new phrase (the voice coming in after a gap) to restart the blat
        quietFor = modPow < 1e-4f ? quietFor + 1.f / (float)fs_ : 0.f;
        pm += (x * x - pm) * kPow;

        float out[kEngines] = {}, sideV = 0.f;
        if (useV) {
            float voc[2] = { 0.f, 0.f };
            const float sh = s.formant / 4.89f;   // semitones to bands (16 bands over 6.1 octaves)
            for (int b = 0; b < kB; ++b) {
                float e;
                if (std::fabs(sh) < 1e-3f) e = env[b];
                else {
                    const float fi = std::max(0.f, std::min((float)(kB - 1), b - sh));
                    const int i0 = (int)fi; const int i1 = std::min(kB - 1, i0 + 1); const float fr = fi - i0;
                    e = env[i0] + fr * (env[i1] - env[i0]);
                }
                const float w = e * wt[type][b];
                for (int c = 0; c < nc; ++c) {
                    const float in = carrier[c] + (noisy[b] ? 0.6f * n : 0.f);
                    voc[c] += bp[1 + c][b].process(in) * w;
                }
            }
            out[enVocoder] = nc == 2 ? 0.5f * (voc[0] + voc[1]) : voc[0];
            sideV = nc == 2 ? 0.5f * (voc[0] - voc[1]) : 0.f;
        }
        const float cm = nc == 2 ? 0.5f * (carrier[0] + carrier[1]) : carrier[0];
        if (useT) { talkAnalyse(x); out[enTalkbox] = talk(cm + 0.12f * n); }
        if (useR) out[enRobot] = robot(s.crunch);
        if (useW) {
            const float r = std::fabs(x);
            vEnv += (r - vEnv) * (r > vEnv ? vAtk : vRel);
            float y = 0.f;
            const float br = s.breath * s.breath * 3.f;
            for (int k = 0; k < 3; ++k) y += vg[k] * (fv[k].process(cm) + br * fn[k].process(n));
            out[enVowel] = y * vEnv;
        }
        // ---- level match each engine to the voice, then mix them
        float sum = 0.f, l2 = 0.f, lmax = 0.f, sd = 0.f;
        for (int e = 0; e < kEngines; ++e) {
            const float lv = s.level[e];
            if (lv <= 1e-3f) continue;
            const float o = out[e];
            pv[e] += (o * o + (e == enVocoder ? sideV * sideV : 0.f) - pv[e]) * kPow;
            if (pm > 1e-9f && pv[e] > 1e-12f) g[e] += (std::min(16.f, std::sqrt(pm / pv[e])) - g[e]) * kGain;
            sum += lv * g[e] * o;
            if (e == enVocoder) sd = lv * g[e] * sideV;
            l2 += lv * lv; lmax = std::max(lmax, lv);
        }
        if (l2 <= 0.f) return 0.f;
        const float norm = lmax / std::sqrt(l2);   // one engine: its level; several: about the same loudness
        side = sd * norm;
        return sum * norm;
    }

private:
    double fs_ = 48000;
    float fc[kB] = {}, atk[kB] = {}, rel[kB] = {}, wt[kSynthTypes][kB] = {}, env[kB] = {};
    bool noisy[kB] = {};
    FBq bp[3][kB];                    // 0: the voice, 1-2: the synth (left, right)
    float kPow = 0.001f, kGain = 0.001f, vAtk = 0.01f, vRel = 0.001f;
    float pm = 0, pv[kEngines] = {}, g[kEngines] = {};
    float ph[8] = {}, inc[8] = {}, rph = 0, rinc = 0;
    float pitch = 0, lastNote = -100;
    uint32_t tick = 0;
    Biquad warmLp, brassLp;
    float swellT = 10.f, swell = 0.55f, quietFor = 1.f;
    float apz[2][4] = {}, apA[2] = {}, fb[2] = {}, lfo = 0;
    uint32_t rng = 1;
    // talkbox: the voice's last kWin samples (pre-emphasised), reflection coefficients
    float tbuf[kWin] = {}, win[kWin] = {}; int tpos = 0, tsince = 0, order = 20;
    float preX = 0, preC = 0, deEm = 0;
    float kCur[kP + 1] = {}, kOld[kP + 1] = {}, kNew[kP + 1] = {}, bl[kP + 1] = {};
    float gOld = 0, gNew = 0, gCur = 0, interp = 1;
    // robot
    FBq rbp[kRB]; float renv[kRB] = {}, rwt[kRB] = {}; int robotHold = 576, rHoldN = 0, crushN = 0; float crushV = 0;
    // vowel
    FBq fv[3], fn[3]; float vg[3] = {}, vEnv = 0, vowelFor = -1;

    float coef(double sec) const { return (float)(1.0 - std::exp(-1.0 / (sec * fs_))); }
    inline float noise() { rng = rng * 1664525u + 1013904223u; return (int32_t)rng * (1.f / 2147483648.f); }

    static inline float blep(float t, float dt) {
        if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
        if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
        return 0.f;
    }
    inline float saw(int k) {
        const float dt = inc[k], t = ph[k];
        const float y = 2.f * t - 1.f - blep(t, dt);
        ph[k] += dt; if (ph[k] >= 1.f) ph[k] -= 1.f;
        return y;
    }

    // every 16 samples: glide the pitch, set the oscillators and the filters
    void control(float note, int type, const SynthSettings& s) {
        if (note > 0.f) {
            if (pitch <= 0.f) pitch = note;
            if (std::fabs(note - lastNote) > 0.6f) { lastNote = note; swellT = 0.f; }   // a new note
            if (quietFor > 0.06f) swellT = 0.f;                                           // a new phrase
            pitch += (note - pitch) * (1.f - std::exp(-16.f / (0.02f * (float)fs_)));  // ~20 ms glide
        }
        order = std::max(8, std::min(kP, 8 + (int)std::lround(s.mouth * 24.f)));
        if (vowelFor != s.vowel) {
            vowelFor = s.vowel;
            const float v = std::max(0.f, std::min(4.f, s.vowel));
            const int i0 = std::min(3, (int)v); const float fr = v - i0;
            for (int k = 0; k < 3; ++k) {
                const float f = kVowelF[i0][k] * std::pow(kVowelF[i0 + 1][k] / kVowelF[i0][k], fr);
                Biquad d; d.bandpass(fs_, f, f / (70.f + 25.f * k));
                fv[k].set(d); fn[k].set(d);
                vg[k] = kVowelG[k] * std::sqrt(f / 500.f);   // the saw is weaker up high: lift the higher formants back
            }
        }
        if (pitch <= 0.f) { for (float& i : inc) i = 0.f; rinc = 0.f; return; }
        const float hz = 440.f * std::exp2((pitch - 69.f) / 12.f);
        const float base = std::min(0.45f, hz / (float)fs_);
        // the robot jumps straight to the nearest semitone of the note it's given
        rinc = std::min(0.45f, 440.f * std::exp2((std::round(note > 0.f ? note : pitch) - 69.f) / 12.f) / (float)fs_);
        auto det = [&](float cents) { return std::min(0.45f, base * std::exp2(cents / 1200.f)); };
        swellT += 16.f / (float)fs_;
        if (type == syWarm) {
            inc[0] = det(-5.f); inc[1] = det(5.f); inc[2] = base * 0.5f;
        } else if (type == syBrass) {
            inc[0] = base; inc[1] = det(6.f); inc[2] = base;
            // the blat: the filter opens fast, then settles a little darker
            swell = swellT < 0.06f ? 1.f - std::exp(-swellT / 0.02f)
                                   : 0.55f + (1.f - std::exp(-3.f) - 0.55f) * std::exp(-(swellT - 0.06f) / 0.25f);
            brassLp.lowpass(fs_, 900.0 + 7000.0 * swell, 0.9);
        } else {
            static const float dl[3] = { -14.f, 0.f, 9.f }, dr[3] = { -8.f, 3.f, 15.f };
            for (int k = 0; k < 3; ++k) { inc[k] = det(dl[k]); inc[3 + k] = det(dr[k]); }
            // the swirl: a phaser sweeping 300 Hz - 3 kHz about every 3 s, left and right opposite
            lfo += 16.f * 0.33f / (float)fs_; if (lfo >= 1.f) lfo -= 1.f;
            for (int c = 0; c < 2; ++c) {
                const float u = 0.5f + 0.5f * std::sin(6.2831853f * (lfo + 0.5f * c));
                const float f = 300.f * std::pow(10.f, u);
                const float tn = std::tan(3.14159265f * std::min(f, 0.45f * (float)fs_) / (float)fs_);
                apA[c] = (tn - 1.f) / (tn + 1.f);
            }
        }
    }

    inline float phaser(int c, float x) {
        float y = x + 0.45f * fb[c];
        for (int k = 0; k < 4; ++k) {   // first-order allpass stages
            const float o = apA[c] * y + apz[c][k];
            apz[c][k] = y - apA[c] * o;
            y = o;
        }
        fb[c] = y;
        return 0.5f * (x + y);
    }

    inline void oscillate(int type, float* out) {
        if (inc[0] <= 0.f) { out[0] = out[1] = 0.f; return; }
        if (type == syWarm) {
            const float s = 0.5f * (saw(0) + saw(1));
            ph[2] += inc[2]; if (ph[2] >= 1.f) ph[2] -= 1.f;
            const float sub = std::sin(6.2831853f * ph[2]);
            out[0] = warmLp.process(s + 0.25f * sub);
        } else if (type == syBrass) {
            // a pulse (35%) from two saws a fraction of a cycle apart, on top of two saws
            const float a = saw(0), b = saw(1);
            float p2 = ph[0] + 0.35f; if (p2 >= 1.f) p2 -= 1.f;
            const float sh = 2.f * p2 - 1.f - blep(p2, inc[0]);
            const float pulse = a - sh;
            const float s = 0.45f * a + 0.35f * b + 0.3f * pulse;
            out[0] = std::tanh(1.4f * brassLp.process(s));
        } else {
            const float l = (saw(0) + saw(1) + saw(2)) * 0.36f;
            const float r = (saw(3) + saw(4) + saw(5)) * 0.36f;
            out[0] = phaser(0, l); out[1] = phaser(1, r);
        }
    }

    // ---- talkbox: fit the voice's mouth (LPC by autocorrelation + Levinson) every kHop samples
    void talkAnalyse(float x) {
        const float pe = x - 0.94f * preX; preX = x;     // pre-emphasis: the fit sees the whole spectrum evenly
        tbuf[tpos] = pe; tpos = (tpos + 1) % kWin;
        if (++tsince < kHop) return;
        tsince = 0;
        float w[kWin];
        for (int i = 0; i < kWin; ++i) w[i] = tbuf[(tpos + i) % kWin] * win[i];
        double r[kP + 1];
        for (int l = 0; l <= order; ++l) { double s = 0; for (int i = l; i < kWin; ++i) s += (double)w[i] * w[i - l]; r[l] = s; }
        for (int m = 0; m <= kP; ++m) kOld[m] = kCur[m];
        gOld = gCur;
        for (int m = 1; m <= kP; ++m) kNew[m] = 0.f;
        interp = 0.f;
        if (r[0] < 1e-9) { gNew = 0.f; return; }
        r[0] *= 1.0001;                                                     // a touch of white noise: always stable
        for (int l = 1; l <= order; ++l) r[l] *= std::exp(-0.5 * std::pow(2 * M_PI * 60.0 * l / fs_, 2));   // lag window: no razor peaks
        double a[kP + 1] = { 1.0 }, E = r[0];
        for (int m = 1; m <= order; ++m) {
            double acc = r[m];
            for (int i = 1; i < m; ++i) acc += a[i] * r[m - i];
            double k = -acc / E;
            k = std::max(-0.995, std::min(0.995, k));
            double tmp[kP + 1];
            for (int i = 1; i < m; ++i) tmp[i] = a[i] + k * a[m - i];
            for (int i = 1; i < m; ++i) a[i] = tmp[i];
            a[m] = k; kNew[m] = (float)k;
            E *= (1.0 - k * k);
        }
        gNew = (float)std::sqrt(std::max(0.0, E) / kWin);
    }
    // the synth (pre-emphasised to a flat spectrum) through the mouth: an all-pole lattice
    inline float talk(float c) {
        if (interp < 1.f) {
            interp = std::min(1.f, interp + 1.f / kHop);
            for (int m = 1; m <= kP; ++m) kCur[m] = kOld[m] + interp * (kNew[m] - kOld[m]);
            gCur = gOld + interp * (gNew - gOld);
        }
        float f = (c - 0.94f * preC) * gCur * 4.f; preC = c;
        for (int m = kP; m >= 1; --m) {
            f -= kCur[m] * bl[m - 1];
            bl[m] = kCur[m] * f + bl[m - 1];
        }
        bl[0] = f;
        deEm = f + 0.94f * deEm;                     // undo the pre-emphasis
        return deEm;
    }

    // ---- robot: 8 coarse bands, stepped levels, a pulse on the exact semitone, crunch
    inline float robot(float crunch) {
        if (++rHoldN >= robotHold) {
            rHoldN = 0;
            for (int j = 0; j < kRB; ++j) renv[j] = 0.5f * (env[2 * j] + env[2 * j + 1]);
        }
        float p = 0.f;
        if (rinc > 0.f) {
            const float t = rph;
            const float a = 2.f * t - 1.f - blep(t, rinc);
            float t2 = t + 0.25f; if (t2 >= 1.f) t2 -= 1.f;
            const float b = 2.f * t2 - 1.f - blep(t2, rinc);
            p = a - b;   // a 25% pulse: buzzy and hollow
            rph += rinc; if (rph >= 1.f) rph -= 1.f;
        }
        float y = 0.f;
        for (int j = 0; j < kRB; ++j) y += rbp[j].process(p) * renv[j] * rwt[j];
        // crunch: hold samples (a lower sample rate) and fewer bits
        const int hold = 1 + (int)std::lround(crunch * 7.f);
        if (++crushN >= hold) { crushN = 0; crushV = y; }
        if (crunch > 0.01f) {
            float lvl = 0.f; for (int j = 0; j < kRB; ++j) lvl += renv[j] * rwt[j];
            const float step = std::max(1e-7f, lvl * std::exp2(-7.f + 5.f * crunch));   // coarser steps as crunch rises
            y = std::round(crushV / step) * step;
        }
        return y;
    }
};

// ------------------------------------------------------------------ effects on the synth
struct SynthFxSettings {
    float drive = 0, filter = 0, ring = 0, ringHz = 220, chop = 0, chorus = 0, delay = 0;
    int chopRate = 1;
};

class SynthFx {
public:
    void setSampleRate(double fs) {
        fs_ = fs;
        dN = 1; while (dN < (int)(fs * 2.1)) dN <<= 1;
        dl[0].assign(dN, 0.f); dl[1].assign(dN, 0.f);
        cN = 1; while (cN < (int)(fs * 0.04)) cN <<= 1;
        ch[0].assign(cN, 0.f); ch[1].assign(cN, 0.f);
        kRms = (float)(1.0 - std::exp(-1.0 / (0.3 * fs)));
        kGate = (float)(1.0 - std::exp(-1.0 / (0.003 * fs)));
        dlLp = (float)(1.0 - std::exp(-2 * M_PI * 4000.0 / fs));
        reset();
    }
    void reset() {
        std::fill(dl[0].begin(), dl[0].end(), 0.f); std::fill(dl[1].begin(), dl[1].end(), 0.f);
        std::fill(ch[0].begin(), ch[0].end(), 0.f); std::fill(ch[1].begin(), ch[1].end(), 0.f);
        dpos = cpos = 0; rms = 0; ringPh = 0; chLfo = 0; gate = 1; freeBeat = 0; fbLp[0] = fbLp[1] = 0;
        for (int c = 0; c < 2; ++c) { flt[c].reset(); dc[c] = dcx[c] = 0; }
        filterFor = -2.f; tail = 0;
    }
    // host tempo and position (beats); playing = the transport is rolling
    void setTransport(double bpm, double beat, bool playing) {
        if (bpm > 20.0 && bpm < 400.0) bpm_ = bpm;
        if (playing) { hostBeat = beat; hostValid = true; } else hostValid = false;
    }

    // a block of the stereo synth bus, in place. Runs while active and for the delay's tail after.
    void process(float* L, float* R, uint32_t n, const SynthFxSettings& s, bool active) {
        if (active) tail = (int)(fs_ * 3.0); else if (tail <= 0) return; else tail -= (int)n;
        if (filterFor != s.filter) {
            filterFor = s.filter;
            Biquad d;
            if (s.filter < -0.01f) d.lowpass(fs_, 20000.0 * std::pow(300.0 / 20000.0, -s.filter), 1.1);
            else if (s.filter > 0.01f) d.highpass(fs_, 20.0 * std::pow(150.0, s.filter), 1.1);
            const bool was = filterOn;
            filterOn = std::fabs(s.filter) > 0.01f;
            for (int c = 0; c < 2; ++c) { const float z1 = flt[c].z1, z2 = flt[c].z2; flt[c].set(d); if (was) { flt[c].z1 = z1; flt[c].z2 = z2; } else flt[c].reset(); }
        }
        const double spb = 60.0 / bpm_ * fs_;                       // samples per beat
        static const float stepBeats[3] = { 0.5f, 0.25f, 0.125f };
        const float stepB = stepBeats[std::max(0, std::min(2, s.chopRate))];
        double beat = hostValid ? hostBeat : freeBeat;
        const float ringInc = s.ringHz / (float)fs_;
        const int dTime = (int)std::min((double)dN - 4.0, 0.75 * spb);   // a dotted eighth
        const float fbk = 0.3f + 0.35f * s.delay, wet = 0.6f * s.delay;
        static const uint8_t pat[16] = { 1,0,1,1, 0,1,0,1, 1,1,0,1, 0,1,1,0 };
        for (uint32_t i = 0; i < n; ++i) {
            float x[2] = { L[i], R[i] };
            // drive: a soft clipper on the bus normalised to its own level, so it bites the same at any volume
            rms += (0.5f * (x[0] * x[0] + x[1] * x[1]) - rms) * kRms;
            if (s.drive > 0.001f) {
                const float ref = 3.f * std::sqrt(rms) + 1e-6f, k = 1.f + 20.f * s.drive, tk = std::tanh(k), bias = 0.15f * s.drive, tb = std::tanh(bias);
                for (int c = 0; c < 2; ++c) {
                    const float y = (std::tanh(k * x[c] / ref + bias) - tb) / tk * ref;
                    const float o = y - dcx[c] + 0.9995f * dc[c]; dcx[c] = y; dc[c] = o;   // the bias's DC out
                    x[c] = (1.f - s.drive) * x[c] + s.drive * o / (1.f + 2.f * s.drive);   // clipping makes it denser: keep the level
                }
            }
            if (filterOn) for (int c = 0; c < 2; ++c) x[c] = flt[c].process(x[c]);
            if (s.ring > 0.001f) {
                const float m = std::sin(6.2831853f * ringPh) * 1.41421f;
                ringPh += ringInc; if (ringPh >= 1.f) ringPh -= 1.f;
                for (int c = 0; c < 2; ++c) x[c] = (1.f - s.ring) * x[c] + s.ring * x[c] * m;
            }
            if (s.chop > 0.001f) {
                const long step = (long)std::floor(beat / stepB);
                const float tgt = pat[((step % 16) + 16) % 16] ? 1.f : 0.f;
                gate += (tgt - gate) * kGate;
                const float gn = 1.f - s.chop * (1.f - gate);
                x[0] *= gn; x[1] *= gn;
            }
            beat += 1.0 / spb;
            if (s.chorus > 0.001f) {
                chLfo += 0.6f / (float)fs_; if (chLfo >= 1.f) chLfo -= 1.f;
                for (int c = 0; c < 2; ++c) {
                    ch[c][cpos] = x[c];
                    const float d = (0.012f + 0.004f * std::sin(6.2831853f * (chLfo + 0.25f * c))) * (float)fs_;
                    const float rp = (float)cpos - d; const int i0 = (int)std::floor(rp); const float fr = rp - i0;
                    const float a = ch[c][i0 & (cN - 1)], b = ch[c][(i0 + 1) & (cN - 1)];
                    x[c] = x[c] * (1.f - 0.3f * s.chorus) + 0.7f * s.chorus * (a + fr * (b - a));
                }
                cpos = (cpos + 1) & (cN - 1);
            }
            {   // ping-pong delay, darker on each repeat
                const int rp = (dpos - dTime) & (dN - 1);
                const float eL = dl[0][rp], eR = dl[1][rp];
                fbLp[0] += (eR - fbLp[0]) * dlLp; fbLp[1] += (eL - fbLp[1]) * dlLp;
                dl[0][dpos] = (s.delay > 0.001f ? 0.5f * (x[0] + x[1]) : 0.f) + fbLp[0] * fbk;
                dl[1][dpos] = fbLp[1] * fbk;
                dpos = (dpos + 1) & (dN - 1);
                x[0] += wet * eL; x[1] += wet * eR;
            }
            L[i] = x[0]; R[i] = x[1];
        }
        if (hostValid) hostBeat = beat; else freeBeat = beat;
    }
private:
    double fs_ = 48000, bpm_ = 120, hostBeat = 0, freeBeat = 0;
    bool hostValid = false, filterOn = false;
    std::vector<float> dl[2], ch[2];
    int dN = 1, cN = 1, dpos = 0, cpos = 0, tail = 0;
    float rms = 0, kRms = 0.001f, kGate = 0.01f, ringPh = 0, chLfo = 0, gate = 1, dlLp = 0.4f, fbLp[2] = {}, filterFor = -2.f;
    float dc[2] = {}, dcx[2] = {};
    FBq flt[2];
};

} // namespace harm
} // namespace afx
