// Audio Fixer - DPF plugin wrapper
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "AudioFixerDSP.hpp"

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
# include <xmmintrin.h>
# define AFX_FTZ_ON() const unsigned int afxOldCsr = _mm_getcsr(); _mm_setcsr(afxOldCsr | 0x8040)
# define AFX_FTZ_OFF() _mm_setcsr(afxOldCsr)
#else
# define AFX_FTZ_ON()
# define AFX_FTZ_OFF()
#endif

START_NAMESPACE_DISTRHO

class PluginAudioFixer : public Plugin
{
public:
    PluginAudioFixer()
        : Plugin(kParamCount, 0, 0)
    {
        engine.setSampleRate(getSampleRate());
    }

protected:
    const char* getLabel() const override       { return "AudioFixer"; }
    const char* getDescription() const override { return "Multiband compressor, stereo widener and octave up/down harmonic repair."; }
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
        const ParamInfo info = getParamInfo(index);
        p.name   = info.name;
        p.symbol = info.symbol;
        p.unit   = info.unit;
        p.ranges.min = info.min;
        p.ranges.max = info.max;
        p.ranges.def = info.def;
        if (info.output)      p.hints = kParameterIsOutput;
        else if (info.toggle) p.hints = kParameterIsAutomatable | kParameterIsBoolean;
        else                  p.hints = kParameterIsAutomatable | (info.log ? kParameterIsLogarithmic : 0);
        if (isIntegerParam(index)) p.hints |= kParameterIsInteger;
        if (index == pHumFreq) {
            p.enumValues.count = 3; p.enumValues.restrictedMode = true;
            ParameterEnumerationValue* v = new ParameterEnumerationValue[3];
            v[0].value = 0.f; v[0].label = "Off"; v[1].value = 1.f; v[1].label = "50 Hz"; v[2].value = 2.f; v[2].label = "60 Hz";
            p.enumValues.values = v;
        }
        if (index == pLevelTarget) {
            p.enumValues.count = 4; p.enumValues.restrictedMode = true;
            ParameterEnumerationValue* v = new ParameterEnumerationValue[4];
            static const char* lab[4] = { "-14 LUFS", "-16 LUFS", "-18 LUFS", "-23 LUFS" };
            for (int k = 0; k < 4; ++k) { v[k].value = (float)k; v[k].label = lab[k]; }
            p.enumValues.values = v;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index) {
        case pGR1: return engine.meterGR[0];
        case pGR2: return engine.meterGR[1];
        case pGR3: return engine.meterGR[2];
        case pGR4: return engine.meterGR[3];
        case pInLevel:  return engine.meterIn;
        case pOutLevel: return engine.meterOut;
        case pBandLvl1: case pBandLvl2: case pBandLvl3: case pBandLvl4: return engine.meterBand[index - pBandLvl1];
        case pGateGR:    return engine.meterGateGR;
        case pDeessGR:   return engine.meterDeessGR;
        case pRiderGain: return engine.meterRider;
        case pLoudness:  return engine.meterLufs;
        default: return index < kParamCount ? engine.params[index] : 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        engine.setParam(index, value);
    }

    void activate() override { engine.reset(); }

    void sampleRateChanged(double newSampleRate) override { engine.setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        engine.process(inputs[0], inputs[1], outputs[0], outputs[1], frames);
        AFX_FTZ_OFF();
    }

private:
    afx::AudioFixerEngine engine;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginAudioFixer)
};

Plugin* createPlugin()
{
    return new PluginAudioFixer();
}

END_NAMESPACE_DISTRHO
