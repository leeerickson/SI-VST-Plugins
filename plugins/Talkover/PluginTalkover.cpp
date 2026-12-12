// SI Talkover - plugin. Put it on the music bed. Inputs 1-2: the music. Inputs 3-4 (sidechain): the
// voice, unless "Voice from" names an SI Chord Sender on the mic track (works in OBS, no routing).
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "PluginExtras.hpp"
#include "TalkoverDSP.hpp"

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
# include <xmmintrin.h>
# define AFX_FTZ_ON() const unsigned int afxOldCsr = _mm_getcsr(); _mm_setcsr(afxOldCsr | 0x8040)
# define AFX_FTZ_OFF() _mm_setcsr(afxOldCsr)
#else
# define AFX_FTZ_ON()
# define AFX_FTZ_OFF()
#endif

START_NAMESPACE_DISTRHO

using namespace afx::talk;

class PluginTalkover : public Plugin
{
public:
    enum { kBypass = kTkCount };

    PluginTalkover() : Plugin(kTkCount + 1, 0, 0)
    {
        engine.setSampleRate(getSampleRate());
        glide.init(kTkCount);
        for (uint32_t i = 0; i < kTkCount; ++i) {
            const FxParam& in = info(i);
            glide.set(i, in.def);
            const bool jump = (in.flags & (fxOut | fxInt | fxBool)) != 0;
            glide.setKind(i, jump ? afx::ParamGlide::kJump : (in.flags & fxLog) ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 48000);
    }

protected:
    const char* getLabel() const override       { return "SITalkover"; }
    const char* getDescription() const override { return "Makes room in the music for a voice: cuts the music only where the voice is talking, just enough to keep every word clear."; }
    const char* getMaker() const override       { return "StreamingIdiot"; }
    const char* getHomePage() const override    { return "https://streamingidiot.com"; }
    const char* getLicense() const override     { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override        { return d_version(SI_VERSION_MAJOR, SI_VERSION_MINOR, SI_VERSION_PATCH); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override
    {
        port.groupId = kPortGroupStereo;
        if (input && index >= 2) {
            port.hints = kAudioPortIsSidechain;
            port.name = index == 2 ? "Voice L" : "Voice R";
            port.symbol = index == 2 ? "voice_l" : "voice_r";
            return;
        }
        Plugin::initAudioPort(input, index, port);
    }

    void initParameter(uint32_t index, Parameter& p) override
    {
        if (index == kBypass) { p.initDesignation(kParameterDesignationBypass); return; }
        const FxParam& in = info(index);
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
        if (info(index).flags & fxOut) return engine.output(index);
        return index < kTkCount ? glide.value(index) : 0.f;
    }
    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kBypass) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override
    {
        glide.snap();
        for (uint32_t i = 0; i < kTkCount; ++i) engine.setParam(i, glide.value(i));
        engine.reset(); bypass.reset();
    }
    void sampleRateChanged(double sr) override { engine.setSampleRate(sr); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        const double fs = getSampleRate();
        const float* ip[4]; float* op[2];
        for (uint32_t off = 0; off < frames; ) {
            const uint32_t n = std::min<uint32_t>(32, frames - off);
            TalkEngine* e = &engine;
            glide.step(n, fs, [e](uint32_t i, float v) { e->setParam(i, v); });
            for (int c = 0; c < 4; ++c) ip[c] = inputs[c] + off;
            for (int c = 0; c < 2; ++c) op[c] = outputs[c] + off;
            bypass.capture(ip, n);
            // copy the inputs: hosts may process in place
            float l[32], r[32], vl[32], vr[32];
            std::memcpy(l, ip[0], n * sizeof(float)); std::memcpy(r, ip[1], n * sizeof(float));
            const int src = (int)std::lround(glide.value(tkSource)) - 1;
            if (src >= 0) {
                const afx::bus::Reader::Status st = reader.read(src, vl, n);
                std::memcpy(vr, vl, n * sizeof(float));
                engine.setListenState(st == afx::bus::Reader::kLive ? 1 : 2);
            } else {
                std::memcpy(vl, ip[2], n * sizeof(float)); std::memcpy(vr, ip[3], n * sizeof(float));
                engine.setListenState(0);
            }
            engine.process(l, r, vl, vr, op[0], op[1], n);
            bypass.mix(op, n, fs);
            off += n;
        }
        AFX_FTZ_OFF();
    }

private:
    TalkEngine engine;
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    afx::bus::Reader reader;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginTalkover)
};

Plugin* createPlugin() { return new PluginTalkover(); }

END_NAMESPACE_DISTRHO
