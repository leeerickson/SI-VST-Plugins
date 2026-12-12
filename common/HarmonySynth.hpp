// SI Harmony - Synth: turns a harmony voice into a vocoder synth.
//
//   Carrier    a synth playing the voice's harmony note (the same note the voice sings, so it
//              follows the chords from the MIDI track, the music track, SI Chord Sender or the key).
//              Warm:          two soft detuned saws and a sub an octave down, rolled off.
//              Bright Brass:  saws and a pulse through a filter that opens with a "blat" on each
//                             new note and settles, like a brass section.
//              Wide Swirling: three detuned saws per side, each side through a slow phaser, the
//                             two sides moving against each other (it adds stereo width).
//   Vocoder    16 bands, 110 Hz to 7.6 kHz. Each band follows the voice's level there and
//              shapes the synth with it, so the synth says your words. Noise is added to the top
//              bands so consonants (s, t, k) still come through.
//   Mix        an equal-power blend of the voice and the synth; the synth is level-matched to the
//              voice, so turning Mix doesn't change the loudness.
#pragma once
#include "DspCommon.hpp"
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace afx {
namespace harm {

enum SynthType { syWarm = 0, syBrass, sySwirl, kSynthTypes };
static const char* const kSynthNames[] = { "Warm", "Bright Brass", "Wide Swirling" };
static const char* const kSynthOnNames[] = { "Off", "On" };

// a float biquad (the vocoder runs dozens of them per voice)
struct FBq {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    void set(const Biquad& d) { b0 = (float)d.b0; b1 = (float)d.b1; b2 = (float)d.b2; a1 = (float)d.a1; a2 = (float)d.a2; }
    inline float process(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

class VocoderSynth {
public:
    static constexpr int kB = 16;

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
        kPow = coef(0.08); kGain = coef(0.03);
        warmLp.lowpass(fs, 3200.0, 0.7071);
        reset();
    }

    void reset() {
        for (int c = 0; c < 3; ++c) for (int b = 0; b < kB; ++b) bp[c][b].reset();
        for (float& e : env) e = 0.f;
        for (float& p : ph) p = 0.f;
        for (int k = 0; k < 8; ++k) ph[k] = 0.137f * k;   // the oscillators start apart, so the detuned ones don't phase in step
        pitch = 0.f; lastNote = -100.f; tick = 0; pm = pv = 0.f; g = 1.f;
        swellT = 10.f; swell = 0.55f; quietFor = 1.f;
        warmLp.reset(); brassLp.reset();
        for (int c = 0; c < 2; ++c) { for (int k = 0; k < 4; ++k) apz[c][k] = 0.f; fb[c] = 0.f; }
        lfo = 0.f; rng = 0x9E3779B9u;
    }

    // One sample. x: the harmony voice (it shapes the synth). note: the MIDI note it sings
    // (0 or less: keep playing the last one). mix 0..1. Returns the mono blend; side gets the
    // stereo part (Wide Swirling only, 0 otherwise).
    inline float process(float x, float note, int type, float mix, float& side) {
        side = 0.f;
        if ((tick++ & 15) == 0) control(note, type);
        // ---- the voice: its level in each band
        float carrier[2] = { 0.f, 0.f };
        oscillate(type, carrier);
        const float n = noise() * 0.6f;
        float voc[2] = { 0.f, 0.f };
        const int nc = type == sySwirl ? 2 : 1;
        float modPow = 0.f;
        for (int b = 0; b < kB; ++b) {
            const float m = bp[0][b].process(x);
            const float r = std::fabs(m);
            env[b] += (r - env[b]) * (r > env[b] ? atk[b] : rel[b]);
            modPow += env[b];
            const float w = env[b] * wt[type][b];
            for (int c = 0; c < nc; ++c) {
                const float in = carrier[c] + (noisy[b] ? n : 0.f);
                voc[c] += bp[1 + c][b].process(in) * w;
            }
        }
        // brass: notice a new phrase (the voice coming in after a gap) to restart the blat
        quietFor = modPow < 1e-4f ? quietFor + 1.f / (float)fs_ : 0.f;
        const float mid = nc == 2 ? 0.5f * (voc[0] + voc[1]) : voc[0];
        const float sd = nc == 2 ? 0.5f * (voc[0] - voc[1]) : 0.f;
        // level match: the synth as loud as the voice it replaces
        pm += (x * x - pm) * kPow;
        pv += (mid * mid + sd * sd - pv) * kPow;
        if (pm > 1e-9f && pv > 1e-12f) {
            const float tgt = std::min(16.f, std::sqrt(pm / pv));
            g += (tgt - g) * kGain;
        }
        const float a = std::cos(mix * 1.5707963f), s = std::sin(mix * 1.5707963f);
        side = s * sd * g;
        return a * x + s * mid * g;
    }

private:
    double fs_ = 48000;
    float fc[kB] = {}, atk[kB] = {}, rel[kB] = {}, wt[kSynthTypes][kB] = {}, env[kB] = {};
    bool noisy[kB] = {};
    FBq bp[3][kB];                    // 0: the voice, 1-2: the synth (left, right)
    float kPow = 0.001f, kGain = 0.001f;
    float pm = 0, pv = 0, g = 1;
    // oscillators
    float ph[8] = {}, inc[8] = {};
    float pitch = 0, lastNote = -100;
    uint32_t tick = 0;
    Biquad warmLp, brassLp;
    float swellT = 10.f, swell = 0.55f, quietFor = 1.f;
    // phaser (Wide Swirling)
    float apz[2][4] = {}, apA[2] = {}, fb[2] = {}, lfo = 0;
    uint32_t rng = 1;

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
    void control(float note, int type) {
        if (note > 0.f) {
            if (pitch <= 0.f) pitch = note;
            if (std::fabs(note - lastNote) > 0.6f) { lastNote = note; swellT = 0.f; }   // a new note
            if (quietFor > 0.06f) swellT = 0.f;                                           // a new phrase
            pitch += (note - pitch) * (1.f - std::exp(-16.f / (0.02f * (float)fs_)));  // ~20 ms glide
        }
        if (pitch <= 0.f) { for (float& i : inc) i = 0.f; return; }
        const float hz = 440.f * std::exp2((pitch - 69.f) / 12.f);
        const float base = std::min(0.45f, hz / (float)fs_);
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
};

} // namespace harm
} // namespace afx
