// Room EQ - DPF plugin wrapper
#include "DistrhoPlugin.hpp"
#include "RoomEqDSP.hpp"
#include "MicCal.hpp"
#include "MicCapture.hpp"
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
# include <xmmintrin.h>
# define AFX_FTZ_ON() const unsigned int afxOldCsr = _mm_getcsr(); _mm_setcsr(afxOldCsr | 0x8040)
# define AFX_FTZ_OFF() _mm_setcsr(afxOldCsr)
#else
# define AFX_FTZ_ON()
# define AFX_FTZ_OFF()
#endif

START_NAMESPACE_DISTRHO

class PluginRoomEQ : public Plugin
{
public:
    PluginRoomEQ()
        : Plugin(kRoomParamCount, 0, 2)   // states: mic calibration, mic device
    {
        engine.setSampleRate(getSampleRate());
    }

protected:
    const char* getLabel() const override       { return "RoomEQ"; }
    const char* getDescription() const override { return "Measures your speakers with pink noise and a mic on the sidechain, then flattens them with a 32-band EQ."; }
    const char* getMaker() const override       { return "StreamingIdiot"; }
    const char* getHomePage() const override    { return "https://streamingidiot.com"; }
    const char* getLicense() const override     { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override        { return d_version(1, 0, 0); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override
    {
        if (input && index >= 2) {
            port.hints   = kAudioPortIsSidechain;
            port.groupId = kPortGroupStereo;
            port.name    = index == 2 ? "Mic Left" : "Mic Right";
            port.symbol  = index == 2 ? "mic_l" : "mic_r";
            return;
        }
        port.groupId = kPortGroupStereo;
        Plugin::initAudioPort(input, index, port);
    }

    void initParameter(uint32_t index, Parameter& p) override
    {
        const RoomParamInfo info = getRoomParamInfo(index);
        p.name   = info.name;
        p.symbol = info.symbol;
        p.unit   = info.unit;
        p.ranges.min = info.min;
        p.ranges.max = info.max;
        p.ranges.def = info.def;
        if (info.output)      p.hints = kParameterIsOutput | (info.integer ? kParameterIsInteger : 0);
        else if (info.toggle) p.hints = kParameterIsAutomatable | kParameterIsBoolean;
        else                  p.hints = kParameterIsAutomatable | (info.integer ? kParameterIsInteger : 0);
        // measuring is not something to automate by accident
        if (index == rMeasure) p.hints = kParameterIsBoolean;
    }

    void initState(uint32_t index, State& state) override
    {
        state.key = index == 0 ? "mic_cal" : "mic_device";
        state.defaultValue = "";   // no calibration / use the DAW sidechain
        state.label = index == 0 ? "Mic calibration" : "Mic device";
        state.hints = 0;           // saved with the project, shared with the UI
    }

    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, "mic_device") == 0) {
            micDevice = value ? value : "";
            if (micDevice.empty()) mic.close();
            else mic.open(micDevice, getSampleRate());
            return;
        }
        if (std::strcmp(key, "mic_cal") != 0) return;
        std::string name; float v[kRoomBands];
        if (miccal::decode(value, name, v)) engine.setMicCal(v);
        else engine.setMicCal(nullptr);
    }

    float getParameterValue(uint32_t index) const override
    {
        if (index >= (uint32_t)rMeasuredBase && index < (uint32_t)kRoomParamCount)
            return engine.measured[index - rMeasuredBase];
        switch (index) {
        case rStatus:   return (float)engine.status;
        case rProgress: return engine.progress;
        case rMicLevel: return engine.micLevelDb;
        case rDevStatus: return micDevice.empty() ? 0.f : (float)mic.status();
        default: return index < kRoomParamCount ? engine.params[index] : 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        engine.setParam(index, value);
    }

    void activate() override
    {
        engine.reset();
        micBuf.assign(std::max<uint32_t>(getBufferSize(), 4096u), 0.f);
    }

    void sampleRateChanged(double newSampleRate) override
    {
        engine.setSampleRate(newSampleRate);
        if (!micDevice.empty()) mic.open(micDevice, newSampleRate);   // reopen at the new rate
    }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        if (!micDevice.empty() && mic.status() == MicCapture::kRunning && !micBuf.empty()) {
            // mic comes straight from the chosen device, in chunks the size of our buffer
            uint32_t done = 0;
            while (done < frames) {
                const uint32_t n = std::min<uint32_t>(frames - done, (uint32_t)micBuf.size());
                mic.read(micBuf.data(), n);
                const float* in[2]  = { inputs[0] + done, inputs[1] + done };
                float*       out[2] = { outputs[0] + done, outputs[1] + done };
                engine.process(in[0], in[1], micBuf.data(), nullptr, out[0], out[1], n);
                done += n;
            }
        } else {
            engine.process(inputs[0], inputs[1], inputs[2], inputs[3], outputs[0], outputs[1], frames);
        }
        AFX_FTZ_OFF();
    }

private:
    afx::RoomEqEngine engine;
    MicCapture mic;
    std::string micDevice;
    std::vector<float> micBuf;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginRoomEQ)
};

Plugin* createPlugin()
{
    return new PluginRoomEQ();
}

END_NAMESPACE_DISTRHO
