// Mid Verb - UI
// A frequency window shows the band the reverb lives in; drag its two handles to set
// where the lows and highs roll off. Four knobs underneath.
#include "DistrhoUI.hpp"
#include "MidVerbDSP.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc mvDesc(uint32_t i) {
    const MidVerbParamInfo p = getMidVerbParamInfo(i);
    return { p.min, p.max, p.def, p.log, false, i == mvLength ? "sec" : p.unit };
}

// band window geometry
static constexpr float kWX = 24, kWY = 72, kWW = 712, kWH = 218;
static constexpr float kPlotX0 = kWX + 24, kPlotX1 = kWX + kWW - 24, kPlotTop = kWY + 44, kPlotBot = kWY + kWH - 34;

// Suggested starting points. Anything a preset doesn't list goes back to its default.
static std::vector<Preset> verbPresets() {
    return {
        { "Vocal Plate",     "bright, keeps words clear", { {mvMix,22}, {mvLength,1.4f}, {mvPreDelay,30}, {mvLowCut,300}, {mvHighCut,7000}, {mvWidth,110} } },
        { "Small Room",      "podcasts and streams",      { {mvMix,15}, {mvLength,0.6f}, {mvPreDelay,8},  {mvLowCut,250}, {mvHighCut,5000}, {mvWidth,90} } },
        { "Studio Booth",    "just a touch of air",       { {mvMix,10}, {mvLength,0.4f}, {mvPreDelay,5},  {mvLowCut,350}, {mvHighCut,6000}, {mvWidth,70} } },
        { "Warm Hall",       "soft tail for singing",     { {mvMix,28}, {mvLength,3.0f}, {mvPreDelay,45}, {mvLowCut,200}, {mvHighCut,3500}, {mvWidth,120} } },
        { "Big Cathedral",   "long and wide",             { {mvMix,35}, {mvLength,7.0f}, {mvPreDelay,70}, {mvLowCut,150}, {mvHighCut,4500}, {mvWidth,150} } },
        { "Drum Room",       "short, punchy, no boom",    { {mvMix,20}, {mvLength,0.8f}, {mvPreDelay,10}, {mvLowCut,500}, {mvHighCut,8000}, {mvWidth,100} } },
        { "Telephone Space", "narrow and lo-fi",          { {mvMix,30}, {mvLength,1.2f}, {mvPreDelay,20}, {mvLowCut,900}, {mvHighCut,2500}, {mvWidth,60} } },
        { "Ambient Pad",     "long, dark music bed",      { {mvMix,40}, {mvLength,9.0f}, {mvPreDelay,100}, {mvLowCut,250}, {mvHighCut,3000}, {mvWidth,140} } },
        { "Start Fresh",     "back to defaults",          { } },
    };
}

class UIMidVerb : public UI
{
public:
    UIMidVerb()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)   // scale with Windows display scaling
    {
        // this plugin's signature colour (purple), set before any control copies it
        T.accent = Color(155, 92, 255); T.accent2 = Color(232, 72, 200);
        loadFonts(*this);
        surf.page = 1;
        surf.onSet  = [this](uint32_t p, float v) { vals[p] = v; setParameterValue(p, v); rematch(); repaint(); };
        menu.list = verbPresets();
        menu.place(DISTRHO_UI_DEFAULT_WIDTH - 24 - 260, 22, 260, 36, 370);
        menu.alignRight = true;
        for (uint32_t i = 0; i < kMidVerbParamCount; ++i) { const MidVerbParamInfo in = getMidVerbParamInfo(i); defs[i] = in.def; settable[i] = !in.output; }
        surf.onEdit = [this](uint32_t p, bool s)  { editParameter(p, s); };

        const float y = 360;
        auto& m = surf.add(kKnob, mvMix,      122, y, 32, 0, "Mix",       mvDesc(mvMix),      T.accent); m.hint = "How much reverb you hear";
        auto& l = surf.add(kKnob, mvLength,   292, y, 32, 0, "Length",    mvDesc(mvLength),   T.accent); l.hint = "How long it rings out";
        auto& p = surf.add(kKnob, mvPreDelay, 466, y, 32, 0, "Pre-delay", mvDesc(mvPreDelay), T.ink);     p.hint = "Gap before it starts";
        auto& w = surf.add(kKnob, mvWidth,    636, y, 32, 0, "Width",     mvDesc(mvWidth),    T.ink);     w.hint = "Stereo spread of the reverb";

        for (uint32_t i = 0; i < kMidVerbParamCount; ++i) {
            const MidVerbParamInfo info = getMidVerbParamInfo(i);
            if (!info.output) { vals[i] = info.def; surf.setValue(i, info.def); }
        }
        rematch();
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index == mvWetLevel) {
            wet = value > wet ? value : wet * 0.85f + value * 0.15f;
            repaint(); return;
        }
        if (index < kMidVerbParamCount) vals[index] = value;
        surf.setValue(index, value);
        rematch();
        repaint();
    }

    void onNanoDisplay() override
    {
        const float W = DISTRHO_UI_DEFAULT_WIDTH, H = DISTRHO_UI_DEFAULT_HEIGHT;
        background(*this, W, H);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, "MID", "VERB", kGlyphVerb);
        drawBand();
        Surface::glass(*this, kWX, kWY, kWW, kWH, 18.f);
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
                const uint32_t p = h == 0 ? mvLowCut : mvHighCut;
                const bool dbl = h == lastHandle && ev.time - lastTime < 350;
                lastHandle = h; lastTime = ev.time;
                editParameter(p, true);
                if (dbl) { setCut(p, getMidVerbParamInfo(p).def); editParameter(p, false); return true; }
                dragHandle = h;
                return true;
            }
        }
        if (ev.button == 1 && !ev.press && dragHandle >= 0) {
            editParameter(dragHandle == 0 ? mvLowCut : mvHighCut, false);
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
        if (dragHandle >= 0) {
            setCut(dragHandle == 0 ? mvLowCut : mvHighCut, (float)freqAt(x));
            return true;
        }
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
            const uint32_t p = h == 0 ? mvLowCut : mvHighCut;
            editParameter(p, true);
            setCut(p, vals[p] * std::pow(2.f, (float)ev.delta.getY() / 12.f));   // a semitone per notch
            editParameter(p, false);
            return true;
        }
        if (surf.scroll(x, y, ev.delta.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }

private:
    Surface surf;
    float vals[kMidVerbParamCount] = {};
    float wet = -60.f;
    PresetMenu menu;
    float defs[kMidVerbParamCount] = {};
    bool settable[kMidVerbParamCount] = {};

    void rematch() { menu.match(vals, defs, settable, kMidVerbParamCount); }

    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < kMidVerbParamCount; ++p) {
            if (!settable[p]) continue;
            const float v = PresetMenu::valueFor(pr, p, defs[p]);
            editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
            vals[p] = v; surf.setValue(p, v);
        }
        rematch();
    }
    int dragHandle = -1, hoverHandle = -1, lastHandle = -1;
    uint32_t lastTime = 0;

    double drawScale() const
    {
        const Window& w = getWindow();
        const double sx = w.getWidth() / double(DISTRHO_UI_DEFAULT_WIDTH), sy = w.getHeight() / double(DISTRHO_UI_DEFAULT_HEIGHT);
        const double s = sx < sy ? sx : sy;
        return s > 0.1 ? s : 1.0;
    }

    static float xAt(double f) { return kPlotX0 + (kPlotX1 - kPlotX0) * (float)(std::log10(f / 20.0) / 3.0); }
    static double freqAt(double x) { return 20.0 * std::pow(1000.0, (x - kPlotX0) / (kPlotX1 - kPlotX0)); }
    static float yAt(double db) { return kPlotTop + (kPlotBot - kPlotTop) * (float)std::min(1.0, std::max(0.0, -db / 48.0)); }

    // wet-path response: 2nd-order Butterworth HP and LP, each applied twice (in and out of the tank)
    double bandDb(double f) const {
        const double lo = vals[mvLowCut], hi = vals[mvHighCut];
        const double hp = std::pow(f / lo, 4.0) / (1.0 + std::pow(f / lo, 4.0));
        const double lp = 1.0 / (1.0 + std::pow(f / hi, 4.0));
        return 2.0 * 10.0 * std::log10(hp * lp + 1e-12);
    }

    // handles sit where the band has fallen 6 dB at each cut frequency
    void handlePos(int h, float& x, float& y) const {
        const double f = h == 0 ? vals[mvLowCut] : vals[mvHighCut];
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
        const MidVerbParamInfo info = getMidVerbParamInfo(p);
        f = std::fmin(info.max, std::fmax(info.min, f));
        vals[p] = f;
        setParameterValue(p, f);
        rematch();
        repaint();
    }

    static std::string hz(float f) {
        char b[24];
        if (f >= 1000.f) std::snprintf(b, sizeof b, "%.1f kHz", f / 1000.f); else std::snprintf(b, sizeof b, "%.0f Hz", f);
        return b;
    }

    void drawBand()
    {
        Surface::screen(*this, kWX, kWY, kWW, kWH, 18.f);
        char wl[32];
        if (wet <= -59.f) std::snprintf(wl, sizeof wl, "Reverb  silent"); else std::snprintf(wl, sizeof wl, "Reverb  %.1f dB", wet);
        Surface::text(*this, kWX + kWW - 20, kWY + 22, wl, 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);

        // frequency marks
        static const double marks[] = { 50, 100, 200, 500, 1000, 2000, 5000, 10000 };
        static const char* mlab[] = { "50", "100", "200", "500", "1k", "2k", "5k", "10k" };
        for (int i = 0; i < 8; ++i) {
            const float x = xAt(marks[i]);
            beginPath(); moveTo(x, kPlotTop - 4); lineTo(x, kPlotBot);
            strokeColor(Color(T.ink, T.well, 0.9f)); strokeWidth(1.f); stroke();
            Surface::text(*this, x, kPlotBot + 16, mlab[i], 11, T.inkSoft);
        }
        beginPath(); moveTo(kPlotX0, kPlotBot + 0.5f); lineTo(kPlotX1, kPlotBot + 0.5f);
        strokeColor(Color(T.ink, T.well, 0.7f)); strokeWidth(1.f); stroke();

        // the band: filled shape that glows with the reverb's level
        const float glow = std::fmax(0.f, std::fmin(1.f, (wet + 48.f) / 48.f));
        beginPath();
        moveTo(kPlotX0, kPlotBot);
        const int steps = 180;
        for (int i = 0; i <= steps; ++i) {
            const double f = 20.0 * std::pow(1000.0, i / double(steps));
            lineTo(xAt(f), yAt(bandDb(f)));
        }
        lineTo(kPlotX1, kPlotBot);
        closePath();
        fillPaint(linearGradient(0, kPlotTop, 0, kPlotBot, withAlpha(T.accent, 0.34f + 0.30f * glow), withAlpha(T.accent, 0.06f + 0.10f * glow))); fill();
        beginPath();
        for (int i = 0; i <= steps; ++i) {
            const double f = 20.0 * std::pow(1000.0, i / double(steps));
            if (i == 0) moveTo(xAt(f), yAt(bandDb(f))); else lineTo(xAt(f), yAt(bandDb(f)));
        }
        strokeColor(T.accent); strokeWidth(2.5f); lineJoin(ROUND); stroke();

        // plain-language labels for the rolled-off sides

        // handles
        for (int h = 0; h < 2; ++h) {
            float x, y; handlePos(h, x, y);
            const bool hot = h == dragHandle || h == hoverHandle;
            const float hr = hot ? 11.f : 9.f;
            beginPath(); circle(x, y + 3, hr + 6); fillPaint(radialGradient(x, y + 3, hr * 0.6f, hr + 6, Color(0, 0, 0, 0.55f), Color(0, 0, 0, 0.f))); fill();
            beginPath(); circle(x, y, hr); fillPaint(radialGradient(x - hr * 0.35f, y - hr * 0.45f, 1.f, hr * 1.3f, T.white, Color(190, 186, 222))); fill();
            beginPath(); circle(x, y, 3.f); fillColor(T.plate); fill();
            const std::string lab = hz(h == 0 ? vals[mvLowCut] : vals[mvHighCut]);
            Surface::text(*this, x, y - 22, lab.c_str(), 12, T.ink, true);
        }
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIMidVerb)
};

UI* createUI() { return new UIMidVerb(); }

END_NAMESPACE_DISTRHO
