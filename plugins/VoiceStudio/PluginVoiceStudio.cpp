// Voice Studio - DPF plugin wrapper
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "VoiceStudioDSP.hpp"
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

class PluginVoiceStudio : public Plugin
{
public:
    PluginVoiceStudio()
        : Plugin(kVoiceParamCount + 1, 0, 0)
    {
        engine.setSampleRate(getSampleRate());
        setLatency(afx::VoiceStudioEngine::kLatency);
        glide.init(kVoiceParamCount);
        for (uint32_t i = 0; i < kVoiceParamCount; ++i) {
            const VoiceParamInfo in = getVoiceParamInfo(i);
            glide.set(i, in.def);
            glide.setKind(i, in.output ? afx::ParamGlide::kJump : in.log ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 4096); bypass.setLatency(afx::VoiceStudioEngine::kLatency);
    }

protected:
    const char* getLabel() const override       { return "VoiceStudio"; }
    const char* getDescription() const override { return "A complete vocal chain: noise removal, de-ess, compression, warmth, tone, width, depth and reverb."; }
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
        if (index == kVoiceParamCount) { p.initDesignation(kParameterDesignationBypass); return; }
        const VoiceParamInfo info = getVoiceParamInfo(index);
        p.name = info.name; p.symbol = info.symbol; p.unit = info.unit;
        p.ranges.min = info.min; p.ranges.max = info.max; p.ranges.def = info.def;
        p.hints = info.output ? kParameterIsOutput : (kParameterIsAutomatable | (info.log ? kParameterIsLogarithmic : 0));
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index) {
        case vNoiseRed: return engine.mNoiseRed;
        case vVoice:    return engine.mVoice;
        case vCompGR:   return engine.mCompGR;
        case vDeessGR:  return engine.mDeessGR;
        case vPopGR:    return engine.mPopGR;
        case vInLvl:    return engine.mIn;
        case vOutLvl:   return engine.mOut;
        case vClicks:   return engine.mClicks;
        case vBreathGR: return engine.mBreathGR;
        case vRideGain: return engine.mRideGain;
        }
        if (index == kVoiceParamCount) return bypass.isOn() ? 1.f : 0.f;
        if (index >= kVoiceParamCount) return 0.f;
        return getVoiceParamInfo(index).output ? engine.params[index] : glide.value(index);
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kVoiceParamCount) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override { glide.snap(); for (uint32_t i = 0; i < kVoiceParamCount; ++i) engine.setParam(i, glide.value(i)); engine.reset(); bypass.reset(); }
    void sampleRateChanged(double newSampleRate) override { engine.setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        afx::VoiceStudioEngine* e = &engine;
        afx::runChunked(frames, getSampleRate(), glide, bypass, [e](uint32_t i, float v) { e->setParam(i, v); },
            inputs, 2, outputs, 2, [e](const float** in, float** out, uint32_t n) { e->process(in[0], in[1], out[0], out[1], n); });
        AFX_FTZ_OFF();
    }

private:
    afx::VoiceStudioEngine engine;
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginVoiceStudio)
};

Plugin* createPlugin() { return new PluginVoiceStudio(); }

END_NAMESPACE_DISTRHO
