// Mid Verb - DPF plugin wrapper
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "MidVerbDSP.hpp"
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

class PluginMidVerb : public Plugin
{
public:
    PluginMidVerb()
        : Plugin(kMidVerbParamCount + 1, 0, 0)
    {
        engine.setSampleRate(getSampleRate());
        glide.init(kMidVerbParamCount);
        for (uint32_t i = 0; i < kMidVerbParamCount; ++i) {
            const MidVerbParamInfo in = getMidVerbParamInfo(i);
            glide.set(i, in.def);
            glide.setKind(i, in.output ? afx::ParamGlide::kJump : in.log ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 0);
    }

protected:
    const char* getLabel() const override       { return "MidVerb"; }
    const char* getDescription() const override { return "A simple reverb that rolls off the lows and highs and lives in the middle."; }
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
        if (index == kMidVerbParamCount) { p.initDesignation(kParameterDesignationBypass); return; }
        const MidVerbParamInfo info = getMidVerbParamInfo(index);
        p.name = info.name; p.symbol = info.symbol; p.unit = info.unit;
        p.ranges.min = info.min; p.ranges.max = info.max; p.ranges.def = info.def;
        p.hints = info.output ? kParameterIsOutput : (kParameterIsAutomatable | (info.log ? kParameterIsLogarithmic : 0));
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index == mvWetLevel) return engine.meterWet;
        if (index == kMidVerbParamCount) return bypass.isOn() ? 1.f : 0.f;
        return index < kMidVerbParamCount ? glide.value(index) : 0.f;
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kMidVerbParamCount) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override { glide.snap(); for (uint32_t i = 0; i < kMidVerbParamCount; ++i) engine.setParam(i, glide.value(i)); engine.reset(); bypass.reset(); }
    void sampleRateChanged(double newSampleRate) override { engine.setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        afx::MidVerbEngine* e = &engine;
        afx::runChunked(frames, getSampleRate(), glide, bypass, [e](uint32_t i, float v) { e->setParam(i, v); },
            inputs, 2, outputs, 2, [e](const float** in, float** out, uint32_t n) { e->process(in[0], in[1], out[0], out[1], n); });
        AFX_FTZ_OFF();
    }

private:
    afx::MidVerbEngine engine;
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginMidVerb)
};

Plugin* createPlugin() { return new PluginMidVerb(); }

END_NAMESPACE_DISTRHO
