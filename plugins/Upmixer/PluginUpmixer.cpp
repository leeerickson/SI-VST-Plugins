// Upmixer - DPF plugin wrapper (5.1 in, 5.1 out; only L/R are analysed)
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "UpmixDSP.hpp"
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

static const char* const kChName[6] = { "L", "R", "C", "LFE", "Ls", "Rs" };
static const char* const kChSym[6]  = { "l", "r", "c", "lfe", "ls", "rs" };

class PluginUpmixer : public Plugin
{
public:
    PluginUpmixer()
        : Plugin(kUpmixParamCount + 1, 0, 0)
    {
        engine = new afx::UpmixEngine();
        engine->setSampleRate(getSampleRate());
        setLatency(afx::UpmixEngine::kLatency);
        glide.init(kUpmixParamCount);
        for (uint32_t i = 0; i < kUpmixParamCount; ++i) {
            const UpmixParamInfo in = getUpmixParamInfo(i);
            glide.set(i, in.def);
            glide.setKind(i, (in.output || in.integer || in.boolean) ? afx::ParamGlide::kJump : in.log ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(6, 4096); bypass.setLatency(afx::UpmixEngine::kLatency);
    }
    ~PluginUpmixer() override { delete engine; }

protected:
    const char* getLabel() const override       { return "Upmixer"; }
    const char* getDescription() const override { return "Turns a stereo file on a 5.1 track into surround, inside a room or outdoor space of your choice."; }
    const char* getMaker() const override       { return "StreamingIdiot"; }
    const char* getHomePage() const override    { return "https://streamingidiot.com"; }
    const char* getLicense() const override     { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override        { return d_version(SI_VERSION_MAJOR, SI_VERSION_MINOR, SI_VERSION_PATCH); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override
    {
        Plugin::initAudioPort(input, index, port);
        port.name = String(input ? "In " : "Out ") + kChName[index];
        port.symbol = String(input ? "in_" : "out_") + kChSym[index];
    }

    void initParameter(uint32_t index, Parameter& p) override
    {
        if (index == kUpmixParamCount) { p.initDesignation(kParameterDesignationBypass); return; }
        const UpmixParamInfo info = getUpmixParamInfo(index);
        p.name = info.name; p.symbol = info.symbol; p.unit = info.unit;
        p.ranges.min = info.min; p.ranges.max = info.max; p.ranges.def = info.def;
        if (info.output) { p.hints = kParameterIsOutput; return; }
        p.hints = kParameterIsAutomatable;
        if (info.log) p.hints |= kParameterIsLogarithmic;
        if (info.integer) p.hints |= kParameterIsInteger;
        if (info.boolean) p.hints |= kParameterIsBoolean;
        if (index == umEnv) {
            static ParameterEnumerationValue ev[kEnvCount];
            for (int i = 0; i < kEnvCount; ++i) { ev[i].value = (float)i; ev[i].label = kEnvNames[i]; }
            p.enumValues.count = kEnvCount; p.enumValues.restrictedMode = true; p.enumValues.values = ev; p.enumValues.deleteLater = false;
        }
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index >= umLvlL && index <= umLvlRs) return engine->meter[index - umLvlL];
        if (index == kUpmixParamCount) return bypass.isOn() ? 1.f : 0.f;
        if (index >= kUpmixParamCount) return 0.f;
        return getUpmixParamInfo(index).output ? engine->params[index] : glide.value(index);
    }

    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kUpmixParamCount) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override { glide.snap(); for (uint32_t i = 0; i < kUpmixParamCount; ++i) engine->setParam(i, glide.value(i)); engine->reset(); bypass.reset(); }
    void sampleRateChanged(double newSampleRate) override { engine->setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        afx::UpmixEngine* e = engine;
        afx::runChunked(frames, getSampleRate(), glide, bypass, [e](uint32_t i, float v) { e->setParam(i, v); },
            inputs, 6, outputs, 6, [e](const float** in, float** out, uint32_t n) { e->process(in, out, n); });
        AFX_FTZ_OFF();
    }

private:
    afx::UpmixEngine* engine;   // large (STFT buffers), so it lives on the heap
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginUpmixer)
};

Plugin* createPlugin() { return new PluginUpmixer(); }

END_NAMESPACE_DISTRHO
