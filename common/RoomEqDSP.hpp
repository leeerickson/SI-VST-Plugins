// Room EQ DSP engine
//   Measure: a short silence (background noise), then a log sine sweep on the left
//   speaker, a pause, and a sweep on the right speaker. The mic (sidechain, or a
//   device opened by SelfMeasure) is recorded throughout; analyse() turns the recording
//   into each speaker's response (RoomSweep.hpp). It runs on a worker thread, never the
//   audio thread. "Check result" measures the same way but through the correction.
//   Apply:   per speaker, up to 20 parametric filters, a level trim and an alignment
//            delay (from the fit, RoomFit.hpp), then the 32-band graphic EQ for the
//            user's own adjustments, Strength and Output trim. Surround Wrap (SurroundWrap.hpp)
//            runs first, on the music, so the correction then evens out the speakers it plays through.
#pragma once
#include "DspCommon.hpp"
#include "RoomParams.hpp"
#include "RoomMeasure.hpp"
#include "RoomSweep.hpp"
#include "RoomFit.hpp"
#include "SurroundWrap.hpp"
#include <atomic>
#include <mutex>
#include <vector>

namespace afx {

// Paul Kellet's refined pink-noise filter on a fast xorshift white source (the Test noise)
struct PinkNoise {
    uint32_t s = 0x12345678u;
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    inline float white() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (int32_t)s * (1.0f / 2147483648.0f); }
    inline float next() {
        const float w = white();
        b0 = 0.99886f * b0 + w * 0.0555179f;
        b1 = 0.99332f * b1 + w * 0.0750759f;
        b2 = 0.96900f * b2 + w * 0.1538520f;
        b3 = 0.86650f * b3 + w * 0.3104856f;
        b4 = 0.55000f * b4 + w * 0.5329522f;
        b5 = -0.7616f * b5 - w * 0.0168980f;
        const float p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362f;
        b6 = w * 0.115926f;
        return p * kRmsNorm;   // ~unit RMS
    }
    static constexpr float kRmsNorm = 1.0f / 1.767f; // raw filter output RMS, measured in tests
};

class RoomEqEngine {
public:
    float params[kRoomParamCount] = {};
    std::atomic<int> status { kStatusIdle };
    float progress = 0.f;
    float micLevelDb = -90.f;
    float raw[kRoomBands] = {};   // last measurement at the 32 band centres (both speakers), for hosts

    static constexpr double kEqQ = roommeas::kEqQ;   // the graphic EQ's Q
    static constexpr double kMaxDelayMs = 20.0;

    RoomEqEngine() {
        for (uint32_t i = 0; i < kRoomParamCount; ++i) params[i] = getRoomParamInfo(i).def;
        setSampleRate(48000.0);
    }

    // ---------------------------------------------------------------- settings (any thread for params)
    void setParam(uint32_t i, float v) {
        if (i >= kRoomParamCount) return;
        const float old = params[i];
        params[i] = v;
        if (i < (uint32_t)rMeasure || i == rAmount) eqDirty = true;
        if (i == rAlign && (old > 0.5f) != (v > 0.5f)) chainDirty = true;
        if (i >= (uint32_t)rWrap && i <= (uint32_t)rSeat) setWrap();
        if ((i == rMeasure || i == rVerify) && v > 0.5f && old <= 0.5f) startMeasure(i == rVerify);
        if ((i == rMeasure || i == rVerify) && v <= 0.5f && status == kStatusMeasuring && verifying == (i == rVerify)) cancel();
    }

    // non-real-time: allocates
    void setSampleRate(double fs) {
        fs_ = fs;
        rec.assign(sweep::makeSpec(fs, 15.0, -6.f).totalLen() + 16, 0.f);
        surround.setSampleRate(fs);
        setWrap();
        const size_t dl = (size_t)(kMaxDelayMs * 0.001 * fs) + 4;
        for (Chain& c : chains) for (int ch = 0; ch < 2; ++ch) c.line[ch].assign(dl, 0.f);
        eqDirty = true; chainDirty = true;
        reset();
    }

    // dB the mic reads too hot, on the measurement grid (nullptr = none). Non-real-time.
    void setMicCal(const float* grid) {
        std::lock_guard<std::mutex> l(resMutex);
        for (int i = 0; i < sweep::kGridN; ++i) cal[i] = grid ? grid[i] : 0.f;
    }

    // the fitted correction (non-real-time; picked up by the audio thread and crossfaded in)
    void setFit(const roomfit::Fit& f) {
        std::lock_guard<std::mutex> l(fitMutex);
        stagedFit = f; staged = true;
    }
    roomfit::Fit currentFit() const { std::lock_guard<std::mutex> l(fitMutex); return stagedOrLive(); }

    void reset() {
        for (int k = 0; k < kRoomBands; ++k) { eqL[k].reset(); eqR[k].reset(); }
        for (Chain& c : chains) c.clear();
        surround.reset();
        updateEq();
        sTrim.setTime(fs_, 20.0); sTrim.snap(dbToGain(params[rOutputTrim]));
        sNoise.setTime(fs_, 30.0); sNoise.snap(0.f);
        if (status == kStatusMeasuring) status = kStatusIdle;
        fade = 0;
    }

    // ---------------------------------------------------------------- audio
    // main in/out stereo, sidechain (mic) stereo; sc pointers may be null
    void process(const float* inL, const float* inR, const float* scL, const float* scR,
                 float* outL, float* outR, uint32_t n)
    {
        if (fitMutex.try_lock()) {            // never waits: picks a new fit up on a later block if busy
            if (staged) { liveFit = stagedFit; staged = false; chainDirty = true; }
            fitMutex.unlock();
        }
        if (eqDirty) updateEq();
        if (chainDirty && fade == 0) startChain();
        else if (eqDirty2) { refreshGains(chains[cur]); eqDirty2 = false; }

        const bool measuring = status == kStatusMeasuring;
        const bool testNoise = params[rTestNoise] > 0.5f && !measuring;
        const bool eqOn = params[rEqOn] > 0.5f;
        const float noiseAmp = dbToGain(params[rNoiseLevel]);
        sTrim.target  = dbToGain(params[rOutputTrim]);
        sNoise.target = testNoise ? 1.f : 0.f;
        const float micDecay = (float)std::exp(-1.0 / (fs_ * 0.3));
        const uint32_t total = spec.totalLen();

        for (uint32_t i = 0; i < n; ++i) {
            const float nz = noise.next() * noiseAmp * sNoise.next();
            const float mic = (scL ? scL[i] : 0.f) + (scR ? scR[i] : 0.f);
            micMs = micDecay * micMs + (1 - micDecay) * mic * mic;

            float L, R;
            if (measuring) {
                // left sweep, then right sweep; nothing else plays
                L = R = 0.f;
                if (pos < total) {
                    for (int c = 0; c < 2; ++c) {
                        const uint32_t s0 = spec.segStart(c);
                        if (pos >= s0 && pos < s0 + spec.sweepLen) (c ? R : L) = sweep::sweepSample(spec, pos - s0);
                    }
                    rec[pos] = mic;
                    ++pos;
                }
                if (!verifying) { outL[i] = L; outR[i] = R; continue; }   // raw speakers + room
            } else {
                L = inL[i]; R = inR[i];
                surround.process(L, R);
                L += nz;   // test noise goes through the correction like music
                R += nz;
            }
            if (eqOn || (measuring && verifying)) {
                float l1 = L, r1 = R;
                chains[cur].run(l1, r1);
                if (fade > 0) {   // crossfade from the previous correction
                    float l0 = L, r0 = R;
                    chains[cur ^ 1].run(l0, r0);
                    const float t = 1.f - (float)fade / (float)fadeLen;
                    const float g = 0.5f - 0.5f * std::cos(t * 3.14159265f);
                    l1 = l0 + (l1 - l0) * g; r1 = r0 + (r1 - r0) * g;
                    --fade;
                }
                L = l1; R = r1;
                for (int k = 0; k < kRoomBands; ++k)
                    if (eqActive[k]) { L = eqL[k].process(L); R = eqR[k].process(R); }
            }
            const float t = sTrim.next();
            outL[i] = L * t; outR[i] = R * t;
        }

        micLevelDb = std::max(-90.f, 10.f * std::log10((float)micMs + 1e-12f));
        if (measuring) {
            progress = std::min(1.f, (float)pos / (float)total);
            if (pos >= total) { status = kStatusAnalysing; pending = true; }
        }
    }

    // ---------------------------------------------------------------- analysis (worker thread)
    bool analysisPending() const { return pending.load(); }

    void analyse() {
        if (!pending.exchange(false)) return;
        float c[sweep::kGridN];
        { std::lock_guard<std::mutex> l(resMutex); std::memcpy(c, cal, sizeof(c)); }
        sweep::Result r = sweep::analyse(spec, rec.data(), spec.totalLen(), c);
        r.verify = verifying;
        {
            std::lock_guard<std::mutex> l(resMutex);
            result = r; ++serial;
        }
        if (r.problem == sweep::kOk) {
            // a summary at the 32 band centres, for hosts that show output parameters
            for (int k = 0; k < kRoomBands; ++k) {
                const double f = roomBandFreq(k);
                raw[k] = (float)(0.5 * (sweep::gridAt(r.ch[0].db, f) + sweep::gridAt(r.ch[1].db, f)));
            }
            const double avg = roommeas::refAverage(std::vector<double>(raw, raw + kRoomBands).data());
            for (int k = 0; k < kRoomBands; ++k) raw[k] = (float)std::max(-40.0, std::min(40.0, raw[k] - avg));
        }
        progress = 1.f;
        status = r.problem == sweep::kOk ? kStatusDone : (r.problem == sweep::kClipped ? kStatusTooLoud : kStatusNoMic);
    }

    // newest result; returns its serial number (0 = none yet)
    uint32_t latest(sweep::Result& out) const {
        std::lock_guard<std::mutex> l(resMutex);
        out = result; return serial;
    }
    uint32_t resultSerial() const { std::lock_guard<std::mutex> l(resMutex); return serial; }
    bool measuringVerify() const { return verifying; }

    // the correction as the audio hears it, for tests/preview (dB, one speaker, at f)
    double correctionDb(int ch, double f) const {
        const roomfit::Fit F = currentFit();
        const float amt = params[rAmount] * 0.01f;
        double v = roomfit::fitDb(F, ch, f, amt);
        float g[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k) g[k] = params[rBandBase + k] * amt;
        return v + roommeas::eqResponseDb(g, f, fs_);
    }

private:
    // one complete correction: per-speaker filters, trim and delay
    struct Chain {
        Biquad pk[2][roomfit::kMaxFilters];
        int n[2] = {0, 0};
        float gain[2] = {1, 1};
        uint32_t delay[2] = {0, 0};
        std::vector<float> line[2];
        uint32_t wpos = 0;
        void clear() {
            for (int c = 0; c < 2; ++c) { for (auto& b : pk[c]) b.reset(); std::fill(line[c].begin(), line[c].end(), 0.f); }
        }
        inline void run(float& L, float& R) {
            float* v[2] = { &L, &R };
            const uint32_t sz = (uint32_t)line[0].size();
            for (int c = 0; c < 2; ++c) {
                float x = *v[c];
                if (delay[c] && sz) {
                    line[c][wpos] = x;
                    x = line[c][(wpos + sz - delay[c]) % sz];
                }
                for (int k = 0; k < n[c]; ++k) x = pk[c][k].process(x);
                *v[c] = x * gain[c];
            }
            if (sz) wpos = (wpos + 1) % sz;
        }
    };

    double fs_ = 48000.0;
    PinkNoise noise;
    wrap::SurroundWrap surround;
    void setWrap() {
        surround.set(params[rWrap] * 0.01f, params[rWrapRear] * 0.01f, params[rWrapHeight] * 0.01f, params[rSpkAngle], (int)std::lround(params[rSeat]));
    }
    Biquad eqL[kRoomBands], eqR[kRoomBands];
    bool eqActive[kRoomBands] = {};
    bool eqDirty = true, eqDirty2 = false, chainDirty = true;
    double micMs = 0;
    Smoother sTrim, sNoise;

    // correction chains (double-buffered for crossfades)
    Chain chains[2];
    int cur = 0;
    uint32_t fade = 0, fadeLen = 1;
    mutable std::mutex fitMutex;
    roomfit::Fit stagedFit, liveFit;
    bool staged = false;
    const roomfit::Fit& stagedOrLive() const { return staged ? stagedFit : liveFit; }

    // measurement
    sweep::Spec spec;
    std::vector<float> rec;
    uint32_t pos = 0;
    bool verifying = false;
    std::atomic<bool> pending { false };
    mutable std::mutex resMutex;
    sweep::Result result;
    uint32_t serial = 0;
    float cal[sweep::kGridN] = {};

    void startMeasure(bool verify) {
        if (status == kStatusAnalysing || status == kStatusMeasuring) return;
        spec = sweep::makeSpec(fs_, params[rMeasureTime], params[rNoiseLevel]);
        if (spec.totalLen() > rec.size()) spec = sweep::makeSpec(fs_, 15.0, params[rNoiseLevel]);
        pos = 0;
        verifying = verify;
        progress = 0.f;
        status = kStatusMeasuring;
    }
    void cancel() { status = kStatusIdle; progress = 0.f; }

    void setChain(Chain& c) {
        const float amt = params[rAmount] * 0.01f;
        const bool align = params[rAlign] > 0.5f;
        for (int ch = 0; ch < 2; ++ch) {
            c.n[ch] = liveFit.n[ch];
            c.delay[ch] = align ? (uint32_t)std::lround(std::min<double>(kMaxDelayMs, liveFit.delayMs[ch]) * 0.001 * fs_) : 0;
            if (!c.line[ch].empty()) c.delay[ch] = std::min<uint32_t>(c.delay[ch], (uint32_t)c.line[ch].size() - 1);
        }
        refreshGains(c);
        (void)amt;
    }
    void refreshGains(Chain& c) {
        const float amt = params[rAmount] * 0.01f;
        for (int ch = 0; ch < 2; ++ch) {
            for (int k = 0; k < c.n[ch]; ++k) {
                const roomfit::Peq& p = liveFit.pk[ch][k];
                Biquad t; t.peaking(fs_, p.f, p.q, p.g * amt);
                Biquad& b = c.pk[ch][k];
                b.b0 = t.b0; b.b1 = t.b1; b.b2 = t.b2; b.a1 = t.a1; b.a2 = t.a2;
            }
            c.gain[ch] = dbToGain(liveFit.trimDb[ch] * amt);
        }
    }
    // build the new correction in the spare chain and crossfade to it over 30 ms
    void startChain() {
        chainDirty = false;
        const int nx = cur ^ 1;
        chains[nx].clear();
        setChain(chains[nx]);
        cur = nx;
        fadeLen = (uint32_t)(0.03 * fs_);
        fade = fadeLen;
        eqDirty2 = false;
    }

    void updateEq() {
        eqDirty = false;
        eqDirty2 = true;   // Strength also scales the fitted filters
        const float amt = params[rAmount] * 0.01f;
        for (int k = 0; k < kRoomBands; ++k) {
            const float g = params[rBandBase + k] * amt;
            eqActive[k] = std::fabs(g) >= 0.05f;
            Biquad t; t.peaking(fs_, roomBandFreq(k), kEqQ, g);
            for (Biquad* b : { &eqL[k], &eqR[k] }) { b->b0 = t.b0; b->b1 = t.b1; b->b2 = t.b2; b->a1 = t.a1; b->a2 = t.a2; }
        }
    }
};

} // namespace afx
