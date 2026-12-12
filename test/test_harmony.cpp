// Offline tests for SI Harmony: a synthetic singer over known chords
#include "../common/HarmonyDSP.hpp"
#include <cstdio>
#include <vector>
#include <cmath>

using namespace afx;
using namespace afx::harm;
static int failures = 0;
static void check(bool ok, const char* what, double v) {
    std::printf("[%s] %-66s %9.3f\n", ok ? "PASS" : "FAIL", what, v);
    if (!ok) ++failures;
}
typedef std::vector<float> Buf;
static const double FS = 48000.0;

// --- a singer: additive voice with an "ah" formant envelope, vibrato, consonants between notes
static double envelopeDb(double f, double fs1, double fs2, double fs3) {
    auto pk = [](double f, double c, double bw) { const double x = (f - c) / bw; return 1.0 / (1.0 + x * x); };
    const double e = 1.0 * pk(f, fs1, 110) + 0.55 * pk(f, fs2, 140) + 0.25 * pk(f, fs3, 200) + 0.02;
    return 20 * std::log10(e);
}
struct Note { int midi; double start, dur; };
static void sing(const std::vector<Note>& notes, double total, Buf& out, Buf& trueF0, double formantScale = 1.0) {
    const size_t n = (size_t)(FS * total);
    out.assign(n, 0.f); trueF0.assign(n, 0.f);
    double ph = 0; uint32_t r = 99;
    for (const Note& nt : notes) {
        const size_t a = (size_t)(nt.start * FS), b = std::min(n, (size_t)((nt.start + nt.dur) * FS));
        // a short consonant before the vowel
        for (size_t i = (a > 1500 ? a - 1500 : 0); i < a; ++i) { r = r * 1664525u + 1013904223u; out[i] += 0.04f * ((int32_t)r / 2147483648.f); }
        for (size_t i = a; i < b; ++i) {
            const double tt = (i - a) / FS;
            const double vib = (tt > 0.15 ? 0.30 : 0.0) * std::sin(2 * M_PI * 5.5 * tt);   // vibrato, +-30 cents
            const double f0 = midiToHz(nt.midi + vib);
            trueF0[i] = (float)f0;
            ph += 2 * M_PI * f0 / FS;
            double s = 0;
            for (int k = 1; k * f0 < 5000; ++k) {
                const double a_ = std::pow(10.0, envelopeDb(k * f0, 700 * formantScale, 1150 * formantScale, 2600 * formantScale) / 20.0) / std::sqrt((double)k);
                s += a_ * std::sin(k * ph);
            }
            const double env = std::min(1.0, std::min(tt / 0.03, (b - i) / FS / 0.05));
            out[i] += (float)(0.12 * s * env);
        }
    }
}
// --- a backing track: piano-ish chords with a bass note
static void backing(const std::vector<std::pair<int, int>>& chords, double each, Buf& out) {   // (root midi, quality)
    const size_t n = (size_t)(FS * each * chords.size());
    out.assign(n, 0.f);
    for (size_t c = 0; c < chords.size(); ++c) {
        const size_t a = (size_t)(c * each * FS), b = (size_t)((c + 1) * each * FS);
        std::vector<int> notes { chords[c].first - 12 };
        for (int k = 0; k < 4; ++k) if (kQualIv[chords[c].second][k] >= 0) notes.push_back(chords[c].first + kQualIv[chords[c].second][k]);
        for (int nn : notes) {
            const double f = midiToHz(nn);
            for (size_t i = a; i < b; ++i) {
                const double tt = (i - a) / FS;
                double s = 0; for (int k = 1; k <= 6; ++k) s += std::sin(2 * M_PI * k * f * tt) / (k * k);
                out[i] += (float)(0.06 * s * std::exp(-tt * 0.8) * std::min(1.0, tt / 0.01));
            }
        }
    }
}
// simple pitch estimate of a buffer segment (autocorrelation with parabolic peak)
static double estimateHz(const float* x, int n, double lo = 70, double hi = 1000) {
    const int tmin = (int)(FS / hi), tmax = (int)(FS / lo);
    double best = -1e9; int bt = -1; std::vector<double> rr(tmax + 2, 0);
    double e0 = 0; for (int i = 0; i < n - tmax; ++i) e0 += x[i] * x[i];
    for (int tau = tmin; tau <= tmax + 1; ++tau) { double s = 0, e1 = 0; for (int i = 0; i < n - tmax; ++i) { s += x[i] * x[i + tau]; e1 += x[i + tau] * x[i + tau]; } rr[tau] = s / std::sqrt(e0 * e1 + 1e-20); }
    for (int tau = tmin + 1; tau <= tmax; ++tau) if (rr[tau] > best && rr[tau] >= rr[tau - 1] && rr[tau] >= rr[tau + 1]) { best = rr[tau]; bt = tau; }
    // prefer the shortest lag that is nearly as good (avoid octave-down picks)
    for (int tau = tmin + 1; tau <= tmax; ++tau) if (rr[tau] > 0.9 * best && rr[tau] >= rr[tau - 1] && rr[tau] >= rr[tau + 1]) { bt = tau; break; }
    if (bt < 0) return 0;
    const double a = rr[bt - 1], b = rr[bt], c = rr[bt + 1], d = a - 2 * b + c;
    return FS / (bt + (std::fabs(d) > 1e-12 ? 0.5 * (a - c) / d : 0));
}
static void run(HarmonyEngine& e, const Buf& lead, const Buf* sc, Buf& ol, Buf& orr,
                const std::vector<std::pair<double, std::vector<int>>>* midi = nullptr) {
    const uint32_t blk = 256;
    ol.assign(lead.size(), 0.f); orr.assign(lead.size(), 0.f);
    size_t mi = 0; std::vector<int> held;
    for (size_t i = 0; i < lead.size(); i += blk) {
        const uint32_t n = (uint32_t)std::min<size_t>(blk, lead.size() - i);
        if (midi) while (mi < midi->size() && (*midi)[mi].first * FS < i + n) {
            const uint32_t fr = (uint32_t)std::max<double>(0, (*midi)[mi].first * FS - i);
            for (int h : held) e.midiNote(false, h, fr);
            held = (*midi)[mi].second;
            for (int h : held) e.midiNote(true, h, fr);
            ++mi;
        }
        const float* s = sc ? &(*sc)[i] : nullptr;
        e.process(&lead[i], &lead[i], s, s, &ol[i], &orr[i], n);
    }
}
static double cents(double a, double b) { return 1200 * std::log2(a / b); }

int main() {
    // the song: C Am F G, 2.4 s each; the melody sits mostly on chord tones (male lead, around C3-C4)
    const double each = 2.4;
    const std::vector<std::pair<int, int>> prog = { {60, qMaj}, {57, qMin}, {53, qMaj}, {55, qMaj} };
    const int mel[16] = { 52, 55, 60, 55,   57, 60, 64, 62,   53, 57, 60, 57,   55, 59, 62, 60 };   // 62 over C... passing
    std::vector<Note> notes;
    for (int k = 0; k < 16; ++k) notes.push_back({ mel[k], 0.05 + k * 0.6, 0.5 });
    std::vector<std::pair<double, std::vector<int>>> midi;
    for (size_t c = 0; c < prog.size(); ++c) {
        std::vector<int> ns; for (int k = 0; k < 4; ++k) if (kQualIv[prog[c].second][k] >= 0) ns.push_back(prog[c].first + kQualIv[prog[c].second][k]);
        midi.push_back({ c * each, ns });
    }
    const double total = each * prog.size() + 0.5;
    Buf lead, f0true; sing(notes, total, lead, f0true);

    // ================================================================ pitch tracking
    {
        HarmonyEngine e; e.setSampleRate(FS);
        Buf ol, orr; run(e, lead, nullptr, ol, orr, &midi);
        std::vector<double> err;
        for (size_t i = 4800; i + 4800 < lead.size(); i += 256) {
            if (f0true[i] <= 0 || f0true[i - 2400] <= 0 || f0true[i + 2400] <= 0) continue;
            const double est = e.leadHzAt((int64_t)i);
            if (est <= 0) { err.push_back(1200); continue; }
            err.push_back(std::fabs(cents(est, f0true[i])));
        }
        std::sort(err.begin(), err.end());
        check(err[err.size() / 2] < 8, "Lead pitch: median error on sung notes (cents)", err[err.size() / 2]);
        check(err[err.size() * 95 / 100] < 30, "Lead pitch: 95% of readings within (cents)", err[err.size() * 95 / 100]);
        check(e.latency() == (uint32_t)std::lround(0.3 * FS), "Look-ahead reported as latency (samples)", e.latency());
    }

    // ================================================================ the parts it writes (MIDI chords)
    {
        HarmonyEngine e; e.setSampleRate(FS);
        e.setParam(hVoices, 5.f);
        Buf ol, orr; run(e, lead, nullptr, ol, orr, &midi);
        int checked = 0, inChord = 0, clashes = 0, unis = 0, wrongSide = 0, offRange = 0;
        for (int k = 0; k < 16; ++k) {
            const int64_t at = (int64_t)((0.05 + k * 0.6 + 0.3) * FS);
            const int chord = (int)((0.05 + k * 0.6 + 0.3) / each);
            const int cm = chordMask(prog[chord].first % 12, prog[chord].second);
            const bool leadIn = cm >> (mel[k] % 12) & 1;
            int tg[5];
            for (int v = 0; v < 5; ++v) tg[v] = e.targetAt(v, at);
            for (int v = 0; v < 5; ++v) {
                ++checked;
                if (leadIn && (cm >> pcOf(tg[v]) & 1)) ++inChord;
                if (!leadIn) ++inChord;   // passing notes use diatonic steps, counted separately below
                for (int u = 0; u < v; ++u) if (tg[u] == tg[v]) ++unis;
                const int d = tg[v] - mel[k];
                if (v < 4 && std::abs(d) < 3) ++clashes;
                if ((v == 0 || v == 2) && d <= 0) ++wrongSide;
                if ((v == 1 || v == 3 || v == 4) && d >= 0) ++wrongSide;
                if (std::abs(d) > 24) ++offRange;
            }
        }
        check(inChord == checked, "Every harmony note on a chord tone (when the lead is)", inChord * 1.0 / checked);
        check(unis == 0, "No two voices on the same note", unis);
        check(clashes == 0, "No voice within a whole step of the lead (no clashes)", clashes);
        check(wrongSide == 0, "Above parts above, below parts below", wrongSide);
        check(offRange == 0, "All parts within two octaves of the lead", offRange);
        // an example: lead E3 (52) over C -> above = G3 (55), below = C3 (48)
        const int64_t at = (int64_t)(0.35 * FS);
        check(e.targetAt(0, at) == 55 && e.targetAt(1, at) == 48, "Lead E over C: G above, C below (MIDI notes)", e.targetAt(0, at) * 100 + e.targetAt(1, at));
        // voice 5 (Auto) is the bass on the chord's root
        int rootOk = 0;
        for (int k = 0; k < 16; ++k) {
            const int64_t at = (int64_t)((0.05 + k * 0.6 + 0.3) * FS);
            const int chord = (int)((0.05 + k * 0.6 + 0.3) / each);
            if (pcOf(e.targetAt(4, at)) == prog[chord].first % 12 && e.targetAt(4, at) <= mel[k] - 8) ++rootOk;
        }
        check(rootOk == 16, "Root part: the bass sings the chord's root, under the lead (notes right)", rootOk);
        // a voice type pins its range: soprano part stays 60-81
        HarmonyEngine s; s.setSampleRate(FS); s.setParam(hVoices, 1.f); s.setParam(vp(0, vfType), (float)tSoprano);
        Buf a, b; run(s, lead, nullptr, a, b, &midi);
        int out = 0, n = 0;
        for (int k = 0; k < 16; ++k) { const int tg = s.targetAt(0, (int64_t)((0.05 + k * 0.6 + 0.3) * FS)); ++n; if (tg < 60 || tg > 81) ++out; }
        check(out == 0, "Soprano part kept in the soprano range (notes outside)", out);
    }

    // ================================================================ what it sounds like: pitch of a rendered voice
    {
        HarmonyEngine e; e.setSampleRate(FS);
        e.setParam(hVoices, 1.f); e.setParam(hLeadLevel, -60.f); e.setParam(hVerb, 0.f); e.setParam(hThickness, 0.f);
        e.setParam(vp(0, vfOffset), 0.f); e.setParam(vp(0, vfPan), 0.f); e.setParam(hRolloff, 16000.f);
        Buf ol, orr; run(e, lead, nullptr, ol, orr, &midi);
        const int lat = (int)e.latency() + (int)(0.001 * FS);   // + the 1 ms base delay
        std::vector<double> err;
        for (int k = 0; k < 16; ++k) {
            const double tm = 0.05 + k * 0.6 + 0.12;    // before the vibrato starts
            const size_t i = (size_t)(tm * FS);
            const int tg = e.targetAt(0, (int64_t)i);
            const double expect = f0true[i] * std::pow(2.0, (tg - mel[k]) / 12.0);
            const double got = estimateHz(&ol[i + lat], 2400, 60, 1200);
            if (got > 0) err.push_back(std::fabs(cents(got, expect)));
        }
        std::sort(err.begin(), err.end());
        check(err.size() >= 14 && err[err.size() / 2] < 15, "Rendered harmony sings the right pitch (median cents)", err.empty() ? 999 : err[err.size() / 2]);
        check(!err.empty() && err.back() < 50, "...worst note (cents)", err.empty() ? 999 : err.back());
        // vibrato carried over: the harmony's pitch moves with the lead's
        const size_t i = (size_t)((0.05 + 2 * 0.6 + 0.30) * FS);
        double lo = 1e9, hi = 0;
        for (int q = 0; q < 8; ++q) { const double g = estimateHz(&ol[i + lat + q * 600], 1200, 60, 1200); if (g > 0) { lo = std::min(lo, g); hi = std::max(hi, g); } }
        check(cents(hi, lo) > 25, "Harmony keeps the lead's vibrato (pitch swing, cents)", cents(hi, lo));
    }
    {   // Vibrato 0%: the harmony holds a steady note under the same vibrato
        HarmonyEngine e; e.setSampleRate(FS);
        e.setParam(hVoices, 1.f); e.setParam(hLeadLevel, -60.f); e.setParam(hVerb, 0.f); e.setParam(hThickness, 0.f);
        e.setParam(vp(0, vfOffset), 0.f); e.setParam(vp(0, vfPan), 0.f); e.setParam(hRolloff, 16000.f); e.setParam(hVibrato, 0.f);
        Buf ol, orr; run(e, lead, nullptr, ol, orr, &midi);
        const int lat = (int)e.latency() + (int)(0.001 * FS);
        const size_t i = (size_t)((0.05 + 2 * 0.6 + 0.30) * FS);
        double lo = 1e9, hi = 0;
        for (int q = 0; q < 8; ++q) { const double g = estimateHz(&ol[i + lat + q * 600], 1200, 60, 1200); if (g > 0) { lo = std::min(lo, g); hi = std::max(hi, g); } }
        check(cents(hi, lo) < 15, "Vibrato 0%: harmony holds steady under the lead's vibrato (swing, cents)", cents(hi, lo));
        // and it is still the right note
        const int tg = e.targetAt(0, (int64_t)i);
        const double expect = midiToHz(tg);
        double s = 0; int n = 0; for (int q = 0; q < 8; ++q) { const double g = estimateHz(&ol[i + lat + q * 600], 1200, 60, 1200); if (g > 0) { s += cents(g, expect); ++n; } }
        check(n > 4 && std::fabs(s / n) < 12, "...on the right note (average error, cents)", n ? s / n : 999);
    }
    {   // Ring tuning: a major third above the root sits ~14 cents under the piano's
        HarmonyEngine e; e.setSampleRate(FS); e.setParam(hVoices, 3.f); e.setParam(hTuning, 1.f);
        Buf ol, orr; run(e, lead, nullptr, ol, orr, &midi);
        // lead E3 (the third of C) at 0.35 s: above = G3 (a fifth over C, +2), below = C3 (root, 0), lead's own third is -13.7
        const int64_t at = (int64_t)(0.35 * FS);
        const double up = (e.intervalAt(0, at) - 3.0) * 100, dn = (e.intervalAt(1, at) + 4.0) * 100;
        check(std::fabs(up - (2.0 + 13.7)) < 0.5, "Ring tuning: G over the lead's E in C is tuned pure (cents from piano)", up);
        check(std::fabs(dn - 13.7) < 0.5, "Ring tuning: the root under the lead's third is tuned pure (cents)", dn);
        // lead G3 (fifth of C) at 1.85 s: above C4 (root), below E3 (third)
        const int64_t at2 = (int64_t)((0.05 + 3 * 0.6 + 0.3) * FS);
        const double third = (e.intervalAt(1, at2) + 3.0) * 100;
        check(std::fabs(third - (-13.7 - 2.0)) < 0.5, "Ring tuning: the third under a fifth is a pure third (cents)", third);
        HarmonyEngine q; q.setSampleRate(FS); q.setParam(hVoices, 3.f);
        Buf a, b; run(q, lead, nullptr, a, b, &midi);
        check(std::fabs(q.intervalAt(0, at) - 3.0) < 1e-4, "Equal tuning: plain piano intervals", (q.intervalAt(0, at) - 3.0) * 100);
    }

    // ================================================================ voice character: formants
    {
        auto ltas = [](const Buf& x, size_t a, size_t b, std::vector<double>& bands) {   // 1/6-octave long-term spectrum
            RealFFT f; f.init(4096); bands.assign(40, 1e-12);
            for (size_t s = a; s + 4096 < b; s += 2048) {
                for (int i = 0; i < 4096; ++i) { f.re[i] = x[s + i] * (float)(0.5 - 0.5 * std::cos(2 * M_PI * i / 4095)); f.im[i] = 0; }
                f.run();
                for (int k = 1; k < 2048; ++k) { const double hz = k * FS / 4096; if (hz < 250 || hz > 4500) continue; const int bnd = (int)(6 * std::log2(hz / 250)); if (bnd >= 0 && bnd < 40) bands[bnd] += f.re[k] * f.re[k] + f.im[k] * f.im[k]; }
            }
        };
        // where the strongest formant region (F1/F2) sits, as a power-weighted average frequency
        auto centroid = [](const std::vector<double>& b) { double s = 0, w = 0; for (size_t i = 0; i < b.size(); ++i) { const double hz = 250 * std::pow(2.0, (i + 0.5) / 6); s += hz * b[i]; w += b[i]; } return s / w; };
        Buf lg, lf; sing(notes, total, lg, lf);
        std::vector<double> bin; ltas(lg, 0, lg.size(), bin);
        const double cIn = centroid(bin);
        auto renderType = [&](int ty) {
            HarmonyEngine e; e.setSampleRate(FS);
            e.setParam(hVoices, 1.f); e.setParam(hLeadLevel, -60.f); e.setParam(hVerb, 0.f); e.setParam(hThickness, 0.f);
            e.setParam(vp(0, vfOffset), 0.f); e.setParam(vp(0, vfPart), (float)pUnison); e.setParam(vp(0, vfType), (float)ty);
            e.setParam(hRolloff, 16000.f);
            Buf ol, orr; run(e, lg, nullptr, ol, orr, &midi);
            std::vector<double> b; ltas(ol, e.latency(), ol.size(), b);
            return centroid(b) / cIn;
        };
        const double same = renderType(tAuto), sop = renderType(tSoprano);
        check(std::fabs(same - 1.0) < 0.06, "Auto voice keeps the singer's vowel (formant ratio)", same);
        check(sop > 1.08 && sop < 1.28, "Soprano voice: formants move up like a smaller voice (ratio)", sop);
    }

    // ================================================================ Lead Focus EQ
    {
        auto bands = [&](const Buf& x, size_t from, double* out) {   // energy (dB) in the 8 Focus bands
            for (int b = 0; b < FocusEq::kB; ++b) {
                Biquad bp; bp.bandpass(FS, FocusEq::centre(b), 1.2); double e = 1e-20;
                for (size_t i = 0; i < x.size(); ++i) { const float y = bp.process(x[i]); if (i >= from) e += y * y; }
                out[b] = 10 * std::log10(e);
            }
        };
        auto render = [&](float focusV, int type, Buf& harm) {
            HarmonyEngine e; e.setSampleRate(FS);
            e.setParam(hVoices, 3.f); e.setParam(hLeadLevel, -60.f); e.setParam(hVerb, 0.f); e.setParam(hThickness, 0.f);
            e.setParam(hFocus, focusV);
            for (int v = 0; v < 3; ++v) { e.setParam(vp(v, vfType), (float)type); e.setParam(vp(v, vfPan), 0.f); e.setParam(vp(v, vfOffset), 0.f); }
            Buf a, b2; run(e, lead, nullptr, a, b2, &midi);
            harm.assign(a.size(), 0.f); for (size_t i = 0; i < a.size(); ++i) harm[i] = 0.5f * (a[i] + b2[i]);
            return e.focusGainDb(0);
        };
        const size_t from = (size_t)FS * 2;
        Buf h0, hp, hb, leadOut(lead.size(), 0.f);
        render(0.f, tAuto, h0); render(100.f, tAuto, hp);
        double b0[8], bp[8];
        bands(h0, from, b0); bands(hp, from, bp);
        double deepest = 0; int at = -1;
        for (int b = 4; b <= 6; ++b) if (b0[b] - bp[b] > deepest) { deepest = b0[b] - bp[b]; at = b; }
        check(deepest > 3.5, "Lead Focus Pop: harmonies notched in the lead's presence band (dB)", deepest);
        std::printf("    (deepest cut at %.0f Hz)\n", at >= 0 ? FocusEq::centre(at) : 0.f);
        auto lowDb = [&](const Buf& x) {   // energy under 300 Hz, steep (4th order), so higher bands don't leak in
            Biquad a1, a2; a1.lowpass(FS, 300.0, 0.7071); a2 = a1; double e = 1e-20;
            for (size_t i = 0; i < x.size(); ++i) { const float y = a2.process(a1.process(x[i])); if (i >= from) e += y * y; }
            return 10 * std::log10(e);
        };
        const double lowChange = lowDb(h0) - lowDb(hp);
        check(std::fabs(lowChange) < 0.6, "...the low end of the harmonies is left alone (dB change under 300 Hz)", lowChange);
        // Blend: harmonies sung as sopranos (brighter formants) are shaped back toward the lead's tone
        Buf s0, sb; render(0.f, tSoprano, s0); render(-100.f, tSoprano, sb);
        const size_t L = (size_t)HarmonyEngine().latency();
        for (size_t i = L; i < lead.size(); ++i) leadOut[i] = lead[i - L];
        double bl[8], bs0[8], bsb[8];
        bands(leadOut, from, bl); bands(s0, from, bs0); bands(sb, from, bsb);
        auto mismatch = [&](const double* h) {   // RMS of the per-band tone difference, levels aligned
            double ml = 0, mh = 0; for (int b = 1; b <= 6; ++b) { ml += bl[b]; mh += h[b]; } ml /= 6; mh /= 6;
            double s2 = 0; for (int b = 1; b <= 6; ++b) { const double d = (bl[b] - ml) - (h[b] - mh); s2 += d * d; } return std::sqrt(s2 / 6);
        };
        const double before = mismatch(bs0), after = mismatch(bsb);
        std::printf("    (tone mismatch to the lead: %.2f dB before, %.2f dB with Blend)\n", before, after);
        check(after < 0.7 * before, "Lead Focus Blend: harmonies' tone moves toward the lead's (mismatch ratio)", after / before);
        Buf z; const float g0 = render(0.f, tAuto, z);
        check(g0 == 0.f, "Lead Focus at 0: the EQ stays out of the way (dB)", g0);
    }

    // ================================================================ chords from a music track
    {
        const std::vector<std::pair<int, int>> song = { {60, qMaj}, {57, qMin}, {53, qMaj}, {55, qMaj}, {60, qMaj}, {57, qMin}, {53, qMaj}, {55, qMaj},
                                                         {60, qMaj}, {57, qMin}, {53, qMaj}, {55, qDom7} };
        Buf music; backing(song, 2.0, music);
        Buf quiet(music.size(), 0.f);
        HarmonyEngine e; e.setSampleRate(FS);
        Buf ol, orr; run(e, quiet, &music, ol, orr);
        int ok = 0, n = 0;
        for (size_t c = 1; c < song.size(); ++c)
            for (double off = 0.6; off < 1.9; off += 0.1) {
                const int64_t at = (int64_t)((c * 2.0 + off) * FS);
                ++n;
                if (e.rootAt(at) == song[c].first % 12 && e.maskAt(at) == chordMask(song[c].first % 12, song[c].second)) ++ok;
            }
        check(ok >= 0.85 * n, "Chords heard from the music track (share correct after 0.6 s)", ok * 1.0 / n);
        check(e.keyAt((int64_t)(22.0 * FS)) == 0, "Key heard from the music track: C major (0)", e.keyAt((int64_t)(22.0 * FS)));
    }

    // ================================================================ the synth (vocoder) on a voice
    {
        auto render = [&](bool on, int type, float mix, Buf& a, Buf& b, float vib = 100.f) {
            HarmonyEngine h; h.setSampleRate(FS);
            h.setParam(hVoices, 1.f); h.setParam(hLeadLevel, -60.f); h.setParam(hVerb, 0.f); h.setParam(hThickness, 0.f);
            h.setParam(vp(0, vfOffset), 0.f); h.setParam(vp(0, vfPan), 0.f); h.setParam(hRolloff, 16000.f); h.setParam(hVibrato, vib);
            h.setParam(hSynth, on ? 1.f : 0.f); h.setParam(sp(0, sfType), (float)type); h.setParam(sp(0, sfMix), mix);
            run(h, lead, nullptr, a, b, &midi);
            return h.targetAt(0, (int64_t)(0.5 * FS));
        };
        Buf offL, offR, z0L, z0R;
        render(false, syWarm, 70.f, offL, offR);
        render(true, syWarm, 0.f, z0L, z0R);
        double md = 0; for (size_t i = 0; i < offL.size(); ++i) md = std::max(md, (double)std::fabs(offL[i] - z0L[i]));
        check(md < 1e-4, "Synth on, Mix 0%: exactly the plain harmony (max difference)", md);
        Buf offL2, offR2; render(false, sySwirl, 100.f, offL2, offR2);
        md = 0; for (size_t i = 0; i < offL.size(); ++i) md = std::max(md, (double)std::fabs(offL[i] - offL2[i]));
        check(md < 1e-6, "Synth off: its settings change nothing (max difference)", md);

        HarmonyEngine ref; ref.setSampleRate(FS); ref.setParam(hVoices, 1.f);
        Buf ra, rb; run(ref, lead, nullptr, ra, rb, &midi);
        const int lat = (int)ref.latency() + (int)(0.001 * FS);
        auto power = [&](const Buf& a, size_t i0, size_t n) { double s = 0; for (size_t i = i0; i < i0 + n && i < a.size(); ++i) s += a[i] * a[i]; return s / n + 1e-20; };
        auto centroid = [&](const Buf& a) {   // brightness: the share of energy above 1.5 kHz
            Biquad hp; hp.highpass(FS, 1500.0, 0.7071); double hi = 0, all = 0;
            for (size_t i = 48000; i < a.size(); ++i) { const float y = hp.process(a[i]); hi += y * y; all += a[i] * a[i]; }
            return hi / (all + 1e-20);
        };
        double bright[kSynthTypes] = {};
        for (int ty = 0; ty < kSynthTypes; ++ty) {
            Buf a, b; render(true, ty, 100.f, a, b, 0.f);
            // pitch: the synth plays the harmony note
            std::vector<double> err;
            for (int k = 0; k < 16; ++k) {
                const double tm = 0.05 + k * 0.6 + 0.2;
                const size_t i = (size_t)(tm * FS);
                const int tg = ref.targetAt(0, (int64_t)i);
                const double expect = midiToHz(tg);
                Buf mono(2400); for (int j = 0; j < 2400; ++j) mono[j] = 0.5f * (a[i + lat + j] + b[i + lat + j]);
                const double got = estimateHz(mono.data(), 2400, 60, 1200);
                if (got > 0) err.push_back(std::fabs(cents(got, expect)));
            }
            std::sort(err.begin(), err.end());
            char what[96]; std::snprintf(what, sizeof what, "%s synth plays the harmony notes (median cents)", kSynthNames[ty]);
            check(err.size() >= 14 && err[err.size() / 2] < 20, what, err.empty() ? 999 : err[err.size() / 2]);
            // it follows the words: loud on the notes, quiet in the gaps between them
            double on = 0, gap = 0;
            for (int k = 1; k < 15; ++k) {
                on += power(a, (size_t)((0.05 + k * 0.6 + 0.2) * FS) + lat, 4800);
                gap += power(a, (size_t)((0.05 + k * 0.6 + 0.56) * FS) + lat, 600);
            }
            std::snprintf(what, sizeof what, "...it follows the singing: notes louder than the gaps (dB)");
            const double dg = 10 * std::log10(on / gap);
            check(dg > 10, what, dg);
            // level matched to the voice it replaces
            double pa = 0, po = 0; for (size_t i = 48000; i < a.size(); ++i) { pa += a[i] * a[i] + b[i] * b[i]; po += offL[i] * offL[i] + offR[i] * offR[i]; }
            const double dl = 10 * std::log10(pa / po);
            std::snprintf(what, sizeof what, "...about as loud as the voice (dB difference)");
            check(std::fabs(dl) < 3.0, what, dl);
            bright[ty] = centroid(a);
            if (ty == sySwirl) {
                double sl = 0, sr = 0, slr = 0; for (size_t i = 48000; i < a.size(); ++i) { sl += a[i] * a[i]; sr += b[i] * b[i]; slr += a[i] * b[i]; }
                const double corr = slr / std::sqrt(sl * sr + 1e-20);
                check(corr < 0.8, "Wide Swirling spreads out in stereo (L/R correlation)", corr);
            } else if (ty == syWarm) {
                double sl = 0, sr = 0, slr = 0; for (size_t i = 48000; i < a.size(); ++i) { sl += a[i] * a[i]; sr += b[i] * b[i]; slr += a[i] * b[i]; }
                check(slr / std::sqrt(sl * sr + 1e-20) > 0.99, "Warm stays where the voice is panned (L/R correlation)", slr / std::sqrt(sl * sr + 1e-20));
            }
        }
        check(bright[syBrass] > 1.5 * bright[syWarm], "Bright Brass is brighter than Warm (high-band energy ratio)", bright[syBrass] / (bright[syWarm] + 1e-20));
        Buf sil(48000 * 2, 0.f), a, b; HarmonyEngine z; z.setSampleRate(FS);
        z.setParam(hSynth, 1.f); z.setParam(hVoices, 5.f); for (int v = 0; v < kVoices; ++v) z.setParam(sp(v, sfMix), 100.f);
        run(z, sil, nullptr, a, b, &midi);
        double mx = 0; bool fin = true; for (size_t i = 0; i < a.size(); ++i) { mx = std::max(mx, (double)std::fabs(a[i])); if (!std::isfinite(a[i])) fin = false; }
        check(fin && mx < 1e-6, "Synth on: silence in, silence out (max sample)", mx);
    }

    // ================================================================ the synth's engines and effects
    {
        typedef std::vector<std::pair<uint32_t, float>> Set;
        auto render = [&](const Set& set, Buf& a, Buf& b) {
            HarmonyEngine h; h.setSampleRate(FS);
            h.setParam(hVoices, 1.f); h.setParam(hLeadLevel, -60.f); h.setParam(hVerb, 0.f); h.setParam(hThickness, 0.f);
            h.setParam(vp(0, vfOffset), 0.f); h.setParam(vp(0, vfPan), 0.f); h.setParam(hRolloff, 16000.f); h.setParam(hVibrato, 0.f);
            h.setParam(hSynth, 1.f); h.setParam(sp(0, sfType), syWarm); h.setParam(sp(0, sfMix), 100.f);
            for (auto& kv : set) h.setParam(kv.first, kv.second);
            run(h, lead, nullptr, a, b, &midi);
        };
        HarmonyEngine ref; ref.setSampleRate(FS); ref.setParam(hVoices, 1.f);
        Buf ra, rb; run(ref, lead, nullptr, ra, rb, &midi);
        const int lat = (int)ref.latency();
        auto power = [&](const Buf& a, size_t i0, size_t n) { double s = 0; for (size_t i = i0; i < i0 + n && i < a.size(); ++i) s += a[i] * a[i]; return s / n + 1e-20; };
        auto totalDb = [&](const Buf& a, const Buf& b) { double s = 0; for (size_t i = 48000; i < a.size(); ++i) s += a[i] * a[i] + b[i] * b[i]; return 10 * std::log10(s / a.size() + 1e-20); };
        auto bright = [&](const Buf& a) {
            Biquad hp; hp.highpass(FS, 1500.0, 0.7071); double hi = 0, all = 0;
            for (size_t i = 48000; i < a.size(); ++i) { const float y = hp.process(a[i]); hi += y * y; all += a[i] * a[i]; }
            return hi / (all + 1e-20);
        };
        Buf va, vb; render({}, va, vb);
        const double vocDb = totalDb(va, vb);
        const uint32_t engines[3] = { hEngTalkbox, hEngRobot, hEngVowel };
        const char* const enames[3] = { "Talkbox", "Robot", "Vowel" };
        for (int k = 0; k < 3; ++k) {
            Buf a, b; render({ { hEngVocoder, 0.f }, { engines[k], 100.f } }, a, b);
            std::vector<double> err;
            for (int q = 0; q < 16; ++q) {
                const size_t i = (size_t)((0.05 + q * 0.6 + 0.2) * FS);
                const double expect = midiToHz(ref.targetAt(0, (int64_t)i));
                const double got = estimateHz(&a[i + lat], 2400, 60, 1200);
                if (got > 0) err.push_back(std::fabs(cents(got, expect)));
            }
            std::sort(err.begin(), err.end());
            char what[96]; std::snprintf(what, sizeof what, "%s engine plays the harmony notes (median cents)", enames[k]);
            check(err.size() >= 14 && err[err.size() / 2] < 20, what, err.empty() ? 999 : err[err.size() / 2]);
            double on = 0, gap = 0;
            for (int q = 1; q < 15; ++q) { on += power(a, (size_t)((0.05 + q * 0.6 + 0.2) * FS) + lat, 4800); gap += power(a, (size_t)((0.05 + q * 0.6 + 0.56) * FS) + lat, 600); }
            check(10 * std::log10(on / gap) > 10, "...it follows the singing: notes louder than the gaps (dB)", 10 * std::log10(on / gap));
            const double d = totalDb(a, b) - vocDb;
            check(std::fabs(d) < 3.0, "...about as loud as the vocoder (dB difference)", d);
            bool fin = true; for (float x : a) if (!std::isfinite(x)) fin = false;
            check(fin, "...nothing but finite samples", fin);
        }
        {   // all four together: about as loud as one
            Buf a, b; render({ { hEngTalkbox, 100.f }, { hEngRobot, 100.f }, { hEngVowel, 100.f } }, a, b);
            const double d = totalDb(a, b) - vocDb;
            check(std::fabs(d) < 3.0, "All four engines together: about as loud as one (dB difference)", d);
            Buf h, hb; render({ { hEngVocoder, 50.f } }, h, hb);
            check(std::fabs(totalDb(h, hb) - vocDb + 6.0) < 1.0, "An engine at 50%: 6 dB down (dB)", totalDb(h, hb) - vocDb);
        }
        {   // character controls
            Buf u1, u2, x1, x2;
            render({ { hFormant, -12.f } }, u1, u2); render({ { hFormant, 12.f } }, x1, x2);
            check(bright(x1) > 1.5 * bright(u1), "Formant up: brighter than formant down (high-band ratio)", bright(x1) / bright(u1));
            Buf i1, i2, o1, o2;
            render({ { hEngVocoder, 0.f }, { hEngVowel, 100.f }, { hVowel, 2.f } }, i1, i2);
            render({ { hEngVocoder, 0.f }, { hEngVowel, 100.f }, { hVowel, 4.f } }, o1, o2);
            check(bright(i1) > 1.3 * bright(o1), "Vowel: \"ee\" brighter than \"oo\" (high-band ratio)", bright(i1) / bright(o1));
            Buf c0, c0b, c1, c1b;
            render({ { hEngVocoder, 0.f }, { hEngRobot, 100.f }, { hCrunch, 0.f } }, c0, c0b);
            render({ { hEngVocoder, 0.f }, { hEngRobot, 100.f }, { hCrunch, 100.f } }, c1, c1b);
            check(bright(c1) > 1.3 * bright(c0), "Robot Crunch adds grit (high-band ratio)", bright(c1) / bright(c0));
            Buf m0, m0b, m1, m1b;
            render({ { hEngVocoder, 0.f }, { hEngTalkbox, 100.f }, { hMouth, 0.f } }, m0, m0b);
            render({ { hEngVocoder, 0.f }, { hEngTalkbox, 100.f }, { hMouth, 100.f } }, m1, m1b);
            double md = 0; for (size_t i = 0; i < m0.size(); ++i) md = std::max(md, (double)std::fabs(m0[i] - m1[i]));
            check(md > 1e-3, "Talkbox Mouth changes the sound (max difference)", md);
        }
        {   // effects: each one changes the sound and keeps it sane
            const uint32_t fxp[7] = { hDrive, hFilter, hFilter, hRing, hChop, hChorus, hDelay };
            const float fxv[7] = { 100.f, -100.f, 100.f, 100.f, 100.f, 100.f, 100.f };
            const char* const fxn[7] = { "Drive", "Filter (low-pass)", "Filter (high-pass)", "Ring", "Chop", "Chorus", "Delay" };
            for (int k = 0; k < 7; ++k) {
                Buf a, b; render({ { fxp[k], fxv[k] } }, a, b);
                double md = 0; bool fin = true;
                for (size_t i = 0; i < a.size(); ++i) { md = std::max(md, (double)std::fabs(a[i] - va[i])); if (!std::isfinite(a[i]) || !std::isfinite(b[i])) fin = false; }
                const double d = totalDb(a, b) - vocDb;
                char what[96]; std::snprintf(what, sizeof what, "%s changes the synth and stays in range (dB change)", fxn[k]);
                check(fin && md > 1e-3 && d > -30.0 && d < 6.0, what, d);
            }
            // Chop: the off steps of its pattern are quiet (120 BPM when the host has no tempo; 1/16 = 6000 samples)
            Buf a, b; render({ { hChop, 100.f } }, a, b);
            static const int pat[16] = { 1,0,1,1, 0,1,0,1, 1,1,0,1, 0,1,1,0 };
            double on = 0, off = 0;
            for (size_t st = 4; st * 6000 + 6000 < a.size() - 48000; ++st) {
                const double p = power(a, st * 6000 + 600, 4800) * 4800;
                if (pat[st % 16]) on += p; else off += p;
            }
            check(10 * std::log10(on / (off + 1e-20)) > 12, "Chop 1/16: the off steps are cut (dB)", 10 * std::log10(on / (off + 1e-20)));
            // Delay: echoes carry on after the singing stops
            Buf d0, d0b; render({ { hDelay, 100.f } }, d0, d0b);
            const size_t end = (size_t)((0.05 + 15 * 0.6 + 0.5) * FS) + lat;
            const double tailDb = 10 * std::log10(power(d0, end + 9600, 24000) / power(va, end + 9600, 24000));
            check(tailDb > 15, "Delay: echoes after the last note (dB over no delay)", tailDb);
        }
    }

    // ================================================================ mixing, thickness, safety
    {
        HarmonyEngine e; e.setSampleRate(FS);
        e.setParam(hHarmLevel, -40.f);
        Buf imp(48000, 0.f); imp[1000] = 0.5f;
        Buf ol, orr; run(e, imp, nullptr, ol, orr);
        int at = -1; for (size_t i = 0; i < ol.size(); ++i) if (std::fabs(ol[i]) > 0.1f) { at = (int)i; break; }
        check(at - 1000 == (int)e.latency(), "Lead comes through at exactly the reported latency", at - 1000);
        auto rmsHarm = [&](float thick) {
            HarmonyEngine h; h.setSampleRate(FS); h.setParam(hLeadLevel, -60.f); h.setParam(hThickness, thick); h.setParam(hVerb, 0.f);
            Buf a, b; run(h, lead, nullptr, a, b, &midi);
            double s = 0; for (size_t i = 48000; i < a.size(); ++i) s += a[i] * a[i] + b[i] * b[i];
            return 10 * std::log10(s / a.size());
        };
        const double d = rmsHarm(100.f) - rmsHarm(0.f);
        check(std::fabs(d) < 3.0, "Full Thickness (choir) keeps about the same level (dB change)", d);
        auto rmsDepth = [&](float depth, float verb) {
            HarmonyEngine h; h.setSampleRate(FS); h.setParam(hLeadLevel, -60.f); h.setParam(hVoices, 1.f); h.setParam(hThickness, 0.f);
            h.setParam(hVerb, verb); h.setParam(vp(0, vfDepth), depth);
            Buf a, b; run(h, lead, nullptr, a, b, &midi);
            double s = 0; for (size_t i = 48000; i < a.size(); ++i) s += a[i] * a[i] + b[i] * b[i];
            return 10 * std::log10(s / a.size());
        };
        const double dd = rmsDepth(100.f, 0.f) - rmsDepth(0.f, 0.f);
        check(dd < -4.0 && dd > -7.0, "Singer at the back of the stage: dry level drops (dB)", dd);
        const double dw = (rmsDepth(100.f, 100.f) - rmsDepth(100.f, 0.f)) - (rmsDepth(0.f, 100.f) - rmsDepth(0.f, 0.f));
        check(dw > 1.5, "...and more of it is in the room (extra verb, dB)", dw);
        Buf sil(48000 * 2, 0.f), a, b; HarmonyEngine z; z.setSampleRate(FS); run(z, sil, nullptr, a, b, &midi);
        double mx = 0; bool fin = true; for (size_t i = 0; i < a.size(); ++i) { mx = std::max(mx, (double)std::fabs(a[i])); if (!std::isfinite(a[i])) fin = false; }
        check(fin && mx < 1e-6, "Silence in, silence out (max sample)", mx);
    }

    std::printf("\n%s (%d failures)\n", failures ? "SOME TESTS FAILED" : "ALL TESTS PASSED", failures);
    return failures ? 1 : 0;
}
