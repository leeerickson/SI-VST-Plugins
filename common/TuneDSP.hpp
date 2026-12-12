// SI Tune - pitch correction for a vocal.
//
//   Pitch    YIN on a ~24 kHz copy (the same tracker SI Harmony uses), one estimate every
//            128 samples at 48 kHz, 70 Hz to 1.1 kHz.
//   Notes    the sung pitch, lightly smoothed (30 ms), picks the nearest allowed note; a little
//            hysteresis keeps it from flipping between two neighbours. A slower centre (two
//            70 ms stages, restarting at each new note) is the note with its vibrato taken out. Allowed notes come from the Key and Scale
//            (or the notes you switch on, in Custom), from MIDI notes held on the plugin's MIDI
//            input, or from the chords of a music track (its chord tones win when the singer is
//            within a semitone of one, the key's scale otherwise).
//   Key      Auto takes the key from the music track when there is one, otherwise from the
//            notes sung so far (a Krumhansl-Kessler match on a ~30 s note histogram).
//   Speed    how fast the correction follows: 0 ms snaps straight to the note (the hard,
//            stepped effect), longer times let slides and note starts through.
//   Vibrato  Keep Vibrato 100% moves only the note's centre, so the singer's vibrato stays.
//            At 0% the pitch is held on the note itself.
//   Shift    TD-PSOLA on each channel: two-period Hann grains cut at the same pitch marks for
//            L and R, re-spaced at the corrected period. Formants stay where they were, so the
//            voice keeps its size. Unvoiced sounds (S, T, breaths) pass through untouched.
//
//   It looks about 55 ms ahead (reported as latency), so pitch marks are known before each grain.
#pragma once
#include "DspCommon.hpp"
#include "FxParams.hpp"
#include "HarmonyDSP.hpp"   // ChordDetector, midi/Hz helpers, scale masks
#include <vector>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <algorithm>

namespace afx {
namespace tune {

enum TuneParam : uint32_t {
    tKey = 0, tScale, tSpeed, tAmount, tVibrato, tFollow, tMusic, tMix,
    tNote0,                                 // Custom scale: 12 note switches, C..B
    oIn = tNote0 + 12, oOut, oTarget, oCents, oKey, oChordRoot, oChordQual, oMusicState, oVoiced, oMask,
    kTuneCount
};
enum Scale { scChromatic = 0, scMajor, scMinor, scMajPent, scMinPent, scBlues, scHarmMinor, scCustom, kScales };
enum Follow { fKey = 0, fMidi, fChords };

static const char* const kKeyNames[] = { "Auto", "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char* const kScaleNames[] = { "Chromatic", "Major", "Minor", "Major Pentatonic", "Minor Pentatonic", "Blues", "Harmonic Minor", "Custom" };
static const char* const kFollowNames[] = { "Key & Scale", "MIDI Notes", "Chords" };
static const char* const kNoteNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char* const kOnOff[] = { "Off", "On" };
// where the chords come from: the sidechain, or an SI Chord Sender by its label
static const char* const kMusicNames[] = { "Sidechain", "Music", "Full Mix", "Piano", "Keys", "Acoustic Guitar", "Electric Guitar", "Bass",
                                           "Strings", "Pads", "Synth", "Organ", "Band", "Track A", "Track B", "Track C", "Track D" };
static constexpr int kMusicCount = 17;

inline const FxParam& info(uint32_t i) {
    static FxParam P[kTuneCount];
    static bool built = false;
    if (!built) {
        built = true;
        P[tKey]     = { "Key",          "key",      "",   0.f,  12.f,   0.f, fxInt, kKeyNames, 13 };
        P[tScale]   = { "Scale",        "scale",    "",   0.f,   7.f,   1.f, fxInt, kScaleNames, kScales };
        P[tSpeed]   = { "Speed",        "speed",    "ms", 0.f, 400.f,  40.f, 0, nullptr, 0 };
        P[tAmount]  = { "Amount",       "amount",   "%",  0.f, 100.f, 100.f, 0, nullptr, 0 };
        P[tVibrato] = { "Keep Vibrato", "vibrato",  "%",  0.f, 100.f,  60.f, 0, nullptr, 0 };
        P[tFollow]  = { "Follow",       "follow",   "",   0.f,   2.f,   0.f, fxInt, kFollowNames, 3 };
        P[tMusic]   = { "Chords From",  "music",    "",   0.f,  16.f,   0.f, fxInt, kMusicNames, kMusicCount };
        P[tMix]     = { "Mix",          "mix",      "%",  0.f, 100.f, 100.f, 0, nullptr, 0 };
        static char nn[12][16], ns[12][8];
        for (int k = 0; k < 12; ++k) {
            std::snprintf(nn[k], 16, "Note %s", kNoteNames[k]); std::snprintf(ns[k], 8, "n_%d", k);
            P[tNote0 + k] = { nn[k], ns[k], "", 0.f, 1.f, 1.f, fxInt | fxBool, kOnOff, 2 };
        }
        P[oIn]         = { "Sung Pitch",     "out_in",     "",   0.f, 127.f,  0.f, fxOut, nullptr, 0 };
        P[oOut]        = { "Output Pitch",   "out_out",    "",   0.f, 127.f,  0.f, fxOut, nullptr, 0 };
        P[oTarget]     = { "Target Note",    "out_target", "",   0.f, 127.f,  0.f, fxOut, nullptr, 0 };
        P[oCents]      = { "Correction",     "out_cents",  "ct", -1200.f, 1200.f, 0.f, fxOut, nullptr, 0 };
        P[oKey]        = { "Key In Use",     "out_key",    "",  -1.f,  23.f, -1.f, fxOut, nullptr, 0 };
        P[oChordRoot]  = { "Chord Root",     "out_root",   "",  -1.f,  11.f, -1.f, fxOut, nullptr, 0 };
        P[oChordQual]  = { "Chord Type",     "out_qual",   "",   0.f,   4.f,  0.f, fxOut, nullptr, 0 };
        P[oMusicState] = { "Music State",    "out_music",  "",   0.f,   2.f,  0.f, fxOut, nullptr, 0 };
        P[oVoiced]     = { "Voiced",         "out_voiced", "",   0.f,   1.f,  0.f, fxOut, nullptr, 0 };
        P[oMask]       = { "Allowed Notes",  "out_mask",   "",   0.f, 4095.f, 4095.f, fxOut, nullptr, 0 };
    }
    return P[i < kTuneCount ? i : 0];
}

// the notes of a scale on a root, as a 12-bit mask
inline int scaleNotes(int scale, int root) {
    static const int iv[kScales][8] = {
        {0,1,2,3,4,5,6,7}, {0,2,4,5,7,9,11,-1}, {0,2,3,5,7,8,10,-1}, {0,2,4,7,9,-1,-1,-1},
        {0,3,5,7,10,-1,-1,-1}, {0,3,5,6,7,10,-1,-1}, {0,2,3,5,7,8,11,-1}, {-1,-1,-1,-1,-1,-1,-1,-1} };
    if (scale == scChromatic) return 0xFFF;
    int m = 0; for (int k = 0; k < 8; ++k) if (iv[scale][k] >= 0) m |= 1 << ((root + iv[scale][k]) % 12);
    return m;
}
inline bool minorFamily(int scale) { return scale == scMinor || scale == scMinPent || scale == scBlues || scale == scHarmMinor; }

class TuneEngine {
public:
    enum { kCount = kTuneCount };
    float params[kTuneCount];

    TuneEngine() { for (uint32_t i = 0; i < kTuneCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kTuneCount) params[i] = v; }
    float output(uint32_t i) const {
        switch (i) {
        case oIn: return shownIn; case oOut: return shownOut; case oTarget: return (float)shownTarget;
        case oCents: return shownCents; case oKey: return (float)keyInUse;
        case oChordRoot: return (float)chordRoot; case oChordQual: return (float)chordQual;
        case oMusicState: return (float)musicState; case oVoiced: return shownIn > 0.f ? 1.f : 0.f;
        case oMask: return (float)lastMask;
        }
        return 0.f;
    }
    uint32_t latency() const { return (uint32_t)L; }
    // 0: the sidechain is used, 1: hearing the chosen SI Chord Sender, 2: that sender isn't there
    void setMusicState(int s) { musicState = s; }

    void setSampleRate(double fs) {
        fs_ = fs;
        D = std::max(1, (int)std::lround(fs / 24000.0));
        const double fa = fs / D;
        tauMax = (int)(fa / 70.0); tauMin = std::max(2, (int)(fa / 1100.0));
        yinN = std::max(128, tauMax);
        H = std::max(32, (int)std::lround(fs * 0.00267));          // 128 at 48 kHz
        need = yinN + tauMax + 2;
        Tmax = (int)(fs / 70.0) + 1;
        L = (int64_t)need * D / 2 + 2 * H + (int64_t)(2.5 * Tmax);
        ringN = 1; while (ringN < L * 2 + (int64_t)(fs * 0.1)) ringN <<= 1;
        inL.assign(ringN, 0.f); inR.assign(ringN, 0.f); lp.assign(ringN, 0.f); accL.assign(ringN, 0.f); accR.assign(ringN, 0.f);
        decN = 1; while (decN < need * 4) decN <<= 1;
        dec.assign(decN, 0.f);
        hopN = 1; while (hopN < (int)(ringN / H) * 2 + 8) hopN <<= 1;
        f0h.assign(hopN, 0.f); shh.assign(hopN, 0.f);
        markN = 2048; marks.assign(markN, Mark());
        lpA.lowpass(fs, 1000.0, 0.7071); lpB = lpA; decLp.lowpass(fs, fs * 0.42 / D, 0.7071);
        chords.setSampleRate(fs);
        reset();
    }

    void reset() {
        for (auto* v : { &inL, &inR, &lp, &accL, &accR, &dec, &f0h, &shh }) std::fill(v->begin(), v->end(), 0.f);
        t = 0; decPos = 0; hopsDone = 0; mHead = mTail = 0; aNext = 0; sNext = 0; markIdx = 0;
        lpA.reset(); lpB.reset(); decLp.reset(); chords.reset();
        c1 = c2 = cf = 0; shift = 0; wasVoiced = false; curNote = -1; vw = 0;
        std::fill(hist, hist + 12, 0.f); histTotal = 0; voiceKey = -1; keyInUse = -1;
        for (bool& h : midiHeld) h = false;
        chordRoot = -1; chordQual = 0; chordUntil = 0;
        shownIn = shownOut = shownCents = 0; shownTarget = 0;
    }

    void midiNote(bool on, int note) { if (note >= 0 && note < 128) midiHeld[note] = on; }
    void midiAllOff() { for (bool& h : midiHeld) h = false; }

    // vocal in (stereo), music for chords (may be null), out stereo
    void process(const float* inL_, const float* inR_, const float* scL, const float* scR, float* outL, float* outR, uint32_t n)
    {
        const float mix = params[tMix] * 0.01f;
        const float vwA = (float)(1.0 - std::exp(-1.0 / (0.004 * fs_)));
        for (uint32_t done = 0; done < n;) {
            const uint32_t m = std::min<uint32_t>(256, n - done);
            for (uint32_t i = 0; i < m; ++i) {
                const float l = inL_[done + i], r = inR_[done + i], x = 0.5f * (l + r);
                const int64_t w = t & (ringN - 1);
                inL[w] = l; inR[w] = r;
                lp[w] = lpB.process(lpA.process(x));
                { const float d = decLp.process(x); if (t % D == 0) { dec[decPos & (decN - 1)] = d; ++decPos; } }
                if (scL || scR) {
                    const float s = 0.5f * ((scL ? scL[done + i] : 0.f) + (scR ? scR[done + i] : 0.f));
                    if (chords.push(s)) noteChords();
                }
                ++t;
                if (t % H == 0) pitchHop();
            }
            markEpochs();
            const int64_t t0 = t - (int64_t)m - L;
            synth(t0 + m + Tmax + 2);
            for (uint32_t i = 0; i < m; ++i) {
                const int64_t to = t0 + (int64_t)i;
                float dl = 0, dr = 0, wl = 0, wr = 0;
                if (to >= 0) {
                    const int64_t k = to & (ringN - 1);
                    dl = inL[k]; dr = inR[k]; wl = accL[k]; wr = accR[k]; accL[k] = accR[k] = 0.f;
                }
                // voiced and being corrected: the shifted grains; otherwise the dry voice
                const float want = (to >= 0 && f0At(to) > 0.f && mix > 0.f) ? 1.f : 0.f;
                vw += (want - vw) * vwA;
                const float g = vw * mix;
                outL[done + i] = dl + g * (wl - dl);
                outR[done + i] = dr + g * (wr - dr);
            }
            done += m;
        }
        // what the screen shows: the moment being heard
        const int64_t hh = std::max<int64_t>(0, (t - L) / H);
        const float f = f0h[hh & (hopN - 1)];
        shownIn = f > 0 ? (float)harm::hzToMidi(f) : 0.f;
        shownCents = f > 0 ? shh[hh & (hopN - 1)] * 100.f : 0.f;
        shownOut = f > 0 ? shownIn + shh[hh & (hopN - 1)] : 0.f;
        shownTarget = f > 0 ? curNoteShown : 0;
    }

    // for tests
    float shiftAt(int64_t time) const { return shh[(time / H) & (hopN - 1)]; }
    float sungAt(int64_t time) const { const float f = f0At(time); return f > 0 ? (float)harm::hzToMidi(f) : 0.f; }
    int allowedNow() const { return lastMask; }

private:
    double fs_ = 48000.0;
    int64_t L = 2600, t = 0;
    int H = 128, D = 2, yinN = 343, tauMax = 343, tauMin = 21, need = 690, Tmax = 686;
    int64_t ringN = 8192;
    std::vector<float> inL, inR, lp, accL, accR, dec;
    int64_t decPos = 0; int decN = 4096;
    Biquad lpA, lpB, decLp;

    int hopN = 256;
    std::vector<float> f0h, shh;   // per hop: sung pitch (Hz, 0 unvoiced), correction (semitones)
    int64_t hopsDone = 0;

    struct Mark { int64_t pos = 0; int T = 240; float Tf = 240.f; bool voiced = false; };
    std::vector<Mark> marks; int markN = 2048; int64_t mHead = 0, mTail = 0, aNext = 0;
    double sNext = 0; int64_t markIdx = 0;

    // note finding
    double c1 = 0, c2 = 0, cf = 0; float shift = 0; bool wasVoiced = false; int curNote = -1, curNoteShown = 0; float vw = 0;
    int lastMask = 0xFFF;
    float hist[12] = {}; float histTotal = 0; int voiceKey = -1, keyInUse = -1;
    bool midiHeld[128] = {};
    harm::ChordDetector chords;
    int chordRoot = -1, chordQual = 0, musicKey = -1; int64_t chordUntil = 0; int musicState = 0;

    float shownIn = 0, shownOut = 0, shownCents = 0; int shownTarget = 0;

    float f0At(int64_t time) const {
        const int64_t h = time / H;
        if (h < 0 || h >= hopsDone) return 0.f;
        return f0h[h & (hopN - 1)];
    }

    void noteChords() {
        if (chords.energy < -55.f) return;
        chordRoot = chords.root; chordQual = chords.qual; musicKey = chords.key;
        chordUntil = t + (int64_t)(fs_ * 2.0);
    }

    // the key being used: 0..11 major, 12..23 minor (-1: none yet, all notes allowed)
    int currentKey() {
        const int scale = (int)std::lround(params[tScale]);
        const int k = (int)std::lround(params[tKey]);
        if (k >= 1) return (k - 1) + (minorFamily(scale) ? 12 : 0);
        int det = (musicKey >= 0 && t < chordUntil) ? musicKey : voiceKey;
        if (det < 0) return -1;
        // a scale of the other family: use the relative key (A minor <-> C major)
        const bool detMinor = det >= 12;
        if (scale != scChromatic && scale != scCustom && detMinor != minorFamily(scale))
            det = detMinor ? ((det % 12 + 3) % 12) : ((det + 9) % 12 + 12);
        return det;
    }

    void voiceKeyUpdate() {
        if (histTotal < 2.0f) return;   // two seconds of singing first
        static const float kMaj[12] = {6.35f,2.23f,3.48f,2.33f,4.38f,4.09f,2.52f,5.19f,2.39f,3.66f,2.29f,2.88f};
        static const float kMin[12] = {6.33f,2.68f,3.52f,5.38f,2.60f,3.53f,2.54f,4.75f,3.98f,2.69f,3.34f,3.17f};
        float ma = 0; for (float h : hist) ma += h; ma /= 12;
        float best = -2, cur = -2; int bk = -1;
        for (int k = 0; k < 24; ++k) {
            const float* pr = k < 12 ? kMaj : kMin;
            float mb = 0; for (int p = 0; p < 12; ++p) mb += pr[p]; mb /= 12;
            float s = 0, sa = 0, sb = 0;
            for (int p = 0; p < 12; ++p) { const float x = hist[p] - ma, y = pr[(p - k % 12 + 12) % 12] - mb; s += x * y; sa += x * x; sb += y * y; }
            const float r = s / std::sqrt(sa * sb + 1e-12f);
            if (r > best) { best = r; bk = k; }
            if (k == voiceKey) cur = r;
        }
        if (voiceKey < 0 || best > cur + 0.05f) voiceKey = bk;   // a little patience before changing
    }

    int allowedMask() {
        const int follow = (int)std::lround(params[tFollow]);
        if (follow == fMidi) {
            int m = 0; for (int k = 0; k < 128; ++k) if (midiHeld[k]) m |= 1 << (k % 12);
            if (m) return m;
        }
        const int scale = (int)std::lround(params[tScale]);
        if (scale == scCustom) {
            int m = 0; for (int k = 0; k < 12; ++k) if (params[tNote0 + k] > 0.5f) m |= 1 << k;
            return m ? m : 0xFFF;
        }
        keyInUse = currentKey();
        if (scale == scChromatic || keyInUse < 0) return 0xFFF;
        return scaleNotes(scale, keyInUse % 12);
    }

    // the nearest note in a mask to a pitch (MIDI), or -1
    static int nearestIn(int mask, double p) {
        const int base = (int)std::floor(p);
        int best = -1; double bd = 1e9;
        for (int n = base - 6; n <= base + 7; ++n)
            if (mask >> harm::pcOf(n) & 1) { const double d = std::fabs(n - p); if (d < bd) { bd = d; best = n; } }
        return best;
    }

    // ---------------------------------------------------------- one pitch estimate, then the correction for it
    void pitchHop() {
        float f0 = 0.f;
        if (decPos >= need) {
            static thread_local std::vector<float> w, d, cm;
            w.resize(need); d.assign(tauMax + 2, 0.f); cm.assign(tauMax + 2, 1.f);
            const int64_t s0 = decPos - need;
            for (int j = 0; j < need; ++j) w[j] = dec[(s0 + j) & (decN - 1)];
            const float* x = w.data();
            double ms = 0; for (int j = 0; j < yinN; ++j) ms += x[j] * x[j];
            if (ms / yinN > 1e-6) {
                for (int tau = 1; tau <= tauMax + 1; ++tau) {
                    const float* y = x + tau;
                    float a0 = 0, a1 = 0, a2 = 0, a3 = 0; int j = 0;
                    for (; j + 4 <= yinN; j += 4) {
                        const float e0 = x[j] - y[j], e1 = x[j + 1] - y[j + 1], e2 = x[j + 2] - y[j + 2], e3 = x[j + 3] - y[j + 3];
                        a0 += e0 * e0; a1 += e1 * e1; a2 += e2 * e2; a3 += e3 * e3;
                    }
                    for (; j < yinN; ++j) { const float e = x[j] - y[j]; a0 += e * e; }
                    d[tau] = a0 + a1 + a2 + a3;
                }
                double run = 0; int best = -1;
                for (int tau = 1; tau <= tauMax + 1; ++tau) { run += d[tau]; cm[tau] = run > 0 ? (float)(d[tau] * tau / run) : 1.f; }
                for (int tau = tauMin; tau <= tauMax; ++tau)
                    if (cm[tau] < 0.15f) { while (tau + 1 <= tauMax && cm[tau + 1] < cm[tau]) ++tau; best = tau; break; }
                if (best < 0) {
                    float mn = 1e9f; for (int tau = tauMin; tau <= tauMax; ++tau) if (cm[tau] < mn) { mn = cm[tau]; best = tau; }
                    if (mn > 0.3f) best = -1;
                }
                if (best > 0) {
                    double tf = best;
                    if (best > 1 && best < tauMax) {
                        const double a = cm[best - 1], b = cm[best], c = cm[best + 1], den = a - 2 * b + c;
                        if (std::fabs(den) > 1e-12) tf = best + 0.5 * (a - c) / den;
                    }
                    f0 = (float)(fs_ / D / tf);
                }
            }
        }
        const int64_t ch = (t - (int64_t)need * D / 2) / H;
        if (ch < 0) return;
        f0h[ch & (hopN - 1)] = f0;
        shh[ch & (hopN - 1)] = correct(f0);
        hopsDone = std::max<int64_t>(hopsDone, ch + 1);
    }

    float correct(float f0) {
        if (f0 <= 0.f) { wasVoiced = false; shift = 0; return 0.f; }
        const double m = harm::hzToMidi(f0);
        const double aC = 1.0 - std::exp(-(double)H / (0.07 * fs_)), aF = 1.0 - std::exp(-(double)H / (0.03 * fs_));
        if (!wasVoiced) { c1 = c2 = cf = m; curNote = -1; }
        // a leap to a new note: the vibrato centre starts again there
        if (std::fabs(m - c2) > 1.0) { c1 = c2 = m; }
        c1 += (m - c1) * aC; c2 += (c1 - c2) * aC;   // the note's centre, vibrato taken out (for Keep Vibrato)
        cf += (m - cf) * aF;                          // the note being sung, quickly (for choosing it)

        // the key from the singing itself (for Key: Auto with no music)
        const float hd = (float)std::exp(-(double)H / (30.0 * fs_));
        for (float& h : hist) h *= hd;
        hist[harm::pcOf((int)std::lround(c2))] += (float)H / (float)fs_;
        histTotal = histTotal * hd + (float)H / (float)fs_;
        if ((t / H) % 64 == 0) voiceKeyUpdate();

        int mask = allowedMask();
        lastMask = mask;
        int note = nearestIn(mask, cf);
        // chords: a chord tone within a semitone wins over the scale
        int prefer = mask;   // the notes the hysteresis may hold on to
        if ((int)std::lround(params[tFollow]) == fChords && chordRoot >= 0 && t < chordUntil + (int64_t)(fs_ * 8.0)) {
            const int cm = harm::chordMask(chordRoot, chordQual);
            const int cn = nearestIn(cm, cf);
            if (cn >= 0 && std::fabs(cn - cf) <= 1.0) { note = cn; prefer = cm; }
        }
        // hysteresis: stay on the current note unless the new one is clearly nearer
        if (curNote >= 0 && note != curNote && (prefer >> harm::pcOf(curNote) & 1) && std::fabs(curNote - cf) < std::fabs(note - cf) + 0.3)
            note = curNote;
        if (note < 0) { wasVoiced = true; return 0.f; }
        if (curNote >= 0 && note != curNote) c1 = c2 = cf;   // a new note: its centre starts where the voice is
        curNote = note; curNoteShown = note;

        const double vib = params[tVibrato] * 0.01;
        const float want = (float)(note - (vib * c2 + (1.0 - vib) * m));
        const float sp = params[tSpeed];
        if (sp <= 0.5f) shift = want;
        else {
            const float a = (float)(1.0 - std::exp(-(double)H / (sp * 0.001 * fs_)));
            if (!wasVoiced) shift = 0.f;
            shift += (want - shift) * a;
        }
        wasVoiced = true;
        return shift * params[tAmount] * 0.01f;
    }

    // ---------------------------------------------------------- pitch marks, one per period
    void markEpochs() {
        const int64_t known = (hopsDone - 1) * (int64_t)H;
        while (aNext + Tmax / 2 < known) {
            const float f0 = f0At(aNext);
            Mark mk;
            if (f0 > 0) {
                const int T = std::max(8, (int)std::lround(fs_ / f0));
                int64_t best = aNext; float bv = -1e9f;
                for (int64_t p = aNext - T / 3; p <= aNext + T / 3; ++p) { const float v = lp[p & (ringN - 1)]; if (v > bv) { bv = v; best = p; } }
                if (mHead > mTail) { const Mark& pr = marks[(mHead - 1) % markN]; if (best <= pr.pos + T / 2) best = pr.pos + T; }
                mk.pos = best; mk.T = T; mk.Tf = (float)(fs_ / f0); mk.voiced = true;
                aNext = best + T;
            } else {
                mk.pos = aNext; mk.T = std::max(8, (int)std::lround(fs_ * 0.005)); mk.Tf = (float)mk.T; mk.voiced = false;
                aNext += mk.T;
            }
            marks[mHead % markN] = mk; ++mHead;
            if (mHead - mTail > markN - 4) ++mTail;
        }
    }

    // ---------------------------------------------------------- PSOLA, both channels on the same marks
    void synth(int64_t until) {
        if (mHead == mTail) return;
        const int64_t mask = ringN - 1;
        if (sNext < (double)(t - L - Tmax)) sNext = (double)(t - L - Tmax);
        while (sNext < (double)until) {
            // the grain is centred on the exact (fractional) position: written at whole samples,
            // read from the source that much earlier, so the new period is exact
            const int64_t s = (int64_t)std::floor(sNext);
            const float fr = (float)(sNext - (double)s);
            int64_t mi = std::max(markIdx, mTail);
            while (mi + 1 < mHead && std::llabs(marks[(mi + 1) % markN].pos - s) <= std::llabs(marks[mi % markN].pos - s)) ++mi;
            markIdx = mi;
            const Mark& mk = marks[mi % markN];
            if (mi + 1 >= mHead && mk.pos + mk.T < s) return;   // marks haven't got this far yet
            const float sh = mk.voiced ? shh[(s / H) & (hopN - 1)] : 0.f;
            const float ratio = std::pow(2.f, sh / 12.f);
            const int T = mk.T;
            const float P = mk.Tf / ratio;
            const float g = std::min(1.5f, P / mk.Tf);
            for (int k = -T; k <= T + 1; ++k) {
                const float u = k - fr;   // offset from the grain's centre
                if (u <= -(T + 1) || u >= T + 1) continue;
                const float w = g * (0.5f + 0.5f * std::cos((float)M_PI * u / (T + 1)));
                const int64_t a = (mk.pos + k - 1) & mask, b = (mk.pos + k) & mask, dst = (s + k) & mask;
                // source at pos + u = pos + k - fr: between pos+k-1 and pos+k
                accL[dst] += (inL[b] + fr * (inL[a] - inL[b])) * w;
                accR[dst] += (inR[b] + fr * (inR[a] - inR[b])) * w;
            }
            sNext += std::max(4.0, (double)P);
        }
    }
};

} // namespace tune
} // namespace afx
