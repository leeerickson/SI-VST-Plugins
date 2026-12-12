// SI EQ - UI. The screen draws the EQ curve over a live spectrum (before: shaded, after: line),
// with a handle for each band: drag left/right for frequency, up/down for gain, scroll over a bell
// to change its width (Q). Double-click a handle to reset it. A dynamic bell shows its range as a
// bar and the curve moves with it. The knobs underneath show the same settings, one column per
// band, with each bell's Threshold and Range in the last row.
#include "DistrhoUI.hpp"
#include "ChordBus.hpp"
#include "FxSpaceDyn.hpp"
#include "UiKit.hpp"
#include "FxUIBase.hpp"

START_NAMESPACE_DISTRHO

using namespace afx;

static constexpr float kSX = 24, kSY = 76, kSW = DISTRHO_UI_DEFAULT_WIDTH - 48, kSH = 278;
static constexpr float kX0 = kSX + 50, kX1 = kSX + kSW - 30, kY0 = kSY + 44, kY1 = kSY + kSH - 36;

static std::vector<Preset> eqPresets() {
    return {
        { "Telephone (300 Hz-3.4 kHz)", "the classic phone band",   { {eqHpOn,1}, {eqHpFreq,300}, {eqHpSlope,2}, {eqLpOn,1}, {eqLpFreq,3400}, {eqLpSlope,2}, {eqP2Freq,1500}, {eqP2Gain,3}, {eqP2Q,0.7f} } },
        { "AM Radio (200 Hz-5 kHz)",    "old broadcast band",       { {eqHpOn,1}, {eqHpFreq,200}, {eqHpSlope,1}, {eqLpOn,1}, {eqLpFreq,5000}, {eqLpSlope,1}, {eqP2Freq,2000}, {eqP2Gain,2} } },
        { "Broadcast Voice",            "clean low end, presence",  { {eqHpOn,1}, {eqHpFreq,80}, {eqP1Freq,200}, {eqP1Gain,-2}, {eqP3Freq,3000}, {eqP3Gain,3}, {eqP3Q,0.8f}, {eqHsFreq,10000}, {eqHsGain,2} } },
        { "Podcast Clarity",            "less mud, more words",     { {eqHpOn,1}, {eqHpFreq,90}, {eqP1Freq,300}, {eqP1Gain,-3}, {eqP1Q,1.2f}, {eqP3Freq,5000}, {eqP3Gain,2.5f}, {eqP3Q,0.9f} } },
        { "Vocal Presence",             "forward and airy",         { {eqHpOn,1}, {eqHpFreq,100}, {eqP3Freq,3000}, {eqP3Gain,3}, {eqHsFreq,12000}, {eqHsGain,2} } },
        { "De-Mud (-3 dB @ 300 Hz)",    "clears the boxy middle",   { {eqP1Freq,300}, {eqP1Gain,-3}, {eqP1Q,1.f} } },
        { "Add Air (+3 dB @ 12 kHz)",   "high shelf sparkle",       { {eqHsFreq,12000}, {eqHsGain,3} } },
        { "Loudness Contour",           "equal-loudness boost for quiet listening", { {eqLsFreq,100}, {eqLsGain,6}, {eqHsFreq,10000}, {eqHsGain,4} } },
        { "Smile Curve",                "scooped mids",             { {eqLsFreq,80}, {eqLsGain,4}, {eqP2Freq,1000}, {eqP2Gain,-2}, {eqP2Q,0.7f}, {eqHsFreq,8000}, {eqHsGain,4} } },
        { "Kick Punch",                 "thump, less box, click",   { {eqP1Freq,60}, {eqP1Gain,4}, {eqP1Q,1.2f}, {eqP2Freq,400}, {eqP2Gain,-4}, {eqP2Q,1.5f}, {eqP3Freq,4000}, {eqP3Gain,3}, {eqP3Q,1.5f} } },
        { "Hum Notch (60 Hz)",          "mains hum, North America", { {eqP1Freq,60}, {eqP1Gain,-18}, {eqP1Q,18}, {eqP2Freq,120}, {eqP2Gain,-12}, {eqP2Q,18}, {eqP3Freq,180}, {eqP3Gain,-8}, {eqP3Q,18} } },
        { "Hum Notch (50 Hz)",          "mains hum, Europe / Asia", { {eqP1Freq,50}, {eqP1Gain,-18}, {eqP1Q,18}, {eqP2Freq,100}, {eqP2Gain,-12}, {eqP2Q,18}, {eqP3Freq,150}, {eqP3Gain,-8}, {eqP3Q,18} } },
        { "Rumble Filter (30 Hz)",      "steep high-pass",          { {eqHpOn,1}, {eqHpFreq,30}, {eqHpSlope,2} } },
        { "De-Harsh (dynamic)",         "3.5 kHz dips only when harsh", { {eqP3Freq,3500}, {eqP3Q,1.5f}, {eqD3Thr,-30}, {eqD3Range,-6} } },
        { "Tame Boom (dynamic)",        "150 Hz dips on boomy notes",   { {eqP1Freq,150}, {eqP1Q,1.2f}, {eqD1Thr,-24}, {eqD1Range,-6} } },
        { "Soft De-Ess (dynamic)",      "6.5 kHz dips on S sounds",     { {eqP3Freq,6500}, {eqP3Q,2}, {eqD3Thr,-32}, {eqD3Range,-8}, {eqDynAttack,2}, {eqDynRelease,60} } },
        { "Room for the Voice",         "music: 2.5 kHz dips while they talk", { {eqP2Freq,2500}, {eqP2Q,0.8f}, {eqD2Thr,-42}, {eqD2Range,-6}, {eqDynAttack,15}, {eqDynRelease,400} } },
        { "Start Fresh",                "flat",                     { } },
    };
}

// the seven handles: which parameters each one drives
struct Node { uint32_t freq, gain, q, on; const char* name; };
static const Node kNodes[7] = {
    { eqHpFreq, 9999, 9999, eqHpOn, "HP" }, { eqLsFreq, eqLsGain, 9999, 9999, "LS" },
    { eqP1Freq, eqP1Gain, eqP1Q, 9999, "1" }, { eqP2Freq, eqP2Gain, eqP2Q, 9999, "2" }, { eqP3Freq, eqP3Gain, eqP3Q, 9999, "3" },
    { eqHsFreq, eqHsGain, 9999, 9999, "HS" }, { eqLpFreq, 9999, 9999, eqLpOn, "LP" } };
static const Color kNodeCol[7] = { Color(150, 160, 255), Color(120, 230, 120), Color(255, 190, 70), Color(255, 120, 90), Color(240, 100, 200), Color(80, 210, 255), Color(150, 160, 255) };

class UIEQ : public FxUIBase
{
public:
    UIEQ()
        : FxUIBase(kEqCount, &EqEngine::info, Color(150, 240, 64), Color(40, 196, 255), "SI", "EQ", kGlyphEq)
    {
        const float cw = 115.f, cx0 = kSX + 57, r1 = 418, r2 = 493, r3 = 568, kr = 13;
        auto col = [&](int i) { return cx0 + cw * i; };
        knob(eqHpFreq, col(0), r1, kr, "Freq", T.ink);  knob(eqHpSlope, col(0), r2, kr, "Slope", T.ink);  toggle(eqHpOn, col(0) - 30, r3 - 13, 70, "On");
        knob(eqLsFreq, col(1), r1, kr, "Freq", T.ink);  knob(eqLsGain, col(1), r2, kr, "Gain", T.accent);
        const uint32_t bf[3] = { eqP1Freq, eqP2Freq, eqP3Freq };
        for (int b = 0; b < 3; ++b) { knob(bf[b], col(2 + b), r1, kr, "Freq", T.ink); knob(bf[b] + 1, col(2 + b), r2, kr, "Gain", T.accent); knob(bf[b] + 2, col(2 + b), r3, kr, "Q", T.ink); }
        knob(eqHsFreq, col(5), r1, kr, "Freq", T.ink);  knob(eqHsGain, col(5), r2, kr, "Gain", T.accent);
        knob(eqLpFreq, col(6), r1, kr, "Freq", T.ink);  knob(eqLpSlope, col(6), r2, kr, "Slope", T.ink);  toggle(eqLpOn, col(6) - 30, r3 - 13, 70, "On");
        knob(eqOutput, col(7), r1 + 30, 22, "Output", T.ink);
        // dynamic bells: threshold and range under each bell, attack and release under Output
        const float r4 = 650;
        for (int b = 0; b < 3; ++b) {
            knob(eqD1Thr + 2 * b,   col(2 + b) - 26, r4, 11, "Thresh", T.ink);
            knob(eqD1Range + 2 * b, col(2 + b) + 26, r4, 11, "Range", T.accent2);
        }
        knob(eqDynAttack,  col(7) - 26, r4, 11, "Attack", T.ink);
        knob(eqDynRelease, col(7) + 26, r4, 11, "Release", T.ink);
        keepOutOfPresets(eqDynKey);   // which track it listens to is routing, not a sound
        presets(eqPresets(), 330);
        keyMenu.place(616, 22, 340, 36, 340); keyMenu.alignRight = true; keyMenu.label = "Dynamics hear"; keyMenu.nameX = 104.f;
        finish();
        for (int w = 0; w < 2; ++w) for (int k = 0; k < kEqSpecBands; ++k) spec[w][k] = -120.f;
    }

protected:
    float out = -60.f, dynNow[3] = {}, spec[2][kEqSpecBands];
    int keyState = 0;
    PresetMenu keyMenu;
    std::vector<int> keyVals;
    int drag = -1, hover = -1, lastNode = -1;
    uint32_t lastTime = 0;
    double dragX = 0, dragY = 0;
    void onMeter(uint32_t p, float v) override {
        if (p == eqOutLvl) out = follow(out, v);
        else if (p >= eqD1Now && p <= eqD3Now) dynNow[p - eqD1Now] = v;
        else if (p == eqKeyState) keyState = (int)std::lround(v);
        else if (p >= eqSpecPre0 && p < eqSpecPre0 + kEqSpecBands) spec[0][p - eqSpecPre0] = v;
        else if (p >= eqSpecPost0 && p < eqSpecPost0 + kEqSpecBands) spec[1][p - eqSpecPost0] = v;
    }
    bool bellDynamic(int b) const { return std::fabs(vals[eqD1Range + 2 * b]) > 0.01f; }

    // "Dynamics hear": this track, or one of the SI Chord Senders on the bus right now
    void refreshKey() {
        afx::bus::SenderInfo inf[afx::bus::kSlots];
        const int n = afx::bus::list(inf, afx::bus::kSlots);
        const int cur = (int)std::lround(vals[eqDynKey]);
        keyMenu.list.clear(); keyVals.clear();
        keyMenu.list.push_back({ "This track", "the band's own level", {} }); keyVals.push_back(0);
        bool seen[afx::bus::kLabels] = {};
        for (int pass = 0; pass < 2; ++pass)
            for (int i = 0; i < n; ++i) {
                const int lb = inf[i].label;
                if (lb + 1 >= 21 || seen[lb] || inf[i].alive != (pass == 0)) continue;
                seen[lb] = true;
                keyMenu.list.push_back({ kEqKeyNames[lb + 1], inf[i].alive ? "SI Chord Sender, live" : "SI Chord Sender, no audio", {} });
                keyVals.push_back(lb + 1);
            }
        if (cur > 0 && cur < 21 && !seen[cur - 1]) { keyMenu.list.push_back({ kEqKeyNames[cur], "not found: add SI Chord Sender", {} }); keyVals.push_back(cur); }
        keyMenu.current = 0;
        for (size_t i = 0; i < keyVals.size(); ++i) if (keyVals[i] == cur) keyMenu.current = (int)i;
    }
    void drawOverlay() override { keyMenu.drawList(*this); }

    static float xAt(double f) { return kX0 + (kX1 - kX0) * (float)(std::log10(f / 20.0) / 3.0); }
    static double fAt(double x) { return 20.0 * std::pow(1000.0, (x - kX0) / (kX1 - kX0)); }
    static float yAt(double db) { return kY0 + (kY1 - kY0) * (float)((18.0 - db) / 36.0); }
    static double dbAt(double y) { return 18.0 - 36.0 * (y - kY0) / (kY1 - kY0); }

    void nodePos(int i, float& x, float& y) const {
        const Node& n = kNodes[i];
        x = xAt(vals[n.freq]);
        y = n.gain != 9999 ? yAt(vals[n.gain]) : yAt(0.0);
    }
    int nodeAt(double x, double y) const {
        for (int i = 6; i >= 0; --i) { float nx, ny; nodePos(i, nx, ny); if ((x - nx) * (x - nx) + (y - ny) * (y - ny) < 13.0 * 13.0) return i; }
        return -1;
    }
    bool nodeOn(int i) const {
        const Node& n = kNodes[i];
        if (n.on != 9999) return vals[n.on] > 0.5f;
        return std::fabs(vals[n.gain]) > 0.01f;
    }

    bool bodyPress(double x, double y, uint32_t time) override {
        if (!keyMenu.open) refreshKey();
        const int pick = keyMenu.press(x, y);
        if (pick >= 0 && pick < (int)keyVals.size()) { setValue(eqDynKey, (float)keyVals[pick]); return true; }
        if (pick != -2) return true;
        const int i = nodeAt(x, y);
        if (i < 0) return false;
        const Node& n = kNodes[i];
        const bool dbl = i == lastNode && time - lastTime < 350;
        lastNode = i; lastTime = time;
        if (dbl) {   // reset: bells/shelves to 0 dB, cuts switched off
            if (n.gain != 9999) setValue(n.gain, 0.f);
            if (n.on != 9999) setValue(n.on, 0.f);
            return true;
        }
        if (n.on != 9999 && vals[n.on] < 0.5f) setValue(n.on, 1.f);   // grabbing a cut turns it on
        drag = i; editParameter(n.freq, true); if (n.gain != 9999) editParameter(n.gain, true);
        return true;
    }
    bool bodyRelease() override {
        if (drag < 0) return false;
        const Node& n = kNodes[drag];
        editParameter(n.freq, false); if (n.gain != 9999) editParameter(n.gain, false);
        drag = -1; return true;
    }
    bool bodyMotion(double x, double y) override {
        if (drag >= 0) {
            const Node& n = kNodes[drag];
            setValue(n.freq, (float)fAt(std::fmax(kX0, std::fmin(kX1, x))), false);
            if (n.gain != 9999) setValue(n.gain, (float)dbAt(std::fmax(kY0, std::fmin(kY1, y))), false);
            return true;
        }
        if (keyMenu.motion(x, y)) return true;
        const int h = nodeAt(x, y);
        if (h != hover) { hover = h; return true; }
        return false;
    }
    bool bodyScroll(double x, double y, double dy) override {
        const int i = nodeAt(x, y);
        if (i < 0) return false;
        const Node& n = kNodes[i];
        if (n.q != 9999) setValue(n.q, vals[n.q] * std::pow(1.15f, (float)dy));
        else setValue(n.freq, vals[n.freq] * std::pow(2.f, (float)dy / 12.f));
        return true;
    }

    void drawBody() override
    {
        Surface::screen(*this, kSX, kSY, kSW, kSH);
        static const double marks[] = { 30, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        static const char* ml[] = { "30", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
        for (int i = 0; i < 10; ++i) {
            const float x = xAt(marks[i]);
            beginPath(); moveTo(x, kY0); lineTo(x, kY1); strokeColor(Color(255, 255, 255, 0.06f)); strokeWidth(1.f); stroke();
            Surface::text(*this, x, kY1 + 16, ml[i], 10, T.inkSoft);
        }
        for (int db = 18; db >= -18; db -= 6) {
            const float y = yAt(db);
            beginPath(); moveTo(kX0, y); lineTo(kX1, y); strokeColor(Color(255, 255, 255, db == 0 ? 0.20f : 0.06f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%+d", db); Surface::text(*this, kX0 - 8, y, b, 10, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        // the live spectrum, on its own scale (0 dB at the top, -90 at the bottom), tilted +3 dB per
        // octave around 1 kHz so music looks roughly level: before the EQ shaded, after it a line
        {
            auto sy = [&](float db, int k) { const float t = db + 3.f * (k - 17) / 3.f; return kY1 - (kY1 - kY0) * std::fmax(0.f, std::fmin(1.f, (t + 90.f) / 90.f)); };
            bool any = false; for (int k = 0; k < kEqSpecBands; ++k) any |= spec[0][k] > -100.f || spec[1][k] > -100.f;
            if (any) {
                save(); intersectScissor(kX0, kY0, kX1 - kX0, kY1 - kY0);
                beginPath(); moveTo(xAt(eqBandHz(0)), kY1);
                for (int k = 0; k < kEqSpecBands; ++k) lineTo(xAt(eqBandHz(k)), sy(spec[0][k], k));
                lineTo(xAt(eqBandHz(kEqSpecBands - 1)), kY1); closePath();
                fillPaint(linearGradient(0, kY0, 0, kY1, Color(255, 255, 255, 0.13f), Color(255, 255, 255, 0.03f))); fill();
                beginPath();
                for (int k = 0; k < kEqSpecBands; ++k) { const float x = xAt(eqBandHz(k)), y = sy(spec[1][k], k); if (k == 0) moveTo(x, y); else lineTo(x, y); }
                strokeColor(withAlpha(T.accent2, 0.75f)); strokeWidth(1.6f); lineJoin(ROUND); stroke();
                restore();
            }
        }
        if ((int)std::lround(vals[eqDynKey]) > 0) {
            const int k = (int)std::lround(vals[eqDynKey]);
            char kt[64]; Color kc = T.inkSoft;
            if (keyState == 1) { std::snprintf(kt, sizeof kt, "Dynamics hear \"%s\"", kEqKeyNames[k]); kc = Color(120, 230, 160); }
            else if (keyState == 2) { std::snprintf(kt, sizeof kt, "\"%s\" isn't sending: hearing this track", kEqKeyNames[k]); kc = Color(255, 176, 96); }
            else std::snprintf(kt, sizeof kt, "Dynamics hear \"%s\"", kEqKeyNames[k]);
            Surface::text(*this, kSX + kSW - 110, kSY + 24, kt, 11, kc, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        char ol[24]; if (out <= -59.f) std::snprintf(ol, sizeof ol, "silent"); else std::snprintf(ol, sizeof ol, "%.1f dB", out);
        Surface::text(*this, kSX + kSW - 22, kSY + 24, ol, 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        if (hover >= 0 || drag >= 0) {
            const int i = drag >= 0 ? drag : hover; const Node& n = kNodes[i];
            char t[64];
            const float f = vals[n.freq];
            char fs[16]; if (f >= 1000) std::snprintf(fs, sizeof fs, "%.2f kHz", f / 1000); else std::snprintf(fs, sizeof fs, "%.0f Hz", f);
            if (n.q != 9999 && bellDynamic(i - 2)) std::snprintf(t, sizeof t, "Bell %s  \xC2\xB7  %s  \xC2\xB7  %+.1f dB, moves %+.0f dB above %.0f dB", n.name, fs, vals[n.gain], vals[eqD1Range + 2 * (i - 2)], vals[eqD1Thr + 2 * (i - 2)]);
            else if (n.q != 9999) std::snprintf(t, sizeof t, "Bell %s  \xC2\xB7  %s  \xC2\xB7  %+.1f dB  \xC2\xB7  Q %.2f", n.name, fs, vals[n.gain], vals[n.q]);
            else if (n.gain != 9999) std::snprintf(t, sizeof t, "%s shelf  \xC2\xB7  %s  \xC2\xB7  %+.1f dB", i == 1 ? "Low" : "High", fs, vals[n.gain]);
            else std::snprintf(t, sizeof t, "%s  \xC2\xB7  %s  \xC2\xB7  %s", i == 0 ? "High-pass" : "Low-pass", fs, nodeOn(i) ? "on" : "off");
            Surface::text(*this, kSX + 22, kSY + 24, t, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        } else Surface::text(*this, kSX + 22, kSY + 24, "Drag a handle; scroll over a bell to change its width", 13, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        save(); intersectScissor(kX0, kY0, kX1 - kX0, kY1 - kY0);
        const double fs = 48000.0;
        bool moving = false; for (int b = 0; b < 3; ++b) moving |= bellDynamic(b) && std::fabs(dynNow[b]) > 0.05f;
        float cy[321];
        for (int k = 0; k <= 320; ++k) cy[k] = yAt(EqEngine::responseDb(vals, fs, 20.0 * std::pow(1000.0, k / 320.0), dynNow));
        if (moving) {   // where the curve sits at rest
            beginPath();
            for (int k = 0; k <= 320; ++k) { const double f = 20.0 * std::pow(1000.0, k / 320.0); const float x = xAt(f), y = yAt(EqEngine::responseDb(vals, fs, f)); if (k == 0) moveTo(x, y); else lineTo(x, y); }
            strokeColor(withAlpha(T.ink, 0.35f)); strokeWidth(1.2f); stroke();
        }
        beginPath();
        for (int k = 0; k <= 320; ++k) { const float x = xAt(20.0 * std::pow(1000.0, k / 320.0)); if (k == 0) moveTo(x, cy[k]); else lineTo(x, cy[k]); }
        const float zy = yAt(0.0);
        lineTo(kX1, zy); lineTo(kX0, zy); closePath();
        fillPaint(linearGradient(0, kY0, 0, kY1, withAlpha(T.accent, 0.30f), withAlpha(T.accent2, 0.30f))); fill();
        beginPath();
        for (int k = 0; k <= 320; ++k) { const float x = xAt(20.0 * std::pow(1000.0, k / 320.0)); if (k == 0) moveTo(x, cy[k]); else lineTo(x, cy[k]); }
        strokeColor(withAlpha(T.accent, 0.35f)); strokeWidth(7.f); lineJoin(ROUND); stroke();
        strokeColor(lighter(T.accent, 0.2f)); strokeWidth(2.2f); stroke();
        // dynamic bells: a bar from rest to the end of the range, a ring where the bell is now
        for (int b = 0; b < 3; ++b) {
            if (!bellDynamic(b)) continue;
            const Node& n = kNodes[2 + b];
            const float x = xAt(vals[n.freq]), y0 = yAt(vals[n.gain]), y1 = yAt(std::fmax(-18.f, std::fmin(18.f, vals[n.gain] + vals[eqD1Range + 2 * b])));
            beginPath(); roundedRect(x - 2.5f, std::fmin(y0, y1), 5, std::fabs(y1 - y0), 2.5f); fillColor(withAlpha(kNodeCol[2 + b], 0.45f)); fill();
            beginPath(); circle(x, yAt(vals[n.gain] + dynNow[b]), 5.5f); strokeColor(kNodeCol[2 + b]); strokeWidth(2.f); stroke();
        }
        restore();
        for (int i = 0; i < 7; ++i) {
            float x, y; nodePos(i, x, y);
            const bool on = nodeOn(i), hot = i == hover || i == drag;
            const Color c = kNodeCol[i];
            const float r = hot ? 10.f : 8.f;
            beginPath(); circle(x, y + 2, r + 5); fillPaint(radialGradient(x, y + 2, r * 0.5f, r + 6, Color(0, 0, 0, 0.5f), Color(0, 0, 0, 0.f))); fill();
            beginPath(); circle(x, y, r);
            if (on) { fillPaint(radialGradient(x - r * 0.3f, y - r * 0.4f, 1, r * 1.3f, lighter(c, 0.5f), c)); fill(); }
            else { fillColor(Color(0, 0, 0, 0.35f)); fill(); strokeColor(withAlpha(c, 0.8f)); strokeWidth(1.6f); stroke(); }
            Surface::text(*this, x, y + 0.5f, kNodes[i].name, 9, on ? textOn(c) : withAlpha(c, 0.9f), true);
        }
        Surface::glass(*this, kSX, kSY, kSW, kSH);
        // column headings
        static const char* heads[8] = { "High-pass", "Low shelf", "Bell 1", "Bell 2", "Bell 3", "High shelf", "Low-pass", "Output" };
        for (int i = 0; i < 8; ++i) Surface::text(*this, kSX + 57 + 115.f * i, 376, heads[i], 12, i < 7 ? kNodeCol[i] : T.ink, true);
        // the dynamic row
        beginPath(); moveTo(kSX + 4, 612); lineTo(kSX + kSW - 4, 612); strokeColor(Color(255, 255, 255, 0.07f)); strokeWidth(1.f); stroke();
        Surface::text(*this, kSX + 6, 636, "Dynamic bells", 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kSX + 6, 656, "Thresh: where a bell starts to move.", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kSX + 6, 672, "Range: how far (minus dips, plus lifts).", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kSX + 6, 688, "0 dB range = a normal bell.", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (!keyMenu.open) refreshKey();
        keyMenu.draw(*this);
    }
};

UI* createUI() { return new UIEQ(); }

END_NAMESPACE_DISTRHO
