// Room EQ - Surround Wrap: virtual surround on two speakers, for one listening seat.
//
//   Two steps, done together in one filter:
//   1. Binaural cues. Sound from the side, behind or above reaches the two ears with a time
//      difference (up to ~0.7 ms) and a level difference from the head's shadow. A spherical-head
//      model gives both (Brown and Duda, "A structural model for binaural sound synthesis",
//      IEEE Trans. Speech and Audio Processing, 1998). Behind and above get the tone colour the
//      ear associates with those directions (Blauert's directional bands).
//   2. Crosstalk cancellation. On speakers each ear also hears the far speaker, which erases those
//      cues. So each speaker also plays an inverted, delayed copy timed to cancel the other one at
//      the far ear (Atal and Schroeder, 1962; "transaural" stereo, Cooper and Bauck, 1989). The
//      exact inverse would boost the bass and some treble by 20 dB or more, so it is regularized
//      (Kirkeby, Nelson et al., 1998): the boost is limited, more so for a wider seat, and the
//      cancellation only runs from about 250 Hz to 7 kHz; outside that band the sound is left as is.
//
//   What feeds the virtual speakers is the side signal (S = (L - R) / 2: wide sounds, room ambience,
//   reverb tails). Three pairs of virtual speakers get it: beside you (90 degrees), behind you (110
//   degrees) and above you (60 degrees out, 45 up), each pair fed slightly different delays (a few ms)
//   so left and right sound like two sources. The dry sound plays as before, a little narrower, with
//   the virtual speakers added on top. Centred sound (voices) is untouched, and so is mono apart from
//   the added ambience. All three pairs come down to two filters on S: what goes to both speakers
//   alike, and what goes to the left and, inverted, to the right.
//
//   Limits: it works for one seat, centred between the speakers (a few cm side to side, about 10
//   degrees of head turn). Elsewhere it sounds like a wide stereo. Height is the least reliable cue.
#pragma once
#include "DspCommon.hpp"
#include "RoomSweep.hpp"   // FFT
#include <complex>
#include <vector>
#include <cmath>
#include <algorithm>

namespace afx {
namespace wrap {

using cplx = std::complex<double>;

static constexpr double kHeadRadius = 0.0875;   // m
static constexpr double kSound = 343.0;         // m/s
static constexpr double kModelDelayMs = 1.0;    // the virtual sound's own delay, so its filter is causal
static constexpr double kFirMs = 16.0;
static constexpr int kAngles = 9;               // speaker angle grid: 5, 10, ... 45 degrees each side
static constexpr int kSweets = 3;               // Focused, Normal, Wide
static constexpr int kParts = 3;                // side, rear, height
static constexpr double kBandLo = 250.0, kBandHi = 7000.0;
static constexpr double kMaxBoost = 2.0;          // +6 dB, per path

inline double angleAt(int i) { return 5.0 * (i + 1); }

// One ear's response to a far source at angle theta (radians, 0 = straight at that ear, pi = from
// the opposite side): head shadow (a one-pole, one-zero filter whose high-frequency gain alpha
// falls as the ear turns away) and the arrival time relative to the head's centre.
inline cplx ear(double w, double theta)
{
    const double w0 = kSound / kHeadRadius, aMin = 0.1, thMin = 150.0 * kPi / 180.0;
    const double alpha = (1 + aMin / 2) + (1 - aMin / 2) * std::cos(theta / thMin * kPi);
    const cplx H = cplx(1, alpha * w / (2 * w0)) / cplx(1, w / (2 * w0));
    const double T = theta < kPi / 2 ? -kHeadRadius / kSound * std::cos(theta) : kHeadRadius / kSound * (theta - kPi / 2);
    return H * std::polar(1.0, -w * T);
}

// Near ear minus far ear for a source at azimuth az (degrees, positive to the left) and elevation el
inline cplx earDiff(double w, double azDeg, double elDeg)
{
    const double az = azDeg * kPi / 180, el = elDeg * kPi / 180;
    const double cl = std::cos(el) * std::sin(az);   // cosine of the angle to the left ear's axis
    const double thL = std::acos(std::max(-1.0, std::min(1.0, cl))), thR = std::acos(std::max(-1.0, std::min(1.0, -cl)));
    return ear(w, thL) - ear(w, thR);
}

// A biquad's complex response at w (radians per sample)
inline cplx biquadAt(const Biquad& b, double w)
{
    const cplx z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w);
    return (b.b0 + b.b1 * z1 + b.b2 * z2) / (1.0 + b.a1 * z1 + b.a2 * z2);
}

// How much the cancellation may boost: larger = a wider seat and a gentler effect
inline double regularization(int sweet) { static const double r[kSweets] = { 0.006, 0.03, 0.12 }; return r[std::max(0, std::min(kSweets - 1, sweet))]; }

// Where each part's virtual speakers sit, and the two slightly different delays that make their
// left and right feeds differ (so they sound like two sources, not one phantom)
static const double kAz[kParts] = { 90.0, 110.0, 60.0 }, kEl[kParts] = { 0.0, 0.0, 45.0 };
static const double kDelayLMs[kParts] = { 0.0, 5.0, 2.5 }, kDelayRMs[kParts] = { 0.0, 7.0, 3.5 };

// The band where the cancellation runs, with an octave's cosine fade at each end
inline double band(double f)
{
    if (f <= kBandLo / 2 || f >= kBandHi * 2) return 0.0;
    if (f < kBandLo) return 0.5 - 0.5 * std::cos(kPi * std::log2(f / (kBandLo / 2)));
    if (f > kBandHi) return 0.5 + 0.5 * std::cos(kPi * std::log2(f / kBandHi));
    return 1.0;
}

// The part's tone colour (behind: duller around 4 kHz, fuller near 1 and 11 kHz; above: brighter near 8 kHz)
inline cplx colour(double fs, int part, double wn)
{
    Biquad c1, c2, c3;
    if (part == 1) { c1.peaking(fs, 4000, 1.2, -4.0); c2.peaking(fs, 1100, 1.4, 2.0); c3.peaking(fs, 11000, 1.6, 2.5); }
    if (part == 2) { c1.peaking(fs, 8000, 1.3, 5.0); c2.peaking(fs, 5500, 2.5, -3.0); }
    return biquadAt(c1, wn) * biquadAt(c2, wn) * biquadAt(c3, wn);
}

// What one part should put at the ears, from the side signal S: its virtual left speaker is fed
// S delayed (P1), its virtual right speaker -S delayed a little more (P2). Returns the ear
// signals' sum and difference halves per unit of S: (eL + eR) / 2 and (eL - eR) / 2.
inline void target(double fs, int part, double f, cplx& sum, cplx& diff)
{
    const double w = 2 * kPi * f, wn = w / fs;
    const cplx P1 = std::polar(1.0, -wn * kDelayLMs[part] * 0.001 * fs), P2 = std::polar(1.0, -wn * kDelayRMs[part] * 0.001 * fs);
    const double az = kAz[part] * kPi / 180, el = kEl[part] * kPi / 180;
    const double cl = std::cos(el) * std::sin(az);
    const cplx Hn = ear(w, std::acos(cl)), Hf = ear(w, std::acos(-cl));   // near and far ear of the left virtual speaker
    const cplx col = colour(fs, part, wn);
    // left virtual speaker: P1 * S, right: -P2 * S
    const cplx eL = (Hn * P1 - Hf * P2) * col, eR = (Hf * P1 - Hn * P2) * col;
    sum = 0.5 * (eL + eR); diff = 0.5 * (eL - eR);
}

// Per-frequency ingredients for the filters (N-point FFT bins 0..N/2), worked out once and reused
// across speaker angles and seats: what a part should put at the ears, what it sends when there is
// no cancellation, and the real speakers' sum and difference at an angle.
struct PartBins { std::vector<cplx> tS, tD, rawS, rawD; };
struct SpeakerBins { std::vector<cplx> S, D; };

inline PartBins partBins(double fs, size_t N, int part)
{
    PartBins pb; pb.tS.resize(N / 2 + 1); pb.tD.resize(N / 2 + 1); pb.rawS.resize(N / 2 + 1); pb.rawD.resize(N / 2 + 1);
    for (size_t k = 0; k <= N / 2; ++k) {
        const double f = k * fs / N, wn = 2 * kPi * f / fs;
        const cplx P1 = std::polar(1.0, -wn * kDelayLMs[part] * 0.001 * fs), P2 = std::polar(1.0, -wn * kDelayRMs[part] * 0.001 * fs);
        const cplx col = colour(fs, part, wn);
        pb.rawS[k] = 0.5 * (P1 - P2) * col; pb.rawD[k] = 0.5 * (P1 + P2) * col;
        if (k && band(f) > 0) target(fs, part, f, pb.tS[k], pb.tD[k]);
    }
    return pb;
}
inline SpeakerBins speakerBins(double fs, size_t N, double spkDeg)
{
    SpeakerBins sb; sb.S.resize(N / 2 + 1); sb.D.resize(N / 2 + 1);
    const double th = spkDeg * kPi / 180;
    for (size_t k = 1; k <= N / 2; ++k) {
        const double w = 2 * kPi * k * fs / N;
        const cplx Hi = ear(w, kPi / 2 - th), Hc = ear(w, kPi / 2 + th);   // near ear, far ear
        sb.S[k] = Hi + Hc; sb.D[k] = Hi - Hc;
    }
    return sb;
}

// The two filters on S for one part: what goes to both speakers (fSum) and what goes to the left
// and, inverted, to the right (fDiff). Inside the band they make the ears hear target(); outside
// it, the virtual feeds go straight to the speakers. Length kFirMs; everything arrives
// kModelDelayMs late, so the filters are causal.
inline void designFrom(double fs, size_t N, size_t L, const PartBins& pb, const SpeakerBins& sb, int sweet,
                       std::vector<float>& fSum, std::vector<float>& fDiff)
{
    std::vector<cplx> XS(N, cplx(0, 0)), XD(N, cplx(0, 0));
    const double tau = kModelDelayMs * 0.001 * fs, beta = regularization(sweet);
    for (size_t k = 0; k <= N / 2; ++k) {
        const double f = k * fs / N, wn = 2 * kPi * f / fs, b = k ? band(f) : 0.0;
        cplx vS = pb.rawS[k], vD = pb.rawD[k];
        if (b > 0) {
            // regularized inverses (Tikhonov): x = t * conj(H) / (|H|^2 + beta)
            cplx xS = pb.tS[k] * std::conj(sb.S[k]) / (std::norm(sb.S[k]) + beta);
            cplx xD = pb.tD[k] * std::conj(sb.D[k]) / (std::norm(sb.D[k]) + beta);
            // and never more than kMaxBoost on either path (where the speakers' own sum or difference
            // nearly cancels, the inverse would ask for a lot): keep the phase, cap the level
            const double mS = std::abs(xS), mD = std::abs(xD);
            if (mS > kMaxBoost) xS *= kMaxBoost / mS;
            if (mD > kMaxBoost) xD *= kMaxBoost / mD;
            vS = b * xS + (1 - b) * vS; vD = b * xD + (1 - b) * vD;
        }
        const cplx d = std::polar(1.0, -wn * tau);
        XS[k] = vS * d; XD[k] = vD * d;
        if (k > 0 && k < N / 2) { XS[N - k] = std::conj(XS[k]); XD[N - k] = std::conj(XD[k]); }
    }
    sweep::fft(XS, true); sweep::fft(XD, true);
    fSum.assign(L, 0.f); fDiff.assign(L, 0.f);
    const size_t fade = L / 8;
    for (size_t n = 0; n < L; ++n) {
        double g = 1.0;
        if (n >= L - fade) g = 0.5 + 0.5 * std::cos(kPi * (double)(n - (L - fade)) / (double)fade);
        fSum[n] = (float)(XS[n].real() / (double)N * g);
        fDiff[n] = (float)(XD[n].real() / (double)N * g);
    }
}
inline size_t firLen(double fs) { return (size_t)std::lround(kFirMs * 0.001 * fs); }
inline size_t fftLen(double fs) { return sweep::nextPow2(firLen(fs) * 4); }

// One part at one speaker angle and seat (for tests; SurroundWrap builds them all at once)
inline void design(double fs, double spkDeg, int sweet, int part, std::vector<float>& fSum, std::vector<float>& fDiff)
{
    const size_t N = fftLen(fs);
    designFrom(fs, N, firLen(fs), partBins(fs, N, part), speakerBins(fs, N, spkDeg), sweet, fSum, fDiff);
}

// The real speakers and a head at the centre: what the ears get from the speaker feeds (for tests)
inline void ears(double f, double spkDeg, cplx spkL, cplx spkR, cplx& eL, cplx& eR)
{
    const double w = 2 * kPi * f, th = spkDeg * kPi / 180;
    const cplx Hi = ear(w, kPi / 2 - th), Hc = ear(w, kPi / 2 + th);
    eL = Hi * spkL + Hc * spkR; eR = Hc * spkL + Hi * spkR;
}

// A plain FIR on one input, the newest len samples kept contiguous (mirrored history)
struct Fir {   // (Surround Wrap runs two of these over the same input with outPair())
    std::vector<float> rev, hist;
    size_t len = 0, pos = 0;
    void init(size_t n) { len = n; rev.assign(n, 0.f); hist.assign(2 * n, 0.f); pos = 0; }
    void set(const std::vector<float>& h) { for (size_t i = 0; i < len; ++i) rev[i] = h[len - 1 - i]; }
    void clear() { std::fill(hist.begin(), hist.end(), 0.f); pos = 0; }
    inline void push(float x) { hist[pos] = x; hist[pos + len] = x; pos = pos + 1 == len ? 0 : pos + 1; }
    // after push(): the filter's output for the newest sample
    inline float out() const {
        const float* x = hist.data() + pos;   // oldest .. newest
        const float* h = rev.data();
        float acc = 0.f;
        for (size_t i = 0; i < len; ++i) acc += h[i] * x[i];
        return acc;
    }
};

// Both filters over the same history at once, eight lanes so the compiler can use SIMD
inline void outPair(const Fir& a, const Fir& b, float& ya, float& yb)
{
    const float* x = a.hist.data() + a.pos;
    const float* ha = a.rev.data();
    const float* hb = b.rev.data();
    float sa[8] = {}, sb[8] = {};
    const size_t n8 = a.len & ~(size_t)7;
    for (size_t i = 0; i < n8; i += 8)
        for (int k = 0; k < 8; ++k) { sa[k] += ha[i + k] * x[i + k]; sb[k] += hb[i + k] * x[i + k]; }
    float ra = 0, rb = 0;
    for (size_t i = n8; i < a.len; ++i) { ra += ha[i] * x[i]; rb += hb[i] * x[i]; }
    for (int k = 0; k < 8; ++k) { ra += sa[k]; rb += sb[k]; }
    ya = ra; yb = rb;
}

class SurroundWrap {
public:
    // non-real-time: builds every speaker angle x seat width x part
    void setSampleRate(double fs)
    {
        len = firLen(fs);
        const size_t N = fftLen(fs);
        PartBins pb[kParts];
        for (int p = 0; p < kParts; ++p) pb[p] = partBins(fs, N, p);
        for (int a = 0; a < kAngles; ++a) {
            const SpeakerBins sb = speakerBins(fs, N, angleAt(a));
            for (int s = 0; s < kSweets; ++s)
                for (int p = 0; p < kParts; ++p)
                    designFrom(fs, N, len, pb[p], sb, s, bankS[a][s][p], bankD[a][s][p]);
        }
        mixS.assign(len, 0.f); mixD.assign(len, 0.f);
        firS.init(len); firD.init(len);
        fadeStep = (float)(1.0 / (0.02 * fs));
        dirty = true;
    }
    void reset() { firS.clear(); firD.clear(); }

    // amount 0..1 (0 = off), rear and height 0..1, speaker angle in degrees each side, seat 0..2
    void set(float amount, float rear, float height, float spkDeg, int seat)
    {
        seat = std::max(0, std::min(kSweets - 1, seat));
        if (rear != rear_ || height != height_ || spkDeg != deg_ || seat != seat_) dirty = true;
        amount_ = amount; rear_ = rear; height_ = height; deg_ = spkDeg; seat_ = seat;
    }

    // one stereo sample, in place. The dry sound passes untouched apart from a little less width
    // (some of its side signal moves to the virtual speakers); the virtual speakers are added.
    inline void process(float& L, float& R)
    {
        const float want = amount_ > 0.0005f ? amount_ : 0.f;
        if (gain == want && want == 0.f) return;
        if (dirty) remix();
        gain += std::max(-fadeStep, std::min(fadeStep, want - gain));
        const float S = 0.5f * (L - R);
        firS.push(S);
        float ws, wd;
        outPair(firS, firD, ws, wd);   // firS's history, both sets of taps
        ws *= gain; wd *= gain;
        const float keep = -kDryCut * gain * S;   // narrower front: the wide part now comes from around you
        L += ws + wd + keep; R += ws - wd - keep;
        if (gain == 0.f) reset();
    }

    const std::vector<float>& sumFilter() const { return mixS; }
    const std::vector<float>& diffFilter() const { return mixD; }
    static constexpr float kDryCut = 0.35f;

private:
    size_t len = 0;
    std::vector<float> bankS[kAngles][kSweets][kParts], bankD[kAngles][kSweets][kParts];
    std::vector<float> mixS, mixD;
    Fir firS, firD;
    float amount_ = 0, rear_ = 0.5f, height_ = 0.3f, deg_ = 30, gain = 0, fadeStep = 0.001f;
    int seat_ = 1;
    bool dirty = true;

    void remix()
    {
        dirty = false;
        if (len == 0) return;
        const double t = std::max(0.0, std::min((double)kAngles - 1, deg_ / 5.0 - 1.0));
        const int a0 = (int)t, a1 = std::min(kAngles - 1, a0 + 1);
        const float fa = (float)(t - a0);
        const float g[kParts] = { 1.f, rear_, height_ };
        const float norm = 1.f / std::sqrt(1.f + rear_ * rear_ + height_ * height_);   // the parts add up in power
        for (size_t n = 0; n < len; ++n) {
            float vs = 0, vd = 0;
            for (int p = 0; p < kParts; ++p) {
                vs += g[p] * ((1 - fa) * bankS[a0][seat_][p][n] + fa * bankS[a1][seat_][p][n]);
                vd += g[p] * ((1 - fa) * bankD[a0][seat_][p][n] + fa * bankD[a1][seat_][p][n]);
            }
            mixS[n] = norm * vs; mixD[n] = norm * vd;
        }
        firS.set(mixS); firD.set(mixD);
    }
};

} // namespace wrap
} // namespace afx
