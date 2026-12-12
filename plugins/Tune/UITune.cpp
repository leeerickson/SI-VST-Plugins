// SI Tune - UI. The screen is a scrolling pitch view: the notes it can tune to are lit lanes, the
// sung pitch is the thin line and the corrected pitch the bright one. On the right: the note it's
// aiming for, how far it's pulling right now, and the key in use. Below: how it picks notes
// (Key & Scale, MIDI Notes or Chords), a keyboard of the notes it tunes to (click to choose your
// own), and the four knobs.
#include "DistrhoUI.hpp"
#include "TuneDSP.hpp"
#include "ChordBus.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <chrono>

START_NAMESPACE_DISTRHO

using namespace afx::tune;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 300;
static constexpr float kFX = 24, kFY = 400, kFW = 300, kFH = 32;     // Follow
static constexpr float kKX = 24, kKY = 448, kKW = 480, kKH = 100;    // keyboard
static constexpr int kHist = 200;                                    // one point every 30 ms = six seconds

static std::vector<Preset> tunePresets() {
    return {
        { "Natural",             "in tune, still sounds sung",  { } },
        { "Gentle Touch-up",     "only nudges",                 { {tSpeed,120}, {tAmount,70}, {tVibrato,90} } },
        { "Tight Pop",           "modern and in the pocket",    { {tSpeed,15}, {tVibrato,40} } },
        { "Backing Vocals",      "tight stacks",                { {tSpeed,10}, {tVibrato,20} } },
        { "Live Stream Singer",  "safe on a live show",         { {tSpeed,60}, {tAmount,85}, {tVibrato,70} } },
        { "Hard Tune (effect)",  "stepped and robotic",         { {tSpeed,0}, {tVibrato,0} } },
        { "Subtle Blend",        "half tuned, half you",        { {tSpeed,40}, {tMix,50} } },
    };
}

static const char* const kPc[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
static const char* const kQual[5] = { "", "m", "7", "m7", "dim" };

class UITune : public FxUIBase
{
public:
    UITune()
        : FxUIBase(kTuneCount, &info, Color(64, 224, 208), Color(255, 136, 112), "SI", "TUNE", kGlyphTune)
    {
        knob(tSpeed,   600, 486, 28, "Speed", T.accent);
        knob(tAmount,  700, 486, 28, "Amount", T.accent);
        knob(tVibrato, 800, 486, 28, "Keep Vibrato", T.accent2);
        knob(tMix,     894, 486, 22, "Mix", T.ink);
        // the key, the scale, the notes, where notes and chords come from: the song, not the sound
        keepOutOfPresets(tKey); keepOutOfPresets(tScale); keepOutOfPresets(tFollow); keepOutOfPresets(tMusic);
        for (int k = 0; k < 12; ++k) keepOutOfPresets(tNote0 + k);
        presets(tunePresets(), 290, 240);
        keyMenu.place(546, 22, 150, 36, 220); keyMenu.label = "Key"; keyMenu.nameX = 46.f;
        for (int k = 0; k < 13; ++k) keyMenu.list.push_back({ kKeyNames[k], k == 0 ? "from the music or the voice" : "", {} });
        scaleMenu.place(708, 22, 228, 36, 300); scaleMenu.alignRight = true; scaleMenu.label = "Scale"; scaleMenu.nameX = 56.f;
        static const char* const about[kScales] = { "every note", "", "natural minor", "five notes", "five notes", "minor pentatonic + b5", "raised 7th", "the notes you pick" };
        for (int k = 0; k < kScales; ++k) scaleMenu.list.push_back({ kScaleNames[k], about[k], {} });
        musicMenu.place(336, kFY, 270, kFH, 300); musicMenu.label = "Chords from"; musicMenu.nameX = 88.f;
        finish();
        for (int k = 0; k < kHist; ++k) hIn[k] = hOut[k] = 0.f;
        syncMenus();
    }

protected:
    float curIn = 0, curOut = 0, cents = 0; int target = 0, keyUsed = -1, chRoot = -1, chQual = 0, music = 0, mask = 0xFFF;
    float hIn[kHist], hOut[kHist]; int hpos = 0; float centre = 64.f;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();
    PresetMenu keyMenu, scaleMenu, musicMenu;
    std::vector<int> musicVals;

    void syncMenus() {
        keyMenu.current = (int)std::lround(vals[tKey]);
        scaleMenu.current = (int)std::lround(vals[tScale]);
    }
    void valueChanged(uint32_t) override { syncMenus(); }

    // "Chords from": the sidechain, or one of the SI Chord Senders on the bus right now
    void refreshMusic() {
        afx::bus::SenderInfo inf[afx::bus::kSlots];
        const int n = afx::bus::list(inf, afx::bus::kSlots);
        const int cur = (int)std::lround(vals[tMusic]);
        musicMenu.list.clear(); musicVals.clear();
        musicMenu.list.push_back({ "Sidechain", "route the music to inputs 3-4", {} }); musicVals.push_back(0);
        bool seen[afx::bus::kLabels] = {};
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < n; ++i) {
                const int lb = inf[i].label;
                if (lb + 1 >= kMusicCount || seen[lb] || inf[i].alive != (pass == 0)) continue;
                seen[lb] = true;
                musicMenu.list.push_back({ kMusicNames[lb + 1], inf[i].alive ? "SI Chord Sender, live" : "SI Chord Sender, no audio", {} });
                musicVals.push_back(lb + 1);
            }
        if (cur > 0 && cur < kMusicCount && !seen[cur - 1]) { musicMenu.list.push_back({ kMusicNames[cur], "not found: add SI Chord Sender", {} }); musicVals.push_back(cur); }
        musicMenu.current = 0;
        for (size_t i = 0; i < musicVals.size(); ++i) if (musicVals[i] == cur) musicMenu.current = (int)i;
    }

    void onMeter(uint32_t p, float v) override {
        switch (p) {
        case oIn: curIn = v; break;
        case oOut: curOut = v; break;
        case oTarget: target = (int)std::lround(v); break;
        case oCents: cents = v; break;
        case oKey: keyUsed = (int)std::lround(v); break;
        case oChordRoot: chRoot = (int)std::lround(v); break;
        case oChordQual: chQual = (int)std::lround(v); break;
        case oMusicState: music = (int)std::lround(v); break;
        case oMask: mask = (int)std::lround(v); break;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now - last >= std::chrono::milliseconds(30)) {
            last = now; hIn[hpos] = curIn; hOut[hpos] = curOut; hpos = (hpos + 1) % kHist;
            if (curOut > 0.f) {   // keep the view on the singing, moving only when it leaves the middle
                if (curOut > centre + 5.f || curOut < centre - 5.f) centre += (curOut - centre) * 0.15f;
            }
        }
    }

    // a key on the keyboard: switch to Custom (keeping the notes lit now) and flip that note
    void toggleNote(int pc) {
        if ((int)std::lround(vals[tScale]) != scCustom) {
            for (int k = 0; k < 12; ++k) setValue(tNote0 + k, (mask >> k & 1) ? 1.f : 0.f);
            setValue(tScale, (float)scCustom);
        }
        setValue(tNote0 + pc, vals[tNote0 + pc] > 0.5f ? 0.f : 1.f);
    }
    // where each key sits: white keys across, black keys between
    static void keyRect(int pc, float& x, float& y, float& w, float& h) {
        static const int whiteOf[12] = { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
        static const float blackAt[12] = { 0, 1, 0, 2, 0, 0, 4, 0, 5, 0, 6, 0 };
        const float ww = kKW / 7.f;
        if (whiteOf[pc] >= 0) { x = kKX + whiteOf[pc] * ww + 2; y = kKY; w = ww - 4; h = kKH; }
        else { w = ww * 0.62f; x = kKX + blackAt[pc] * ww - w * 0.5f; y = kKY; h = kKH * 0.58f; }
    }
    int keyAt(double px, double py) const {
        for (int pass = 0; pass < 2; ++pass)   // black keys sit on top
            for (int pc = 0; pc < 12; ++pc) {
                const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                if (black != (pass == 0)) continue;
                float x, y, w, h; keyRect(pc, x, y, w, h);
                if (px >= x && px <= x + w && py >= y && py <= y + h) return pc;
            }
        return -1;
    }

    bool bodyPress(double x, double y, uint32_t) override {
        // an open list takes the click
        if (keyMenu.open)   { const int r = keyMenu.press(x, y);   if (r >= 0) setValue(tKey, (float)r); return true; }
        if (scaleMenu.open) { const int r = scaleMenu.press(x, y); if (r >= 0) setValue(tScale, (float)r); return true; }
        if (musicMenu.open) { const int r = musicMenu.press(x, y); if (r >= 0 && r < (int)musicVals.size()) setValue(tMusic, (float)musicVals[r]); return true; }
        if (keyMenu.press(x, y) != -2) { scaleMenu.open = musicMenu.open = false; return true; }
        if (scaleMenu.press(x, y) != -2) { keyMenu.open = musicMenu.open = false; return true; }
        refreshMusic();
        if (musicMenu.press(x, y) != -2) { keyMenu.open = scaleMenu.open = false; return true; }
        if (x >= kFX && x <= kFX + kFW && y >= kFY && y <= kFY + kFH) { setValue(tFollow, (float)std::min(2, (int)((x - kFX) / (kFW / 3.f)))); return true; }
        const int pc = keyAt(x, y);
        if (pc >= 0) { toggleNote(pc); return true; }
        return false;
    }
    bool bodyMotion(double x, double y) override { return keyMenu.motion(x, y) || scaleMenu.motion(x, y) || musicMenu.motion(x, y); }

    static void noteName(int n, char* b, size_t sz) { if (n <= 0) std::snprintf(b, sz, "-"); else std::snprintf(b, sz, "%s%d", kPc[n % 12], n / 12 - 1); }

    void drawBody() override
    {
        char b[96];
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        // ---- the pitch view ----
        const float gx = kSX + 52, gy = kSY + 36, gw = 610, gh = 236;
        const int lo = (int)std::lround(centre) - 7, hi = lo + 14;
        const float lane = gh / (float)(hi - lo + 1);
        auto py = [&](float m) { return gy + gh - (m - lo + 0.5f) * lane; };
        Surface::text(*this, gx, kSY + 18, "Sung pitch (thin) and tuned pitch (bright), last 6 seconds", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        for (int n = lo; n <= hi; ++n) {
            const bool on = mask >> (((n % 12) + 12) % 12) & 1;
            const float y = py((float)n);
            if (on) {
                beginPath(); rect(gx, y - lane * 0.5f + 1, gw, lane - 2);
                fillColor(withAlpha(n == target ? T.accent2 : T.accent, n == target ? 0.16f : 0.07f)); fill();
                noteName(n, b, sizeof b);
                Surface::text(*this, gx - 8, y, b, 10.5f, n == target ? T.ink : T.inkSoft, n == target, ALIGN_RIGHT | ALIGN_MIDDLE);
            }
            beginPath(); moveTo(gx, y - lane * 0.5f); lineTo(gx + gw, y - lane * 0.5f); strokeColor(Color(255, 255, 255, 0.04f)); strokeWidth(1.f); stroke();
        }
        save(); scissor(gx, gy, gw, gh);
        for (int pass = 0; pass < 2; ++pass) {
            const float* h = pass == 0 ? hIn : hOut;
            bool pen = false; float prev = 0.f;
            beginPath();
            for (int k = 0; k < kHist; ++k) {
                const float v = h[(hpos + k) % kHist];
                const float x = gx + gw * k / (kHist - 1.f);
                if (v <= 0.f || v < lo - 1 || v > hi + 1) { pen = false; continue; }
                if (pen && std::fabs(v - prev) > 2.f) pen = false;   // a leap to a new note: no line across it
                if (!pen) { moveTo(x, py(v)); pen = true; } else lineTo(x, py(v));
                prev = v;
            }
            lineCap(ROUND); lineJoin(ROUND);
            if (pass == 0) { strokeColor(withAlpha(T.ink, 0.45f)); strokeWidth(1.6f); }
            else { strokePaint(linearGradient(gx, 0, gx + gw, 0, T.accent, T.accent2)); strokeWidth(3.f); }
            stroke();
        }
        restore();

        // ---- the right panel ----
        const float rx = kSX + 690, rw = kSW - 690 - 20;
        Surface::text(*this, rx, kSY + 30, "Tuning to", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        noteName(curIn > 0 ? target : 0, b, sizeof b);
        Surface::text(*this, rx, kSY + 72, b, 46, curIn > 0 ? T.ink : T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (curIn > 0) { std::snprintf(b, sizeof b, "sung %+.0f ct", (curIn - target) * 100.f); Surface::text(*this, rx + rw, kSY + 72, b, 12, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE); }
        // how hard it's pulling right now: -100..+100 cents
        const float bx = rx, by = kSY + 108, bw = rw, bh = 14;
        Surface::inset(*this, bx, by, bw, bh, 7, T.wellDeep);
        beginPath(); moveTo(bx + bw * 0.5f, by - 3); lineTo(bx + bw * 0.5f, by + bh + 3); strokeColor(withAlpha(T.ink, 0.4f)); strokeWidth(1.f); stroke();
        if (curIn > 0 && std::fabs(cents) > 0.5f) {
            const float c = std::fmax(-100.f, std::fmin(100.f, cents)), x0 = bx + bw * 0.5f, x1 = x0 + (bw * 0.5f - 3) * c / 100.f;
            beginPath(); roundedRect(std::fmin(x0, x1), by + 3, std::fabs(x1 - x0), bh - 6, 3);
            fillPaint(linearGradient(x0, 0, x1, 0, T.accent, T.accent2)); fill();
        }
        std::snprintf(b, sizeof b, curIn > 0 ? "Pulling %+.0f ct" : "Waiting for a sung note", cents);
        Surface::text(*this, rx, by + bh + 16, b, 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, rx + rw, by + bh + 16, "-100 . 0 . +100", 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);

        // the key and where the notes come from
        const int scale = (int)std::lround(vals[tScale]), follow = (int)std::lround(vals[tFollow]);
        const bool autoKey = (int)std::lround(vals[tKey]) == 0;
        if (follow == fMidi) std::snprintf(b, sizeof b, "Notes: held MIDI notes");
        else if (scale == scCustom) std::snprintf(b, sizeof b, "Notes: your own");
        else if (scale == scChromatic) std::snprintf(b, sizeof b, "Notes: all twelve");
        else if (keyUsed < 0) std::snprintf(b, sizeof b, "Key: listening...");
        else std::snprintf(b, sizeof b, "Key: %s %s%s", kPc[keyUsed % 12], kScaleNames[scale], autoKey ? " (auto)" : "");
        Surface::text(*this, rx, kSY + 176, b, 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        const Color good(120, 230, 160), warn(255, 176, 96);
        Color lc = T.inkSoft;
        const bool needMusic = follow == fChords || autoKey;
        const int src = (int)std::lround(vals[tMusic]);
        if (!needMusic) std::snprintf(b, sizeof b, "Music not needed");
        else if (src > 0 && music == 2) { std::snprintf(b, sizeof b, "\"%s\" isn't sending", kMusicNames[src]); lc = warn; }
        else if (chRoot >= 0) { std::snprintf(b, sizeof b, "Chord now: %s%s", kPc[chRoot], kQual[chQual]); lc = good; }
        else std::snprintf(b, sizeof b, src > 0 ? "Hearing \"%s\", no chord yet" : "No music on the sidechain", kMusicNames[src]);
        Surface::text(*this, rx, kSY + 200, b, 12, lc, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (follow == fMidi) Surface::text(*this, rx, kSY + 224, "Play the melody on a MIDI track", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        else if (follow == fChords) Surface::text(*this, rx, kSY + 224, "Chord tones win within a semitone", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        static const double latMs = afx::tune::TuneEngine().latency() / 48.0;   // the engine starts at 48 kHz
        std::snprintf(b, sizeof b, "Looks %.0f ms ahead (reported to your DAW)", latMs);
        Surface::text(*this, rx, kSY + kSH - 22, b, 10, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::glass(*this, kSX, kSY, kSW, kSH);

        // ---- Follow ----
        static const char* const fol[3] = { "Key & Scale", "MIDI Notes", "Chords" };
        Surface::inset(*this, kFX, kFY, kFW, kFH, kFH * 0.5f, T.well);
        const float sw = kFW / 3.f;
        for (int i = 0; i < 3; ++i) {
            const float x = kFX + i * sw;
            if (i == follow) { beginPath(); roundedRect(x + 3, kFY + 3, sw - 6, kFH - 6, (kFH - 6) * 0.5f); fillPaint(linearGradient(x, 0, x + sw, 0, T.accent, T.accent2)); fill(); }
            Surface::text(*this, x + sw * 0.5f, kFY + kFH * 0.5f + 1, fol[i], 12, i == follow ? textOn(T.accent) : T.ink, true);
        }
        Surface::text(*this, kFX, kFY - 10, "Tune to", 11, T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        refreshMusic();
        musicMenu.draw(*this);

        // ---- keyboard: the notes it tunes to ----
        const int tpc = (curIn > 0 && target > 0) ? target % 12 : -1;
        for (int pass = 0; pass < 2; ++pass)
            for (int pc = 0; pc < 12; ++pc) {
                const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                if (black != (pass == 1)) continue;
                float x, y, w, h; keyRect(pc, x, y, w, h);
                const bool on = mask >> pc & 1;
                beginPath(); roundedRect(x, y, w, h, 6);
                if (on) fillPaint(linearGradient(x, y, x, y + h, black ? darker(T.accent, 0.35f) : lighter(T.accent, 0.25f), black ? darker(T.accent, 0.1f) : T.accent));
                else fillColor(black ? Color(26, 24, 46) : Color(200, 204, 220));
                fill();
                if (pc == tpc) { beginPath(); roundedRect(x + 1, y + 1, w - 2, h - 2, 6); strokeColor(T.accent2); strokeWidth(3.f); stroke(); }
                Surface::text(*this, x + w * 0.5f, y + h - 12, kPc[pc], 10.5f, on ? textOn(T.accent) : (black ? T.inkSoft : Color(60, 60, 80)), true);
            }
        Surface::text(*this, kKX, kKY + kKH + 16, follow == fMidi ? "MIDI notes decide while held; these are used between them" : "Click a key to choose your own notes", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        keyMenu.draw(*this); scaleMenu.draw(*this);
    }
    void drawOverlay() override { keyMenu.drawList(*this); scaleMenu.drawList(*this); musicMenu.drawList(*this); }
};

UI* createUI() { return new UITune(); }

END_NAMESPACE_DISTRHO
