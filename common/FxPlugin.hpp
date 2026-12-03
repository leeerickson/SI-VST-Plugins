// Generic DPF wrapper for the SI effect plugins. Define before including:
//   FX_ENGINE  engine class (afx::...): kCount, static info(i), params[], setParam(), setSampleRate(),
//              reset(), process(inL, inR, outL, outR, n), output(i) for meter params,
//              optional setTempo(bpm) when FX_WANT_TEMPO is 1, kLatency when FX_LATENCY is 1
//   FX_LABEL, FX_DESCRIPTION
#include "DistrhoPlugin.hpp"
#include "Version.hpp"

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

START_NAMESPACE_DISTRHO

class FxPlugin : public Plugin
{
public:
    FxPlugin()
        : Plugin(FX_ENGINE::kCount, 0, 0)
    {
        engine = new FX_ENGINE();
        engine->setSampleRate(getSampleRate());
#if FX_LATENCY
        setLatency(FX_ENGINE::kLatency);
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
        if (FX_ENGINE::info(index).flags & fxOut) return engine->output(index);
        return index < (uint32_t)FX_ENGINE::kCount ? engine->params[index] : 0.f;
    }

    void setParameterValue(uint32_t index, float value) override { engine->setParam(index, value); }
    void activate() override { engine->reset(); }
    void sampleRateChanged(double sr) override { engine->setSampleRate(sr); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
#if FX_WANT_TEMPO
        const TimePosition& tp = getTimePosition();
        if (tp.bbt.valid) engine->setTempo(tp.bbt.beatsPerMinute);
#endif
        AFX_FTZ_ON();
        engine->process(inputs[0], inputs[1], outputs[0], outputs[1], frames);
        AFX_FTZ_OFF();
    }

private:
    FX_ENGINE* engine;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxPlugin)
};

Plugin* createPlugin() { return new FxPlugin(); }

END_NAMESPACE_DISTRHO
