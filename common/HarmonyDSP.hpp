// SI Harmony - natural backing-vocal harmonies from a lead vocal.
//
//   Lead     YIN pitch tracking (on a 2x decimated copy), pitch marks one per period at the
//            waveform peak, so every grain is cut at the same point of the voice's cycle.
//   Voices   TD-PSOLA: two-period Hann grains, re-spaced at the harmony's period, so the
//            harmony keeps the lead's vibrato, slides and phrasing. Reading each grain a
//            little faster or slower moves the formants (the voice's size): that's how a
//            part becomes soprano, alto, tenor, baritone or bass. Consonants pass through
//            softer, the way backing singers keep them.
//   Chords   from MIDI (the notes held), or from a music track on the sidechain (chroma,
//            chord templates, a key profile and a little patience before changing), or from
//            the Key setting alone (diatonic harmony).
//   Parts    each voice takes a chord tone above or below the lead (or an octave, or a
//            double), keeps a minimum third away from it, stays in its voice's range, never
//            lands on another voice, and over passing notes moves in diatonic thirds.
//   Blend    per-voice delay and pitch drift (Offset), unison copies (Thickness, up to a
//            choir), a low cut and a soft high roll-off, Mid Verb on the harmonies only.
//
//   Synth    (1.9) each voice can also play a synth on its harmony note, shaped by the singing:
//            four engines (Vocoder, Talkbox, Robot, Vowel) with their own levels, a sound per voice
//            (Warm, Bright Brass, Wide Swirling), a Voice / Synth mix per voice, and an effects
//            rack on the synth (Drive, Filter, Ring, Chop, Chorus, Delay). See HarmonySynth.hpp.
//
//   Studio design: it looks 0.3 s ahead, reported as latency, so chords and notes are
//   known before the harmony needs them.
#pragma once
#include "DspCommon.hpp"
#include "FxParams.hpp"
#include "MidVerbDSP.hpp"
#include "HarmonySynth.hpp"
#include <vector>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <algorithm>

namespace afx {
namespace harm {

static constexpr int kVoices = 5;
static constexpr int kPerVoice = 6;

enum HarmParam : uint32_t {
    hVoices = 0, hSource, hKeyRoot, hKeyScale, hThickness, hRolloff, hVerb, hHarmLevel, hLeadLevel,
    hVoiceBase,                                             // per voice: part, type, pan, level, offset, depth
    hTuning = hVoiceBase + kVoices * kPerVoice, hVibrato,   // added in 1.6, after the voices so 1.5 sessions still load
    hFocus,                                                 // added in 1.7
    hListen,                                                // added in 1.8: an SI Chord Sender to take chords from
    hSynth,                                                 // added in 1.9: the vocoder synth on/off
    hSynthVoiceBase,                                        // per voice: synth type, synth mix
    hEngVocoder = hSynthVoiceBase + kVoices * 2, hEngTalkbox, hEngRobot, hEngVowel,   // the synth engines' levels
    hFormant, hMouth, hCrunch, hVowel, hBreath,             // their character
    hDrive, hFilter, hRing, hRingHz, hChop, hChopRate, hChorus, hDelay,   // the synth's effects
    oKey, oChordRoot, oChordQual, oSourceUsed, oLead, oFocusFreq, oFocusDb, oListenState,
    oVoiceNote, kHarmCount = oVoiceNote + kVoices
};
enum VoiceField { vfPart = 0, vfType, vfPan, vfLevel, vfOffset, vfDepth };
inline uint32_t vp(int v, int f) { return hVoiceBase + v * kPerVoice + f; }
enum SynthField { sfType = 0, sfMix };
inline uint32_t sp(int v, int f) { return hSynthVoiceBase + v * 2 + f; }

enum Part { pAuto = 0, pAbove, pAbove2, pBelow, pBelow2, pOctaveDown, pUnison, pRoot };
enum VType { tAuto = 0, tSoprano, tAlto, tTenor, tBaritone, tBass };
enum Source { sAuto = 0, sMidi, sAudio, sKey };
enum Quality { qMaj = 0, qMin, qDom7, qMin7, qDim, kQualities };

static const char* const kSourceNames[] = { "Auto", "MIDI track", "Music track", "Key only" };
static const char* const kKeyNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char* const kScaleNames[] = { "Major", "Minor" };
static const char* const kPartNames[] = { "Auto", "Above", "Above 2", "Below", "Below 2", "Octave down", "Unison", "Root (bass)" };
static const char* const kTuningNames[] = { "Equal", "Ring (just)" };
// "Listen to": off, or the name of an SI Chord Sender (same names as the sender offers)
static const char* const kListenNames[] = { "Off", "Music", "Full Mix", "Piano", "Keys", "Acoustic Guitar", "Electric Guitar", "Bass",
                                            "Strings", "Pads", "Synth", "Organ", "Band", "Track A", "Track B", "Track C", "Track D",
                                            "Mic", "Host", "Guest", "Voice" };   // the voice names (1.10) are for SI Talkover
static const char* const kTypeNames[] = { "Auto", "Soprano", "Alto", "Tenor", "Baritone", "Bass" };
static const char* const kQualNames[] = { "", "m", "7", "m7", "dim" };

inline const FxParam& info(uint32_t i) {
    static FxParam P[kHarmCount];
    static bool built = false;
    if (!built) {
        built = true;
        P[hVoices]    = { "Voices",        "voices",   "",   1.f,    5.f,    3.f, fxInt, nullptr, 0 };
        P[hSource]    = { "Chords From",   "source",   "",   0.f,    3.f,    0.f, fxInt, kSourceNames, 4 };
        P[hKeyRoot]   = { "Key",           "key",      "",   0.f,   11.f,    0.f, fxInt, kKeyNames, 12 };
        P[hKeyScale]  = { "Scale",         "scale",    "",   0.f,    1.f,    0.f, fxInt, kScaleNames, 2 };
        P[hThickness] = { "Thickness",     "thick",    "%",  0.f,  100.f,   20.f, 0, nullptr, 0 };
        P[hRolloff]   = { "Soften",        "rolloff",  "Hz", 2500.f, 16000.f, 7000.f, fxLog, nullptr, 0 };
        P[hVerb]      = { "Blend Verb",    "verb",     "%",  0.f,  100.f,   30.f, 0, nullptr, 0 };
        P[hHarmLevel] = { "Harmony Level", "harmlvl",  "dB", -40.f,   6.f,   -4.f, 0, nullptr, 0 };
        P[hLeadLevel] = { "Lead Level",    "leadlvl",  "dB", -60.f,   6.f,    0.f, 0, nullptr, 0 };
        static char names[kVoices][kPerVoice][24], syms[kVoices][kPerVoice][16];
        static const float pans[kVoices] = { -45.f, 45.f, -80.f, 80.f, 0.f };
        for (int v = 0; v < kVoices; ++v) {
            const char* fn[kPerVoice] = { "Part", "Voice", "Pan", "Level", "Offset", "Depth" };
            const char* fs[kPerVoice] = { "part", "type", "pan", "lvl", "offset", "depth" };
            for (int f = 0; f < kPerVoice; ++f) {
                std::snprintf(names[v][f], 24, "Voice %d %s", v + 1, fn[f]);
                std::snprintf(syms[v][f], 16, "v%d_%s", v + 1, fs[f]);
            }
            P[vp(v, vfPart)]   = { names[v][0], syms[v][0], "",   0.f,   7.f,   0.f, fxInt, kPartNames, 8 };
            P[vp(v, vfType)]   = { names[v][1], syms[v][1], "",   0.f,   5.f,   0.f, fxInt, kTypeNames, 6 };
            P[vp(v, vfPan)]    = { names[v][2], syms[v][2], "",  -100.f, 100.f, pans[v], 0, nullptr, 0 };
            P[vp(v, vfLevel)]  = { names[v][3], syms[v][3], "dB", -40.f,  6.f,  v < 2 ? 0.f : -2.f, 0, nullptr, 0 };
            P[vp(v, vfOffset)] = { names[v][4], syms[v][4], "%",   0.f, 100.f,  25.f + 10.f * v, 0, nullptr, 0 };
            static const float depths[kVoices] = { 25.f, 25.f, 55.f, 55.f, 80.f };
            P[vp(v, vfDepth)]  = { names[v][5], syms[v][5], "%",   0.f, 100.f, depths[v], 0, nullptr, 0 };
        }
        P[hTuning]     = { "Tuning",       "tuning",    "",   0.f,  1.f,  0.f, fxInt, kTuningNames, 2 };
        P[hVibrato]    = { "Vibrato",      "vibrato",   "%",  0.f, 100.f, 100.f, 0, nullptr, 0 };
        P[hFocus]      = { "Lead Focus",   "focus",     "",  -100.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hListen]     = { "Listen To",    "listen",    "",   0.f, 20.f, 0.f, fxInt, kListenNames, 21 };
        P[hSynth]      = { "Synth",        "synth",     "",   0.f, 1.f, 0.f, fxInt | fxBool, kSynthOnNames, 2 };
        {
            static char sn[kVoices][2][24], ss[kVoices][2][16];
            static const float types[kVoices] = { syWarm, syBrass, sySwirl, syWarm, sySwirl };
            for (int v = 0; v < kVoices; ++v) {
                std::snprintf(sn[v][0], 24, "Voice %d Synth", v + 1);     std::snprintf(ss[v][0], 16, "v%d_synth", v + 1);
                std::snprintf(sn[v][1], 24, "Voice %d Synth Mix", v + 1); std::snprintf(ss[v][1], 16, "v%d_smix", v + 1);
                P[sp(v, sfType)] = { sn[v][0], ss[v][0], "",  0.f, 2.f, types[v], fxInt, kSynthNames, 3 };
                P[sp(v, sfMix)]  = { sn[v][1], ss[v][1], "%", 0.f, 100.f, 70.f, 0, nullptr, 0 };
            }
        }
        P[hEngVocoder] = { "Vocoder",      "e_vocoder", "%",  0.f, 100.f, 100.f, 0, nullptr, 0 };
        P[hEngTalkbox] = { "Talkbox",      "e_talkbox", "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hEngRobot]   = { "Robot",        "e_robot",   "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hEngVowel]   = { "Vowel Synth",  "e_vowel",   "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hFormant]    = { "Formant",      "formant",   "st", -12.f, 12.f, 0.f, 0, nullptr, 0 };
        P[hMouth]      = { "Mouth",        "mouth",     "%",  0.f, 100.f, 60.f, 0, nullptr, 0 };
        P[hCrunch]     = { "Crunch",       "crunch",    "%",  0.f, 100.f, 40.f, 0, nullptr, 0 };
        P[hVowel]      = { "Vowel",        "vowel",     "",   0.f, 4.f, 0.f, 0, nullptr, 0 };
        P[hBreath]     = { "Breath",       "breath",    "%",  0.f, 100.f, 20.f, 0, nullptr, 0 };
        P[hDrive]      = { "Drive",        "fx_drive",  "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hFilter]     = { "Filter",       "fx_filter", "",  -100.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hRing]       = { "Ring",         "fx_ring",   "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hRingHz]     = { "Ring Freq",    "fx_ringhz", "Hz", 20.f, 2000.f, 220.f, fxLog, nullptr, 0 };
        P[hChop]       = { "Chop",         "fx_chop",   "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hChopRate]   = { "Chop Rate",    "fx_choprt", "",   0.f, 2.f, 1.f, fxInt, kChopNames, 3 };
        P[hChorus]     = { "Chorus",       "fx_chorus", "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[hDelay]      = { "Delay",        "fx_delay",  "%",  0.f, 100.f, 0.f, 0, nullptr, 0 };
        P[oListenState] = { "Listen State", "out_listen", "", 0.f, 2.f, 0.f, fxOut, nullptr, 0 };
        P[oFocusFreq]  = { "Focus Freq",   "out_ffreq", "Hz",  0.f, 20000.f, 0.f, fxOut, nullptr, 0 };
        P[oFocusDb]    = { "Focus Depth",  "out_fdb",   "dB", -24.f, 24.f, 0.f, fxOut, nullptr, 0 };
        P[oKey]        = { "Detected Key", "out_key",   "",  -1.f, 23.f, -1.f, fxOut, nullptr, 0 };
        P[oChordRoot]  = { "Chord Root",   "out_root",  "",  -1.f, 11.f, -1.f, fxOut, nullptr, 0 };
        P[oChordQual]  = { "Chord Type",   "out_qual",  "",   0.f,  4.f,  0.f, fxOut, nullptr, 0 };
        P[oSourceUsed] = { "Using",        "out_src",   "",   0.f,  3.f,  3.f, fxOut, nullptr, 0 };
        P[oLead]       = { "Lead Note",    "out_lead",  "",   0.f, 127.f, 0.f, fxOut, nullptr, 0 };
        static char vn[kVoices][16], vs[kVoices][12];
        for (int v = 0; v < kVoices; ++v) {
            std::snprintf(vn[v], 16, "Voice %d Note", v + 1); std::snprintf(vs[v], 12, "out_v%d", v + 1);
            P[oVoiceNote + v] = { vn[v], vs[v], "", 0.f, 127.f, 0.f, fxOut, nullptr, 0 };
        }
    }
    return P[i < kHarmCount ? i : 0];
}

// ------------------------------------------------------------------ small helpers
inline double midiToHz(double m) { return 440.0 * std::pow(2.0, (m - 69.0) / 12.0); }
inline double hzToMidi(double f) { return 69.0 + 12.0 * std::log2(f / 440.0); }
inline int pcOf(int m) { return ((m % 12) + 12) % 12; }

static const int kQualIv[kQualities][4] = { {0,4,7,-1}, {0,3,7,-1}, {0,4,7,10}, {0,3,7,10}, {0,3,6,-1} };
inline int chordMask(int root, int q) {
    int m = 0; for (int k = 0; k < 4; ++k) if (kQualIv[q][k] >= 0) m |= 1 << ((root + kQualIv[q][k]) % 12);
    return m;
}
inline int scaleMask(int root, int minor) {
    static const int maj[7] = {0,2,4,5,7,9,11}, mnr[7] = {0,2,3,5,7,8,10};
    int m = 0; for (int k = 0; k < 7; ++k) m |= 1 << ((root + (minor ? mnr[k] : maj[k])) % 12);
    return m;
}

// in-place radix-2 FFT on floats, twiddles precomputed (no allocation per call)
class RealFFT {
public:
    void init(int n) {
        N = n; re.assign(n, 0.f); im.assign(n, 0.f); cs.resize(n / 2); sn.resize(n / 2); rev.resize(n);
        for (int k = 0; k < n / 2; ++k) { cs[k] = (float)std::cos(2 * M_PI * k / n); sn[k] = (float)-std::sin(2 * M_PI * k / n); }
        int bits = 0; while ((1 << bits) < n) ++bits;
        for (int i = 0; i < n; ++i) { int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[i] = r; }
    }
    // input in re[] (im zeroed by caller); result in re/im
    void run() {
        for (int i = 0; i < N; ++i) if (i < rev[i]) { std::swap(re[i], re[rev[i]]); std::swap(im[i], im[rev[i]]); }
        for (int len = 2; len <= N; len <<= 1) {
            const int half = len / 2, step = N / len;
            for (int i = 0; i < N; i += len)
                for (int k = 0; k < half; ++k) {
                    const float wr = cs[k * step], wi = sn[k * step];
                    const int a = i + k, b = a + half;
                    const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                    re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
                }
        }
    }
    int N = 0;
    std::vector<float> re, im;
private:
    std::vector<float> cs, sn;
    std::vector<int> rev;
};

// ------------------------------------------------------------------ chords from a music track
class ChordDetector {
public:
    void setSampleRate(double fs) {
        fs_ = fs;
        N = 1; while (N < (int)(fs * 0.17)) N <<= 1;           // 8192 at 48 kHz
        hop = N / 4;
        fft.init(N);
        buf.assign(N, 0.f); win.resize(N);
        for (int i = 0; i < N; ++i) win[i] = (float)(0.5 - 0.5 * std::cos(2 * M_PI * i / (N - 1)));
        reset();
    }
    void reset() {
        std::fill(buf.begin(), buf.end(), 0.f); pos = 0; sinceHop = 0;
        std::fill(chroma, chroma + 12, 0.f); std::fill(bass, bass + 12, 0.f); std::fill(keyAcc, keyAcc + 12, 0.f);
        root = -1; qual = 0; cand = -1; candCount = 0; key = -1; energy = 0; keyPending = 0;
        std::fill(chordHist, chordHist + 24, 0.f);
    }
    int latency() const { return N / 2 + 3 * hop; }   // centre of the window + the patience before a change
    // push one sidechain sample; returns true when a new estimate is ready (it describes the time N/2 ago)
    bool push(float x) {
        buf[pos] = x; pos = (pos + 1) % N;
        if (++sinceHop < hop) return false;
        sinceHop = 0; analyse(); return true;
    }
    int root = -1, qual = 0, key = -1;   // key: 0..11 major, 12..23 minor, -1 unknown
    float energy = 0;
private:
    double fs_ = 48000; int N = 8192, hop = 2048, pos = 0, sinceHop = 0;
    RealFFT fft; std::vector<float> buf, win;
    float chroma[12] = {}, bass[12] = {}, keyAcc[12] = {};
    int cand = -1, candCount = 0, keyPending = 0;
    float chordHist[24] = {};
    void noteChord() {
        if (root < 0) return;
        for (float& h : chordHist) h *= 0.998f;   // ~20 s memory
        const bool mn = qual == qMin || qual == qMin7 || qual == qDim;
        chordHist[root + (mn ? 12 : 0)] += 1.f;
    }
    void analyse() {
        for (int i = 0; i < N; ++i) { fft.re[i] = buf[(pos + i) % N] * win[i]; fft.im[i] = 0.f; }
        fft.run();
        float c[12] = {}, b[12] = {};
        double e = 0;
        const double binHz = fs_ / N;
        for (int k = (int)(55 / binHz); k < (int)(4200 / binHz) && k < N / 2; ++k) {
            const double mag = std::sqrt((double)fft.re[k] * fft.re[k] + (double)fft.im[k] * fft.im[k]);
            e += mag * mag;
            const double m = hzToMidi(k * binHz);
            const int pc = pcOf((int)std::lround(m));
            const double w = std::max(0.0, 1.0 - 2.0 * std::fabs(m - std::round(m)));   // near a semitone centre
            const double v = std::sqrt(mag) * w;
            c[pc] += (float)v;
            if (k * binHz < 260) b[pc] += (float)v;
        }
        energy = (float)(10 * std::log10(e / N + 1e-20));
        const float a = 0.55f;   // ~0.2 s of smoothing
        float mx = 1e-9f;
        for (int p = 0; p < 12; ++p) { chroma[p] = a * chroma[p] + (1 - a) * c[p]; bass[p] = a * bass[p] + (1 - a) * b[p]; mx = std::max(mx, chroma[p]); }
        if (energy < -55.f) return;   // too quiet to judge: keep the last chord
        // key: a slow average against the Krumhansl-Kessler profiles
        for (int p = 0; p < 12; ++p) keyAcc[p] = 0.996f * keyAcc[p] + 0.004f * chroma[p] / mx;   // ~10 s
        static const float kMaj[12] = {6.35f,2.23f,3.48f,2.33f,4.38f,4.09f,2.52f,5.19f,2.39f,3.66f,2.29f,2.88f};
        static const float kMin[12] = {6.33f,2.68f,3.52f,5.38f,2.60f,3.53f,2.54f,4.75f,3.98f,2.69f,3.34f,3.17f};
        float best = -1e9f; int bk = -1, cnt = 0;
        float histSum = 1e-9f; for (int c = 0; c < 24; ++c) histSum += chordHist[c];
        float kscore[24];
        for (int k = 0; k < 24; ++k) {
            const float* pr = k < 12 ? kMaj : kMin;
            float s = 0, sa = 0, sb = 0, ma = 0, mb = 0;
            for (int p = 0; p < 12; ++p) { ma += keyAcc[p]; mb += pr[p]; }
            ma /= 12; mb /= 12;
            for (int p = 0; p < 12; ++p) { const float x = keyAcc[p] - ma, y = pr[(p - k % 12 + 12) % 12] - mb; s += x * y; sa += x * x; sb += y * y; }
            float r = s / std::sqrt(sa * sb + 1e-12f);
            // the chords heard so far: how many fit the key, how often its I and V come round
            const int tonic = k % 12; const bool mnr = k >= 12;
            const int sm = scaleMask(tonic, mnr);
            float dia = 0;
            for (int c = 0; c < 24; ++c) if ((chordMask(c % 12, c >= 12 ? qMin : qMaj) & sm) == chordMask(c % 12, c >= 12 ? qMin : qMaj)) dia += chordHist[c];
            const float tonicShare = chordHist[tonic + (mnr ? 12 : 0)] / histSum;
            const float domShare = chordHist[(tonic + 7) % 12] / histSum;   // V is a major chord in both modes
            r += 0.4f * dia / histSum + 0.35f * tonicShare + 0.25f * domShare;
            kscore[k] = r;
            if (r > best) { best = r; bk = k; }
        }
        (void)cnt;
        // patience for the key too: a new key must lead clearly, or for a few seconds
        if (key < 0) key = bk;
        else if (bk != key) {
            if (best > kscore[key] + 0.08f || ++keyPending > 60) { key = bk; keyPending = 0; }
        } else keyPending = 0;
        // chord: weighted templates, a bass-note bonus, a small bonus for chords in the key
        float bmx = 1e-9f; int bassPc = 0; for (int p = 0; p < 12; ++p) if (bass[p] > bmx) { bmx = bass[p]; bassPc = p; }
        const int km = key >= 0 ? scaleMask(key % 12, key >= 12) : 0xFFF;
        float bs = -1e9f; int bc = -1;
        float norm = 0; for (int p = 0; p < 12; ++p) norm += chroma[p] * chroma[p]; norm = std::sqrt(norm) + 1e-9f;
        for (int r = 0; r < 12; ++r)
            for (int q = 0; q < kQualities; ++q) {
                static const float w[4] = { 1.0f, 0.85f, 0.8f, 0.55f };
                float s = 0, tn = 0;
                for (int k = 0; k < 4; ++k) if (kQualIv[q][k] >= 0) { const int p = (r + kQualIv[q][k]) % 12; s += w[k] * chroma[p]; tn += w[k] * w[k]; }
                float off = 0; const int cm = chordMask(r, q);
                for (int p = 0; p < 12; ++p) if (!(cm >> p & 1)) off += chroma[p];
                float score = s / (norm * std::sqrt(tn)) - 0.08f * off / norm;
                if (q == qDom7 || q == qMin7) {                   // the 7th must really be there, not an overtone
                    const float c7 = chroma[(r + 10) % 12], c1 = chroma[r], c5 = chroma[(r + 7) % 12];
                    if (c7 < 0.6f * std::max(c1, c5)) continue;
                    score -= 0.03f;
                }
                if (q == qDim) score -= 0.05f;
                if (bassPc == r) score += 0.06f;
                if ((cm & km) == cm) score += 0.04f;
                if (score > bs) { bs = score; bc = r * kQualities + q; }
            }
        // patience: a new chord must win three analyses in a row (~130 ms)
        const int curId = root >= 0 ? root * kQualities + qual : -1;
        if (bc == curId) { candCount = 0; noteChord(); return; }
        if (bc == cand) ++candCount; else { cand = bc; candCount = 1; }
        if (candCount >= 3 || root < 0) { root = bc / kQualities; qual = bc % kQualities; candCount = 0; }
        noteChord();
    }
};

// ------------------------------------------------------------------ Lead Focus EQ
// An EQ on the harmonies that listens to the lead (a sidechain EQ).
//   Pop (focus > 0): a notch in the harmonies at the band where the lead's presence and the
//     harmonies collide most (1.8-4.6 kHz, where words are understood), deeper while the lead is singing, plus a gentle broad
//     presence dip, so the lead's words cut through the stack.
//   Blend (focus < 0): a matching EQ: eight bands shape the harmonies' long-term tone toward the
//     lead's (formant shifts, softening and thickness change it), so they sound like one group.
class FocusEq {
public:
    static constexpr int kB = 8;
    float shownFreq = 0.f, shownDb = 0.f;

    void setSampleRate(double fs) {
        fs_ = fs;
        for (int b = 0; b < kB; ++b) { bpL[b].bandpass(fs, centre(b), 1.2); bpH[b] = bpL[b]; }
        fast = (float)(1.0 - std::exp(-1.0 / (0.06 * fs)));
        slow = (float)(1.0 - std::exp(-1.0 / (2.0 * fs)));
        reset();
    }
    void reset() {
        for (int b = 0; b < kB; ++b) {
            bpL[b].reset(); bpH[b].reset(); lf[b] = hf[b] = ls[b] = hs[b] = 0.f; g[b] = 0.f;
            for (int c = 0; c < 4; ++c) eq[c][b].reset();
        }
        active = false; shownFreq = shownDb = 0.f;
    }
    // one sample of the lead and of the harmonies (before this EQ)
    inline void analyse(float lead, float harm) {
        for (int b = 0; b < kB; ++b) {
            const float a = bpL[b].process(lead), h = bpH[b].process(harm);
            lf[b] += (a * a - lf[b]) * fast; hf[b] += (h * h - hf[b]) * fast;
            ls[b] += (a * a - ls[b]) * slow; hs[b] += (h * h - hs[b]) * slow;
        }
    }
    // once per chunk: new band gains (focus -1..1)
    void update(float focusAmt, uint32_t m) {
        float target[kB] = {};
        float lt = 1e-12f, ht = 1e-12f, lts = 1e-12f, hts = 1e-12f;
        for (int b = 0; b < kB; ++b) { lt += lf[b]; ht += hf[b]; lts += ls[b]; hts += hs[b]; }
        int notchBand = -1;
        if (focusAmt > 0.f) {
            // where the lead's presence and the harmonies overlap most
            float best = 0.f;
            for (int b = 4; b <= 6; ++b) { const float v = (lf[b] / lt) * (hf[b] / ht); if (v > best) { best = v; notchBand = b; } }
            const float act = lt / (lt + 0.05f * lts);   // ~1 while the lead sings, falls away in its gaps
            if (notchBand >= 0) {
                target[notchBand] -= 6.f * focusAmt * act;
                if (notchBand > 0) target[notchBand - 1] -= 3.f * focusAmt * act;
                if (notchBand < kB - 1) target[notchBand + 1] -= 3.f * focusAmt * act;
            }
            target[4] -= 1.5f * focusAmt; target[5] -= 1.5f * focusAmt;
        } else if (focusAmt < 0.f && lts > 1e-9f && hts > 1e-9f) {
            for (int b = 0; b < kB; ++b) {
                const float l = ls[b] / lts, h = hs[b] / hts;
                if (l < 1e-6f || h < 1e-6f) continue;   // nothing there to match
                const float d = 10.f * std::log10(l / h);
                target[b] = std::fmax(-6.f, std::fmin(6.f, d)) * -focusAmt;
            }
        }
        // glide: quick for Pop (it follows words), slow for Blend (a tone match)
        const float tc = focusAmt >= 0.f ? 0.03f : 0.3f;
        const float k = (float)(1.0 - std::exp(-(double)m / (tc * fs_)));
        bool any = false;
        float deepest = 0.f; int deepBand = -1;
        for (int b = 0; b < kB; ++b) {
            g[b] += (target[b] - g[b]) * k;
            if (std::fabs(g[b]) > 0.01f) any = true;
            if (std::fabs(g[b]) > std::fabs(deepest)) { deepest = g[b]; deepBand = b; }
        }
        if (any && !active) for (int c = 0; c < 4; ++c) for (int b = 0; b < kB; ++b) eq[c][b].reset();
        active = any;
        if (!active) { shownFreq = 0.f; shownDb = 0.f; return; }
        for (int b = 0; b < kB; ++b) {
            Biquad d; d.peaking(fs_, centre(b), 1.4, g[b]);
            for (int c = 0; c < 4; ++c) { Biquad& e = eq[c][b]; e.b0 = d.b0; e.b1 = d.b1; e.b2 = d.b2; e.a1 = d.a1; e.a2 = d.a2; }
        }
        shownDb = deepest; shownFreq = deepBand >= 0 ? centre(deepBand) : 0.f;
    }
    inline float process(int ch, float x) {
        if (!active) return x;
        for (int b = 0; b < kB; ++b) x = eq[ch][b].process(x);
        return x;
    }
    float gainDb(int b) const { return g[b]; }
    static float centre(int b) { static const float c[kB] = { 180.f, 350.f, 650.f, 1100.f, 1800.f, 2900.f, 4600.f, 7500.f }; return c[b]; }
private:
    double fs_ = 48000;
    Biquad bpL[kB], bpH[kB], eq[4][kB];
    float lf[kB] = {}, hf[kB] = {}, ls[kB] = {}, hs[kB] = {}, g[kB] = {};
    float fast = 0.001f, slow = 0.0001f;
    bool active = false;
};

// ------------------------------------------------------------------ the engine
class HarmonyEngine {
public:
    enum { kCount = kHarmCount };
    float params[kHarmCount];

    HarmonyEngine() { for (uint32_t i = 0; i < kHarmCount; ++i) params[i] = info(i).def; setSampleRate(48000.0); }
    void setParam(uint32_t i, float v) { if (i < kHarmCount) params[i] = v; }
    float output(uint32_t i) const {
        if (i == oKey) return (float)curKey;
        if (i == oChordRoot) return (float)curRoot;
        if (i == oChordQual) return (float)curQual;
        if (i == oSourceUsed) return (float)srcUsed;
        if (i == oLead) return leadOut;
        if (i == oFocusFreq) return focus.shownFreq;
        if (i == oListenState) return (float)listenState;
        if (i == oFocusDb) return focus.shownDb;
        if (i >= oVoiceNote && i < oVoiceNote + kVoices) return voiceOut[i - oVoiceNote];
        return 0.f;
    }
    uint32_t latency() const { return (uint32_t)L; }
    // set by the plugin: 0 off, 1 hearing the chosen SI Chord Sender, 2 that sender isn't there
    void setListenState(int st) { listenState = st; }
    // host tempo and position, for the synth's Chop and Delay
    // (the output is L behind the input, so the beat being heard is that much earlier)
    void setTransport(double bpm, double beat, bool playing) { fx.setTransport(bpm, beat - (bpm > 0 ? L * bpm / 60.0 / fs_ : 0.0), playing); }

    void setSampleRate(double fs) {
        fs_ = fs;
        L = (int64_t)std::lround(0.3 * fs);
        H = std::max(64, (int)std::lround(fs * 0.00533));          // pitch hop (256 at 48 kHz)
        D = std::max(1, (int)std::lround(fs / 24000.0));          // pitch is found on a ~24 kHz copy, whatever the rate
        const double fa = fs / D;
        yinN = std::max(128, (int)std::lround(fa * 0.0213));      // YIN integration window
        tauMax = (int)(fa / 65.0); tauMin = (int)(fa / 1100.0);
        ringN = 1; while (ringN < L * 2 + (int64_t)(fs * 0.2)) ringN <<= 1;
        in.assign(ringN, 0.f); lp.assign(ringN, 0.f);
        dec.assign(4096 * 4, 0.f); decN = (int)dec.size();
        hopN = 1; while (hopN < (int)(fs * 45.0 / H)) hopN <<= 1;   // 45 s of note history (for the screen and tests; small)
        f0h.assign(hopN, 0.f); noteh.assign(hopN, 0); chordh.assign(hopN, 0); rooth.assign(hopN, -1); keyh.assign(hopN, -1);
        for (int v = 0; v < kVoices; ++v) { absh[v].assign(hopN, 0.f); ivh[v].assign(hopN, 0.f); tgth[v].assign(hopN, 0); acc[v].assign(ringN, 0.f); dl[v].assign((size_t)(fs * 0.12) + 4, 0.f); }
        markN = 4096; marks.assign(markN, Mark());
        lpA.lowpass(fs, 1000.0, 0.7071); lpB = lpA; decLp.lowpass(fs, fs * 0.42 / D, 0.7071);
        chords.setSampleRate(fs);
        verb.setSampleRate(fs);
        focus.setSampleRate(fs);
        for (int v = 0; v < kVoices; ++v) synth[v].setSampleRate(fs);
        fx.setSampleRate(fs);
        kMixGlide = (float)(1.0 - std::exp(-1.0 / (0.015 * fs)));
        reset();
    }

    void reset() {
        std::fill(in.begin(), in.end(), 0.f); std::fill(lp.begin(), lp.end(), 0.f); std::fill(dec.begin(), dec.end(), 0.f);
        std::fill(f0h.begin(), f0h.end(), 0.f); std::fill(noteh.begin(), noteh.end(), 0);
        std::fill(chordh.begin(), chordh.end(), 0); std::fill(rooth.begin(), rooth.end(), -1); std::fill(keyh.begin(), keyh.end(), -1);
        for (int v = 0; v < kVoices; ++v) {
            std::fill(ivh[v].begin(), ivh[v].end(), 0.f); std::fill(absh[v].begin(), absh[v].end(), 0.f); absNow[v] = 0; std::fill(tgth[v].begin(), tgth[v].end(), 0);
            std::fill(acc[v].begin(), acc[v].end(), 0.f); std::fill(dl[v].begin(), dl[v].end(), 0.f);
            sNext[v] = 0; markIdx[v] = 0; ivNow[v] = 0; prevTarget[v] = 0; dpos[v] = 0;
            for (int k = 0; k < 4; ++k) { wander[v][k] = 0; wanderT[v][k] = 0; tapInit[v][k] = false; phase[v][k] = 0.7f * k; }
        }
        t = 0; decPos = 0; hopsDone = 0; arrHop = 0; mHead = mTail = 0; aNext = 0;
        lpA.reset(); lpB.reset(); decLp.reset(); chords.reset(); verb.reset(); focus.reset();
        for (int v = 0; v < kVoices; ++v) { synth[v].reset(); synthMix[v] = 0.f; synthNote[v] = 0.f; }
        fx.reset();
        for (auto* b : { &hpL, &hpR, &rlL1, &rlR1, &rlL2, &rlR2, &srL, &srR }) b->reset();
        midiMask = 0; midiLowest = 128; midiChordMask = 0; midiRoot = -1; lastMidiT = -(int64_t)1e12; midiHead = 0;
        for (bool& m : midiHeld) m = false;
        curNote = 0; noteCand = 0; noteCandN = 0; leadCentre = 0; logF0avg = std::log(130.0); nAvg = 0;
        curKey = -1; curRoot = -1; curQual = 0; srcUsed = sKey; leadOut = 0;
        for (float& o : voiceOut) o = 0;
        rng = 0x1234567u;
        filtersFor = -1;
    }

    // MIDI from the chord track (frame within the block)
    void midiNote(bool on, int note, uint32_t frame) {
        if (note < 0 || note > 127) return;
        if (on) { midiHeld[note] = true; } else midiHeld[note] = false;
        int mask = 0, lowest = 128;
        for (int n = 0; n < 128; ++n) if (midiHeld[n]) { mask |= 1 << (n % 12); lowest = std::min(lowest, n); }
        if (mask) {   // a gap between chords keeps the last one
            midiChordMask = mask; midiRoot = lowest % 12;
            MidiChord& e = midiHist[midiHead % kMidiHist]; e.time = t + (int64_t)frame; e.mask = mask; e.root = lowest % 12; ++midiHead;
        }
        lastMidiT = t;
    }
    void midiAllOff() { for (bool& h : midiHeld) h = false; }

    // lead in (stereo summed), sidechain music (may be null), out stereo
    void process(const float* inL, const float* inR, const float* scL, const float* scR,
                 float* outL, float* outR, uint32_t n)
    {
        updateFilters();
        const float leadG = params[hLeadLevel] <= -59.5f ? 0.f : dbToGain(params[hLeadLevel]);
        const float harmG = params[hHarmLevel] <= -39.5f ? 0.f : dbToGain(params[hHarmLevel]);
        const int nv = std::max(1, std::min(kVoices, (int)std::lround(params[hVoices])));
        const float thick = params[hThickness] * 0.01f;
        verb.setParam(mvMix, 100.f);   // we mix the verb ourselves
        verb.setParam(mvLength, 1.4f + 1.4f * params[hVerb] * 0.01f);
        verb.setParam(mvPreDelay, 18.f);
        const float verbAmt = params[hVerb] * 0.01f;
        const bool synthOn = params[hSynth] > 0.5f;
        float vbL[512], vbR[512], drL[512], drR[512];   // verb send and dry harmony per chunk

        for (uint32_t done = 0; done < n;) {
            const uint32_t m = std::min<uint32_t>(512, n - done);
            for (uint32_t i = 0; i < m; ++i) {
                const float x = 0.5f * (inL[done + i] + inR[done + i]);
                const int64_t w = t & (ringN - 1);
                in[w] = x;
                lp[w] = lpB.process(lpA.process(x));
                { const float d = decLp.process(x); if (t % D == 0) { dec[decPos % decN] = d; ++decPos; } }
                const float s = (scL ? scL[done + i] : 0.f) + (scR ? scR[done + i] : 0.f);
                if (chords.push(0.5f * s)) noteChordFromAudio();
                ++t;
                if (t % H == 0) pitchHop();
            }
            markEpochs();
            arrange(nv);
            // output for times t-L .. t-L+m-1 (the lead and its harmonies, L behind)
            const int64_t t0 = t - (int64_t)m - L;
            for (int v = 0; v < nv; ++v) synthVoice(v, t0 + m + 2048);
            prepareTaps(nv, thick, m);
            focus.update(params[hFocus] * 0.01f, m);
            // the synth's settings for this chunk
            SynthSettings ss;
            for (int e = 0; e < kEngines; ++e) ss.level[e] = params[hEngVocoder + e] * 0.01f;
            ss.formant = params[hFormant]; ss.mouth = params[hMouth] * 0.01f; ss.crunch = params[hCrunch] * 0.01f;
            ss.vowel = params[hVowel]; ss.breath = params[hBreath] * 0.01f;
            float sendRatio = 0.f, gainSum = 0.f;
            for (int v = 0; v < nv; ++v) { sendRatio += vSend[v]; gainSum += vGain[v]; }
            sendRatio = gainSum > 0.f ? sendRatio / gainSum : 0.f;
            float hlA[512], hrA[512], slA[512], srA[512], busL[512], busR[512];
            bool anySynth = false;
            for (uint32_t i = 0; i < m; ++i) {
                const int64_t to = t0 + (int64_t)i;
                float hl = 0, hr = 0, sl = 0, sr = 0, bl = 0, br = 0;
                for (int v = 0; v < kVoices; ++v) {
                    float y = 0;
                    if (v < nv && to >= 0) { float& a = acc[v][to & (ringN - 1)]; y = a; a = 0.f; }
                    // the synth: the voice also plays a synth on its harmony note, shaped by the singing.
                    // The voice part stays on the voice's path; the synth goes to the synth bus (and its effects).
                    if (v < nv) {
                        const float want = synthOn ? params[sp(v, sfMix)] * 0.01f : 0.f;
                        synthMix[v] += (want - synthMix[v]) * kMixGlide;
                        if (synthMix[v] > 1e-4f || want > 0.f) {
                            anySynth = true;
                            if ((i & 15) == 0) synthNote[v] = to >= 0 ? synthNoteAt(v, to) : 0.f;
                            const float mx = std::min(1.f, synthMix[v]);
                            const float a = std::cos(mx * 1.5707963f), b = std::sin(mx * 1.5707963f);
                            float side = 0.f;
                            const float syn = b * synth[v].process(y, synthNote[v], (int)std::lround(params[sp(v, sfType)]), ss, side) * vGain[v];
                            bl += syn * vPanL[v] + b * side * vGain[v];
                            br += syn * vPanR[v] - b * side * vGain[v];
                            y *= a;
                        }
                    }
                    voiceTap(v, y, i, hl, hr, sl, sr, v < nv);
                }
                hlA[i] = hl; hrA[i] = hr; slA[i] = sl; srA[i] = sr; busL[i] = bl; busR[i] = br;
            }
            SynthFxSettings fs;
            fs.drive = params[hDrive] * 0.01f; fs.filter = params[hFilter] * 0.01f; fs.ring = params[hRing] * 0.01f;
            fs.ringHz = params[hRingHz]; fs.chop = params[hChop] * 0.01f; fs.chopRate = (int)std::lround(params[hChopRate]);
            fs.chorus = params[hChorus] * 0.01f; fs.delay = params[hDelay] * 0.01f;
            fx.process(busL, busR, m, fs, anySynth);
            for (uint32_t i = 0; i < m; ++i) {
                const int64_t to = t0 + (int64_t)i;
                const float lead = to >= 0 ? in[to & (ringN - 1)] : 0.f;
                float hl = hlA[i] + busL[i], hr = hrA[i] + busR[i];
                float sl = slA[i] + busL[i] * sendRatio, sr = srA[i] + busR[i] * sendRatio;
                // soften: low cut, then a gentle 2-stage high roll-off
                hl = rlL2.process(rlL1.process(hpL.process(hl)));
                hr = rlR2.process(rlR1.process(hpR.process(hr)));
                sl = srL.process(sl); sr = srR.process(sr);   // the verb send, softened the same way (cheaper: one filter)
                focus.analyse(lead, 0.5f * (hl + hr));
                hl = focus.process(0, hl); hr = focus.process(1, hr); sl = focus.process(2, sl); sr = focus.process(3, sr);
                drL[i] = hl; drR[i] = hr; vbL[i] = sl; vbR[i] = sr;
                outL[done + i] = lead * leadG;   // harmonies added after the verb
                outR[done + i] = lead * leadG;
            }
            float wl[512], wr[512];
            verb.process(vbL, vbR, wl, wr, m);
            for (uint32_t i = 0; i < m; ++i) {
                const float hl = drL[i] * (1.f - 0.4f * verbAmt) + wl[i] * verbAmt * 1.1f;
                const float hr = drR[i] * (1.f - 0.4f * verbAmt) + wr[i] * verbAmt * 1.1f;
                outL[done + i] += hl * harmG;
                outR[done + i] += hr * harmG;
            }
            done += m;
        }
        // what the screen shows: the moment that's being heard
        const int64_t hh = std::max<int64_t>(0, (t - L) / H);
        leadOut = f0h[hh & (hopN - 1)] > 0 ? (float)hzToMidi(f0h[hh & (hopN - 1)]) : 0.f;
        for (int v = 0; v < kVoices; ++v) voiceOut[v] = (v < nv && leadOut > 0) ? (float)tgth[v][hh & (hopN - 1)] : 0.f;
        curRoot = rooth[hh & (hopN - 1)]; curKey = keyh[hh & (hopN - 1)];
        curQual = qualAt(hh);
    }

    // for tests: the harmony note a voice is given at a time (MIDI number, 0 = none)
    int targetAt(int v, int64_t time) const { return tgth[v][(time / H) & (hopN - 1)]; }
    float intervalAt(int v, int64_t time) const { return ivh[v][(time / H) & (hopN - 1)]; }
    float leadHzAt(int64_t time) const { return f0h[(time / H) & (hopN - 1)]; }
    int rootAt(int64_t time) const { return rooth[(time / H) & (hopN - 1)]; }
    int keyAt(int64_t time) const { return keyh[(time / H) & (hopN - 1)]; }
    int maskAt(int64_t time) const { return chordh[(time / H) & (hopN - 1)]; }
    int pitchHopSize() const { return H; }
    float focusGainDb(int b) const { return focus.gainDb(b); }

private:
    double fs_ = 48000.0;
    int64_t L = 14400, t = 0;
    int H = 256, yinN = 512, tauMax = 370, tauMin = 22, D = 2;
    int64_t ringN = 65536;
    std::vector<float> in, lp, dec;
    int64_t decPos = 0; int decN = 16384;
    Biquad lpA, lpB, decLp;

    // per pitch hop
    int hopN = 1024;
    std::vector<float> f0h;        // lead pitch (Hz, 0 = unvoiced) at hop centre
    std::vector<int> noteh, chordh, rooth, keyh;
    std::vector<float> ivh[kVoices];   // interval (semitones) each voice sings at, following the lead
    std::vector<float> absh[kVoices];  // the same note as a steady pitch (MIDI, vibrato taken out)
    std::vector<int> tgth[kVoices];    // its note (MIDI)
    int64_t hopsDone = 0, arrHop = 0;

    // pitch marks
    struct Mark { int64_t pos = 0; int T = 240; bool voiced = false; };
    std::vector<Mark> marks; int markN = 4096; int64_t mHead = 0, mTail = 0; int64_t aNext = 0;

    // voices
    std::vector<float> acc[kVoices];
    int64_t sNext[kVoices] = {}; int64_t markIdx[kVoices] = {};
    float ivNow[kVoices] = {}, absNow[kVoices] = {}; int prevTarget[kVoices] = {};
    double leadCentre = 0;   // the lead's pitch with vibrato smoothed out (keeps its intonation and slides)
    std::vector<float> dl[kVoices]; int dpos[kVoices] = {};
    float wander[kVoices][4] = {}, wanderT[kVoices][4] = {};
    uint32_t rng = 1;

    // chords and key
    ChordDetector chords;
    int64_t chordValidFrom = 0;
    bool midiHeld[128] = {};
    struct MidiChord { int64_t time = 0; int mask = 0; int root = -1; };
    static constexpr int kMidiHist = 256;
    MidiChord midiHist[kMidiHist]; int64_t midiHead = 0;
    // the MIDI chord sounding at a given time (MIDI arrives in step with the input, the arranger runs behind)
    bool midiChordAt(int64_t time, int& mask, int& root) const {
        for (int64_t i = midiHead - 1; i >= std::max<int64_t>(0, midiHead - kMidiHist); --i) {
            const MidiChord& e = midiHist[i % kMidiHist];
            if (e.time <= time) { mask = e.mask; root = e.root; return true; }
        }
        return false;
    }
    int midiMask = 0, midiLowest = 128, midiChordMask = 0, midiRoot = -1;
    int64_t lastMidiT = 0;
    int audioRoot = -1, audioQual = 0, audioKey = -1; int64_t audioUntil = 0;
    float audioEnergy = -120.f;

    // lead note tracking
    int curNote = 0, noteCand = 0, noteCandN = 0;
    double logF0avg = 4.87; int nAvg = 0;

    // blend
    Biquad hpL, hpR, rlL1, rlR1, rlL2, rlR2, srL, srR;
    float filtersFor = -1;
    MidVerbEngine verb;
    FocusEq focus;

    // the synth (vocoder) on each voice
    SynthVoice synth[kVoices];
    SynthFx fx;
    float vPanL[kVoices] = {}, vPanR[kVoices] = {};
    float synthMix[kVoices] = {}, synthNote[kVoices] = {}, kMixGlide = 0.001f;
    // the note a voice's synth plays at an output time: its harmony note, with the lead's
    // vibrato as much as Vibrato says (0 while the lead isn't singing: the synth holds its note)
    float synthNoteAt(int v, int64_t time) const {
        const int64_t h = (time / H) & (hopN - 1);
        if (tgth[v][h] <= 0) return 0.f;
        const float lm = leadMidiAt(time);
        if (lm <= 0.f) return absh[v][h];
        const float vib = params[hVibrato] * 0.01f;
        return vib * (lm + ivh[v][h]) + (1.f - vib) * absh[v][h];
    }

    // what's shown
    int curKey = -1, curRoot = -1, curQual = 0, srcUsed = sKey, listenState = 0;
    float leadOut = 0, voiceOut[kVoices] = {};

    float rnd() { rng = rng * 1664525u + 1013904223u; return ((rng >> 8) & 0xFFFF) / 65535.f * 2.f - 1.f; }

    void updateFilters() {
        if (filtersFor == params[hRolloff]) return;
        filtersFor = params[hRolloff];
        hpL.highpass(fs_, 110.0, 0.7071); hpR = hpL;
        rlL1.lowpass(fs_, params[hRolloff], 0.6); rlR1 = rlL1;
        srL.lowpass(fs_, params[hRolloff] * 0.8, 0.6); srR = srL;
        Biquad sh; sh.highShelf(fs_, params[hRolloff] * 0.6, -3.0); rlL2 = sh; rlR2 = sh;
    }

    // ---------------------------------------------------------- lead pitch (YIN, half rate)
    void pitchHop() {
        const int64_t hop = t / H - 1;   // this hop's index; its window ends at t
        const int64_t endD = decPos;     // half-rate samples available
        const int need = yinN + tauMax + 2;
        float f0 = 0.f;
        if (endD >= need) {
            static thread_local std::vector<float> d; d.assign(tauMax + 2, 0.f);
            const int64_t s0 = endD - need;
            static thread_local std::vector<float> w; w.resize(need);
            for (int j = 0; j < need; ++j) w[j] = dec[(s0 + j) % decN];   // a straight copy, so the loops below vectorise
            const float* x = w.data();
            double ms = 0;
            for (int j = 0; j < yinN; ++j) ms += x[j] * x[j];
            if (ms / yinN > 1e-6) {   // about -60 dBFS: quieter is silence
                for (int tau = 1; tau <= tauMax + 1; ++tau) {
                    const float* y = x + tau;
                    float s0_ = 0, s1_ = 0, s2_ = 0, s3_ = 0;
                    int j = 0;
                    for (; j + 4 <= yinN; j += 4) {
                        const float a0 = x[j] - y[j], a1 = x[j + 1] - y[j + 1], a2 = x[j + 2] - y[j + 2], a3 = x[j + 3] - y[j + 3];
                        s0_ += a0 * a0; s1_ += a1 * a1; s2_ += a2 * a2; s3_ += a3 * a3;
                    }
                    for (; j < yinN; ++j) { const float a = x[j] - y[j]; s0_ += a * a; }
                    d[tau] = s0_ + s1_ + s2_ + s3_;
                }
                // cumulative mean normalised difference, first dip under the threshold
                double run = 0; int best = -1;
                std::vector<float>& c = d;
                float prev = 1.f;
                static thread_local std::vector<float> cm; cm.assign(tauMax + 2, 1.f);
                for (int tau = 1; tau <= tauMax + 1; ++tau) { run += c[tau]; cm[tau] = run > 0 ? (float)(c[tau] * tau / run) : 1.f; }
                (void)prev;
                for (int tau = tauMin; tau <= tauMax; ++tau)
                    if (cm[tau] < 0.15f) { while (tau + 1 <= tauMax && cm[tau + 1] < cm[tau]) ++tau; best = tau; break; }
                if (best < 0) {   // nothing under the threshold: take the global minimum if it's clear enough
                    float mn = 1e9f; for (int tau = tauMin; tau <= tauMax; ++tau) if (cm[tau] < mn) { mn = cm[tau]; best = tau; }
                    if (mn > 0.3f) best = -1;
                }
                if (best > 0) {
                    double tf = best;
                    if (best > 1 && best < tauMax) {
                        const double a = cm[best - 1], b = cm[best], cc = cm[best + 1], den = a - 2 * b + cc;
                        if (std::fabs(den) > 1e-12) tf = best + 0.5 * (a - cc) / den;
                    }
                    f0 = (float)(fs_ / D / tf);
                }
            }
        }
        // the window's centre is (need/2) half-rate samples back = need full-rate samples back
        const int64_t centreT = t - (int64_t)need * D / 2;
        const int64_t ch = centreT / H;
        if (ch >= 0) f0h[ch & (hopN - 1)] = f0;
        (void)hop;
        hopsDone = std::max<int64_t>(hopsDone, ch + 1);
        if (f0 > 0) { const double lf = std::log(f0); logF0avg += (lf - logF0avg) * (nAvg < 200 ? 1.0 / (++nAvg) : 0.005); }
    }

    float f0At(int64_t time) const {
        const int64_t h = time / H;
        if (h < 0 || h >= hopsDone) return 0.f;
        return f0h[h & (hopN - 1)];
    }

    // ---------------------------------------------------------- pitch marks, one per period
    void markEpochs() {
        const int64_t known = (hopsDone - 2) * (int64_t)H;   // pitch known up to here
        const int Tmax = (int)(fs_ / 60.0);
        while (aNext + 2 * Tmax < known) {
            const float f0 = f0At(aNext);
            Mark mk;
            if (f0 > 0) {
                const int T = std::max(8, (int)std::lround(fs_ / f0));
                // the peak of the smoothed waveform near where the next period should start
                int64_t best = aNext; float bv = -1e9f;
                for (int64_t p = aNext - T / 3; p <= aNext + T / 3; ++p) { const float v = lp[p & (ringN - 1)]; if (v > bv) { bv = v; best = p; } }
                if (mHead > mTail) { const Mark& pr = marks[(mHead - 1) % markN]; if (best <= pr.pos + T / 2) best = pr.pos + T; }
                mk.pos = best; mk.T = T; mk.voiced = true;
                aNext = best + T;
            } else {
                mk.pos = aNext; mk.T = std::max(8, (int)std::lround(fs_ * 0.005)); mk.voiced = false;
                aNext += mk.T;
            }
            marks[mHead % markN] = mk; ++mHead;
            if (mHead - mTail > markN - 4) ++mTail;
        }
    }

    // ---------------------------------------------------------- chords
    void noteChordFromAudio() {
        audioEnergy = chords.energy;
        audioRoot = chords.root; audioQual = chords.qual; audioKey = chords.key;
        audioUntil = t + (int64_t)(fs_ * 2.0);
    }
    int qualAt(int64_t h) const {
        const int mask = chordh[h & (hopN - 1)], r = rooth[h & (hopN - 1)];
        if (r < 0) return 0;
        for (int q = 0; q < kQualities; ++q) if (chordMask(r, q) == mask) return q;
        return 0;
    }

    // ---------------------------------------------------------- the arranger, one pitch hop at a time
    void arrange(int nv) {
        // chord information describes the input as it was (detector latency) ago
        const int64_t readyT = t - chords.latency() - H;
        while (arrHop < hopsDone && (arrHop + 1) * (int64_t)H < readyT) {
            const int64_t h = arrHop++;
            const int hi = (int)(h & (hopN - 1));
            // which source
            int src = (int)std::lround(params[hSource]);
            if (src == sAuto) {
                if (t - lastMidiT < (int64_t)(fs_ * 8) && midiChordMask) src = sMidi;
                else if (audioRoot >= 0 && audioEnergy > -55.f && t < audioUntil) src = sAudio;
                else src = sKey;
            }
            srcUsed = src;
            int cmask = 0, root = -1, key = -1;
            const int manualKey = (int)std::lround(params[hKeyRoot]) + 12 * (int)std::lround(params[hKeyScale]);
            int mm = 0, mr = -1;
            if (src == sMidi && midiChordAt(h * (int64_t)H + H / 2, mm, mr)) { cmask = mm; root = mr; key = manualKey; }
            else if (src == sAudio && audioRoot >= 0) { root = audioRoot; cmask = chordMask(audioRoot, audioQual); key = audioKey >= 0 ? audioKey : manualKey; }
            else { key = manualKey; }
            chordh[hi] = cmask; rooth[hi] = root; keyh[hi] = key;

            // the lead's note, with a little patience so vibrato doesn't flip it
            const float f0 = f0h[hi];
            if (f0 > 0) {
                const double m = hzToMidi(f0);
                const int nn = (int)std::lround(m);
                if (curNote == 0) curNote = nn;
                if (nn != curNote && std::fabs(m - curNote) > 0.6) {
                    if (nn == noteCand) ++noteCandN; else { noteCand = nn; noteCandN = 1; }
                    if (noteCandN >= 4) { curNote = nn; noteCandN = 0; }
                } else noteCandN = 0;
            }
            noteh[hi] = f0 > 0 ? curNote : 0;
            // the lead's centre pitch: a ~0.3 s average that removes vibrato but keeps intonation
            if (f0 > 0) {
                const double m = hzToMidi(f0);
                if (std::fabs(leadCentre - curNote) > 0.8 || leadCentre == 0) leadCentre = m;   // new note: start there
                else leadCentre += (m - leadCentre) * std::min(1.0, H / (0.3 * fs_));
            }
            // Ring tuning: harmony notes tuned pure against the chord's root (or the key's tonic)
            const bool ring = params[hTuning] > 0.5f;
            const int tuneRoot = root >= 0 ? root : (key >= 0 ? key % 12 : -1);
            const bool dom7 = root >= 0 && cmask == chordMask(root, qDom7);
            int used[kVoices]; int nu = 0;
            for (int v = 0; v < kVoices; ++v) {
                const int hp = (int)((h - 1) & (hopN - 1));
                if (v >= nv || curNote == 0) { ivh[v][hi] = ivh[v][hp]; absh[v][hi] = absh[v][hp]; tgth[v][hi] = f0 > 0 ? tgth[v][hp] : 0; continue; }
                int tg = chooseNote(v, curNote, cmask, key, root, used, nu);
                used[nu++] = tg;
                prevTarget[v] = tg;
                float just = 0.f;
                if (ring && tuneRoot >= 0) just = (justCents(pcOf(tg - tuneRoot), dom7) - justCents(pcOf(curNote - tuneRoot), dom7)) * 0.01f;
                ivh[v][hi] = (float)(tg - curNote) + just;
                absh[v][hi] = (float)(leadCentre + (tg - curNote)) + just;
                tgth[v][hi] = f0 > 0 ? tg : 0;
            }
        }
    }

    // how far a pure (just) interval above the root sits from the piano's, in cents
    static float justCents(int iv, bool dom7) {
        static const float c[12] = { 0.f, 11.7f, 3.9f, 15.6f, -13.7f, -2.0f, -9.8f, 2.0f, 13.7f, -15.6f, -3.9f, -11.7f };
        if (iv == 10 && dom7) return -31.2f;   // the barbershop seventh: the 7th harmonic
        return c[iv];
    }

    static int typeLow(int ty)  { static const int lo[6] = { 0, 60, 53, 48, 43, 38 }; return lo[ty]; }
    static int typeHigh(int ty) { static const int hi[6] = { 127, 81, 74, 69, 64, 60 }; return hi[ty]; }

    int chooseNote(int v, int lead, int cmask, int key, int root, const int* used, int nu) const {
        int part = (int)std::lround(params[vp(v, vfPart)]);
        if (part == pAuto) { static const int autoPart[kVoices] = { pAbove, pBelow, pAbove2, pBelow2, pRoot }; part = autoPart[v]; }
        const int ty = (int)std::lround(params[vp(v, vfType)]);
        int target;
        const int rootPc = root >= 0 ? root : -1;
        if (part == pRoot && rootPc < 0) part = pBelow2;   // no chord to take a root from
        if (part == pRoot) {
            // the bass sings the chord's root, at least a sixth under the lead
            target = lead - 8; while (pcOf(target) != rootPc) --target;
        }
        else if (part == pUnison) target = lead;
        else if (part == pOctaveDown) target = lead - 12;
        else {
            const bool up = part == pAbove || part == pAbove2;
            const int k = (part == pAbove2 || part == pBelow2) ? 2 : 1;
            const int smask = key >= 0 ? scaleMask(key % 12, key >= 12) : 0;
            const bool leadInChord = cmask && (cmask >> pcOf(lead) & 1);
            int cand = 0, found = 0;
            if (leadInChord) {
                // the k-th chord tone above (or below), at least a minor third away
                for (int d = 3; d <= 24 && found < k; ++d) { const int n = lead + (up ? d : -d); if (cmask >> pcOf(n) & 1) { cand = n; ++found; } }
            } else if (smask) {
                // passing note: diatonic thirds (k = 1) or fifths (k = 2) in the key
                int steps = 2 * k, n = lead;
                if (!(smask >> pcOf(n) & 1)) { while (!(smask >> pcOf(n) & 1)) n += up ? -1 : 1; }   // snap to the scale first
                while (steps > 0) { n += up ? 1 : -1; if (smask >> pcOf(n) & 1) --steps; }
                cand = n; found = k;
                if (cmask && !(cmask >> pcOf(cand) & 1)) {   // prefer a chord tone if one is a step away
                    for (int d = 1; d <= 2; ++d) for (int s = -1; s <= 1; s += 2) { const int c = cand + s * d; if ((cmask >> pcOf(c) & 1) && std::abs(c - lead) >= 3) { cand = c; d = 3; break; } }
                }
            } else {
                cand = lead + (up ? (k == 1 ? 4 : 7) : -(k == 1 ? 5 : 8)); found = k;
            }
            target = found ? cand : lead + (up ? 4 : -5);
        }
        // the voice's range: move by octaves (Auto keeps it within an octave and a fifth of the lead)
        if (ty != tAuto) {
            while (target < typeLow(ty) && target + 12 <= lead + 19) target += 12;
            while (target > typeHigh(ty) && target - 12 >= lead - 24) target -= 12;
        }
        while (target - lead > 19) target -= 12;
        while (lead - target > 24) target += 12;
        // never on the same note as another voice: step to the next chord (or scale) tone
        const int pool = cmask ? cmask : (key >= 0 ? scaleMask(key % 12, key >= 12) : 0xFFF);
        for (int tries = 0; tries < 12; ++tries) {
            bool clash = false;
            for (int i = 0; i < nu; ++i) if (used[i] == target) clash = true;
            if (!clash || part == pUnison) break;
            if (part == pRoot) { target -= 12; continue; }   // the bass stays on the root, an octave lower
            const bool up = target >= lead;
            do { target += up ? 1 : -1; } while (!(pool >> pcOf(target) & 1) || std::abs(target - lead) < 3);
        }
        return target;
    }

    // ---------------------------------------------------------- voices (PSOLA)
    float formantFor(int v) const {
        const int ty = (int)std::lround(params[vp(v, vfType)]);
        if (ty == tAuto) return 1.f;
        static const float absF[6] = { 1.f, 1.17f, 1.09f, 1.0f, 0.95f, 0.89f };
        const double leadHz = std::exp(logF0avg);
        const float base = leadHz > 262.0 ? 1.11f : 1.0f;   // above middle C on average: a higher (smaller) voice   // the lead's own voice size, from its average pitch
        return absF[ty] / base;
    }

    // the lead's pitch (MIDI) at a moment, between pitch hops
    float leadMidiAt(int64_t time) const {
        const double x = (double)time / H - 0.5; const int64_t h0 = (int64_t)std::floor(x);
        const float a = f0At(h0 * H), b = f0At((h0 + 1) * H);
        if (a <= 0.f || b <= 0.f) { const float c = a > 0.f ? a : b; return c > 0.f ? (float)hzToMidi(c) : 0.f; }
        const double fr = x - h0;
        return (float)((1 - fr) * hzToMidi(a) + fr * hzToMidi(b));
    }

    void synthVoice(int v, int64_t until) {
        if (mHead == mTail) return;
        const float form = formantFor(v);
        const int64_t mask = ringN - 1;
        if (sNext[v] < t - L - 4096) sNext[v] = t - L - 4096;
        while (sNext[v] < until) {
            const int64_t s = sNext[v];
            // the pitch mark nearest s
            int64_t mi = std::max(markIdx[v], mTail);
            while (mi + 1 < mHead && std::llabs(marks[(mi + 1) % markN].pos - s) <= std::llabs(marks[mi % markN].pos - s)) ++mi;
            markIdx[v] = mi;
            const Mark& mk = marks[mi % markN];
            if (mi + 1 >= mHead && mk.pos + mk.T < s) return;   // marks haven't got this far yet
            // interval (semitones) at this moment, gliding ~25 ms between notes; the offset's pitch drift on top
            const int64_t h = s / H;
            const float ivT = ivh[v][h & (hopN - 1)], absT = absh[v][h & (hopN - 1)];
            const float glide = std::min(1.f, (float)H / (float)(0.025 * fs_));
            ivNow[v] += (ivT - ivNow[v]) * glide;
            if (absNow[v] == 0.f || std::fabs(absT - absNow[v]) > 24.f) absNow[v] = absT;
            absNow[v] += (absT - absNow[v]) * glide;
            // Vibrato 100%: the harmony moves with the lead's vibrato. 0%: it holds a steady note
            // (the lead's own pitch at this moment is taken out, so its vibrato doesn't reach the harmony)
            const float vib = params[hVibrato] * 0.01f;
            float iv = ivNow[v];
            if (vib < 0.999f) {
                const float lm = leadMidiAt(s);
                if (lm > 0.f && absNow[v] > 0.f) iv = vib * ivNow[v] + (1.f - vib) * (absNow[v] - lm);
            }
            const float off = params[vp(v, vfOffset)] * 0.01f;
            const float cents = (wander[v][0] * 9.f + (v % 2 ? 3.f : -3.f)) * off;
            const bool voiced = mk.voiced && ivh[v][h & (hopN - 1)] == ivh[v][h & (hopN - 1)];
            const float ratio = voiced ? std::pow(2.f, (iv + cents * 0.01f) / 12.f) : 1.f;
            const float f = voiced ? form : 1.f;
            const int T = mk.T;
            const int Tg = std::max(4, (int)std::lround(T / f));
            const float P = T / ratio;
            const float g = (voiced ? 1.f : 0.4f) * std::min(1.5f, P / Tg);   // overlap compensation; consonants softer
            std::vector<float>& A = acc[v];
            for (int k = -Tg; k <= Tg; ++k) {
                const double src = (double)mk.pos + k * (double)f;
                const int64_t i0 = (int64_t)std::floor(src); const float fr = (float)(src - i0);
                const float x = in[i0 & mask] + fr * (in[(i0 + 1) & mask] - in[i0 & mask]);
                const float w = 0.5f + 0.5f * std::cos((float)M_PI * k / (Tg + 1));
                A[(s + k) & mask] += x * w * g;
            }
            sNext[v] = s + std::max<int64_t>(4, (int64_t)std::lround(P));
            // drift for the offset: slow random walks (pitch, delay)
            for (int q = 0; q < 2; ++q) {
                wanderT[v][q] += (rnd() * 0.5f - wanderT[v][q]) * 0.02f;
                wander[v][q] += (wanderT[v][q] - wander[v][q]) * 0.05f;
                wander[v][q] = std::max(-1.f, std::min(1.f, wander[v][q]));
            }
        }
    }

    // per voice: offset delay, unison copies for thickness, pan. Delays and pans are worked out
    // once per chunk and the delays slide linearly across it (no per-sample trig).
    struct Tap { float d0 = 0, dStep = 0, gl = 0, gr = 0; };
    Tap taps[kVoices][4]; int nCopies[kVoices] = {}, nCopiesPrev[kVoices] = {}; float vGain[kVoices] = {}, vSend[kVoices] = {};
    void prepareTaps(int nv, float thick, uint32_t m) {
        for (int v = 0; v < nv; ++v) {
            const float off = params[vp(v, vfOffset)] * 0.01f;
            const float pan = params[vp(v, vfPan)] * 0.01f;
            const float base = (float)fs_ * 0.001f * (off * 28.f + wander[v][1] * off * 8.f + 1.f);
            const int copies = 1 + (int)std::lround(thick * 3.f);
            nCopiesPrev[v] = nCopies[v]; nCopies[v] = copies;
            const float norm = 1.f / std::sqrt(1.f + 0.5625f * (copies - 1));   // about the same level as it thickens
            // further back on the stage: a little quieter in the dry sound, more of it in the room
            const float depth = params[vp(v, vfDepth)] * 0.01f;
            const float g = dbToGain(params[vp(v, vfLevel)]) * norm * 1.41421f;
            vGain[v] = g * (1.f - 0.45f * depth);
            vSend[v] = g * (0.35f + 0.9f * depth);
            vPanL[v] = std::cos((pan + 1) * 0.25f * (float)M_PI); vPanR[v] = std::sin((pan + 1) * 0.25f * (float)M_PI);
            const int n = (int)dl[v].size();
            for (int c = 0; c < copies; ++c) {
                auto delayAt = [&](float ph) {
                    const float extra = c == 0 ? 0.f : (float)fs_ * 0.001f * (9.f + 7.f * c + 2.5f * std::sin(ph));
                    return std::min((float)n - 3.f, base + extra);
                };
                const float dph = (float)(2 * M_PI * (0.17 + 0.11 * c + 0.03 * v) / fs_);
                Tap& tp = taps[v][c];
                const float d1 = delayAt(phase[v][c] + dph * m);
                if (c >= nCopiesPrev[v]) tapInit[v][c] = false;   // a new unison copy starts where it should
                const float d0 = tapInit[v][c] ? tp.d0 + tp.dStep * lastM : delayAt(phase[v][c]);
                tapInit[v][c] = true;
                tp.d0 = d0; tp.dStep = (d1 - d0) / (float)m;
                phase[v][c] = std::fmod(phase[v][c] + dph * m, (float)(2 * M_PI));
                const float p = std::max(-1.f, std::min(1.f, pan + (c == 0 ? 0.f : (c % 2 ? -0.35f : 0.35f) * thick)));
                const float gc = c == 0 ? 1.f : 0.75f;
                tp.gl = gc * std::cos((p + 1) * 0.25f * (float)M_PI);
                tp.gr = gc * std::sin((p + 1) * 0.25f * (float)M_PI);
            }
        }
        for (int v = nv; v < kVoices; ++v) for (int c = 0; c < 4; ++c) tapInit[v][c] = false;
        lastM = (float)m;
    }
    float lastM = 0; bool tapInit[kVoices][4] = {};
    void voiceTap(int v, float y, uint32_t i, float& L_, float& R_, float& SL, float& SR, bool active) {
        std::vector<float>& D_ = dl[v];
        const int n = (int)D_.size();
        D_[dpos[v]] = y;
        if (active) {
            float l = 0, r = 0;
            for (int c = 0; c < nCopies[v]; ++c) {
                const Tap& tp = taps[v][c];
                const float rp = (float)dpos[v] - (tp.d0 + tp.dStep * i);
                int i0 = (int)std::floor(rp); const float fr = rp - i0;
                i0 %= n; if (i0 < 0) i0 += n;
                const int i1 = i0 + 1 == n ? 0 : i0 + 1;
                const float s = D_[i0] + fr * (D_[i1] - D_[i0]);
                l += s * tp.gl; r += s * tp.gr;
            }
            L_ += l * vGain[v]; R_ += r * vGain[v];
            SL += l * vSend[v]; SR += r * vSend[v];
        }
        dpos[v] = dpos[v] + 1 == n ? 0 : dpos[v] + 1;
    }
    float phase[kVoices][4] = {};
};

} // namespace harm
} // namespace afx
