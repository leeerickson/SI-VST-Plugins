// SI Chord Sender - put it on any track (music, piano, guitar) and choose a name. SI Harmony can
// then pick that track in "Listen to" and take its chords from it, with no sidechain routing.
// The audio passes through untouched.
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "ChordSenderParams.hpp"
#include "HarmonyDSP.hpp"   // its chord detector, to show what the track is playing

START_NAMESPACE_DISTRHO

using namespace afx::cs;

class PluginChordSender : public Plugin
{
public:
    PluginChordSender() : Plugin(kCsCount, 0, 0)
    {
        detector.setSampleRate(getSampleRate());
        sender.claim(0);
    }

protected:
    const char* getLabel() const override       { return "SIChordSender"; }
    const char* getDescription() const override { return "Shares this track with SI Harmony so it can follow its chords, with no sidechain routing."; }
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
        const FxParam& in = info(index);
        p.name = in.name; p.symbol = in.symbol; p.unit = in.unit;
        p.ranges.min = in.min; p.ranges.max = in.max; p.ranges.def = in.def;
        if (in.flags & fxOut) { p.hints = kParameterIsOutput; return; }
        p.hints = kParameterIsAutomatable | kParameterIsInteger;
        ParameterEnumerationValue* ev = new ParameterEnumerationValue[in.nameCount];
        for (int i = 0; i < in.nameCount; ++i) { ev[i].value = (float)i; ev[i].label = in.names[i]; }
        p.enumValues.count = (uint8_t)in.nameCount; p.enumValues.restrictedMode = true;
        p.enumValues.values = ev; p.enumValues.deleteLater = true;
    }

    float getParameterValue(uint32_t index) const override
    {
        switch (index) {
        case csName: return (float)name;
        case oRoot:  return (float)detector.root;
        case oQual:  return (float)detector.qual;
        case oKey:   return (float)detector.key;
        case oLevel: return level;
        case oStatus: return !sender.claimed() ? 0.f : sender.heard() ? 2.f : 1.f;
        }
        return 0.f;
    }
    void setParameterValue(uint32_t index, float value) override
    {
        if (index == csName) { name = std::max(0, std::min(afx::bus::kLabels - 1, (int)std::lround(value))); sender.claim(name); }
    }
    void activate() override { detector.reset(); sender.claim(name); }
    void sampleRateChanged(double sr) override { detector.setSampleRate(sr); }

    void run(const float** inputs, float** outputs, uint32_t frames) override
    {
        if (!sender.claimed()) sender.claim(name);   // e.g. the bus was full when we started
        const uint32_t rate = (uint32_t)getSampleRate();
        sender.setBlock(frames);
        float pk = 0.f;
        for (uint32_t off = 0; off < frames; ) {
            const uint32_t n = std::min<uint32_t>(256, frames - off);
            float mono[256];
            for (uint32_t i = 0; i < n; ++i) {
                mono[i] = 0.5f * (inputs[0][off + i] + inputs[1][off + i]);
                pk = std::max(pk, std::fabs(mono[i]));
                detector.push(mono[i]);
            }
            sender.write(mono, n, rate);
            // audio passes straight through (hosts may process in place)
            if (outputs[0] != inputs[0]) std::memcpy(outputs[0] + off, inputs[0] + off, n * sizeof(float));
            if (outputs[1] != inputs[1]) std::memcpy(outputs[1] + off, inputs[1] + off, n * sizeof(float));
            off += n;
        }
        const float db = pk > 1e-5f ? 20.f * std::log10(pk) : -90.f;
        level = std::max(db, level - 1.5f);   // simple falling peak meter
    }

private:
    afx::bus::Sender sender;
    afx::harm::ChordDetector detector;
    int name = 0;
    float level = -90.f;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginChordSender)
};

Plugin* createPlugin() { return new PluginChordSender(); }

END_NAMESPACE_DISTRHO
