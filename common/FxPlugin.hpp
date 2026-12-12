// Generic DPF wrapper for the SI effect plugins. Define before including:
//   FX_ENGINE  engine class (afx::...): kCount, static info(i), params[], setParam(), setSampleRate(),
//              reset(), process(inL, inR, outL, outR, n), output(i) for meter params,
//              optional setTempo(bpm) when FX_WANT_TEMPO is 1, setPlaying(bool) when FX_WANT_TRANSPORT is 1, kLatency when FX_LATENCY is 1
//   FX_LABEL, FX_DESCRIPTION
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "PluginExtras.hpp"

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
# include <xmmintrin.h>
# define AFX_FTZ_ON() const unsigned int afxOldCsr = _mm_getcsr(); _mm_setcsr(afxOldCsr | 0x8040)
# define AFX_FTZ_OFF() _mm_setcsr(afxOldCsr)
#else
# define AFX_FTZ_ON()
# define AFX_FTZ_OFF()
#endif

#ifndef FX_WANT_TEMPO
# define FX_WANT_TEMPO 0
#endif
#ifndef FX_LATENCY
# define FX_LATENCY 0
#endif
// FX_WANT_TRANSPORT 1: the engine has setPlaying(bool), told whether the host's transport is rolling
#ifndef FX_WANT_TRANSPORT
# define FX_WANT_TRANSPORT 0
#endif
// FX_BUS_KEY 1: the engine has keyLabel() (an SI Chord Sender label, -1 for none) and
//   setKey(buf, n, state): the plugin reads that sender off the chord bus for it each chunk
#ifndef FX_BUS_KEY
# define FX_BUS_KEY 0
#endif
#if FX_BUS_KEY
# include "ChordBus.hpp"
#endif
// FX_DYNAMIC_LATENCY 1: the engine has latency() (samples), which can change with its settings
#ifndef FX_DYNAMIC_LATENCY
# define FX_DYNAMIC_LATENCY 0
#endif

START_NAMESPACE_DISTRHO

class FxPlugin : public Plugin
{
public:
    enum { kBypass = FX_ENGINE::kCount };

    FxPlugin()
        : Plugin(FX_ENGINE::kCount + 1, 0, 0)
    {
        engine = new FX_ENGINE();
        engine->setSampleRate(getSampleRate());
        glide.init(FX_ENGINE::kCount);
        for (uint32_t i = 0; i < (uint32_t)FX_ENGINE::kCount; ++i) {
            const FxParam& in = FX_ENGINE::info(i);
            glide.set(i, in.def);
            const bool jump = (in.flags & (fxOut | fxInt | fxBool)) != 0;
            glide.setKind(i, jump ? afx::ParamGlide::kJump : (in.flags & fxLog) ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 48000);
#if FX_LATENCY
        setLatency(FX_ENGINE::kLatency);
        bypass.setLatency(FX_ENGINE::kLatency);
#endif
#if FX_DYNAMIC_LATENCY
        lastLatency = engine->latency();   // tell the host before the first block
        setLatency(lastLatency);
        bypass.setLatency(lastLatency);
#endif
    }
    ~FxPlugin() override { delete engine; }

protected:
    const char* getLabel() const override       { return FX_LABEL; }
    const char* getDescription() const override { return FX_DESCRIPTION; }
    const char* getMaker() const override       { return "StreamingIdiot"; }
    const char* getHomePage() const override    { return "https://streamingidiot.com"; }
    const char* getLicense() const override     { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override        { return d_version(SI_VERSION_MAJOR, SI_VERSION_MINOR, SI_VERSION_PATCH); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override
    {
        port.groupId = kPortGroupStereo;
        Plugin::initAudioPort(input, index, port);
    }

    void initParameter(uint32_t index, Parameter& p) override
    {
        if (index == kBypass) { p.initDesignation(kParameterDesignationBypass); return; }
        const FxParam& in = FX_ENGINE::info(index);
        p.name = in.name; p.symbol = in.symbol; p.unit = in.unit;
        p.ranges.min = in.min; p.ranges.max = in.max; p.ranges.def = in.def;
        if (in.flags & fxOut) { p.hints = kParameterIsOutput; return; }
        p.hints = kParameterIsAutomatable;
        if (in.flags & fxLog)  p.hints |= kParameterIsLogarithmic;
        if (in.flags & fxInt)  p.hints |= kParameterIsInteger;
        if (in.flags & fxBool) p.hints |= kParameterIsBoolean;
        if (in.names && in.nameCount > 0) {
            ParameterEnumerationValue* ev = new ParameterEnumerationValue[in.nameCount];
            for (int i = 0; i < in.nameCount; ++i) { ev[i].value = (float)i; ev[i].label = in.names[i]; }
            p.enumValues.count = (uint8_t)in.nameCount; p.enumValues.restrictedMode = true;
            p.enumValues.values = ev; p.enumValues.deleteLater = true;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index == kBypass) return bypass.isOn() ? 1.f : 0.f;
        if (FX_ENGINE::info(index).flags & fxOut) return engine->output(index);
        return index < (uint32_t)FX_ENGINE::kCount ? glide.value(index) : 0.f;
    }

    // the host's value is the glide target; the engine follows it smoothly in run()
    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kBypass) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override { glide.snap(); for (uint32_t i = 0; i < (uint32_t)FX_ENGINE::kCount; ++i) engine->setParam(i, glide.value(i)); engine->reset(); bypass.reset(); }
    void sampleRateChanged(double sr) override { engine->setSampleRate(sr); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
#if FX_WANT_TEMPO
        const TimePosition& tp = getTimePosition();
        if (tp.bbt.valid) engine->setTempo(tp.bbt.beatsPerMinute);
#endif
#if FX_WANT_TRANSPORT
        engine->setPlaying(getTimePosition().playing);
#endif
#if FX_DYNAMIC_LATENCY
        const uint32_t lat = engine->latency();
        if (lat != lastLatency) { lastLatency = lat; setLatency(lat); bypass.setLatency(lat); }
#endif
        AFX_FTZ_ON();
        FX_ENGINE* e = engine;
        afx::runChunked(frames, getSampleRate(), glide, bypass,
            [e](uint32_t i, float v) { e->setParam(i, v); },
            inputs, 2, outputs, 2,
#if FX_BUS_KEY
            [this, e](const float** in, float** out, uint32_t n) {
                const int lb = e->keyLabel();
                if (lb >= 0) {
                    const afx::bus::Reader::Status st = reader.read(lb, keyBuf, n);
                    e->setKey(keyBuf, n, st == afx::bus::Reader::kLive ? 1 : 2);
                } else e->setKey(nullptr, 0, 0);
                e->process(in[0], in[1], out[0], out[1], n);
            });
#else
            [e](const float** in, float** out, uint32_t n) { e->process(in[0], in[1], out[0], out[1], n); });
#endif
        AFX_FTZ_OFF();
    }

private:
    FX_ENGINE* engine;
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    uint32_t lastLatency = 0;
#if FX_BUS_KEY
    afx::bus::Reader reader;
    float keyBuf[32] = {};
#endif
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxPlugin)
};

Plugin* createPlugin() { return new FxPlugin(); }

END_NAMESPACE_DISTRHO
