// SI Harmony - UI. The screen shows what the harmonies are built on (key, chord, where the chords
// come from) and a scrolling pitch roll: the lead in white and each harmony voice in its colour.
// Below it, the stage: the lead singer front and centre, and the harmony singers you drag around
// them (left/right = pan, front/back = distance). Then a strip per voice (part, voice type, level,
// offset), with the synth for each voice underneath (type and mix), and the controls for the whole stack.
#include "DistrhoUI.hpp"
#include "HarmonyDSP.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include "ChordBus.hpp"
#include <chrono>

START_NAMESPACE_DISTRHO

using namespace afx::harm;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 196;
static constexpr float kStageY = 286, kStageH = 222;
static constexpr float kSynthBarY = 520;                       // the Synth switch, above the strips
static constexpr float kStripY = 558, kStripH = 236, kGap = 12;
static constexpr float kSynthRowY = kStripY + 124;              // where each strip's synth half starts
static constexpr float kGlobalY = 842;
static constexpr float kStripW = (kSW - 4 * kGap) / 5.f;
static constexpr int kHist = 240;   // 6 s at 25 ms

static const Color kVoiceCol[kVoices] = {
    Color(255, 196, 92), Color(110, 214, 196), Color(255, 132, 150), Color(150, 160, 255), Color(196, 230, 120)
};

// Genre presets follow how each style is sung: barbershop and gospel put the bass on the chord's
// root and tune pure (Ring) with little vibrato; bluegrass is a close trio; R&B stacks wide.
static std::vector<Preset> harmPresets() {
    return {
        { "Pop Backing (2 parts)",    "a third above, a sixth below",   { {hVoices,2}, {hThickness,20}, {hVerb,30}, {hFocus,40} } },
        { "Three-Part Stack",         "above, below and on top",        { {hVoices,3} } },
        { "Country Third Above",      "one close harmony on top",       { {hVoices,1}, {vp(0,vfPart),pAbove}, {vp(0,vfPan),20}, {hThickness,0}, {hVerb,20}, {hHarmLevel,-5} } },
        { "Bluegrass Trio",           "tenor over, baritone under",     { {hVoices,2}, {vp(0,vfPart),pAbove}, {vp(0,vfType),tTenor}, {vp(1,vfPart),pBelow}, {vp(1,vfType),tBaritone},
                                                                          {vp(0,vfPan),-30}, {vp(1,vfPan),30}, {vp(0,vfDepth),15}, {vp(1,vfDepth),15}, {hTuning,1}, {hVibrato,60}, {hThickness,0}, {hVerb,15} } },
        { "Barbershop Quartet",       "tenor, baritone, bass on root",  { {hVoices,3}, {vp(0,vfPart),pAbove}, {vp(0,vfType),tTenor}, {vp(1,vfPart),pBelow}, {vp(1,vfType),tBaritone},
                                                                          {vp(2,vfPart),pRoot}, {vp(2,vfType),tBass}, {vp(0,vfPan),-40}, {vp(1,vfPan),40}, {vp(2,vfPan),14},
                                                                          {vp(0,vfDepth),20}, {vp(1,vfDepth),20}, {vp(2,vfDepth),50}, {hTuning,1}, {hVibrato,15}, {hThickness,0}, {hVerb,15}, {hFocus,-50} } },
        { "Gospel Choir",             "five parts, pure, wide, huge",   { {hVoices,5}, {hThickness,100}, {hVerb,55}, {hHarmLevel,-3}, {hTuning,1}, {hVibrato,70}, {hFocus,-30},
                                                                          {vp(0,vfDepth),45}, {vp(1,vfDepth),45}, {vp(2,vfDepth),75}, {vp(3,vfDepth),75}, {vp(4,vfDepth),95} } },
        { "Doo-Wop Oohs",             "soft steady chords behind",      { {hVoices,3}, {vp(2,vfPart),pRoot}, {hVibrato,40}, {hThickness,30}, {hVerb,40}, {hRolloff,6000}, {hHarmLevel,-6}, {hFocus,30},
                                                                          {vp(0,vfDepth),50}, {vp(1,vfDepth),50}, {vp(2,vfDepth),60} } },
        { "R&B Stack",                "three wide layered parts",       { {hVoices,3}, {hThickness,50}, {hVibrato,90}, {hVerb,30}, {hFocus,50}, {vp(0,vfPan),-70}, {vp(1,vfPan),70}, {vp(2,vfPan),0} } },
        { "A Cappella Group",         "five voices, pure, no band",     { {hVoices,5}, {hTuning,1}, {hVibrato,40}, {hThickness,20}, {hVerb,35}, {hFocus,-50} } },
        { "Worship Pads",             "a big soft choir far back",      { {hVoices,5}, {hThickness,100}, {hVibrato,30}, {hVerb,70}, {hHarmLevel,-6}, {hRolloff,5500}, {hFocus,60},
                                                                          {vp(0,vfDepth),70}, {vp(1,vfDepth),70}, {vp(2,vfDepth),85}, {vp(3,vfDepth),85}, {vp(4,vfDepth),100} } },
        { "Female Backing Singers",   "soprano and alto parts",         { {hVoices,3}, {vp(0,vfType),tSoprano}, {vp(1,vfType),tAlto}, {vp(2,vfType),tSoprano}, {hThickness,30} } },
        { "Male Backing Singers",     "tenor and baritone parts",       { {hVoices,3}, {vp(0,vfType),tTenor}, {vp(1,vfType),tBaritone}, {vp(2,vfType),tTenor}, {hThickness,30} } },
        { "Octave Down Double",       "a deep voice under the lead",    { {hVoices,1}, {vp(0,vfPart),pOctaveDown}, {vp(0,vfPan),0}, {hThickness,10}, {hHarmLevel,-8} } },
        { "Lead Doubles (wide)",      "two unison doubles, L and R",    { {hVoices,2}, {vp(0,vfPart),pUnison}, {vp(1,vfPart),pUnison}, {vp(0,vfPan),-70}, {vp(1,vfPan),70},
                                                                          {vp(0,vfOffset),70}, {vp(1,vfOffset),85}, {vp(0,vfDepth),10}, {vp(1,vfDepth),10}, {hThickness,0}, {hVerb,10}, {hRolloff,10000}, {hFocus,-60} } },
        // the synth (vocoder) presets: the voices play synths on the chords, shaped by your singing
        { "Vocoder Lead",             "you as a synth, with chords",    { {hSynth,1}, {hVoices,4}, {hLeadLevel,-60}, {hHarmLevel,0}, {hVibrato,0}, {hThickness,0}, {hVerb,25}, {hRolloff,12000},
                                                                          {vp(0,vfPart),pUnison}, {vp(1,vfPart),pAbove}, {vp(2,vfPart),pBelow}, {vp(3,vfPart),pRoot},
                                                                          {vp(0,vfPan),0}, {vp(1,vfPan),-50}, {vp(2,vfPan),50}, {vp(3,vfPan),0}, {vp(0,vfLevel),0}, {vp(3,vfLevel),-4},
                                                                          {vp(0,vfOffset),0}, {vp(1,vfOffset),0}, {vp(2,vfOffset),0}, {vp(3,vfOffset),0},
                                                                          {vp(0,vfDepth),0}, {vp(1,vfDepth),10}, {vp(2,vfDepth),10}, {vp(3,vfDepth),20},
                                                                          {sp(0,sfType),syWarm}, {sp(1,sfType),syWarm}, {sp(2,sfType),syWarm}, {sp(3,sfType),syWarm},
                                                                          {sp(0,sfMix),100}, {sp(1,sfMix),100}, {sp(2,sfMix),100}, {sp(3,sfMix),100} } },
        { "Synth Brass Section",      "bright brass stabs on the chords", { {hSynth,1}, {hVoices,3}, {hVibrato,20}, {hThickness,30}, {hVerb,20}, {hRolloff,14000}, {hFocus,40},
                                                                          {sp(0,sfType),syBrass}, {sp(1,sfType),syBrass}, {sp(2,sfType),syBrass},
                                                                          {sp(0,sfMix),85}, {sp(1,sfMix),85}, {sp(2,sfMix),85} } },
        { "Swirling Synth Pad",       "a wide moving synth behind you", { {hSynth,1}, {hVoices,5}, {hVibrato,0}, {hThickness,40}, {hVerb,50}, {hHarmLevel,-6}, {hRolloff,9000}, {hFocus,50},
                                                                          {sp(0,sfType),sySwirl}, {sp(1,sfType),sySwirl}, {sp(2,sfType),sySwirl}, {sp(3,sfType),sySwirl}, {sp(4,sfType),sySwirl},
                                                                          {sp(0,sfMix),100}, {sp(1,sfMix),100}, {sp(2,sfMix),100}, {sp(3,sfMix),100}, {sp(4,sfMix),100},
                                                                          {vp(0,vfDepth),60}, {vp(1,vfDepth),60}, {vp(2,vfDepth),80}, {vp(3,vfDepth),80}, {vp(4,vfDepth),95} } },
        { "Talkbox Funk",             "a synth talking through your mouth", { {hSynth,1}, {hVoices,3}, {hLeadLevel,-60}, {hVibrato,0}, {hThickness,0}, {hVerb,15}, {hRolloff,14000},
                                                                          {vp(0,vfPart),pUnison}, {vp(0,vfPan),0}, {vp(0,vfOffset),0}, {vp(0,vfLevel),0},
                                                                          {hEngVocoder,0}, {hEngTalkbox,100}, {hMouth,70}, {hDrive,35}, {hChorus,25},
                                                                          {sp(0,sfType),syBrass}, {sp(1,sfType),syWarm}, {sp(2,sfType),syWarm},
                                                                          {sp(0,sfMix),100}, {sp(1,sfMix),100}, {sp(2,sfMix),100} } },
        { "Robot Voice",              "a crunchy machine on your note", { {hSynth,1}, {hVoices,2}, {hLeadLevel,-60}, {hVibrato,0}, {hThickness,0}, {hVerb,10}, {hRolloff,16000},
                                                                          {vp(0,vfPart),pUnison}, {vp(1,vfPart),pOctaveDown}, {vp(0,vfPan),0}, {vp(1,vfPan),0}, {vp(1,vfLevel),-6},
                                                                          {vp(0,vfOffset),0}, {vp(1,vfOffset),0},
                                                                          {hEngVocoder,0}, {hEngRobot,100}, {hCrunch,60}, {hRing,20}, {hRingHz,90},
                                                                          {sp(0,sfMix),100}, {sp(1,sfMix),100} } },
        { "Vowel Choir Pad",          "an 'ooh' synth choir that floats", { {hSynth,1}, {hVoices,5}, {hVibrato,30}, {hThickness,60}, {hVerb,60}, {hHarmLevel,-6}, {hFocus,50},
                                                                          {hEngVocoder,40}, {hEngVowel,100}, {hVowel,4}, {hBreath,40}, {hChorus,40}, {hDelay,20},
                                                                          {sp(0,sfType),sySwirl}, {sp(1,sfType),sySwirl}, {sp(2,sfType),syWarm}, {sp(3,sfType),syWarm}, {sp(4,sfType),syWarm},
                                                                          {sp(0,sfMix),90}, {sp(1,sfMix),90}, {sp(2,sfMix),90}, {sp(3,sfMix),90}, {sp(4,sfMix),90} } },
        { "Glitch Chop",              "chopped synth stabs and echoes", { {hSynth,1}, {hVoices,3}, {hVibrato,0}, {hThickness,0}, {hVerb,20},
                                                                          {hFilter,25}, {hChop,90}, {hChopRate,1}, {hDelay,45}, {hDrive,20},
                                                                          {sp(0,sfType),syBrass}, {sp(1,sfType),sySwirl}, {sp(2,sfType),syBrass},
                                                                          {sp(0,sfMix),100}, {sp(1,sfMix),100}, {sp(2,sfMix),100} } },
        { "Voice + Synth Blend",      "half singers, half synth",       { {hSynth,1}, {hVoices,3}, {hThickness,20}, {hVerb,30}, {hFocus,40},
                                                                          {sp(0,sfMix),50}, {sp(1,sfMix),50}, {sp(2,sfMix),50} } },
        { "Harmonies Only",           "lead muted, for printing a track", { {hVoices,3}, {hLeadLevel,-60}, {hHarmLevel,0} } },
        { "Start Fresh",              "back to defaults",               { } },
    };
}

class UIHarmony : public FxUIBase
{
public:
    UIHarmony()
        : FxUIBase(kHarmCount, &info, Color(255, 153, 204), Color(255, 226, 241), "SI", "HARMONY", kGlyphHarmony)
    {
        for (int v = 0; v < kVoices; ++v) {
            const float x = kSX + v * (kStripW + kGap), cx = x + kStripW * 0.5f;
            knob(vp(v, vfPart),   cx - 69, kStripY + 64, 17, "Part", kVoiceCol[v]);
            knob(vp(v, vfType),   cx - 23, kStripY + 64, 17, "Voice", kVoiceCol[v]);
            knob(vp(v, vfLevel),  cx + 23, kStripY + 64, 15, "Level", T.ink);
            knob(vp(v, vfOffset), cx + 69, kStripY + 64, 15, "Offset", T.ink);
            knob(sp(v, sfType),   cx - 42, kSynthRowY + 48, 17, "Synth", kVoiceCol[v]);
            knob(sp(v, sfMix),    cx + 42, kSynthRowY + 48, 17, "Voice / Synth", T.accent);
        }
        toggle(hSynth, kSX + 4, kSynthBarY + 4, 200, "Synth voices (vocoder)");
        // the Synth page (in place of the stage): engines and effects, a column each
        {
            const float cw = kSW / 10.f, top = kStageY + 86, bot = kStageY + 172;
            auto cx = [&](int i) { return kSX + cw * (i + 0.5f); };
            static const uint32_t eng[4] = { hEngVocoder, hEngTalkbox, hEngRobot, hEngVowel };
            static const char* const en[4] = { "Vocoder", "Talkbox", "Robot", "Vowel" };
            for (int i = 0; i < 4; ++i) knob(eng[i], cx(i), top, 19, en[i], T.accent, 2);
            knob(hFormant, cx(0), bot, 14, "Formant", T.ink, 2).d.unit = "st";
            knob(hMouth,   cx(1), bot, 14, "Mouth", T.ink, 2);
            knob(hCrunch,  cx(2), bot, 14, "Crunch", T.ink, 2);
            knob(hVowel,   cx(3) - 25, bot, 12, "Vowel", T.ink, 2).d.unit = "vowel";
            knob(hBreath,  cx(3) + 25, bot, 12, "Breath", T.ink, 2);
            static const uint32_t fxp[6] = { hDrive, hFilter, hRing, hChop, hChorus, hDelay };
            static const char* const fxn[6] = { "Drive", "Filter", "Ring", "Chop", "Chorus", "Delay" };
            for (int i = 0; i < 6; ++i) {
                Control& k = knob(fxp[i], cx(4 + i), top, 19, fxn[i], T.accent2, 2);
                if (fxp[i] == hFilter) k.d.unit = "lphp";
            }
            knob(hRingHz,   cx(6), bot, 14, "Ring freq", T.ink, 2);
            knob(hChopRate, cx(7), bot, 14, "Chop rate", T.ink, 2);
        }
        static const uint32_t g[12] = { hVoices, hSource, hKeyRoot, hKeyScale, hTuning, hVibrato, hThickness, hFocus, hRolloff, hVerb, hHarmLevel, hLeadLevel };
        static const char* const gl[12] = { "Voices", "Chords from", "Key", "Scale", "Tuning", "Vibrato", "Thickness", "Lead focus", "Soften", "Blend verb", "Harmonies", "Lead" };
        const float step = kSW / 12.f;
        for (int i = 0; i < 12; ++i) {
            const bool big = g[i] == hThickness || g[i] == hFocus;
            Control& k = knob(g[i], kSX + step * (i + 0.5f), kGlobalY, big ? 23 : 19, gl[i], big || i == 0 ? T.accent : T.ink);
            if (g[i] == hVoices) k.d.unit = "int";
            if (g[i] == hFocus) k.d.unit = "focus";
        }
        presets(harmPresets(), 420, 300);
        // where the chords come from, and the key, belong to the session, not to a sound: presets leave them
        keepOutOfPresets(hSource); keepOutOfPresets(hKeyRoot); keepOutOfPresets(hKeyScale); keepOutOfPresets(hListen);
        listen.place(752, 22, 284, 36, 360); listen.alignRight = true; listen.label = "Listen to"; listen.nameX = 84.f;
        finish();
        for (int k = 0; k < kHist; ++k) { hLead[k] = 0; for (int v = 0; v < kVoices; ++v) hVoice[v][k] = 0; }
    }

protected:
    float lead = 0, voice[kVoices] = {};
    int key = -1, root = -1, qual = 0, src = sKey;
    float focusHz = 0, focusDb = 0;
    int listenState = 0;
    // "Listen to": a dropdown of the SI Chord Senders on the bus right now
    PresetMenu listen;
    std::vector<int> listenVals;
    void refreshListen() {
        afx::bus::SenderInfo info[afx::bus::kSlots];
        const int n = afx::bus::list(info, afx::bus::kSlots);
        const int cur = (int)std::lround(vals[hListen]);
        listen.list.clear(); listenVals.clear();
        listen.list.push_back({ "Off", "chords from the sidechain or MIDI", {} }); listenVals.push_back(0);
        bool seen[afx::bus::kLabels] = {};
        for (int pass = 0; pass < 2; ++pass)   // live senders first
            for (int i = 0; i < n; ++i) {
                const int lb = info[i].label;
                if (lb >= afx::bus::kMic || seen[lb] || info[i].alive != (pass == 0)) continue;   // voices are for SI Talkover
                seen[lb] = true;
                listen.list.push_back({ kListenNames[lb + 1], info[i].alive ? "SI Chord Sender, live" : "SI Chord Sender, no audio", {} });
                listenVals.push_back(lb + 1);
            }
        if (cur > 0 && !seen[cur - 1]) { listen.list.push_back({ kListenNames[cur], "not found: add SI Chord Sender", {} }); listenVals.push_back(cur); }
        listen.current = 0;
        for (size_t i = 0; i < listenVals.size(); ++i) if (listenVals[i] == cur) listen.current = (int)i;
    }
    float hLead[kHist] = {}, hVoice[kVoices][kHist] = {};
    int hpos = 0;
    float rollCentre = 57.f;
    std::chrono::steady_clock::time_point leadSeen = std::chrono::steady_clock::now() - std::chrono::seconds(10);
    int lastLeadNote = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

    void onMeter(uint32_t p, float v) override {
        if (p == oLead) { lead = v; if (v > 0) leadSeen = std::chrono::steady_clock::now(); }
        else if (p >= oVoiceNote && p < oVoiceNote + kVoices) voice[p - oVoiceNote] = v;
        else if (p == oKey) key = (int)std::lround(v);
        else if (p == oChordRoot) root = (int)std::lround(v);
        else if (p == oChordQual) qual = (int)std::lround(v);
        else if (p == oSourceUsed) src = (int)std::lround(v);
        else if (p == oFocusFreq) focusHz = v;
        else if (p == oFocusDb) focusDb = v;
        else if (p == oListenState) listenState = (int)std::lround(v);
        const auto now = std::chrono::steady_clock::now();
        if (now - last >= std::chrono::milliseconds(25)) {
            last = now;
            hLead[hpos] = lead;
            // each voice drawn at its note plus the lead's own bend, so it moves with the singer
            const float bend = lead > 0 ? lead - std::round(lead) : 0.f;
            for (int k = 0; k < kVoices; ++k) hVoice[k][hpos] = (lead > 0 && voice[k] > 0) ? voice[k] + bend : 0.f;
            hpos = (hpos + 1) % kHist;
            if (lead > 0) rollCentre += (lead - rollCentre) * 0.02f;
        }
    }

    // ---- the stage: a floor in perspective. depth 0 = front row beside the lead, 100 = back wall
    static constexpr float kFloorFront = kStageY + kStageH - 34, kFloorBack = kStageY + 52;
    static float rowY(float depth) { return kFloorFront - (kFloorFront - kFloorBack) * depth * 0.01f; }
    static float rowHalfW(float depth) { return (kSW * 0.5f - 70) * (1.f - 0.38f * depth * 0.01f); }
    static float rowScale(float depth) { return 1.f - 0.42f * depth * 0.01f; }
    static float stageCx() { return kSX + kSW * 0.5f; }
    void singerPos(int v, float& x, float& y, float& sc) const {
        const float d = vals[vp(v, vfDepth)];
        x = stageCx() + rowHalfW(d) * vals[vp(v, vfPan)] * 0.01f; y = rowY(d); sc = rowScale(d);
    }
    int drag = -1, hover = -1;

    // a singer: shoulders and head, a soft shadow on the floor, a glow in its colour
    void figure(float x, float y, float sc, Color col, const char* tag, bool lead, bool hot) {
        const float s = 34.f * sc * (lead ? 1.2f : 1.f);
        beginPath(); ellipse(x, y + 2, s * 0.85f, s * 0.22f); fillColor(Color(0, 0, 0, 0.45f)); fill();
        beginPath(); circle(x, y - s * 1.0f, s * 1.25f);
        fillPaint(radialGradient(x, y - s * 1.0f, s * 0.2f, s * 1.25f, withAlpha(col, hot ? 0.38f : 0.22f), withAlpha(col, 0.f))); fill();
        // body
        beginPath();
        moveTo(x - s * 0.62f, y); bezierTo(x - s * 0.66f, y - s * 0.75f, x - s * 0.40f, y - s * 1.02f, x, y - s * 1.04f);
        bezierTo(x + s * 0.40f, y - s * 1.02f, x + s * 0.66f, y - s * 0.75f, x + s * 0.62f, y); closePath();
        fillPaint(linearGradient(x, y - s, x, y, col, withAlpha(col, 0.72f))); fill();
        // head
        beginPath(); circle(x, y - s * 1.42f, s * 0.34f); fillColor(col); fill();
        if (lead) {   // a microphone on a stand in front
            beginPath(); moveTo(x + s * 0.30f, y + 2); lineTo(x + s * 0.30f, y - s * 1.20f);
            strokeColor(Color(20, 20, 26, 0.9f)); strokeWidth(2.f); stroke();
            beginPath(); roundedRect(x + s * 0.22f, y - s * 1.38f, s * 0.16f, s * 0.26f, s * 0.08f); fillColor(Color(40, 40, 48)); fill();
        }
        if (hot) { beginPath(); circle(x, y - s * 0.95f, s * 1.18f); strokeColor(withAlpha(col, 0.9f)); strokeWidth(1.5f); stroke(); }
        Surface::text(*this, x, y - s * 0.55f, tag, lead ? 11 : 12, Color(16, 16, 24, 0.9f), true);
    }

    // the switch between the stage and the synth page, top left of that panel
    static constexpr float kTabX = kSX + 12, kTabY = kStageY + 6, kTabW = 190, kTabH = 26;
    void drawSynthPage() {
        const float x0 = kSX, y0 = kStageY, cw = kSW / 10.f;
        Surface::inset(*this, x0, y0, kSW, kStageH, 16, T.wellDeep);
        // the two groups: engines (how the synth takes your voice) and effects (on the whole synth)
        beginPath(); roundedRect(x0 + 8, y0 + 40, cw * 4 - 12, kStageH - 48, 12); fillColor(Color(255, 255, 255, 0.035f)); fill();
        beginPath(); roundedRect(x0 + cw * 4 + 4, y0 + 40, cw * 6 - 12, kStageH - 48, 12); fillColor(Color(255, 255, 255, 0.035f)); fill();
        Surface::text(*this, x0 + 22, y0 + 48, "Engines: how each synth takes your voice (mix them)", 11, T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, x0 + cw * 4 + 18, y0 + 48, "Effects on the synth", 11, T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, x0 + kSW - 18, y0 + 18, "Sound and Voice / Synth mix are set per voice, below", 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::segmented(*this, kTabX, kTabY, kTabW, kTabH, "Stage", "Synth", 1);
    }

    void drawStage() {
        if (surf.page == 2) { drawSynthPage(); return; }
        const float x0 = kSX, y0 = kStageY;
        Surface::inset(*this, x0, y0, kSW, kStageH, 16, T.wellDeep);
        // floor: a trapezoid with boards, lit from the front
        const float cx = stageCx();
        const float fw = rowHalfW(0) + 50, bw = rowHalfW(100) + 30;
        beginPath(); moveTo(cx - fw, kFloorFront + 22); lineTo(cx + fw, kFloorFront + 22); lineTo(cx + bw, kFloorBack - 18); lineTo(cx - bw, kFloorBack - 18); closePath();
        fillPaint(linearGradient(0, kFloorBack - 18, 0, kFloorFront + 22, Color(44, 36, 58), Color(70, 54, 84))); fill();
        for (int k = 1; k < 9; ++k) {   // boards
            const float u = k / 9.f;
            beginPath(); moveTo(cx - fw + 2 * fw * u, kFloorFront + 22); lineTo(cx - bw + 2 * bw * u, kFloorBack - 18);
            strokeColor(Color(0, 0, 0, 0.16f)); strokeWidth(1.f); stroke();
        }
        // a spotlight on the lead
        beginPath(); ellipse(cx, kFloorFront + 2, 120, 28);
        fillPaint(radialGradient(cx, kFloorFront + 2, 10, 120, withAlpha(T.white, 0.16f), withAlpha(T.white, 0.f))); fill();
        Surface::text(*this, x0 + kSW - 18, y0 + 18, "Drag the singers: left and right to place them, back to put them further away", 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::segmented(*this, kTabX, kTabY, kTabW, kTabH, "Stage", "Synth", 0);
        Surface::text(*this, x0 + 30, kFloorFront + 4, "L", 13, T.inkSoft, true);
        Surface::text(*this, x0 + kSW - 30, kFloorFront + 4, "R", 13, T.inkSoft, true);
        // singers, back to front so nearer ones overlap farther ones
        const int nv = (int)std::lround(vals[hVoices]);
        int order[kVoices + 1]; int n = 0;
        for (int v = 0; v < nv; ++v) order[n++] = v;
        order[n++] = -1;   // the lead, at depth 0
        std::sort(order, order + n, [&](int a, int b) {
            const float da = a < 0 ? -1.f : vals[vp(a, vfDepth)], db = b < 0 ? -1.f : vals[vp(b, vfDepth)];
            return da > db;
        });
        char tag[4];
        for (int i = 0; i < n; ++i) {
            const int v = order[i];
            if (v < 0) { figure(cx, kFloorFront + 6, 1.f, T.white, "LEAD", true, false); continue; }
            float x, y, sc; singerPos(v, x, y, sc);
            std::snprintf(tag, sizeof tag, "%d", v + 1);
            figure(x, y, sc, kVoiceCol[v], tag, false, v == drag || v == hover);
            if (v == drag) {
                char b[40]; const float pan = vals[vp(v, vfPan)];
                if (std::fabs(pan) < 2.f) std::snprintf(b, sizeof b, "Centre, %.0f%% back", vals[vp(v, vfDepth)]);
                else std::snprintf(b, sizeof b, "%s %.0f, %.0f%% back", pan < 0 ? "L" : "R", std::fabs(pan), vals[vp(v, vfDepth)]);
                Surface::text(*this, x, y + 14, b, 11, kVoiceCol[v], true);
            }
        }
    }

    int hitSinger(double mx, double my) const {
        const int nv = (int)std::lround(vals[hVoices]);
        int best = -1; float bd = 1e9f;
        for (int v = 0; v < nv; ++v) {
            float x, y, sc; singerPos(v, x, y, sc);
            const float s = 34.f * sc, cy = y - s * 0.95f;
            const float d = (float)((mx - x) * (mx - x) + (my - cy) * (my - cy));
            if (d < (s * 1.25f) * (s * 1.25f) && d < bd) { bd = d; best = v; }
        }
        return best;
    }
    void moveSinger(int v, double mx, double my) {
        const float fy = (float)my;
        float depth = (kFloorFront - fy) / (kFloorFront - kFloorBack) * 100.f;
        depth = std::fmax(0.f, std::fmin(100.f, depth));
        float pan = ((float)mx - stageCx()) / rowHalfW(depth) * 100.f;
        pan = std::fmax(-100.f, std::fmin(100.f, pan));
        setValue(vp(v, vfPan), pan, false);
        setValue(vp(v, vfDepth), depth, false);
    }
    bool bodyPress(double x, double y, uint32_t) override {
        refreshListen();
        const int pick = listen.press(x, y);
        if (pick >= 0 && pick < (int)listenVals.size()) {
            const float v = (float)listenVals[pick];
            vals[hListen] = v; editParameter(hListen, true); setParameterValue(hListen, v); editParameter(hListen, false);
            return true;
        }
        if (pick != -2) return true;
        if (x >= kTabX && x <= kTabX + kTabW && y >= kTabY && y <= kTabY + kTabH) {
            surf.page = x < kTabX + kTabW * 0.5 ? 1 : 2;
            return true;
        }
        if (surf.page != 1) return false;
        const int v = hitSinger(x, y);
        if (v < 0) return false;
        drag = v; dragDy = 0;
        float sx, sy, sc; singerPos(v, sx, sy, sc); dragDy = (float)(sy - y); dragDx = (float)(sx - x);
        editParameter(vp(v, vfPan), true); editParameter(vp(v, vfDepth), true);
        return true;
    }
    bool bodyMotion(double x, double y) override {
        if (listen.motion(x, y)) return true;
        if (drag >= 0) { moveSinger(drag, x + dragDx, y + dragDy); return true; }
        const int h = (surf.page == 1 && y > kStageY && y < kStageY + kStageH) ? hitSinger(x, y) : -1;
        if (h != hover) { hover = h; return true; }
        return false;
    }
    bool bodyRelease() override {
        if (drag < 0) return false;
        editParameter(vp(drag, vfPan), false); editParameter(vp(drag, vfDepth), false);
        drag = -1; return true;
    }
    float dragDx = 0, dragDy = 0;

    static std::string noteName(int m) {
        char b[8]; std::snprintf(b, sizeof b, "%s%d", kKeyNames[pcOf(m)], m / 12 - 1); return b;
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        // ---- what the harmony is built on
        const float lx = kSX + 26;
        char b[48];
        Surface::text(*this, lx, kSY + 30, "Key", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        const int k = key >= 0 ? key : (int)std::lround(vals[hKeyRoot]) + 12 * (int)std::lround(vals[hKeyScale]);
        std::snprintf(b, sizeof b, "%s %s", kKeyNames[k % 12], k >= 12 ? "minor" : "major");
        Surface::text(*this, lx, kSY + 56, b, 24, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, lx, kSY + 92, "Chord", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (root >= 0) std::snprintf(b, sizeof b, "%s%s", kKeyNames[root], kQualNames[qual < 0 || qual > 4 ? 0 : qual]);
        else std::snprintf(b, sizeof b, "from the key");
        Surface::text(*this, lx, kSY + 120, b, root >= 0 ? 30 : 18, root >= 0 ? T.accent : T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        static const char* const using_[] = { "", "Following the MIDI track", "Following the music track", "Using the key only" };
        const int lsn = (int)std::lround(vals[hListen]);
        char how[80];
        std::snprintf(how, sizeof how, "%s", using_[src < 1 || src > 3 ? 3 : src]);
        if (lsn > 0 && listenState == 1 && src == sAudio) std::snprintf(how, sizeof how, "Following %s (SI Chord Sender)", kListenNames[lsn]);
        if (lsn > 0 && listenState == 2)
            Surface::text(*this, lx, kSY + 156, (std::string(kListenNames[lsn]) + " isn't sending: add SI Chord Sender").c_str(), 11, Color(255, 176, 96), true, ALIGN_LEFT | ALIGN_MIDDLE);
        else
            Surface::text(*this, lx, kSY + 156, how, 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        const float fv = vals[hFocus];
        if (std::fabs(fv) >= 2.f) {
            if (fv > 0 && focusDb < -0.3f) std::snprintf(b, sizeof b, "Lead pops: %.1f dB at %.1f kHz", focusDb, focusHz / 1000.f);
            else if (fv > 0) std::snprintf(b, sizeof b, "Lead pops: waiting for the lead");
            else std::snprintf(b, sizeof b, "Blending to the lead's tone (up to %.1f dB)", std::fabs(focusDb));
            Surface::text(*this, lx, kSY + 174, b, 11, T.accent, true, ALIGN_LEFT | ALIGN_MIDDLE);
        } else if (src == sKey && (int)std::lround(vals[hSource]) == sAuto)
            Surface::text(*this, lx, kSY + 174, "Send a music track to the sidechain", 10, withAlpha(T.inkSoft, 0.8f), false, ALIGN_LEFT | ALIGN_MIDDLE);

        // ---- pitch roll
        const float gx = kSX + 270, gy = kSY + 22, gw = kSW - 300, gh = kSH - 44;
        const float span = 30.f, lo = rollCentre - span * 0.55f;
        auto py = [&](float m) { return gy + gh * (1.f - (m - lo) / span); };
        save(); intersectScissor(gx - 40, gy - 2, gw + 44, gh + 4);
        for (int m = (int)std::ceil(lo); m <= (int)(lo + span); ++m) {
            const bool c = pcOf(m) == 0;
            const int km = scaleMask(k % 12, k >= 12);
            if (!c && !(km >> pcOf(m) & 1)) continue;
            beginPath(); moveTo(gx, py((float)m)); lineTo(gx + gw, py((float)m));
            strokeColor(Color(255, 255, 255, c ? 0.12f : 0.04f)); strokeWidth(1.f); stroke();
            if (c) Surface::text(*this, gx - 8, py((float)m), noteName(m).c_str(), 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        auto trace = [&](const float* h, Color col, float wdt) {
            bool pen = false;
            beginPath();
            for (int i = 0; i < kHist; ++i) {
                const float m = h[(hpos + i) % kHist];
                const float x = gx + gw * i / (kHist - 1.f);
                if (m <= 0) { pen = false; continue; }
                if (!pen) { moveTo(x, py(m)); pen = true; } else lineTo(x, py(m));
            }
            strokeColor(withAlpha(col, 0.30f)); strokeWidth(wdt * 3.f); lineJoin(ROUND); lineCap(ROUND); stroke();
            strokeColor(col); strokeWidth(wdt); stroke();
        };
        const int nv = (int)std::lround(vals[hVoices]);
        for (int v = nv - 1; v >= 0; --v) trace(hVoice[v], kVoiceCol[v], 2.f);
        trace(hLead, T.white, 2.6f);
        restore();
        if (lead > 0) lastLeadNote = (int)std::lround(lead);
        if (std::chrono::steady_clock::now() - leadSeen < std::chrono::seconds(2) && lastLeadNote > 0) {
            std::snprintf(b, sizeof b, "Lead %s", noteName(lastLeadNote).c_str());
            Surface::text(*this, gx + gw - 4, kSY + 14, b, 11, T.ink, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        } else Surface::text(*this, gx + gw - 4, kSY + 14, "Waiting for the lead vocal", 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::glass(*this, kSX, kSY, kSW, kSH);

        drawStage();

        // ---- voice strips
        for (int v = 0; v < kVoices; ++v) {
            const float x = kSX + v * (kStripW + kGap);
            Surface::inset(*this, x, kStripY, kStripW, kStripH, 14, T.well);
            beginPath(); circle(x + 20, kStripY + 20, 5); fillColor(kVoiceCol[v]); fill();
            std::snprintf(b, sizeof b, "Voice %d", v + 1);
            Surface::text(*this, x + 32, kStripY + 20, b, 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
            if (v < nv && voice[v] > 0 && lead > 0)
                Surface::text(*this, x + kStripW - 14, kStripY + 20, noteName((int)voice[v]).c_str(), 12, kVoiceCol[v], true, ALIGN_RIGHT | ALIGN_MIDDLE);
            // the synth half
            beginPath(); moveTo(x + 14, kSynthRowY); lineTo(x + kStripW - 14, kSynthRowY);
            strokeColor(Color(255, 255, 255, 0.07f)); strokeWidth(1.f); stroke();
        }
        Surface::text(*this, kSX + 300, kSynthBarY + 17,
                      "Each voice can stay your real sung harmony, become a synth on the same note, or a blend: Voice / Synth at 0% is fully human.",
                      11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    void drawOverlay() override
    {
        refreshListen();
        listen.draw(*this);
        const int nv = (int)std::lround(vals[hVoices]);
        for (int v = nv; v < kVoices; ++v) {
            const float x = kSX + v * (kStripW + kGap);
            beginPath(); roundedRect(x, kStripY, kStripW, kStripH, 14); fillColor(Color(12, 14, 20, 0.55f)); fill();
            Surface::text(*this, x + kStripW - 14, kStripY + 20, "off", 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        if (vals[hSynth] < 0.5f && surf.page == 2) {
            beginPath(); roundedRect(kSX + 2, kStageY + 38, kSW - 4, kStageH - 40, 14); fillColor(Color(12, 14, 20, 0.45f)); fill();
            Surface::text(*this, kSX + kSW * 0.5f, kStageY + 22, "Turn on Synth voices (below) to hear these", 12, Color(255, 196, 120), true);
        }
        if (vals[hSynth] < 0.5f)   // synth switched off: its knobs stay usable but dimmed
            for (int v = 0; v < nv; ++v) {
                const float x = kSX + v * (kStripW + kGap);
                beginPath(); roundedRect(x + 2, kSynthRowY + 2, kStripW - 4, kStripH - (kSynthRowY - kStripY) - 4, 12); fillColor(Color(12, 14, 20, 0.45f)); fill();
                Surface::text(*this, x + kStripW * 0.5f, kSynthRowY + 12, "Synth is off", 10, T.inkSoft, false);
            }
        listen.drawList(*this);   // on top of everything
    }
};

UI* createUI() { return new UIHarmony(); }

END_NAMESPACE_DISTRHO
