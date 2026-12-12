// Room EQ - sine-sweep measurement.
//
//   Each speaker plays an exponential (log) sine sweep, one at a time, after a short
//   silence that measures the room's background noise. Dividing what the mic recorded
//   by the sweep that was sent (deconvolution) gives each speaker's impulse response:
//     - high signal-to-noise ratio (the sweep's energy is spread over seconds)
//     - harmonic distortion lands *before* the main response and is cut away
//       (and measured on the way)
//     - the arrival time and polarity of each speaker
//   The frequency response is then read through a frequency-dependent window:
//   about 15 cycles long at each frequency (750 ms in the deep bass, where the room's
//   steady state matters, down to ~6 ms in the treble, where only the speaker's direct
//   sound and the earliest reflections count, as the ear hears it).
//   Results are on a 1/24-octave grid from 20 Hz to 20 kHz.
//
//   Everything here except sweepSample() runs off the audio thread.
#pragma once
#include "DspCommon.hpp"
#include <complex>
#include <vector>
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace afx {
namespace sweep {

// ---------------------------------------------------------------- grid
static constexpr int kGridPerOct = 24;
static constexpr int kGridN = 240;                 // 20 Hz .. 19.9 kHz
inline double gridFreq(int i) { return 20.0 * std::pow(2.0, i / double(kGridPerOct)); }
inline double gridPos(double f) { return kGridPerOct * std::log2(f / 20.0); }   // fractional index

// value of a grid curve at any frequency (linear in log-frequency, held at the ends)
inline double gridAt(const float* g, double f)
{
    const double p = gridPos(f);
    if (p <= 0) return g[0];
    if (p >= kGridN - 1) return g[kGridN - 1];
    const int i = (int)p; const double t = p - i;
    return g[i] + t * (g[i + 1] - g[i]);
}

// ---------------------------------------------------------------- FFT
using cplx = std::complex<double>;

inline size_t nextPow2(size_t n) { size_t p = 1; while (p < n) p <<= 1; return p; }

// in-place iterative radix-2 FFT; inverse is unscaled
inline void fft(std::vector<cplx>& a, bool inverse)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    std::vector<cplx> tw(n / 2);
    const double sgn = inverse ? 1.0 : -1.0;
    for (size_t k = 0; k < n / 2; ++k) tw[k] = std::polar(1.0, sgn * 2.0 * M_PI * (double)k / (double)n);
    for (size_t len = 2; len <= n; len <<= 1) {
        const size_t step = n / len, half = len / 2;
        for (size_t i = 0; i < n; i += len)
            for (size_t k = 0; k < half; ++k) {
                const cplx u = a[i + k], v = a[i + k + half] * tw[k * step];
                a[i + k] = u + v; a[i + k + half] = u - v;
            }
    }
}

// ---------------------------------------------------------------- the sweep
struct Spec {
    double fs = 48000.0;
    double f1 = 10.0, f2 = 21000.0;   // sweep range (a little beyond what's analysed)
    double seconds = 5.0;             // sweep length per speaker
    uint32_t sweepLen = 0, gapLen = 0, preLen = 0;
    float amp = 0.1f;                 // peak level
    uint32_t totalLen() const { return preLen + 2 * (sweepLen + gapLen); }
    uint32_t segStart(int ch) const { return preLen + (uint32_t)ch * (sweepLen + gapLen); }
};

// seconds: sweep length per speaker. levelDb: RMS level (same loudness as the pink test noise).
inline Spec makeSpec(double fs, double seconds, float levelDb)
{
    Spec s;
    s.fs = fs;
    s.f2 = std::min(21000.0, 0.46 * fs);
    s.seconds = std::max(2.0, std::min(20.0, seconds));
    s.sweepLen = (uint32_t)std::lround(s.seconds * fs);
    s.gapLen = (uint32_t)std::lround(1.5 * fs);    // room decay + host/driver round trip
    s.preLen = (uint32_t)std::lround(0.6 * fs);    // background noise
    s.amp = std::min(0.9f, dbToGain(levelDb) * 1.41421356f);
    return s;
}

// sample n of the sweep (0 <= n < sweepLen), with short fades so it starts and stops cleanly
inline float sweepSample(const Spec& s, uint32_t n)
{
    if (n >= s.sweepLen) return 0.f;
    const double t = n / s.fs, T = s.seconds;
    const double L = T / std::log(s.f2 / s.f1);
    const double ph = 2.0 * M_PI * s.f1 * L * (std::exp(t / L) - 1.0);
    double g = 1.0;
    const double fin = 0.03, fout = 0.004;
    if (t < fin) g = 0.5 - 0.5 * std::cos(M_PI * t / fin);
    else if (t > T - fout) g = 0.5 - 0.5 * std::cos(M_PI * std::max(0.0, T - t) / fout);
    return (float)(s.amp * g * std::sin(ph));
}

// ---------------------------------------------------------------- results
// A room mode found in the bass: a resonance that keeps ringing after the music stops
static constexpr int kMaxModes = 8;
struct Mode {
    float f = 0;        // Hz
    float t60 = 0;      // seconds for its ringing to fall 60 dB
    float promDb = 0;   // how far its peak stands above the 1/3-octave average around it
};

struct Channel {
    float db[kGridN] = {};      // magnitude response (dB, relative to the sweep sent), mic calibration removed
    double arrivalMs = 0;       // when the direct sound arrived (includes the host's or driver's delay)
    int polarity = 1;           // sign of the direct sound
    float thdPct = 0;           // 2nd + 3rd harmonic distortion during the sweep
    float snrDb = 0;            // sweep vs background noise, broadband
    float snrBassDb = 0;        // same, below 120 Hz
    Mode modes[kMaxModes];      // the longest-ringing bass resonances, lowest first
    int nModes = 0;
    bool ok = false;
};

enum Problem { kOk = 0, kTooQuiet = 1, kClipped = 2, kNoArrival = 3 };

struct Result {
    Channel ch[2];
    float peakDbfs = -120.f;    // loudest mic sample during the sweeps
    float noiseDbfs = -120.f;   // mic level in the silence before
    int problem = kOk;
    bool verify = false;        // measured through the correction (Check result)
};

// ---------------------------------------------------------------- analysis
namespace detail {

inline double rms(const float* x, size_t n)
{
    double s = 0; for (size_t i = 0; i < n; ++i) s += (double)x[i] * x[i];
    return std::sqrt(s / std::max<size_t>(1, n));
}
inline double rmsLow(const float* x, size_t n, double fs)
{
    Biquad a, b; a.lowpass(fs, 120.0, 0.7071); b = a;
    double s = 0;
    for (size_t i = 0; i < n; ++i) { const float y = b.process(a.process(x[i])); if (i > fs * 0.05) s += (double)y * y; }
    return std::sqrt(s / std::max<double>(1.0, n - fs * 0.05));
}

// power spectrum (|H|^2 per bin) of a windowed piece of the impulse response
inline void windowedPower(const std::vector<double>& h, long start, long len, long rise, size_t nfft, std::vector<double>& out)
{
    std::vector<cplx> buf(nfft, cplx(0, 0));
    rise = std::max(2L, std::min(rise, len / 4));
    const long fall = len / 2;
    for (long i = 0; i < len && i < (long)nfft; ++i) {
        const long idx = start + i;
        if (idx < 0 || idx >= (long)h.size()) continue;
        double w = 1.0;
        if (i < rise) w = 0.5 - 0.5 * std::cos(M_PI * i / rise);
        else if (i > len - fall) w = 0.5 + 0.5 * std::cos(M_PI * (double)(i - (len - fall)) / fall);
        buf[i] = cplx(h[idx] * w, 0);
    }
    fft(buf, false);
    out.resize(nfft / 2 + 1);
    for (size_t k = 0; k <= nfft / 2; ++k) out[k] = std::norm(buf[k]);
}

// power at frequency f, averaged over +-1/48 octave (one grid cell)
inline double cellPower(const std::vector<double>& P, double fs, size_t nfft, double f)
{
    const double binHz = fs / (double)nfft;
    const double lo = f * std::pow(2.0, -1.0 / 48.0), hi = f * std::pow(2.0, 1.0 / 48.0);
    const long k0 = (long)std::ceil(lo / binHz), k1 = (long)std::floor(hi / binHz);
    if (k1 - k0 >= 1) {
        double s = 0; long n = 0;
        for (long k = k0; k <= k1 && k < (long)P.size(); ++k) { s += P[k]; ++n; }
        return n ? s / n : 1e-30;
    }
    const double kf = f / binHz;   // fewer than two bins in the cell: interpolate
    const long k = std::min<long>((long)kf, (long)P.size() - 2);
    const double t = kf - k;
    return P[k] * (1 - t) + P[k + 1] * t;
}


// How long the response h (from the direct sound at start) keeps ringing at frequency f:
// its level is followed through short windows centred on f (demodulated, Hann-weighted), and the
// decay rate is the straight-line fit of that level (dB) over time, from 3 dB below its peak down to
// 30 dB below it (at least 20 dB of decay), stopping 8 dB above the noise floor. Seconds to fall 60 dB, or 0
// when there is no clear decay to read. ringHz: the exact frequency it rings at, from how fast its
// phase turns over the same stretch. That is the resonance itself (the pole), which can sit a little
// off the peak in the magnitude response when the speaker's own roll-off tilts it.
inline double decayAt(const std::vector<double>& h, long start, long end, double fs, double f, double* ringHz = nullptr)
{
    const double W = f < 80 ? 0.20 : (f < 150 ? 0.15 : 0.10);   // analysis window (s)
    const long wl = (long)(W * fs), hop = (long)(0.005 * fs);
    const long avail = std::min<long>(end, (long)h.size()) - start;
    const long frames = (avail - wl) / hop;
    if (start < 0 || frames < 20) return 0;
    const double dw = -2.0 * M_PI * f / fs;
    std::vector<double> hw(wl);
    for (long i = 0; i < wl; ++i) hw[i] = 0.5 - 0.5 * std::cos(2.0 * M_PI * (i + 0.5) / wl);
    const long z0 = start - wl / 2, zn = avail + wl;
    std::vector<cplx> z(zn, cplx(0, 0));
    for (long i = 0; i < zn; ++i) {
        const long idx = z0 + i;
        if (idx >= 0 && idx < (long)h.size()) z[i] = h[idx] * std::polar(1.0, dw * (double)i);
    }
    std::vector<double> lev(frames), ph(frames);
    for (long fr = 0; fr < frames; ++fr) {
        cplx s(0, 0);
        const cplx* zp = z.data() + fr * hop;   // centred on the frame's time
        for (long i = 0; i < wl; ++i) s += zp[i] * hw[i];
        lev[fr] = 10 * std::log10(std::norm(s) + 1e-30);
        ph[fr] = std::arg(s);
    }
    long pk = 0;
    for (long fr = 0; fr < std::min<long>(frames, (long)(0.15 * fs / hop) + 1); ++fr) if (lev[fr] > lev[pk]) pk = fr;
    double floorDb = 0; long nf = 0;
    for (long fr = frames - (long)(0.25 * fs / hop); fr < frames; ++fr) if (fr > pk) { floorDb += lev[fr]; ++nf; }
    floorDb = nf ? floorDb / nf : -300.0;
    long a = pk + wl / (2 * hop);   // past the window's own rise
    while (a < frames && lev[a] > lev[pk] - 3.0) ++a;
    if (a >= frames) return 0;
    // follow it 30 dB below its peak, or 20 dB below where the reading starts if that is further
    const double stopDb = std::max(std::min(lev[pk] - 30.0, lev[a] - 20.0), floorDb + 8.0);
    long b = a;
    while (b + 1 < frames && lev[b + 1] > stopDb) ++b;
    if (b - a < 4 || lev[a] - lev[b] < 8.0) return 0;
    double sx = 0, sy = 0, sxx = 0, sxy = 0; const double m = (double)(b - a + 1);
    for (long fr = a; fr <= b; ++fr) { const double t = fr * hop / fs; sx += t; sy += lev[fr]; sxx += t * t; sxy += t * lev[fr]; }
    const double slope = (m * sxy - sx * sy) / (m * sxx - sx * sx + 1e-30);
    if (slope >= -1.0) return 0;
    const double t60 = -60.0 / slope;
    if (t60 < 0.05 || t60 > 5.0) return 0;
    if (ringHz) {
        // unwrapped phase over the decay, and its slope (radians per second)
        double px = 0, py = 0, pxx = 0, pxy = 0, prev = ph[a], acc = ph[a];
        for (long fr = a; fr <= b; ++fr) {
            double d = ph[fr] - prev; prev = ph[fr];
            while (d > M_PI) d -= 2 * M_PI;
            while (d < -M_PI) d += 2 * M_PI;
            if (fr > a) acc += d;
            const double t = fr * hop / fs;
            px += t; py += acc; pxx += t * t; pxy += t * acc;
        }
        const double w = (m * pxy - px * py) / (m * pxx - px * px + 1e-30);
        *ringHz = f + w / (2 * M_PI);
    }
    return t60;
}

// Room modes in the bass (20-230 Hz), from the impulse response h, starting at the direct sound.
// Each candidate is a peak in a long-window spectrum that stands out from its 1/3-octave
// surroundings by 3 dB or more; its ringing time comes from decayAt().
inline int findModes(const std::vector<double>& h, long start, long end, double fs, Mode* out, int maxOut)
{
    const double fLo = 20.0, fHi = 230.0;
    const long len = std::min(end - start, (long)(1.4 * fs));
    if (start < 0 || len < (long)(0.4 * fs)) return 0;

    // long-window spectrum (flat for the first 3/4, then a half-cosine fade), 0.25 Hz bins
    const size_t nfft = nextPow2((size_t)(fs * 4.0));
    std::vector<cplx> buf(nfft, cplx(0, 0));
    const long flat = len * 3 / 4;
    for (long i = 0; i < len; ++i) {
        const double w = i < flat ? 1.0 : 0.5 + 0.5 * std::cos(M_PI * (double)(i - flat) / (double)(len - flat));
        buf[i] = cplx(h[start + i] * w, 0);
    }
    fft(buf, false);
    const double bin = fs / (double)nfft;
    const long k0 = (long)(fLo / 1.26 / bin), k1 = (long)(fHi * 1.26 / bin) + 2;
    std::vector<double> db(k1 + 1);
    for (long k = 0; k <= k1; ++k) db[k] = 10 * std::log10(std::norm(buf[k]) + 1e-30);

    struct Cand { double f, prom; };
    std::vector<Cand> cand;
    const long nb = std::max(2L, (long)std::lround(1.5 / bin));   // a peak is the highest point within +-1.5 Hz
    for (long k = (long)(fLo / bin); k <= (long)(fHi / bin) && k + nb <= k1; ++k) {
        if (k - nb < 1) continue;
        bool top = true;
        for (long j = k - nb; j <= k + nb && top; ++j) if (j != k && db[j] > db[k]) top = false;
        if (!top) continue;
        const double f = k * bin;
        const long a = std::max(k0, (long)(f / 1.26 / bin)), b = std::min(k1, (long)(f * 1.26 / bin));
        double m = 0; for (long j = a; j <= b; ++j) m += db[j];
        m /= (double)(b - a + 1);
        const double prom = db[k] - m;
        if (prom < 3.0) continue;
        // parabolic interpolation for the exact frequency
        const double y0 = db[k - 1], y1 = db[k], y2 = db[k + 1], d = y0 - 2 * y1 + y2;
        const double off = std::fabs(d) > 1e-12 ? 0.5 * (y0 - y2) / d : 0.0;
        cand.push_back({ (k + std::max(-0.5, std::min(0.5, off))) * bin, prom });
    }
    std::sort(cand.begin(), cand.end(), [](const Cand& x, const Cand& y) { return x.prom > y.prom; });
    if (cand.size() > 12) cand.resize(12);

    std::vector<Mode> found;
    for (const Cand& c : cand) {
        double fr = c.f;
        const double t60 = decayAt(h, start, end, fs, c.f, &fr);
        if (t60 <= 0 || std::fabs(fr - c.f) > 3.0) continue;
        Mode md; md.f = (float)fr; md.t60 = (float)t60; md.promDb = (float)c.prom;
        found.push_back(md);
    }
    int n = 0;
    // the longest-ringing ones, then lowest first
    std::sort(found.begin(), found.end(), [](const Mode& x, const Mode& y) { return x.t60 > y.t60; });
    for (const Mode& md : found) { if (n >= maxOut) break; out[n++] = md; }
    std::sort(out, out + n, [](const Mode& x, const Mode& y) { return x.f < y.f; });
    return n;
}

} // namespace detail

// rec: the whole recording (Spec::totalLen samples). calGrid: the mic's own error (dB, may be null).
inline Result analyse(const Spec& s, const float* rec, size_t recLen, const float* calGrid)
{
    using namespace detail;
    Result r;
    if (recLen < s.totalLen()) { r.problem = kTooQuiet; return r; }
    const double fs = s.fs;

    // background noise (skip the first 0.1 s: the room may still be settling)
    const size_t nz0 = (size_t)(0.1 * fs), nzN = s.preLen - nz0;
    const double noise = rms(rec + nz0, nzN), noiseLow = rmsLow(rec + nz0, nzN, fs);
    r.noiseDbfs = (float)(20 * std::log10(noise + 1e-12));
    float peak = 0.f;
    for (size_t i = s.preLen; i < s.totalLen(); ++i) peak = std::max(peak, std::fabs(rec[i]));
    r.peakDbfs = 20.f * std::log10(peak + 1e-12f);

    // the exact sweep that was sent, and its spectrum
    const size_t segLen = s.sweepLen + s.gapLen;
    const size_t N = nextPow2(segLen + s.sweepLen);
    std::vector<cplx> X(N, cplx(0, 0));
    for (uint32_t n = 0; n < s.sweepLen; ++n) X[n] = cplx(sweepSample(s, n), 0);
    fft(X, false);

    // band limits for the division, with soft edges
    const double binHz = fs / (double)N;
    auto bandWeight = [&](double f) {
        const double a = s.f1 * 1.25, b = s.f2 / 1.08;
        if (f <= s.f1 || f >= s.f2) return 0.0;
        if (f < a) return 0.5 - 0.5 * std::cos(M_PI * std::log(f / s.f1) / std::log(a / s.f1));
        if (f > b) return 0.5 - 0.5 * std::cos(M_PI * std::log(s.f2 / f) / std::log(s.f2 / b));
        return 1.0;
    };

    // frequency-dependent window lengths (seconds), longest first
    static const double kWin[] = { 0.75, 0.40, 0.20, 0.10, 0.05, 0.025, 0.0125, 0.00625 };
    static const int kNWin = 8;
    const size_t nfft = nextPow2((size_t)(fs * 1.0)) * 2;

    bool anyQuiet = false;
    for (int c = 0; c < 2; ++c) {
        Channel& ch = r.ch[c];
        const float* seg = rec + s.segStart(c);
        const double sig = rms(seg, s.sweepLen), sigLow = rmsLow(seg, s.sweepLen, fs);
        ch.snrDb = (float)(20 * std::log10((sig + 1e-12) / (noise + 1e-12)));
        ch.snrBassDb = (float)(20 * std::log10((sigLow + 1e-12) / (noiseLow + 1e-12)));
        if (20 * std::log10(sig + 1e-12) < -66.0) { anyQuiet = true; continue; }

        // deconvolve: H = Y / X inside the sweep's range
        std::vector<cplx> Y(N, cplx(0, 0));
        for (size_t n = 0; n < segLen; ++n) Y[n] = cplx(seg[n], 0);
        fft(Y, false);
        for (size_t k = 0; k <= N / 2; ++k) {
            const double w = bandWeight(k * binHz);
            const cplx h = w > 0 ? Y[k] / X[k] * w : cplx(0, 0);
            Y[k] = h;
            if (k > 0 && k < N / 2) Y[N - k] = std::conj(h);
        }
        fft(Y, true);
        std::vector<double> h(N);
        for (size_t n = 0; n < N; ++n) h[n] = Y[n].real() / (double)N;

        // direct sound: the first strong peak in the causal part
        const long causal = (long)s.gapLen;
        long p = 0; double pv = 0;
        for (long n = 0; n < causal; ++n) if (std::fabs(h[n]) > pv) { pv = std::fabs(h[n]); p = n; }
        if (pv <= 0) { r.problem = kNoArrival; continue; }
        long first = p;
        for (long n = std::max(0L, p - (long)(0.005 * fs)); n <= p; ++n)
            if (std::fabs(h[n]) >= 0.35 * pv) { first = n; break; }
        long q = first; double qv = 0;
        for (long n = first; n <= std::min(causal - 1, first + (long)(0.0004 * fs)); ++n)
            if (std::fabs(h[n]) > qv) { qv = std::fabs(h[n]); q = n; }
        double frac = 0;   // parabolic interpolation for sub-sample timing
        if (q > 0 && q + 1 < causal) {
            const double a = std::fabs(h[q - 1]), b = std::fabs(h[q]), cc = std::fabs(h[q + 1]);
            const double d = a - 2 * b + cc;
            if (std::fabs(d) > 1e-20) frac = 0.5 * (a - cc) / d;
        }
        ch.arrivalMs = (q + frac) / fs * 1000.0;
        ch.polarity = h[q] < 0 ? -1 : 1;

        // harmonic distortion: the 2nd and 3rd harmonic responses sit L*ln(k) before the direct sound
        {
            const double L = s.seconds / std::log(s.f2 / s.f1);
            auto energy = [&](long centre) {
                double e = 0;
                for (long n = centre - (long)(0.004 * fs); n < centre + (long)(0.04 * fs); ++n) {
                    const long i = ((n % (long)N) + (long)N) % (long)N;
                    e += h[i] * h[i];
                }
                return e;
            };
            const double e1 = energy(q);
            const double e2 = energy(q - (long)std::lround(L * std::log(2.0) * fs));
            const double e3 = energy(q - (long)std::lround(L * std::log(3.0) * fs));
            ch.thdPct = (float)(100.0 * std::sqrt((e2 + e3) / (e1 + 1e-30)));
        }

        // magnitude through each window, then blend per frequency (15 cycles, clamped)
        const long start = q - (long)(0.002 * fs);
        std::vector<std::vector<double>> P(kNWin);
        double winSec[kNWin];
        for (int w = 0; w < kNWin; ++w) {
            long len = (long)(kWin[w] * fs);
            len = std::min(len, causal - start);   // never past the recorded part
            winSec[w] = len / fs;
            windowedPower(h, start, len, (long)(0.001 * fs), nfft, P[w]);
        }
        for (int i = 0; i < kGridN; ++i) {
            const double f = gridFreq(i);
            const double want = std::max(kWin[kNWin - 1], std::min(kWin[0], 15.0 / f));
            int w1 = 0;
            while (w1 + 1 < kNWin && winSec[w1 + 1] >= want) ++w1;
            const int w2 = std::min(kNWin - 1, w1 + 1);
            double db1 = 10 * std::log10(cellPower(P[w1], fs, nfft, f) + 1e-30);
            double db = db1;
            if (w2 != w1 && winSec[w1] > want) {
                const double db2 = 10 * std::log10(cellPower(P[w2], fs, nfft, f) + 1e-30);
                const double t = std::log(winSec[w1] / want) / std::log(winSec[w1] / winSec[w2]);
                db = db1 + std::max(0.0, std::min(1.0, t)) * (db2 - db1);
            }
            ch.db[i] = (float)(db - (calGrid ? calGrid[i] : 0.f));
        }
        ch.nModes = findModes(h, q, causal, fs, ch.modes, kMaxModes);
        ch.ok = true;
    }
    if (r.peakDbfs > -0.15f) r.problem = kClipped;
    else if (anyQuiet) r.problem = kTooQuiet;
    return r;
}

} // namespace sweep
} // namespace afx
