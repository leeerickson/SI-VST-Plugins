// Mid Echo - UI
// Left: the band the echoes live in, with draggable low/high handles (same as Mid Verb).
// Right: the echo map - every repeat drawn at its real time and level; in ping-pong
// the left repeats sit above the line and the right repeats below it.
// Five knobs underneath; Sync and Ping-Pong switches in the header.
#include "DistrhoUI.hpp"
#include "MidEchoDSP.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc meDesc(uint32_t i) {
    const MidEchoParamInfo p = getMidEchoParamInfo(i);
    if (i == meDivision) return { p.min, p.max, p.def, false, false, "enum" };
    if (i == meSync || i == mePingPong) return { p.min, p.max, p.def, false, true, "" };
    return { p.min, p.max, p.def, p.log, false, p.unit };
}

static constexpr float kW = DISTRHO_UI_DEFAULT_WIDTH, kH = DISTRHO_UI_DEFAULT_HEIGHT;
// band window
static constexpr float kWX = 24, kWY = 76, kWW = 420, kWH = 250;
static constexpr float kPlotX0 = kWX + 22, kPlotX1 = kWX + kWW - 22, kPlotTop = kWY + 50, kPlotBot = kWY + kWH - 34;
// echo map
static constexpr float kMX = 456, kMY = 76, kMW = 420, kMH = 250;
static constexpr float kMapX0 = kMX + 22, kMapX1 = kMX + kMW - 22, kMapTop = kMY + 50, kMapBot = kMY + kMH - 34;

// Suggested starting points (division index: 0 1/16, 1 1/8T, 2 1/8, 3 1/8D, 4 1/4T, 5 1/4, 6 1/4D, 7 1/2, 8 1 bar).
// Anything a preset doesn't list goes back to its default.
static std::vector<Preset> echoPresets() {
    return {
        { "Slapback",          "quick 50s double",        { {meSync,0}, {meTime,110}, {meFeedback,10}, {meMix,30}, {meLowCut,200}, {meHighCut,5000}, {meWobble,10} } },
        { "Vocal Quarter",     "sits behind the voice",   { {meDivision,5}, {meFeedback,30}, {meMix,22}, {meDuck,60} } },
        { "Dotted Eighth",     "the rhythmic classic",    { {meDivision,3}, {meFeedback,40}, {meMix,25}, {meDuck,40} } },
        { "Ping-Pong Eighths", "bounces side to side",    { {meDivision,2}, {mePingPong,1}, {meFeedback,45}, {meMix,25}, {meDuck,30} } },
        { "Tape Echo",         "warm, wobbly repeats",    { {meSync,0}, {meTime,320}, {meFeedback,55}, {meMix,30}, {meLowCut,250}, {meHighCut,3000}, {meWobble,55} } },
        { "Telephone Echo",    "thin and lo-fi",          { {meDivision,2}, {meFeedback,35}, {meMix,30}, {meLowCut,800}, {meHighCut,2500}, {meWobble,20} } },
        { "Dub Throw",         "long, dark, spinning",    { {meDivision,6}, {mePingPong,1}, {meFeedback,75}, {meMix,35}, {meHighCut,2500}, {meWobble,30} } },
        { "Subtle Space",      "depth without echoes",    { {meDivision,0}, {meFeedback,15}, {meMix,12}, {meDuck,70} } },
        { "Ambient Wash",      "slow, wide trails",       { {meDivision,7}, {mePingPong,1}, {meFeedback,65}, {meMix,25}, {meHighCut,3500}, {meWobble,25}, {meDuck,50} } },
        { "Start Fresh",       "back to defaults",        { } },
    };
}

class UIMidEcho : public UI
{
public:
    UIMidEcho()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)
    {
        // signature colour: gold -> coral
        T.accent = Color(255, 196, 58); T.accent2 = Color(255, 94, 98);
        gEnumNames = kDivNames; gEnumCount = kDivCount;
        loadFonts(*this);
        surf.onSet = [this](uint32_t p, float v) {
            if (p == meDivision) v = std::round(v);
            vals[p] = v; setParameterValue(p, v);
            if (p == meSync) surf.page = v > 0.5f ? 1 : 2;
            rematch();
            repaint();
        };
        menu.list = echoPresets();
        menu.place(298, 22, 236, 36, 380);
        for (uint32_t i = 0; i < kMidEchoParamCount; ++i) { const MidEchoParamInfo in = getMidEchoParamInfo(i); defs[i] = in.def; settable[i] = !in.output; }
        surf.onEdit = [this](uint32_t p, bool s) { editParameter(p, s); };

        surf.add(kToggle, meSync,     560, 26, 110, 28, "Tempo Sync", meDesc(meSync),     T.accent);
        surf.add(kToggle, mePingPong, 726, 26, 110, 28, "Ping-Pong",  meDesc(mePingPong), T.accent);

        const float y = 410;
        auto& m = surf.add(kKnob, meMix,      110, y, 30, 0, "Mix",      meDesc(meMix),      T.accent); m.hint = "How loud the echoes are";
        auto& d = surf.add(kKnob, meDivision, 280, y, 30, 0, "Time",     meDesc(meDivision), T.accent, 1); d.hint = "Note value, locked to your tempo";
        auto& t = surf.add(kKnob, meTime,     280, y, 30, 0, "Time",     meDesc(meTime),     T.accent, 2); t.hint = "Gap between repeats";
        auto& f = surf.add(kKnob, meFeedback, 450, y, 30, 0, "Feedback", meDesc(meFeedback), T.accent); f.hint = "How many repeats you hear";
        auto& w = surf.add(kKnob, meWobble,   620, y, 30, 0, "Wobble",   meDesc(meWobble),   T.ink);    w.hint = "Tape-style drift in pitch";
        auto& k = surf.add(kKnob, meDuck,     790, y, 30, 0, "Duck",     meDesc(meDuck),     T.ink);    k.hint = "Echoes step back while you talk";

        for (uint32_t i = 0; i < kMidEchoParamCount; ++i) {
            const MidEchoParamInfo info = getMidEchoParamInfo(i);
            if (!info.output) { vals[i] = info.def; surf.setValue(i, info.def); }
        }
        surf.page = vals[meSync] > 0.5f ? 1 : 2;
        rematch();
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index == meEchoLevel) { echo = value > echo ? value : echo * 0.85f + value * 0.15f; repaint(); return; }
        if (index == meDuckGR)    { duck = value > duck ? value : duck * 0.8f + value * 0.2f; repaint(); return; }
        if (index == meTempo)     { if (value != bpm) { bpm = value; repaint(); } return; }
        if (index < kMidEchoParamCount) vals[index] = value;
        if (index == meSync) surf.page = value > 0.5f ? 1 : 2;
        surf.setValue(index, value);
        rematch();
        repaint();
    }

    void onNanoDisplay() override
    {
        background(*this, kW, kH);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, "MID", "ECHO", kGlyphEcho);
        drawBand();
        drawMap();
        Surface::glass(*this, kWX, kWY, kWW, kWH, 18.f);
        Surface::glass(*this, kMX, kMY, kMW, kMH, 18.f);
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
        if (ev.button == 1 && ev.press) {
            const int h = handleAt(x, y);
            if (h >= 0) {
                const uint32_t p = h == 0 ? meLowCut : meHighCut;
                const bool dbl = h == lastHandle && ev.time - lastTime < 350;
                lastHandle = h; lastTime = ev.time;
                editParameter(p, true);
                if (dbl) { setCut(p, getMidEchoParamInfo(p).def); editParameter(p, false); return true; }
                dragHandle = h;
                return true;
            }
        }
        if (ev.button == 1 && !ev.press && dragHandle >= 0) {
            editParameter(dragHandle == 0 ? meLowCut : meHighCut, false);
            dragHandle = -1; repaint(); return true;
        }
        if (surf.mouse(ev.button, ev.press, x, y, ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = drawScale();
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (menu.motion(x, y)) { repaint(); return true; }
        if (dragHandle >= 0) { setCut(dragHandle == 0 ? meLowCut : meHighCut, (float)freqAt(x)); return true; }
        const int h = handleAt(x, y);
        if (h != hoverHandle) { hoverHandle = h; repaint(); }
        if (surf.motion(x, y, ev.mod)) { repaint(); return true; }
        return false;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        const double sc = drawScale();
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (menu.open) return true;
        const int h = handleAt(x, y);
        if (h >= 0) {
            const uint32_t p = h == 0 ? meLowCut : meHighCut;
            editParameter(p, true);
            setCut(p, vals[p] * std::pow(2.f, (float)ev.delta.getY() / 12.f));
            editParameter(p, false);
            return true;
        }
        if (surf.scroll(x, y, ev.delta.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }

private:
    Surface surf;
    float vals[kMidEchoParamCount] = {};
    float echo = -60.f, duck = 0.f, bpm = 120.f;
    PresetMenu menu;
    float defs[kMidEchoParamCount] = {};
    bool settable[kMidEchoParamCount] = {};

    void rematch() { menu.match(vals, defs, settable, kMidEchoParamCount); }

    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < kMidEchoParamCount; ++p) {
            if (!settable[p]) continue;
            const float v = PresetMenu::valueFor(pr, p, defs[p]);
            editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
            vals[p] = v; surf.setValue(p, v);
        }
        surf.page = vals[meSync] > 0.5f ? 1 : 2;
        rematch();
    }
    int dragHandle = -1, hoverHandle = -1, lastHandle = -1;
    uint32_t lastTime = 0;

    double drawScale() const
    {
        const Window& w = getWindow();
        const double sx = w.getWidth() / double(kW), sy = w.getHeight() / double(kH);
        const double s = sx < sy ? sx : sy;
        return s > 0.1 ? s : 1.0;
    }

    double echoMs() const
    {
        if (vals[meSync] > 0.5f) {
            const int d = std::max(0, std::min(kDivCount - 1, (int)std::lround(vals[meDivision])));
            return std::min(4150.0, kDivBeats[d] * 60000.0 / std::max(20.f, bpm));
        }
        return vals[meTime];
    }

    // ---------- band window ----------
    static float xAt(double f) { return kPlotX0 + (kPlotX1 - kPlotX0) * (float)(std::log10(f / 20.0) / 3.0); }
    static double freqAt(double x) { return 20.0 * std::pow(1000.0, (x - kPlotX0) / (kPlotX1 - kPlotX0)); }
    static float yAt(double db) { return kPlotTop + (kPlotBot - kPlotTop) * (float)std::min(1.0, std::max(0.0, -db / 36.0)); }
    double bandDb(double f) const {   // 2nd-order HP and LP on the way in
        const double lo = vals[meLowCut], hi = std::max(vals[meHighCut], vals[meLowCut] * 1.5f);
        const double hp = std::pow(f / lo, 4.0) / (1.0 + std::pow(f / lo, 4.0));
        const double lp = 1.0 / (1.0 + std::pow(f / hi, 4.0));
        return 10.0 * std::log10(hp * lp + 1e-12);
    }
    void handlePos(int h, float& x, float& y) const {
        const double f = h == 0 ? vals[meLowCut] : vals[meHighCut];
        x = xAt(f); y = yAt(bandDb(f));
    }
    int handleAt(double x, double y) const {
        for (int h = 0; h < 2; ++h) {
            float hx, hy; handlePos(h, hx, hy);
            if ((x - hx) * (x - hx) + (y - hy) * (y - hy) <= 16.0 * 16.0) return h;
        }
        return -1;
    }
    void setCut(uint32_t p, float f)
    {
        const MidEchoParamInfo info = getMidEchoParamInfo(p);
        f = std::fmin(info.max, std::fmax(info.min, f));
        vals[p] = f; setParameterValue(p, f); rematch(); repaint();
    }
    static std::string hz(float f) {
        char b[24];
        if (f >= 1000.f) std::snprintf(b, sizeof b, "%.1f kHz", f / 1000.f); else std::snprintf(b, sizeof b, "%.0f Hz", f);
        return b;
    }

    void drawBand()
    {
        Surface::screen(*this, kWX, kWY, kWW, kWH, 18.f);
        Surface::text(*this, kWX + 20, kWY + 24, "Echo band", 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kWX + kWW - 20, kWY + 24, "drag the handles", 12, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);

        static const double marks[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
        static const char* mlab[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
        for (int i = 0; i < 8; ++i) {
            const float x = xAt(marks[i]);
            beginPath(); moveTo(x, kPlotTop - 4); lineTo(x, kPlotBot);
            strokeColor(Color(T.ink, T.well, 0.9f)); strokeWidth(1.f); stroke();
            Surface::text(*this, x, kPlotBot + 16, mlab[i], 11, T.inkSoft);
        }
        const float glow = std::fmax(0.f, std::fmin(1.f, (echo + 48.f) / 48.f));
        const int steps = 160;
        beginPath(); moveTo(kPlotX0, kPlotBot);
        for (int i = 0; i <= steps; ++i) { const double f = 20.0 * std::pow(1000.0, i / double(steps)); lineTo(xAt(f), yAt(bandDb(f))); }
        lineTo(kPlotX1, kPlotBot); closePath();
        fillPaint(linearGradient(0, kPlotTop, 0, kPlotBot, withAlpha(T.accent, 0.34f + 0.30f * glow), withAlpha(T.accent, 0.06f + 0.10f * glow))); fill();
        beginPath();
        for (int i = 0; i <= steps; ++i) {
            const double f = 20.0 * std::pow(1000.0, i / double(steps));
            if (i == 0) moveTo(xAt(f), yAt(bandDb(f))); else lineTo(xAt(f), yAt(bandDb(f)));
        }
        strokeColor(T.accent); strokeWidth(2.5f); lineJoin(ROUND); stroke();

        for (int h = 0; h < 2; ++h) {
            float x, y; handlePos(h, x, y);
            const bool hot = h == dragHandle || h == hoverHandle;
            const float hr = hot ? 11.f : 9.f;
            beginPath(); circle(x, y + 3, hr + 6); fillPaint(radialGradient(x, y + 3, hr * 0.6f, hr + 6, Color(0, 0, 0, 0.55f), Color(0, 0, 0, 0.f))); fill();
            beginPath(); circle(x, y, hr); fillPaint(radialGradient(x - hr * 0.35f, y - hr * 0.45f, 1.f, hr * 1.3f, T.white, Color(190, 186, 222))); fill();
            beginPath(); circle(x, y, 3.f); fillColor(T.plate); fill();
            Surface::text(*this, x, y - 22, hz(h == 0 ? vals[meLowCut] : vals[meHighCut]).c_str(), 12, T.ink, true);
        }
    }

    // ---------- echo map ----------
    void drawMap()
    {
        Surface::screen(*this, kMX, kMY, kMW, kMH, 18.f);
        const double ms = echoMs();
        char head[64];
        if (vals[meSync] > 0.5f) {
            const int d = std::max(0, std::min(kDivCount - 1, (int)std::lround(vals[meDivision])));
            std::snprintf(head, sizeof head, "%s at %.0f BPM  =  %.0f ms", kDivNames[d], bpm, ms);
        } else std::snprintf(head, sizeof head, "Every %.0f ms", ms);
        Surface::text(*this, kMX + 20, kMY + 24, head, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (duck > 0.5f) {
            char dk[32]; std::snprintf(dk, sizeof dk, "ducking -%.0f dB", duck);
            Surface::text(*this, kMX + kMW - 20, kMY + 24, dk, 12, T.accent, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        }

        const bool ping = vals[mePingPong] > 0.5f;
        const float mid = (kMapTop + kMapBot) * 0.5f, half = (kMapBot - kMapTop) * 0.5f;
        // time span: at least 1.2 s, about seven repeats
        const double span = std::min(4400.0, std::max(1200.0, ms * 7.2));
        auto xT = [&](double t) { return kMapX0 + (kMapX1 - kMapX0) * (float)(t / span); };

        // time grid every 250/500/1000 ms
        const double step = span > 3000 ? 1000 : span > 1500 ? 500 : 250;
        for (double t = 0; t <= span + 1; t += step) {
            const float x = xT(t);
            beginPath(); moveTo(x, kMapTop - 4); lineTo(x, kMapBot);
            strokeColor(Color(T.ink, T.well, 0.9f)); strokeWidth(1.f); stroke();
            char l[16]; if (t >= 1000) std::snprintf(l, sizeof l, "%.1f s", t / 1000); else std::snprintf(l, sizeof l, "%.0f", t);
            Surface::text(*this, x, kMapBot + 16, l, 11, T.inkSoft);
        }
        beginPath(); moveTo(kMapX0, mid); lineTo(kMapX1, mid); strokeColor(Color(T.ink, T.well, 0.7f)); strokeWidth(1.f); stroke();
        if (ping) {
            Surface::text(*this, kMapX1, kMapTop + 2, "L", 11, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
            Surface::text(*this, kMapX1, kMapBot - 4, "R", 11, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        }

        // the dry sound
        beginPath(); roundedRect(xT(0) - 3, mid - half * 0.92f, 6, half * 1.84f, 3); fillColor(T.inkSoft); fill();

        // repeats: level = mix * feedback^(k-1); fade out under -48 dB
        const double mix = vals[meMix] * 0.01, fb = vals[meFeedback] * 0.01;
        const float wob = vals[meWobble] * 0.01f;
        const float bright = 0.55f + 0.45f * std::fmax(0.f, std::fmin(1.f, (echo + 40.f) / 40.f));
        for (int k = 1; k < 64; ++k) {
            const double t = ms * k;
            if (t > span) break;
            const double g = mix * std::pow(fb, k - 1);
            const double db = 20.0 * std::log10(g + 1e-9) - (duck > 0.5f ? duck : 0.f);
            if (db < -48.0) break;
            const float h = half * 0.92f * (float)((db + 48.0) / 48.0);
            const float x = xT(t) + wob * 3.f * std::sin(k * 2.1f);   // a little drift when wobbling
            const Color c(T.accent, T.accent2, std::fmin(1.f, (k - 1) / 6.f));
            float top, bot;
            if (!ping) { top = mid - h; bot = mid + h; }
            else if (k & 1) { top = mid - h * 2.f + 2; bot = mid - 2; if (top < kMapTop) top = kMapTop; }
            else { top = mid + 2; bot = mid + h * 2.f - 2; if (bot > kMapBot) bot = kMapBot; }
            beginPath(); circle(x, (top + bot) * 0.5f, 14); fillPaint(radialGradient(x, (top + bot) * 0.5f, 2, 16, withAlpha(c, 0.22f * bright), withAlpha(c, 0.f))); fill();
            beginPath(); roundedRect(x - 3.5f, top, 7, std::fmax(2.f, bot - top), 3.5f);
            fillPaint(linearGradient(x, top, x, bot, withAlpha(lighter(c, 0.25f), bright), withAlpha(c, bright))); fill();
        }
        if (mix < 0.005) Surface::text(*this, (kMapX0 + kMapX1) * 0.5f, mid - 30, "Mix is at zero", 13, T.inkSoft, true);
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIMidEcho)
};

UI* createUI() { return new UIMidEcho(); }

END_NAMESPACE_DISTRHO
