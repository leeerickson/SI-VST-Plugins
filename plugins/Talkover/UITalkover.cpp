// SI Talkover - UI. The screen shows six bands of the music (columns) with the voice's level in
// each and the cut Talkover is making there right now; on the right, whether someone is talking,
// where the voice comes from, and the last ten seconds of reduction.
#include "DistrhoUI.hpp"
#include "TalkoverDSP.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"
#include <chrono>

START_NAMESPACE_DISTRHO

using namespace afx::talk;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 286;
static constexpr int kHist = 200;   // one point every 50 ms = ten seconds

static std::vector<Preset> talkPresets() {
    return {
        { "Podcast Music Bed",  "music under talk",          { } },
        { "Livestream Music",   "a bit more room, slower",   { {tkAmount,12}, {tkClarity,8}, {tkDuck,3}, {tkRelease,700} } },
        { "Video Voice-over",   "narration over a track",    { {tkAmount,10}, {tkClarity,7}, {tkDuck,3}, {tkRelease,400} } },
        { "Gentle",             "only the clashing bands",   { {tkAmount,6}, {tkClarity,4}, {tkDuck,0} } },
        { "Strong",             "words always on top",       { {tkAmount,18}, {tkClarity,10}, {tkDuck,4}, {tkAttack,8} } },
        { "Event Announcer",    "PA talk over show music",   { {tkAmount,14}, {tkClarity,9}, {tkDuck,6}, {tkAttack,10}, {tkRelease,1200} } },
        { "Radio DJ Duck",      "the classic whole-bed dip", { {tkAmount,0}, {tkDuck,12}, {tkAttack,10}, {tkRelease,900} } },
        { "Start Fresh",        "back to defaults",          { } },
    };
}

class UITalkover : public FxUIBase
{
public:
    UITalkover()
        : FxUIBase(kTkCount, &info, Color(124, 140, 255), Color(255, 120, 196), "SI", "TALKOVER", kGlyphTalkover)
    {
        knob(tkAmount,    84, 436, 30, "Amount", T.accent);
        knob(tkClarity,  196, 436, 26, "Clarity", T.accent);
        knob(tkDuck,     304, 436, 26, "Duck", T.accent2);
        knob(tkThreshold,412, 436, 26, "Voice above", T.ink);
        knob(tkAttack,   520, 436, 26, "Attack", T.ink);
        knob(tkRelease,  628, 436, 26, "Release", T.ink);
        toggle(tkDelta,  716, 424, 160, "Hear removed");
        keepOutOfPresets(tkSource); keepOutOfPresets(tkDelta);   // routing and listening aren't part of a sound
        presets(talkPresets(), 292, 262);
        source.place(570, 22, 306, 36, 360); source.alignRight = true; source.label = "Voice from"; source.nameX = 92.f;
        finish();
        for (int k = 0; k < kHist; ++k) hRed[k] = 0;
    }

protected:
    float voice = -90, total = 0, cut[kBands] = {}, mus[kBands], vce[kBands];
    bool talking = false;
    int link = 0;
    float hRed[kHist];
    int hpos = 0;
    std::chrono::steady_clock::time_point last = std::chrono::steady_clock::now();

    // "Voice from": the sidechain, or one of the SI Chord Senders on the bus right now
    PresetMenu source;
    std::vector<int> sourceVals;
    void refreshSource() {
        afx::bus::SenderInfo inf[afx::bus::kSlots];
        const int n = afx::bus::list(inf, afx::bus::kSlots);
        const int cur = (int)std::lround(vals[tkSource]);
        const char* const* nm = sourceNames();
        source.list.clear(); sourceVals.clear();
        source.list.push_back({ "Sidechain", "route the mic to the sidechain", {} }); sourceVals.push_back(0);
        bool seen[afx::bus::kLabels] = {};
        for (int pass = 0; pass < 2; ++pass)   // live senders first, voices before music names
            for (int i = 0; i < n; ++i) {
                const int lb = inf[i].label;
                if (seen[lb] || inf[i].alive != (pass == 0)) continue;
                seen[lb] = true;
                source.list.push_back({ nm[lb + 1], inf[i].alive ? "SI Chord Sender, live" : "SI Chord Sender, no audio", {} });
                sourceVals.push_back(lb + 1);
            }
        if (cur > 0 && !seen[cur - 1]) { source.list.push_back({ nm[cur], "not found: add SI Chord Sender", {} }); sourceVals.push_back(cur); }
        source.current = 0;
        for (size_t i = 0; i < sourceVals.size(); ++i) if (sourceVals[i] == cur) source.current = (int)i;
    }

    void onMeter(uint32_t p, float v) override {
        if (p == oVoice) voice = v;
        else if (p == oActive) talking = v > 0.5f;
        else if (p == oTotal) total = v;
        else if (p == oListen) link = (int)std::lround(v);
        else if (p >= oCut0 && p < oCut0 + kBands) cut[p - oCut0] = v;
        else if (p >= oMusic0 && p < oMusic0 + kBands) { float& m = mus[p - oMusic0]; m = follow(m, v, 0.8f); }
        else if (p >= oVoiceB0 && p < oVoiceB0 + kBands) { float& m = vce[p - oVoiceB0]; m = follow(m, v, 0.8f); }
        const auto now = std::chrono::steady_clock::now();
        if (now - last >= std::chrono::milliseconds(50)) { last = now; hRed[hpos] = total; hpos = (hpos + 1) % kHist; }
    }

    bool bodyPress(double x, double y, uint32_t) override {
        refreshSource();
        const int pick = source.press(x, y);
        if (pick >= 0 && pick < (int)sourceVals.size()) { setValue(tkSource, (float)sourceVals[pick]); return true; }
        return pick != -2;
    }
    bool bodyMotion(double x, double y) override { return source.motion(x, y); }

    void drawBody() override
    {
        static bool first = true;
        if (first) { first = false; for (int k = 0; k < kBands; ++k) { mus[k] = vce[k] = -90.f; } }
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        char b[96];
        // ---- six bands of the music, the voice in each, and the cut ----
        const float gx = kSX + 54, gy = kSY + 44, gw = 500, gh = 196;
        const float lo = -66.f, hi = 0.f;
        auto py = [&](float d) { return gy + gh * (1.f - (std::fmax(lo, std::fmin(hi, d)) - lo) / (hi - lo)); };
        for (float d = -60.f; d <= 0.f; d += 12.f) {
            beginPath(); moveTo(gx, py(d)); lineTo(gx + gw, py(d)); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke();
            std::snprintf(b, sizeof b, "%.0f", d);
            Surface::text(*this, gx - 8, py(d), b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        const float slot = gw / kBands;
        static const char* const names[kBands] = { "200", "400", "800", "1.6k", "3.2k", "6.4k" };
        for (int k = 0; k < kBands; ++k) {
            const float cx = gx + slot * (k + 0.5f), bw = slot * 0.46f;
            // the music as it comes in (dim), and what's left after the cut (bright)
            const float top = py(mus[k]), after = py(mus[k] - cut[k]), base = py(lo);
            beginPath(); roundedRect(cx - bw * 0.5f, top, bw, base - top, 4); fillColor(withAlpha(T.accent2, 0.18f)); fill();
            beginPath(); roundedRect(cx - bw * 0.5f, after, bw, base - after, 4);
            fillPaint(linearGradient(cx, base, cx, after, withAlpha(T.accent2, 0.55f), withAlpha(T.accent2, 0.95f))); fill();
            if (cut[k] > 0.3f) {   // the bite taken out for the voice
                beginPath(); rect(cx - bw * 0.5f, top, bw, after - top); fillColor(withAlpha(T.onAir, 0.35f)); fill();
                std::snprintf(b, sizeof b, "-%.1f", cut[k]);
                Surface::text(*this, cx, top - 10, b, 11, T.ink, true);
            }
            // the voice in this band
            if (vce[k] > lo) {
                const float vy = py(vce[k]);
                beginPath(); moveTo(cx - slot * 0.4f, vy); lineTo(cx + slot * 0.4f, vy);
                strokeColor(withAlpha(T.accent, 0.35f)); strokeWidth(7.f); lineCap(ROUND); stroke();
                strokeColor(T.accent); strokeWidth(2.5f); stroke();
            }
            Surface::text(*this, cx, gy + gh + 14, names[k], 11, T.inkSoft, false);
        }
        Surface::text(*this, gx, kSY + 20, "Music in each band, the voice (line), and the room made for it", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        // ---- status ----
        const float rx = kSX + 600;
        const Color good(120, 230, 160);
        Surface::inset(*this, rx, kSY + 26, 226, 30, 15, T.well);
        beginPath(); circle(rx + 16, kSY + 41, 4.5f); fillColor(talking ? good : T.inkSoft); fill();
        Surface::text(*this, rx + 28, kSY + 41, talking ? "Talking: making room" : "Quiet: music as is", 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        const int src = (int)std::lround(vals[tkSource]);
        const char* const* nm = sourceNames();
        Color lc = T.inkSoft;
        if (src == 0) std::snprintf(b, sizeof b, "Voice from the sidechain");
        else if (link == 1) { std::snprintf(b, sizeof b, "Hearing \"%s\" (SI Chord Sender)", nm[src]); lc = good; }
        else { std::snprintf(b, sizeof b, "\"%s\" isn't sending: add SI Chord Sender", nm[src]); lc = Color(255, 176, 96); }
        Surface::text(*this, rx, kSY + 74, b, 11, lc, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, rx, kSY + 104, "Music stepped back", 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        std::snprintf(b, sizeof b, total > 0.05f ? "-%.1f dB" : "0 dB", total);
        Surface::text(*this, rx, kSY + 134, b, 30, total > 0.05f ? T.accent2 : T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (voice > -89.f) std::snprintf(b, sizeof b, "Voice %.0f dB", voice); else std::snprintf(b, sizeof b, "No voice");
        Surface::text(*this, rx + 226, kSY + 134, b, 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        // the last ten seconds of reduction
        const float hx = rx, hy = kSY + 164, hw = 226, hh = 82;
        Surface::inset(*this, hx, hy, hw, hh, 10, T.wellDeep);
        beginPath(); moveTo(hx, hy + 4);
        for (int k = 0; k < kHist; ++k) lineTo(hx + hw * k / (kHist - 1.f), hy + 4 + (hh - 8) * std::fmin(1.f, hRed[(hpos + k) % kHist] / 24.f));
        lineTo(hx + hw, hy + 4); closePath(); fillColor(withAlpha(T.accent2, 0.45f)); fill();
        Surface::text(*this, hx, hy + hh + 14, "last 10 s (down = more room)", 10, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::glass(*this, kSX, kSY, kSW, kSH);
        refreshSource();
        source.draw(*this);
    }
    void drawOverlay() override { source.drawList(*this); }
};

UI* createUI() { return new UITalkover(); }

END_NAMESPACE_DISTRHO
