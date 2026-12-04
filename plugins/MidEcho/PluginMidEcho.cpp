// Mid Echo - DPF plugin wrapper
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "MidEchoDSP.hpp"
#include "PluginExtras.hpp"

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
# include <xmmintrin.h>
# define AFX_FTZ_ON() const unsigned int afxOldCsr = _mm_getcsr(); _mm_setcsr(afxOldCsr | 0x8040)
# define AFX_FTZ_OFF() _mm_setcsr(afxOldCsr)
#else
# define AFX_FTZ_ON()
# define AFX_FTZ_OFF()
#endif

START_NAMESPACE_DISTRHO

class PluginMidEcho : public Plugin
{
public:
    PluginMidEcho()
        : Plugin(kMidEchoParamCount + 1, 0, 0)
    {
        engine.setSampleRate(getSampleRate());
        glide.init(kMidEchoParamCount);
        for (uint32_t i = 0; i < kMidEchoParamCount; ++i) {
            const MidEchoParamInfo in = getMidEchoParamInfo(i);
            glide.set(i, in.def);
            glide.setKind(i, (in.output || in.integer || in.boolean) ? afx::ParamGlide::kJump : in.log ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 0);
    }

protected:
    const char* getLabel() const override       { return "MidEcho"; }
    const char* getDescription() const override { return "A tempo-synced echo that lives in the middle: lows and highs stay out of the repeats."; }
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
        if (index == kMidEchoParamCount) { p.initDesignation(kParameterDesignationBypass); return; }
        const MidEchoParamInfo info = getMidEchoParamInfo(index);
        p.name = info.name; p.symbol = info.symbol; p.unit = info.unit;
        p.ranges.min = info.min; p.ranges.max = info.max; p.ranges.def = info.def;
        if (info.output) { p.hints = kParameterIsOutput; return; }
        p.hints = kParameterIsAutomatable;
        if (info.log) p.hints |= kParameterIsLogarithmic;
        if (info.integer) p.hints |= kParameterIsInteger;
        if (info.boolean) p.hints |= kParameterIsBoolean;
        if (index == meDivision) {
            static ParameterEnumerationValue ev[kDivCount];
            for (int i = 0; i < kDivCount; ++i) { ev[i].value = (float)i; ev[i].label = kDivNames[i]; }
            p.enumValues.count = kDivCount; p.enumValues.restrictedMode = true; p.enumValues.values = ev; p.enumValues.deleteLater = false;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index == meEchoLevel) return engine.meterEcho;
        if (index == meDuckGR)    return engine.meterDuck;
        if (index == meTempo)     return (float)engine.tempo();
        if (index == kMidEchoParamCount) return bypass.isOn() ? 1.f : 0.f;
        if (index >= kMidEchoParamCount) return 0.f;
        return getMidEchoParamInfo(index).output ? engine.params[index] : glide.value(index);
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kMidEchoParamCount) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override { glide.snap(); for (uint32_t i = 0; i < kMidEchoParamCount; ++i) engine.setParam(i, glide.value(i)); engine.reset(); bypass.reset(); }
    void sampleRateChanged(double newSampleRate) override { engine.setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        const TimePosition& tp = getTimePosition();
        if (tp.bbt.valid) engine.setTempo(tp.bbt.beatsPerMinute);
        AFX_FTZ_ON();
        afx::MidEchoEngine* e = &engine;
        afx::runChunked(frames, getSampleRate(), glide, bypass, [e](uint32_t i, float v) { e->setParam(i, v); },
            inputs, 2, outputs, 2, [e](const float** in, float** out, uint32_t n) { e->process(in[0], in[1], out[0], out[1], n); });
        AFX_FTZ_OFF();
    }

private:
    afx::MidEchoEngine engine;
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginMidEcho)
};

Plugin* createPlugin() { return new PluginMidEcho(); }

END_NAMESPACE_DISTRHO
