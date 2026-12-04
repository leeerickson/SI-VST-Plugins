// SI Orbit: psychoacoustic motion. The sound is doubled (two voices per side, never matching),
// flown around the listener's head along a path, flanged very slowly with left and right
// sweeping in opposite directions, and sent into two different band-limited reverbs.
//
// How "behind" works: sound arriving from behind is shaped by the outer ear - a little duller
// around 3-5 kHz and a little fuller near 1 kHz and 10-12 kHz (Blauert's directional bands) -
// and left/right become less alike. As the path swings behind, those cues are applied.
// Strongest on headphones; on speakers it mostly reads as very wide, outside the speakers.
#pragma once
#include "FxSpaceDyn.hpp"

namespace afx {

enum OrbitParam : uint32_t {
    obMix = 0, obSpeed, obPath, obBehind, obDistance, obChaos, obWidth,
    obFlange, obFlangeRate, obDouble, obReverb, obSkew, obLowCut, obHighCut, obMono,
    obPosX, obPosY, obOut, kOrbitCount
};
static const char* const kOrbitPaths[5] = { "Circle", "Figure 8", "Front-Back", "Spiral", "Wander" };

class OrbitEngine {
public:
    enum { kCount = kOrbitCount };
    static const FxParam& info(uint32_t i) {
        static const FxParam P[kOrbitCount] = {
            { "Mix",          "mix",       "%",   0.f, 100.f,  70.f, 0, nullptr, 0 },
            { "Orbit Speed",  "speed",     "Hz",  0.01f, 2.f,  0.08f, fxLog, nullptr, 0 },
            { "Path",         "path",      "",    0.f,   4.f,   0.f, fxInt, kOrbitPaths, 5 },
            { "Behind",       "behind",    "%",   0.f, 100.f,  60.f, 0, nullptr, 0 },
            { "Distance",     "distance",  "%",   0.f, 100.f,  35.f, 0, nullptr, 0 },
            { "Chaos",        "chaos",     "%",   0.f, 100.f,  20.f, 0, nullptr, 0 },
            { "Width",        "width",     "%",   0.f, 150.f, 120.f, 0, nullptr, 0 },
            { "Flange",       "flange",    "%",   0.f, 100.f,  50.f, 0, nullptr, 0 },
            { "Flange Rate",  "flangerate","Hz",  0.01f, 1.f,  0.03f, fxLog, nullptr, 0 },
            { "Double",       "double",    "%",   0.f, 100.f,  50.f, 0, nullptr, 0 },
            { "Reverb",       "reverb",    "%",   0.f, 100.f,  45.f, 0, nullptr, 0 },
            { "L/R Skew",     "skew",      "%",   0.f, 100.f,  60.f, 0, nullptr, 0 },
            { "Low Cut",      "lowcut",    "Hz", 80.f, 1000.f, 250.f, fxLog, nullptr, 0 },
            { "High Cut",     "highcut",   "Hz", 2000.f, 14000.f, 6000.f, fxLog, nullptr, 0 },
            { "Hear in Mono", "mono",      "",    0.f,   1.f,   0.f, fxInt | fxBool, nullptr, 0 },
            { "Position X",   "pos_x",     "",   -1.5f,  1.5f,  0.f, fxOut, nullptr, 0 },
            { "Position Y",   "pos_y",     "",   -1.5f,  1.5f,  1.f, fxOut, nullptr, 0 },
            { "Output",       "out_lvl",   "dB", -60.f,  6.f, -60.f, fxOut, nullptr, 0 },
        };
        return P[i < kOrbitCount ? i : 0];
    }
    float params[kOrbitCount];
    float posX = 0.f, posY = 1.f, outLvl = -60.f;

    // the path's position (x right, y front) for a phase in cycles; Wander is handled separately
    static void pathPos(int path, double ph, float& x, float& y) {
        const double a = 2 * kPi * ph;
        switch (path) {
        case 1:  x = (float)std::sin(a); y = (float)(std::sin(2 * a) * 0.9); break;                       // figure 8 through the head
        case 2:  x = (float)(0.25 * std::sin(a * 0.5)); y = (float)std::cos(a); break;                     // front to back and round again
        case 3: { const double r = 0.35 + 0.65 * (0.5 + 0.5 * std::sin(a * 0.21)); x = (float)(r * std::sin(a * 1.5)); y = (float)(r * std::cos(a * 1.5)); break; }
        default: x = (float)std::sin(a); y = (float)std::cos(a); break;                                    // circle
        }
    }

    OrbitEngine() {
        for (uint32_t i = 0; i < kOrbitCount; ++i) params[i] = info(i).def;
        verbL = new ReverbEngine(); verbR = new ReverbEngine();
        setSampleRate(48000.0);
    }
    ~OrbitEngine() { delete verbL; delete verbR; }
    OrbitEngine(const OrbitEngine&) = delete;
    OrbitEngine& operator=(const OrbitEngine&) = delete;

    void setParam(uint32_t i, float v) { if (i < kOrbitCount) { params[i] = v; dirty = true; } }
    float output(uint32_t i) const { return i == obPosX ? posX : i == obPosY ? posY : outLvl; }

    void setSampleRate(double fs) {
        fs_ = fs;
        dbl.init((size_t)(fs * 0.06));
        for (auto& l : itd) l.init((size_t)(fs * 0.004));
        for (auto& l : fl) l.init((size_t)(fs * 0.03));
        verbL->setSampleRate(fs); verbR->setSampleRate(fs);
        dirty = true; reset();
    }
    void reset() {
        dbl.clear(); for (auto& l : itd) l.clear(); for (auto& l : fl) l.clear();
        for (int c = 0; c < 2; ++c) { shadow[c].reset(); b1k[c].reset(); b4k[c].reset(); b11k[c].reset(); air[c].reset(); flHP[c].reset(); flLP[c].reset(); flFb[c] = 0.f; }
        verbL->reset(); verbR->reset();
        ph = flPh = 0.0; for (int k = 0; k < 4; ++k) vPh[k] = k * 0.27;
        for (int k = 0; k < 8; ++k) { walk[k] = 0.f; walkT[k] = 0.f; }
        wx = 0.f; wy = 1.f; wtx = 0.f; wty = 1.f; ctr = 0;
        update();
    }

    void process(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        // in chunks, so the two reverbs can run block-wise on what the chain produced
        while (n > 0) {
            const uint32_t k = n < 256 ? n : 256;
            chunk(inL, inR, outL, outR, k);
            inL += k; inR += k; outL += k; outR += k; n -= k;
        }
    }

private:
    float bufF[2][256], bufS[2][256], bufRL[2][256], bufRR[2][256];

    void chunk(const float* inL, const float* inR, float* outL, float* outR, uint32_t n) {
        if (dirty) update();
        const int path = std::max(0, std::min(4, (int)std::lround(params[obPath])));
        const float mix = params[obMix] * 0.01f, gDry = std::cos(mix * 1.5707963f), gWet = std::sin(mix * 1.5707963f);
        const float behind = params[obBehind] * 0.01f, dist = params[obDistance] * 0.01f, chaos = params[obChaos] * 0.01f;
        const float width = params[obWidth] * 0.01f, flAmt = params[obFlange] * 0.01f, dAmt = params[obDouble] * 0.01f;
        const float verbAmt = params[obReverb] * 0.01f;
        const bool mono = params[obMono] > 0.5f;
        const double speed = params[obSpeed];
        const double itdMax = 0.00066 * fs_;                         // ~0.66 ms: the widest timing gap between the ears
        static const double vBase[4] = { 0.013, 0.023, 0.017, 0.029 }, vRate[4] = { 0.11, 0.19, 0.15, 0.27 };
        const float walkA = (float)(1.0 - std::exp(-1.0 / (fs_ * 1.5)));
        const float wanderA = (float)(1.0 - std::exp(-1.0 / (fs_ * (0.4 + 2.0 / std::max(0.02, speed)) * 0.25)));
        const float dirGain = 1.f / (1.f + 2.2f * dist), send = 0.25f + 0.75f * dist;
        float pk = 0.f;

        for (uint32_t i = 0; i < n; ++i) {
            // ---- chaos: slow random walks that nudge everything ----
            if ((ctr & 2047) == 0) for (int k = 0; k < 8; ++k) walkT[k] = (rnd() * 2.f - 1.f) * chaos;
            for (int k = 0; k < 8; ++k) walk[k] += walkA * (walkT[k] - walk[k]);

            // ---- orbit position (updated every 32 samples, it moves slowly) ----
            if ((ctr & 31) == 0) {
                float x, y;
                if (path == 4) {   // wander: drift toward random points that change with speed
                    if ((ctr & 8191) == 0 || rnd() < (float)(speed * 32.0 / fs_)) { const float a = rnd() * 6.2831853f, r = 0.3f + 0.9f * rnd(); wtx = r * std::sin(a); wty = r * std::cos(a); }
                    wx += wanderA * 32.f * (wtx - wx); wy += wanderA * 32.f * (wty - wy);
                    x = wx; y = wy;
                } else pathPos(path, ph + walk[0] * 0.25, x, y);
                x += walk[1] * 0.5f; y += walk[2] * 0.5f;
                posX = x; posY = y;
                const float r = std::max(0.15f, std::sqrt(x * x + y * y));
                const float az = std::atan2(x, y);                 // 0 = front, + = right, +-pi = behind
                pan = std::sin(az) * std::min(1.f, r);
                rear = std::max(0.f, -std::cos(az)) * behind;
                near_ = 1.f / (0.6f + 0.4f * r);
                // head shadow on the far ear, behind-the-head tone shape, air absorption with distance
                const float far = std::fabs(pan);
                for (int c = 0; c < 2; ++c) {
                    const bool isFar = (c == 0) ? pan > 0.f : pan < 0.f;
                    keep(shadow[c], [&](Biquad& b) { b.lowpass(fs_, isFar ? 20000.0 - 16500.0 * far : 20000.0, kSqrtHalf); });
                    keep(b1k[c],  [&](Biquad& b) { b.peaking(fs_, 1000.0, 1.4, 3.0 * rear); });
                    keep(b4k[c],  [&](Biquad& b) { b.peaking(fs_, 4000.0, 0.9, -9.0 * rear); });
                    keep(b11k[c], [&](Biquad& b) { b.peaking(fs_, 11000.0, 1.2, 3.0 * rear); });
                    keep(air[c],  [&](Biquad& b) { b.lowpass(fs_, std::min(fs_ * 0.45, 18000.0 - 12000.0 * dist), kSqrtHalf); });
                }
                itdL = itdMax * std::max(0.f, pan); itdR = itdMax * std::max(0.f, -pan);
            }
            ++ctr;
            ph += speed * (1.0 + walk[3] * 0.8) / fs_; if (ph > 1e6) ph -= 1e6;

            const float xL = inL[i], xR = inR[i];
            const float m = 0.5f * (xL + xR), sd = 0.5f * (xL - xR);

            // ---- doubled doubled: two voices per side, none of them matching ----
            dbl.push(m);
            float v[4];
            for (int k = 0; k < 4; ++k) {
                vPh[k] += vRate[k] * (1.0 + walk[4 + (k & 3)] * 0.6) / fs_;
                const double d = (vBase[k] + 0.0035 * std::sin(2 * kPi * vPh[k]) + walk[4 + k] * 0.004) * fs_;
                v[k] = dbl.read(d);
            }
            float sL = m * (1.f - 0.35f * dAmt) + (v[0] + v[1]) * 0.5f * dAmt + sd * width;
            float sR = m * (1.f - 0.35f * dAmt) + (v[2] + v[3]) * 0.5f * dAmt - sd * width;

            // ---- orbit: level, timing and tone between the ears ----
            // level difference up to about 12 dB (a real head gives up to ~20 dB at high frequencies, the shadow filter adds that)
            const float gL = std::sqrt(0.5f * (1.f - 0.88f * pan)) * 1.41421356f, gR = std::sqrt(0.5f * (1.f + 0.88f * pan)) * 1.41421356f;
            itd[0].push(sL * gL); itd[1].push(sR * gR);
            float y[2] = { itd[0].read(1.0 + itdL), itd[1].read(1.0 + itdR) };
            for (int c = 0; c < 2; ++c) y[c] = air[c].process(b11k[c].process(b4k[c].process(b1k[c].process(shadow[c].process(y[c]))))) * dirGain * near_;
            {   // behind: left and right less alike - more side, a little less middle
                const float mm = 0.5f * (y[0] + y[1]), ss = 0.5f * (y[0] - y[1]);
                const float ms = 1.f - 0.35f * rear, sg = 1.f + 1.4f * rear;
                y[0] = mm * ms + ss * sg; y[1] = mm * ms - ss * sg;
            }

            // ---- crazy slow flange: left and right sweep in opposite directions ----
            flPh += params[obFlangeRate] * (1.0 + walk[5] * 0.7) / fs_; if (flPh > 1e6) flPh -= 1e6;
            float f[2];
            for (int c = 0; c < 2; ++c) {
                const double lfo = std::sin(2 * kPi * (flPh + (c ? 0.5 : 0.0)));
                const double dms = std::max(0.08, 2.2 * std::pow(2.0, 2.6 * lfo));
                const float w = fl[c].read(dms * 0.001 * fs_);
                fl[c].push(y[c] + std::tanh(flFb[c] * 0.72f));
                flFb[c] = flLP[c].process(flHP[c].process(w));
                f[c] = y[c] * (1.f - 0.5f * flAmt) + flFb[c] * 0.5f * flAmt * (c ? -1.f : 1.f) * 1.2f;
            }

            bufF[0][i] = f[0]; bufF[1][i] = f[1];
            bufS[0][i] = f[0] * send * verbAmt; bufS[1][i] = f[1] * send * verbAmt;
        }

        // ---- two different rooms, lows and highs kept out ----
        verbL->process(bufS[0], bufS[0], bufRL[0], bufRL[1], n);
        verbR->process(bufS[1], bufS[1], bufRR[0], bufRR[1], n);
        const float bal = 0.5f + walk[6] * 0.4f;                 // chaos tips the rooms back and forth
        for (uint32_t i = 0; i < n; ++i) {
            const float wl = bufF[0][i] + (bufRL[0][i] * 0.96f + bufRR[1][i] * 0.04f) * 1.6f * (1.5f - bal);
            const float wr = bufF[1][i] + (bufRR[0][i] * 0.96f + bufRL[1][i] * 0.04f) * 1.6f * (0.5f + bal);
            float oL = inL[i] * gDry + wl * gWet, oR = inR[i] * gDry + wr * gWet;
            if (mono) { const float mo = 0.5f * (oL + oR); oL = oR = mo; }
            oL = std::max(-4.f, std::min(4.f, oL)); oR = std::max(-4.f, std::min(4.f, oR));
            outL[i] = oL; outR[i] = oR;
            pk = std::max(pk, std::max(std::fabs(oL), std::fabs(oR)));
        }
        outLvl = std::max(-60.f, gainToDb(pk));
    }

    double fs_ = 48000.0, ph = 0.0, flPh = 0.0, vPh[4] = {};
    bool dirty = true;
    FracLine dbl, itd[2], fl[2];
    Biquad shadow[2], b1k[2], b4k[2], b11k[2], air[2], flHP[2], flLP[2];
    float flFb[2] = {}, pan = 0.f, rear = 0.f, near_ = 1.f;
    double itdL = 0.0, itdR = 0.0;
    float walk[8] = {}, walkT[8] = {}, wx = 0.f, wy = 1.f, wtx = 0.f, wty = 1.f;
    uint32_t ctr = 0, seed = 0x0c4a2717u;
    ReverbEngine* verbL;
    ReverbEngine* verbR;

    float rnd() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.f; }
    template <class F> static void keep(Biquad& b, F design) { const double z1 = b.z1, z2 = b.z2; design(b); b.z1 = z1; b.z2 = z2; }

    void update() {
        dirty = false;
        for (int c = 0; c < 2; ++c) {
            keep(flHP[c], [&](Biquad& b) { b.highpass(fs_, params[obLowCut], kSqrtHalf); });
            keep(flLP[c], [&](Biquad& b) { b.lowpass(fs_, std::min((double)params[obHighCut], fs_ * 0.45), kSqrtHalf); });
        }
        // two different spaces: Skew pulls them apart in size, decay and pre-delay
        const float amt = params[obReverb] * 0.01f, skew = params[obSkew] * 0.01f;
        const float baseDecay = 0.6f + 4.4f * amt;
        ReverbEngine* v[2] = { verbL, verbR };
        for (int s = 0; s < 2; ++s) {
            const float k = s ? 1.f + 0.7f * skew : 1.f - 0.55f * skew;
            v[s]->setParam(rvMix, 100.f);
            v[s]->setParam(rvDecay, std::max(0.3f, std::min(18.f, baseDecay * k)));
            v[s]->setParam(rvSize, std::max(10.f, std::min(100.f, 55.f * k)));
            v[s]->setParam(rvPreDelay, s ? 15.f + 60.f * skew : 12.f);
            v[s]->setParam(rvLowCut, std::min(1000.f, params[obLowCut]));
            v[s]->setParam(rvDamping, params[obHighCut]);
            v[s]->setParam(rvEarly, s ? 20.f : 45.f);
            v[s]->setParam(rvMod, 40.f + 40.f * skew);
            v[s]->setParam(rvWidth, 60.f);
        }
    }
};

} // namespace afx
