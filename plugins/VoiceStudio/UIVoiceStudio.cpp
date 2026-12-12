// Voice Studio - UI
// The vocal chain is the interface: nine stage tiles in signal order, each with its knob
// and a live readout of what it is doing. A stage at zero is bypassed and goes dim.
// Detailed view adds the fine controls inside the tiles. Meters and a voice lamp sit below.
#include "DistrhoUI.hpp"
#include "VoiceStudioDSP.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc vDesc(uint32_t i) {
    const VoiceParamInfo p = getVoiceParamInfo(i);
    return { p.min, p.max, p.def, p.log, false, i == vRevLength ? "sec" : p.unit };
}

static constexpr float kW = DISTRHO_UI_DEFAULT_WIDTH, kH = DISTRHO_UI_DEFAULT_HEIGHT;
static constexpr int   kStages = 9;
static constexpr float kTX = 24, kTY = 80, kTW = 118, kTGap = 10, kTH = 368;
static constexpr float kSwX = kW - 24 - 184, kSwY = 22, kSwW = 184, kSwH = 36;
static constexpr float kBX = 24, kBY = 462, kBW = kW - 48, kBH = 134;

enum Stage { sClean, sPolish, sDeess, sComp, sWarm, sTone, sWidth, sDepth, sVerb };
static const char* const kStageName[kStages] = { "Clean", "Polish", "De-ess", "Compress", "Warmth", "Tone", "Width", "Depth", "Reverb" };
static const char* const kStageAbout[kStages] = {
    "Removes hiss, fans, hum and room noise. Cuts rumble and pops too.",
    "",
    "Softens sharp S and T sounds.",
    "Evens out loud and quiet words so every line sits forward.",
    "Adds gentle tube colour and thickness.",
    "",
    "Spreads a mono voice into stereo. Still safe in mono.",
    "Moves the voice from right up close to further back in the room.",
    "Adds a clean vocal room. Lows and highs are kept out of it.",
};
static const uint32_t kStageParam[kStages] = { vClean, vMouth, vDeess, vCompress, vWarmth, vPresence, vWidth, vDepth, vReverb };

// Suggested starting points. Anything a preset doesn't list goes back to its default.
static std::vector<Preset> voicePresets() {
    return {
        { "Podcast Voice",      "clean, even, clear",       { {vClean,50}, {vMouth,40}, {vBreath,35}, {vRide,50}, {vDeess,50}, {vCompress,60}, {vWarmth,25}, {vBody,1.5f}, {vPresence,2}, {vAir,1.5f} } },
        { "Livestream Mic",     "loud and steady on air",   { {vClean,70}, {vRide,60}, {vDeess,45}, {vCompress,72}, {vWarmth,20}, {vPresence,2.5f}, {vAir,1} } },
        { "Noisy Room Rescue",  "fans, traffic, hum",       { {vClean,100}, {vDeess,40}, {vCompress,55}, {vLowCut,120}, {vPresence,3}, {vAir,-1} } },
        { "Video Call Cleanup", "laptop or headset mic",    { {vClean,80}, {vRide,50}, {vDeess,50}, {vCompress,60}, {vLowCut,150}, {vBody,-2}, {vPresence,3} } },
        { "Radio Announcer",    "big, close, punchy",       { {vClean,40}, {vMouth,50}, {vBreath,30}, {vDeess,60}, {vCompress,85}, {vWarmth,45}, {vBody,3}, {vPresence,2}, {vAir,2}, {vCompAttack,4}, {vCompRelease,100} } },
        { "Warm Narration",     "audiobooks, voice-over",   { {vClean,40}, {vMouth,60}, {vBreath,50}, {vRide,40}, {vDeess,40}, {vCompress,45}, {vWarmth,35}, {vBody,2}, {vPresence,0.5f}, {vAir,0.5f}, {vDepth,10}, {vReverb,8}, {vRevLength,0.6f} } },
        { "Edit-Ready Voice-Over", "no clicks, soft breaths", { {vClean,40}, {vMouth,80}, {vBreath,60}, {vRide,70}, {vDeess,40}, {vCompress,40}, {vPresence,1} } },
        { "Gentle Polish",      "just a touch",             { {vClean,25}, {vDeess,30}, {vCompress,30}, {vWarmth,15}, {vPresence,1}, {vAir,1} } },
        { "Singer: Pop Lead",   "bright, wide, roomy",      { {vClean,20}, {vDeess,55}, {vCompress,65}, {vWarmth,25}, {vPresence,2}, {vAir,3}, {vWidth,25}, {vDepth,15}, {vReverb,30}, {vRevLength,1.8f}, {vRevPreDelay,40} } },
        { "Singer: Ballad",     "soft, spacious hall",      { {vClean,15}, {vDeess,45}, {vCompress,50}, {vWarmth,20}, {vAir,2.5f}, {vWidth,30}, {vDepth,30}, {vReverb,55}, {vRevLength,3.2f}, {vRevPreDelay,60} } },
        // AI-generated vocals (Suno, Higgsfield, ElevenLabs): after the bitwize-music stem polish settings (CC0):
        // a little presence, the harsh 7 kHz shimmer tamed, gentle 2.5:1 compression, air added only if dull
        { "AI Vocal (Suno etc.)", "tame shimmer, add life",   { {vClean,20}, {vDeess,45}, {vCompress,30}, {vCompAttack,10}, {vWarmth,10}, {vPresence,2}, {vAir,-1}, {vAutoAir,60} } },
        { "AI Backing Vocals",  "softer, wider, behind",    { {vClean,20}, {vDeess,50}, {vCompress,40}, {vCompAttack,8}, {vPresence,1}, {vAir,-1.5f}, {vAutoAir,50}, {vWidth,30}, {vDepth,20}, {vReverb,20} } },
        { "Far Away (effect)",  "voice in another room",    { {vClean,30}, {vBody,-3}, {vAir,-3}, {vDepth,85}, {vReverb,40}, {vRevLength,1.2f} } },
        { "Start Fresh",        "everything off",           { } },
    };
}

static inline float tileX(int s) { return kTX + s * (kTW + kTGap); }
static inline float tileCX(int s) { return tileX(s) + kTW * 0.5f; }

class UIVoiceStudio : public UI
{
public:
    UIVoiceStudio()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)
    {
        // signature colour: green -> lime
        T.accent = Color(46, 226, 140); T.accent2 = Color(188, 232, 64);
        loadFonts(*this);
        surf.page = 1;
        surf.onSet  = [this](uint32_t p, float v) { vals[p] = v; setParameterValue(p, v); rematch(); repaint(); };
        menu.list = voicePresets();
        menu.place(350, 22, 250, 36, 400);
        for (uint32_t i = 0; i < kVoiceParamCount; ++i) { const VoiceParamInfo in = getVoiceParamInfo(i); defs[i] = in.def; settable[i] = !in.output; }
        settable[vInput] = settable[vOutput] = false;   // presets leave your gain staging alone
        surf.onEdit = [this](uint32_t p, bool s)  { editParameter(p, s); };

        const float ky = kTY + 104;
        for (int s = 0; s < kStages; ++s) {
            if (s == sTone || s == sPolish) continue;
            surf.add(kKnob, kStageParam[s], tileCX(s), ky, 30, 0, "", vDesc(kStageParam[s]), T.accent);
        }
        // Tone: three small knobs stacked
        const float tx = tileCX(sTone);
        surf.add(kKnob, vBody,     tx, kTY + 90,  15, 0, "Body",     vDesc(vBody),     T.accent);
        surf.add(kKnob, vPresence, tx, kTY + 184, 15, 0, "Presence", vDesc(vPresence), T.accent);
        surf.add(kKnob, vAir,      tx, kTY + 278, 15, 0, "Air",      vDesc(vAir),      T.accent);

        // Polish: the same, for mouth noises, breaths and riding the level
        const float px = tileCX(sPolish);
        surf.add(kKnob, vMouth,  px, kTY + 76,  15, 0, "Mouth",  vDesc(vMouth),  T.accent);
        surf.add(kKnob, vBreath, px, kTY + 170, 15, 0, "Breath", vDesc(vBreath), T.accent);
        surf.add(kKnob, vRide,   px, kTY + 264, 15, 0, "Ride",   vDesc(vRide),   T.accent);

        // detailed controls inside the tiles
        const float d1 = kTY + 230, d2 = kTY + 306;
        surf.add(kKnob, vLowCut,      tileCX(sClean), d1, 14, 0, "Low Cut",   vDesc(vLowCut),      T.ink, 2);
        surf.add(kKnob, vAutoAir,     tileCX(sWarm),  d1, 14, 0, "Auto Air",  vDesc(vAutoAir),     T.ink, 2);
        surf.add(kKnob, vDeessFreq,   tileCX(sDeess), d1, 14, 0, "S Sounds",  vDesc(vDeessFreq),   T.ink, 2);
        surf.add(kKnob, vCompAttack,  tileCX(sComp),  d1, 14, 0, "Attack",    vDesc(vCompAttack),  T.ink, 2);
        surf.add(kKnob, vCompRelease, tileCX(sComp),  d2, 14, 0, "Release",   vDesc(vCompRelease), T.ink, 2);
        surf.add(kKnob, vRevLength,   tileCX(sVerb),  d1, 14, 0, "Length",    vDesc(vRevLength),   T.ink, 2);
        surf.add(kKnob, vRevPreDelay, tileCX(sVerb),  d2, 14, 0, "Pre-delay", vDesc(vRevPreDelay), T.ink, 2);

        // bottom bar
        surf.add(kKnob, vInput,   kBX + 62,       kBY + 58, 20, 0, "Input",   vDesc(vInput),   T.ink);
        surf.add(kKnob, vOutput,  kBX + kBW - 132, kBY + 58, 20, 0, "Output",  vDesc(vOutput),  T.ink);
        surf.add(kKnob, vCeiling, kBX + kBW - 52, kBY + 58, 20, 0, "Ceiling", vDesc(vCeiling), T.ink, 2);

        for (uint32_t i = 0; i < kVoiceParamCount; ++i) {
            const VoiceParamInfo info = getVoiceParamInfo(i);
            if (!info.output) { vals[i] = info.def; surf.setValue(i, info.def); }
        }
        rematch();
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        switch (index) {
        case vNoiseRed: mNR   = smooth(mNR, value);   repaint(); return;
        case vVoice:    mVad  = smooth(mVad, value);  repaint(); return;
        case vCompGR:   mComp = smooth(mComp, value); repaint(); return;
        case vDeessGR:  mDe   = smooth(mDe, value);   repaint(); return;
        case vPopGR:    mPop  = smooth(mPop, value);  repaint(); return;
        case vInLvl:    mIn   = smooth(mIn, value);   repaint(); return;
        case vOutLvl:   mOut  = smooth(mOut, value);  repaint(); return;
        case vClicks:   if (value != mClicks) { mClickFlash = 1.f; mClicks = value; } else mClickFlash *= 0.85f; repaint(); return;
        case vBreathGR: mBreath = smooth(mBreath, value); repaint(); return;
        case vRideGain: mRide = value; repaint(); return;
        }
        if (index < kVoiceParamCount) vals[index] = value;
        surf.setValue(index, value);
        rematch();
        repaint();
    }

    void onNanoDisplay() override
    {
        background(*this, kW, kH);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, "VOICE", "STUDIO", kGlyphVoice);
        Surface::segmented(*this, kSwX, kSwY, kSwW, kSwH, "Simple", "Detailed", surf.page == 2 ? 1 : 0);

        drawSignalLine();
        for (int s = 0; s < kStages; ++s) drawTile(s);
        drawBottom();
        surf.draw(*this);
        menu.draw(*this);
        menu.drawList(*this);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const double sc = drawScale();
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (ev.button == 1 && ev.press) {
            const int r = menu.press(x, y);
            if (r >= 0) applyPreset(r);
            if (r != -2) { repaint(); return true; }
        } else if (menu.open) return true;
        if (ev.button == 1 && ev.press && x >= kSwX && x <= kSwX + kSwW && y >= kSwY && y <= kSwY + kSwH) {
            surf.page = (x < kSwX + kSwW * 0.5) ? 1 : 2;
            repaint(); return true;
        }
        if (surf.mouse(ev.button, ev.press, x, y, ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = drawScale();
        if (menu.motion(ev.pos.getX() / sc, ev.pos.getY() / sc)) { repaint(); return true; }
        if (surf.motion(ev.pos.getX() / sc, ev.pos.getY() / sc, ev.mod)) { repaint(); return true; }
        return false;
    }
    bool onScroll(const ScrollEvent& ev) override
    {
        const double sc = drawScale();
        if (menu.open) return true;
        if (surf.scroll(ev.pos.getX() / sc, ev.pos.getY() / sc, ev.delta.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }

private:
    Surface surf;
    float vals[kVoiceParamCount] = {};
    PresetMenu menu;
    float defs[kVoiceParamCount] = {};
    bool settable[kVoiceParamCount] = {};
    float mNR = 0, mVad = 0, mComp = 0, mDe = 0, mPop = 0, mIn = -60, mOut = -60;
    float mClicks = 0, mClickFlash = 0, mBreath = 0, mRide = 0;

    void rematch() { menu.match(vals, defs, settable, kVoiceParamCount); }

    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < kVoiceParamCount; ++p) {
            if (!settable[p]) continue;
            const float v = PresetMenu::valueFor(pr, p, defs[p]);
            editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
            vals[p] = v; surf.setValue(p, v);
        }
        rematch();
    }

    static float smooth(float cur, float v) { return v > cur ? v : cur * 0.8f + v * 0.2f; }

    double drawScale() const
    {
        const Window& w = getWindow();
        const double sx = w.getWidth() / double(kW), sy = w.getHeight() / double(kH);
        const double s = sx < sy ? sx : sy;
        return s > 0.1 ? s : 1.0;
    }

    bool stageOn(int s) const
    {
        if (s == sPolish) return vals[vMouth] > 0.05f || vals[vBreath] > 0.05f || vals[vRide] > 0.05f;
        if (s == sTone) return std::fabs(vals[vBody]) > 0.05f || std::fabs(vals[vPresence]) > 0.05f || std::fabs(vals[vAir]) > 0.05f;
        return vals[kStageParam[s]] > 0.05f;
    }

    // 0..1 activity for the light strip at the top of each tile
    float activity(int s) const
    {
        switch (s) {
        case sClean: return std::fmin(1.f, mNR / 24.f);
        case sDeess: return std::fmin(1.f, mDe / 8.f);
        case sComp:  return std::fmin(1.f, mComp / 10.f);
        case sPolish: return std::fmin(1.f, std::fmax(mClickFlash, std::fmax(mBreath / 12.f, std::fabs(mRide) / 12.f)));
        case sTone:  return std::fmin(1.f, (std::fabs(vals[vBody]) + std::fabs(vals[vPresence]) + std::fabs(vals[vAir])) / 12.f);
        default:     return vals[kStageParam[s]] * 0.01f;
        }
    }

    void readout(int s, char* big, char* small, size_t n) const
    {
        const float v = vals[kStageParam[s]];
        if (!stageOn(s)) {
            std::snprintf(big, n, "Off");
            std::snprintf(small, n, s == sWidth ? "mono" : s == sDepth ? "up close" : s == sVerb ? "dry" : "bypassed");
            return;
        }
        switch (s) {
        case sClean:
            std::snprintf(big, n, mNR < 0.5f ? "Listening" : "-%.0f dB", mNR);
            std::snprintf(small, n, mPop > 1.f ? "pop caught" : "noise removed"); break;
        case sDeess: std::snprintf(big, n, "-%.1f dB", mDe);   std::snprintf(small, n, "on S sounds"); break;
        case sComp:  std::snprintf(big, n, "-%.1f dB", mComp); std::snprintf(small, n, "leveling"); break;
        case sWarm:  std::snprintf(big, n, "%s", v < 35 ? "Subtle" : v < 70 ? "Warm" : "Hot"); std::snprintf(small, n, "tube colour"); break;
        case sWidth: std::snprintf(big, n, "%.0f%%", v); std::snprintf(small, n, "wider, mono-safe"); break;
        case sDepth: std::snprintf(big, n, "%s", v < 40 ? "Near" : v < 75 ? "In the room" : "Far back"); std::snprintf(small, n, "distance"); break;
        case sVerb:  std::snprintf(big, n, "%.0f%%", v); std::snprintf(small, n, "%.1f s room", vals[vRevLength]); break;
        default: big[0] = small[0] = 0;
        }
    }

    // the signal path: a line running behind the tiles, with a chevron between each pair
    void drawSignalLine()
    {
        const float y = kTY + 26;
        beginPath(); moveTo(kTX - 10, y); lineTo(tileX(kStages - 1) + kTW + 10, y);
        strokeColor(withAlpha(T.accent, 0.35f)); strokeWidth(2.f); stroke();
        for (int s = 0; s < kStages - 1; ++s) {
            const float x = tileX(s) + kTW + kTGap * 0.5f;
            beginPath(); moveTo(x - 3, y - 5); lineTo(x + 3, y); lineTo(x - 3, y + 5);
            strokeColor(T.accent); strokeWidth(2.f); lineCap(ROUND); lineJoin(ROUND); stroke();
        }
    }

    void drawTile(int s)
    {
        const float x = tileX(s), y = kTY, cx = x + kTW * 0.5f;
        const bool on = stageOn(s);
        Surface::well(*this, x, y, kTW, kTH, 16.f, on ? T.well : darker(T.well, 0.18f));
        if (on) {   // lit edge when the stage is working
            beginPath(); roundedRect(x + 0.5f, y + 0.5f, kTW - 1, kTH - 1, 16.f);
            strokeColor(withAlpha(T.accent, 0.55f)); strokeWidth(1.5f); stroke();
        }

        // number + name
        char num[4]; std::snprintf(num, sizeof num, "%d", s + 1);
        beginPath(); circle(x + 18, y + 26, 9); fillColor(on ? T.accent : T.wellDeep); fill();
        Surface::text(*this, x + 18, y + 27, num, 11, on ? textOn(T.accent) : T.inkSoft, true);
        Surface::text(*this, x + 32, y + 27, kStageName[s], 15, on ? T.ink : T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);

        // activity strip
        const float ax = x + 14, ay = y + 46, aw = kTW - 28;
        Surface::inset(*this, ax, ay, aw, 6, 3, T.well);
        const float a = on ? std::fmax(0.f, std::fmin(1.f, activity(s))) : 0.f;
        if (a > 0.01f) {
            beginPath(); roundedRect(ax + 1, ay + 1, (aw - 2) * a, 4, 2);
            fillPaint(linearGradient(ax, ay, ax + aw, ay, T.accent, T.accent2)); fill();
        }

        if (s == sPolish) {   // what each of its knobs is doing, under its label
            char t[32];
            if (vals[vMouth] > 0.05f) std::snprintf(t, sizeof t, "%.0f fixed", mClicks); else std::snprintf(t, sizeof t, "off");
            Surface::text(*this, cx, y + 142, t, 11, vals[vMouth] > 0.05f ? T.accent : T.inkSoft);
            if (vals[vBreath] > 0.05f) std::snprintf(t, sizeof t, mBreath > 0.5f ? "-%.0f dB" : "listening", mBreath); else std::snprintf(t, sizeof t, "off");
            Surface::text(*this, cx, y + 236, t, 11, vals[vBreath] > 0.05f ? T.accent : T.inkSoft);
            if (vals[vRide] > 0.05f) std::snprintf(t, sizeof t, "%+.1f dB", mRide); else std::snprintf(t, sizeof t, "off");
            Surface::text(*this, cx, y + 330, t, 11, vals[vRide] > 0.05f ? T.accent : T.inkSoft);
            return;
        }
        if (s == sTone) return;   // its three knobs fill the tile

        // live readout under the big knob
        char big[32], small[32];
        readout(s, big, small, sizeof big);
        Surface::text(*this, cx, y + 170, big, 17, on ? T.ink : T.inkSoft, true);
        Surface::text(*this, cx, y + 189, small, 12, T.inkSoft);

        // simple view: what the stage does
        if (surf.page == 1 && kStageAbout[s][0]) {
            fontFace(kFontBody); fontSize(12.5f); fillColor(withAlpha(T.inkSoft, on ? 0.95f : 0.65f));
            textAlign(ALIGN_CENTER | ALIGN_TOP); textLineHeight(1.25f);
            textBox(x + 12, y + 222, kTW - 24, kStageAbout[s], nullptr);
        }
        // Clean: voice lamp inside the tile
        if (s == sClean && on) {
            const float lx = cx - 26, ly = y + kTH - 22;
            const float v = std::fmin(1.f, mVad * 1.4f);
            beginPath(); circle(lx, ly, 8); fillPaint(radialGradient(lx, ly, 1, 9, withAlpha(T.accent, 0.25f + 0.75f * v), withAlpha(T.accent, 0.f))); fill();
            beginPath(); circle(lx, ly, 4); fillColor(v > 0.4f ? T.accent : T.wellDeep); fill();
            Surface::text(*this, lx + 12, ly + 1, "voice", 12, v > 0.4f ? T.ink : T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        }
    }

    void meter(float x, float y, float w, float h, float db, const char* label)
    {
        Surface::text(*this, x, y - 12, label, 12, T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        char v[16];
        if (db <= -59.f) std::snprintf(v, sizeof v, "silent"); else std::snprintf(v, sizeof v, "%.1f dB", db);
        Surface::text(*this, x + w, y - 12, v, 12, T.ink, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::inset(*this, x, y, w, h, h * 0.5f, T.well);
        const float n = std::fmax(0.f, std::fmin(1.f, (db + 60.f) / 60.f));
        if (n > 0.005f) {
            beginPath(); roundedRect(x + 2, y + 2, (w - 4) * n, h - 4, (h - 4) * 0.5f);
            fillPaint(linearGradient(x, y, x + w, y, T.accent, db > -3.f ? T.onAir : T.accent2)); fill();
        }
        for (int t = -48; t <= 0; t += 12) {   // ticks every 12 dB
            const float tx = x + 2 + (w - 4) * (t + 60.f) / 60.f;
            beginPath(); moveTo(tx, y + h + 3); lineTo(tx, y + h + 7); strokeColor(withAlpha(T.inkSoft, 0.6f)); strokeWidth(1.f); stroke();
        }
    }

    void drawBottom()
    {
        Surface::well(*this, kBX, kBY, kBW, kBH, 18.f);
        const float mw = 240, my = kBY + 52;
        meter(kBX + 120, my, mw, 14, mIn, "In");
        meter(kBX + kBW - 176 - mw, my, mw, 14, mOut, "Out");

        // centre: what the chain is doing, in one line
        int active = 0; for (int s = 0; s < kStages; ++s) active += stageOn(s) ? 1 : 0;
        char line[48];
        if (active == 0) std::snprintf(line, sizeof line, "Turn up any stage to start");
        else std::snprintf(line, sizeof line, "%d of 9 stages working", active);
        const float cx = kBX + (120 + mw + kBW - 176 - mw) * 0.5f;
        Surface::text(*this, cx, my + 2, line, 13, T.ink, true);
        Surface::text(*this, cx, my + 22, "10 ms latency, reported to your DAW", 11, T.inkSoft);
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIVoiceStudio)
};

UI* createUI() { return new UIVoiceStudio(); }

END_NAMESPACE_DISTRHO
