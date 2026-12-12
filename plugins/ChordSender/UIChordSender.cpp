// SI Chord Sender - screen: the name it sends as (dropdown), whether SI Harmony is listening, and
// the chord and key it hears on this track.
#include "DistrhoUI.hpp"
#include "ChordSenderParams.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"

START_NAMESPACE_DISTRHO

using namespace afx::cs;

static const char* const kNoteNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char* const kQual[] = { "", "m", "7", "m7", "dim" };
static constexpr float kSX = 24, kSY = 80, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 276;

static std::vector<Preset> names() {
    static const char* const about[afx::bus::kLabels] = {
        "the song's music track", "everything but the vocals", "a piano part", "keyboards", "an acoustic guitar", "an electric guitar",
        "the bass line", "a string section", "pads", "a synth part", "an organ", "the whole band", "any track", "any track", "any track", "any track",
        "your mic, for SI Talkover", "the host's mic", "a guest's mic", "any voice" };
    std::vector<Preset> v;
    for (int i = 0; i < afx::bus::kLabels; ++i) v.push_back({ afx::bus::kLabelNames[i], about[i], { { csName, (float)i } } });
    return v;
}

class UIChordSender : public FxUIBase
{
public:
    UIChordSender()
        : FxUIBase(kCsCount, &info, Color(255, 153, 204), Color(255, 226, 241), "SI", "CHORD SENDER", kGlyphSender)
    {
        presets(names(), 300, 316);
        menu.label = "Send as"; menu.nameX = 78.f;
        finish();
    }

protected:
    int root = -1, qual = 0, key = -1, status = 0;
    float level = -90.f;

    void onMeter(uint32_t p, float v) override {
        if (p == oRoot) root = (int)std::lround(v);
        else if (p == oQual) qual = (int)std::lround(v);
        else if (p == oKey) key = (int)std::lround(v);
        else if (p == oLevel) level = v;
        else if (p == oStatus) status = (int)std::lround(v);
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        const int nm = std::max(0, std::min(afx::bus::kLabels - 1, (int)std::lround(vals[csName])));
        char b[96];
        // status
        const Color live = status == 2 ? Color(120, 230, 160) : status == 1 ? Color(255, 200, 110) : Color(255, 120, 120);
        beginPath(); circle(kSX + 32, kSY + 34, 6); fillColor(live); fill();
        beginPath(); circle(kSX + 32, kSY + 34, 11); fillColor(withAlpha(live, 0.18f)); fill();
        const bool voiceName = nm >= afx::bus::kMic;
        const char* who = voiceName ? "SI Talkover" : "SI Harmony";
        if (status == 2) std::snprintf(b, sizeof b, "%s is listening to \"%s\"", who, afx::bus::kLabelNames[nm]);
        else if (status == 1) std::snprintf(b, sizeof b, "Sending as \"%s\": no %s listening yet", afx::bus::kLabelNames[nm], who);
        else std::snprintf(b, sizeof b, "Can't share audio on this computer");
        Surface::text(*this, kSX + 52, kSY + 34, b, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        // what it hears
        Surface::text(*this, kSX + 28, kSY + 82, "Chord", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (root >= 0 && level > -60.f) std::snprintf(b, sizeof b, "%s%s", kNoteNames[root % 12], kQual[qual < 0 || qual > 4 ? 0 : qual]);
        else std::snprintf(b, sizeof b, "-");
        Surface::text(*this, kSX + 28, kSY + 128, b, 48, T.accent, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kSX + 250, kSY + 82, "Key", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (key >= 0) std::snprintf(b, sizeof b, "%s %s", kNoteNames[key % 12], key >= 12 ? "minor" : "major");
        else std::snprintf(b, sizeof b, "listening...");
        Surface::text(*this, kSX + 250, kSY + 118, b, 24, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        // level
        const float mx = kSX + 28, my = kSY + 176, mw = kSW - 56, mh = 10;
        Surface::inset(*this, mx, my, mw, mh, 5, T.wellDeep);
        const float f = std::fmax(0.f, std::fmin(1.f, (level + 60.f) / 60.f));
        if (f > 0) { beginPath(); roundedRect(mx, my, mw * f, mh, 5); fillColor(withAlpha(T.accent, 0.85f)); fill(); }
        Surface::text(*this, mx, my + 26, "Track level", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        // how to use it
        if (voiceName) std::snprintf(b, sizeof b, "In SI Talkover on the music, choose \"%s\" under Voice from. The audio here passes through untouched.", afx::bus::kLabelNames[nm]);
        else std::snprintf(b, sizeof b, "In SI Harmony, choose \"%s\" under Listen to. The audio here passes through untouched.", afx::bus::kLabelNames[nm]);
        Surface::text(*this, kSX + 28, kSY + kSH - 30, b, 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::glass(*this, kSX, kSY, kSW, kSH);
    }
};

UI* createUI() { return new UIChordSender(); }

END_NAMESPACE_DISTRHO
