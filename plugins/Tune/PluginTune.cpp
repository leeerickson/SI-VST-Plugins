// SI Tune - plugin. Inputs 1-2: the vocal. Inputs 3-4 (sidechain): a music track to take chords
// and the key from (or an SI Chord Sender, chosen in "Chords From"). MIDI in: notes to tune to.
#include "DistrhoPlugin.hpp"
#include "Version.hpp"
#include "PluginExtras.hpp"
#include "TuneDSP.hpp"
#include "ChordBus.hpp"

#if defined(__SSE__) || defined(_M_X64) || defined(__x86_64__)
# include <xmmintrin.h>
# define AFX_FTZ_ON() const unsigned int afxOldCsr = _mm_getcsr(); _mm_setcsr(afxOldCsr | 0x8040)
# define AFX_FTZ_OFF() _mm_setcsr(afxOldCsr)
#else
# define AFX_FTZ_ON()
# define AFX_FTZ_OFF()
#endif

START_NAMESPACE_DISTRHO

using namespace afx::tune;

class PluginTune : public Plugin
{
public:
    enum { kBypass = kTuneCount };

    PluginTune() : Plugin(kTuneCount + 1, 0, 0)
    {
        engine.setSampleRate(getSampleRate());
        glide.init(kTuneCount);
        for (uint32_t i = 0; i < kTuneCount; ++i) {
            const FxParam& in = info(i);
            glide.set(i, in.def);
            const bool jump = (in.flags & (fxOut | fxInt | fxBool)) != 0;
            glide.setKind(i, jump ? afx::ParamGlide::kJump : (in.flags & fxLog) ? afx::ParamGlide::kLog : afx::ParamGlide::kLinear, in.min, in.max);
        }
        bypass.init(2, 192000 / 10 + 64);
        lastLatency = engine.latency();
        setLatency(lastLatency); bypass.setLatency(lastLatency);
    }

protected:
    const char* getLabel() const override       { return "SITune"; }
    const char* getDescription() const override { return "Pitch correction for vocals: to a key and scale, to MIDI notes, or to the chords of a music track."; }
    const char* getMaker() const override       { return "StreamingIdiot"; }
    const char* getHomePage() const override    { return "https://streamingidiot.com"; }
    const char* getLicense() const override     { return "GPL-3.0-or-later"; }
    uint32_t getVersion() const override        { return d_version(SI_VERSION_MAJOR, SI_VERSION_MINOR, SI_VERSION_PATCH); }

    void initAudioPort(bool input, uint32_t index, AudioPort& port) override
    {
        port.groupId = kPortGroupStereo;
        if (input && index >= 2) {
            port.hints = kAudioPortIsSidechain;
            port.name = index == 2 ? "Music Track L" : "Music Track R";
            port.symbol = index == 2 ? "music_l" : "music_r";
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
        return index < kTuneCount ? glide.value(index) : 0.f;
    }
    void setParameterValue(uint32_t index, float value) override
    {
        if (index == kBypass) { bypass.setOn(value > 0.5f); return; }
        glide.set(index, value);
    }
    void activate() override
    {
        glide.snap();
        for (uint32_t i = 0; i < kTuneCount; ++i) engine.setParam(i, glide.value(i));
        engine.reset(); bypass.reset();
    }
    void sampleRateChanged(double sr) override
    {
        engine.setSampleRate(sr);
        lastLatency = engine.latency(); setLatency(lastLatency); bypass.setLatency(lastLatency);
    }

    void run(const float** inputs, float** outputs, uint32_t frames, const MidiEvent* midi, uint32_t midiCount) override
    {
        const uint32_t lat = engine.latency();
        if (lat != lastLatency) { lastLatency = lat; setLatency(lat); bypass.setLatency(lat); }
        AFX_FTZ_ON();
        const double fs = getSampleRate();
        uint32_t mi = 0;
        const float* ip[4]; float* op[2];
        for (uint32_t off = 0; off < frames; ) {
            const uint32_t n = std::min<uint32_t>(32, frames - off);
            // MIDI for this chunk
            for (; mi < midiCount && midi[mi].frame < off + n; ++mi) {
                const MidiEvent& ev = midi[mi];
                const uint8_t* d = ev.size > MidiEvent::kDataSize ? ev.dataExt : ev.data;
                if (ev.size < 2) continue;
                const uint8_t st = d[0] & 0xF0;
                if (st == 0x90 && ev.size >= 3) engine.midiNote(d[2] > 0, d[1]);
                else if (st == 0x80) engine.midiNote(false, d[1]);
                else if (st == 0xB0 && ev.size >= 3 && (d[1] == 123 || d[1] == 120)) engine.midiAllOff();
            }
            afx::tune::TuneEngine* e = &engine;
            glide.step(n, fs, [e](uint32_t i, float v) { e->setParam(i, v); });
            for (int c = 0; c < 4; ++c) ip[c] = inputs[c] + off;
            for (int c = 0; c < 2; ++c) op[c] = outputs[c] + off;
            bypass.capture(ip, n);
            // copy the inputs: hosts may process in place
            float l[32], r[32], sl[32], sr[32];
            std::memcpy(l, ip[0], n * sizeof(float)); std::memcpy(r, ip[1], n * sizeof(float));
            // the chords come from the sidechain, or from the SI Chord Sender chosen in "Chords From"
            const int listen = (int)std::lround(glide.value(tMusic)) - 1;
            const bool wantMusic = (int)std::lround(glide.value(tFollow)) == fChords || (int)std::lround(glide.value(tKey)) == 0;
            if (!wantMusic) {   // nothing needs the music: don't spend time listening
                engine.setMusicState(0);
                engine.process(l, r, nullptr, nullptr, op[0], op[1], n);
                bypass.mix(op, n, fs);
                off += n;
                continue;
            }
            if (listen >= 0) {
                const afx::bus::Reader::Status st = reader.read(listen, sl, n);
                std::memcpy(sr, sl, n * sizeof(float));
                engine.setMusicState(st == afx::bus::Reader::kLive ? 1 : 2);
            } else {
                std::memcpy(sl, ip[2], n * sizeof(float)); std::memcpy(sr, ip[3], n * sizeof(float));
                engine.setMusicState(0);
            }
            engine.process(l, r, sl, sr, op[0], op[1], n);
            bypass.mix(op, n, fs);
            off += n;
        }
        AFX_FTZ_OFF();
    }

private:
    afx::tune::TuneEngine engine;
    afx::ParamGlide glide;
    afx::SoftBypass bypass;
    afx::bus::Reader reader;
    uint32_t lastLatency = 0;
    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginTune)
};

Plugin* createPlugin() { return new PluginTune(); }

END_NAMESPACE_DISTRHO
