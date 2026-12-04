// Room EQ - DPF plugin wrapper
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "PluginExtras.hpp"
#include "RoomWorker.hpp"
#include "RoomEqDSP.hpp"
#include "MicCal.hpp"
#include "SelfMeasure.hpp"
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
        : Plugin(kRoomParamCount + 1, 0, 5)   // states: mic calibration, mic device, speaker device, measurements, fitted correction
    {
        engine.setSampleRate(getSampleRate());
        glide.init(kRoomParamCount);
        for (uint32_t i = 0; i < kRoomParamCount; ++i) {
            const RoomParamInfo in = getRoomParamInfo(i);
            glide.set(i, in.def);
            // band gains and amount glide; measuring, test noise and switches act at once
            const bool jump = in.output || in.toggle || in.integer || i == rMeasure || i == rTestNoise || i == rVerify;
            glide.setKind(i, jump ? afx::ParamGlide::kJump : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 0);
        self.setHostParams(engine.params);
        self.setHostEngine(&engine);
        SelfMeasure::registerFor(static_cast<Plugin*>(this), &self);
    }

    ~PluginRoomEQ() override
    {
        SelfMeasure::unregister(static_cast<Plugin*>(this));
    }

protected:
    const char* getLabel() const override       { return "RoomEQ"; }
    const char* getDescription() const override { return "Measures your speakers with pink noise and a mic on the sidechain, then flattens them with a 32-band EQ."; }
    const char* getMaker() const override       { return "StreamingIdiot"; }
    const char* getHomePage() const override    { return "https://streamingidiot.com"; }
    const char* getLicense() const override     { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override        { return d_version(SI_VERSION_MAJOR, SI_VERSION_MINOR, SI_VERSION_PATCH); }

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
        if (index == kRoomParamCount) { p.initDesignation(kParameterDesignationBypass); return; }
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
        if (index == rMeasure || index == rVerify) p.hints = kParameterIsBoolean;
    }

    void initState(uint32_t index, State& state) override
    {
        static const char* keys[5]   = { "mic_cal", "mic_device", "out_device", "room_meas", "room_fit" };
        static const char* labels[5] = { "Mic calibration", "Mic device", "Speaker device", "Room measurements", "Room correction" };
        state.key = keys[index];
        state.defaultValue = "";   // no calibration / DAW sidechain / default speakers
        state.label = labels[index];
        state.hints = 0;           // saved with the project, shared with the UI
    }

    void setState(const char* key, const char* value) override
    {
        if (std::strcmp(key, "mic_device") == 0 || std::strcmp(key, "out_device") == 0) {
            (key[0] == 'm' ? micDevice : outDevice) = value ? value : "";
            self.setDevices(micDevice, outDevice);
            return;
        }
        if (std::strcmp(key, "room_fit") == 0) {
            afx::roomfit::Fit f;
            if (!afx::roomfit::decodeFit(value, f)) f = afx::roomfit::Fit();
            engine.setFit(f); self.setFit(f);
            return;
        }
        if (std::strcmp(key, "mic_cal") != 0) return;
        std::string name; float v[afx::sweep::kGridN];
        if (miccal::decode(value, name, v)) { engine.setMicCal(v); self.setMicCal(v); }
        else { engine.setMicCal(nullptr); self.setMicCal(nullptr); }
    }

    float getParameterValue(uint32_t index) const override
    {
        const bool sm = self.active();
        if (index >= (uint32_t)rMeasuredBase && index < (uint32_t)rDevStatus) {
            const afx::RoomEqEngine* src = sm ? self.results() : &engine;
            return src ? src->raw[index - rMeasuredBase] : 0.f;
        }
        switch (index) {
        case rStatus:   return sm ? (float)self.status() : (float)engine.status;
        case rProgress: return sm ? self.progress() : engine.progress;
        case rMicLevel: return sm ? self.micLevel() : engine.micLevelDb;
        case rDevStatus: return sm ? (float)self.micStatus() : 0.f;
        default:
            if (index == kRoomParamCount) return bypass.isOn() ? 1.f : 0.f;
            return index < kRoomParamCount ? glide.value(index) : 0.0f;
        }
    }

    void setParameterValue(uint32_t index, float value) override
    {
        // with a mic chosen in the plugin, noise and measuring run in SelfMeasure, never through the host
        if (index == kRoomParamCount) { bypass.setOn(value > 0.5f); return; }
        if (self.active() && (index == rMeasure || index == rTestNoise || index == rVerify)) value = 0.f;
        glide.set(index, value);
    }

    void activate() override { glide.snap(); for (uint32_t i = 0; i < kRoomParamCount; ++i) engine.setParam(i, glide.value(i)); engine.reset(); bypass.reset(); }

    void sampleRateChanged(double newSampleRate) override { engine.setSampleRate(newSampleRate); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        AFX_FTZ_ON();
        afx::RoomEqEngine* e = &engine;
        afx::runChunked(frames, getSampleRate(), glide, bypass, [e](uint32_t i, float v) { e->setParam(i, v); },
            inputs, 4, outputs, 2, [e](const float** in, float** out, uint32_t n) { e->process(in[0], in[1], in[2], in[3], out[0], out[1], n); });
        AFX_FTZ_OFF();
    }

private:
    afx::RoomEqEngine engine;
    RoomWorker worker { &engine };   // after engine: analyses finished recordings off the audio thread
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    SelfMeasure self;
    std::string micDevice, outDevice;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginRoomEQ)
};

Plugin* createPlugin()
{
    return new PluginRoomEQ();
}

END_NAMESPACE_DISTRHO
