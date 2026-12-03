// Upmixer - UI
// Left: the space from above. The stage is at the top; drag the listener (with the five
// speakers around them) closer or further back. Speakers glow with their live levels.
// Right: environment picker and the knobs. Bottom: a meter per channel.
#include "DistrhoUI.hpp"
#include "UpmixDSP.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc umDesc(uint32_t i) {
    const UpmixParamInfo p = getUpmixParamInfo(i);
    if (i == umDownmix) return { p.min, p.max, p.def, false, true, "" };
    return { p.min, p.max, p.def, p.log, false, p.unit };
}

static constexpr float kW = DISTRHO_UI_DEFAULT_WIDTH, kH = DISTRHO_UI_DEFAULT_HEIGHT;
static constexpr float kVX = 24, kVY = 80, kVW = 560, kVH = 456;          // space view
static constexpr float kPX = 600, kPY = 80, kPW = 336, kPH = 456;         // controls panel
static constexpr float kMX = 24, kMY = 550, kMW = 912, kMH = 72;          // meters
static constexpr float kStageY = kVY + 70, kNearY = kVY + 170, kFarY = kVY + kVH - 70;

// Full presets. Anything not listed goes back to its default.
static std::vector<Preset> upmixPresets() {
    return {
        { "Film Dialogue",    "voices locked to centre",  { {umEnv,2}, {umCenter,85}, {umSurround,35}, {umLfe,50}, {umRoom,25}, {umWidth,90}, {umDistance,30} } },
        { "Live Concert",     "in the hall, mid seats",   { {umEnv,4}, {umCenter,40}, {umSurround,70}, {umLfe,60}, {umRoom,60}, {umWidth,110}, {umDistance,60} } },
        { "Music Wide",       "studio-clean surround",    { {umEnv,1}, {umCenter,30}, {umSurround,55}, {umLfe,45}, {umRoom,25}, {umWidth,120}, {umDistance,35} } },
        { "Podcast in a Room","close and natural",        { {umEnv,0}, {umCenter,90}, {umSurround,20}, {umLfe,20}, {umRoom,20}, {umDistance,20} } },
        { "Club Night",       "low ceiling, lots of LFE", { {umEnv,3}, {umCenter,45}, {umSurround,60}, {umLfe,80}, {umRoom,45}, {umWidth,115}, {umDistance,50} } },
        { "Stadium Event",    "the crowd all around",     { {umEnv,11}, {umCenter,50}, {umSurround,75}, {umLfe,60}, {umRoom,55}, {umDistance,70} } },
        { "Cathedral Choir",  "stone and long tail",      { {umEnv,6}, {umCenter,30}, {umSurround,80}, {umRoom,75}, {umDistance,65} } },
        { "Outdoor Park",     "open air, a few trees",    { {umEnv,8}, {umCenter,50}, {umSurround,50}, {umRoom,45}, {umDistance,40} } },
        { "City Street",      "buildings either side",    { {umEnv,9}, {umCenter,50}, {umSurround,55}, {umRoom,50}, {umDistance,45} } },
        { "Canyon Echo",      "far rock walls answer",    { {umEnv,12}, {umCenter,45}, {umSurround,55}, {umRoom,60}, {umDistance,40} } },
        { "Start Fresh",      "back to defaults",         { } },
    };
}

class UIUpmixer : public UI
{
public:
    UIUpmixer()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)
    {
        // signature colour: sky blue -> pink
        T.accent = Color(84, 170, 255); T.accent2 = Color(255, 84, 196);
        loadFonts(*this);
        surf.onSet  = [this](uint32_t p, float v) { vals[p] = v; setParameterValue(p, v); rematch(); repaint(); };
        surf.onEdit = [this](uint32_t p, bool s)  { editParameter(p, s); };

        surf.add(kToggle, umDownmix, 760, 28, 160, 26, "Hear as stereo", umDesc(umDownmix), T.accent);

        const float c1 = kPX + 84, c2 = kPX + kPW - 84;
        auto& kc = surf.add(kKnob, umCenter,   c1, kPY + 118, 22, 0, "Center",   umDesc(umCenter),   T.accent);  (void)kc;
        surf.add(kKnob, umSurround, c2, kPY + 118, 22, 0, "Surround", umDesc(umSurround), T.accent);
        surf.add(kKnob, umRoom,     c1, kPY + 214, 22, 0, "Room",     umDesc(umRoom),     T.accent);
        surf.add(kKnob, umLfe,      c2, kPY + 214, 22, 0, "LFE",      umDesc(umLfe),      T.accent);
        surf.add(kKnob, umWidth,    c1, kPY + 310, 22, 0, "Width",    umDesc(umWidth),    T.ink);
        surf.add(kKnob, umDistance, c2, kPY + 310, 22, 0, "Distance", umDesc(umDistance), T.ink);
        surf.add(kKnob, umLfeFreq,  c1, kPY + 398, 13, 0, "LFE below", umDesc(umLfeFreq), T.inkSoft);
        surf.add(kKnob, umSurDelay, c2, kPY + 398, 13, 0, "Rear delay", umDesc(umSurDelay), T.inkSoft);

        menu.list = upmixPresets();
        menu.place(330, 22, 270, 36, 400);
        envMenu.place(kPX + 20, kPY + 20, kPW - 40, 38, kPW - 40);
        envMenu.label = "Environment"; envMenu.nameX = 104.f;
        for (int i = 0; i < kEnvCount; ++i) envMenu.list.push_back({ kEnvNames[i], kEnvAbout[i], {} });

        for (uint32_t i = 0; i < kUpmixParamCount; ++i) {
            const UpmixParamInfo in = getUpmixParamInfo(i);
            defs[i] = in.def; settable[i] = !in.output && i != umDownmix;   // monitoring isn't part of a preset
            if (!in.output) { vals[i] = in.def; surf.setValue(i, in.def); }
        }
        rematch();
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index >= umLvlL && index <= umLvlRs) {
            float& m = lvl[index - umLvlL];
            m = value > m ? value : m * 0.85f + value * 0.15f;
            repaint(); return;
        }
        if (index < kUpmixParamCount) vals[index] = value;
        surf.setValue(index, value);
        rematch();
        repaint();
    }

    void onNanoDisplay() override
    {
        background(*this, kW, kH);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, "UP", "MIXER", kGlyphUpmix, 44.f, true);
        drawSpace();
        Surface::glass(*this, kVX, kVY, kVW, kVH, 18.f);
        Surface::well(*this, kPX, kPY, kPW, kPH, 18.f);
        drawMeters();
        surf.draw(*this);
        envMenu.draw(*this);
        menu.draw(*this);
        envMenu.drawList(*this);
        menu.drawList(*this);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const double sc = drawScale();
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (ev.button == 1 && ev.press) {
            if (!envMenu.open) {
                const int r = menu.press(x, y);
                if (r >= 0) applyPreset(r);
                if (r != -2) { repaint(); return true; }
            }
            if (!menu.open) {
                const int r = envMenu.press(x, y);
                if (r >= 0) setValue(umEnv, (float)r);
                if (r != -2) { repaint(); return true; }
            }
            if (onListener(x, y)) { dragging = true; editParameter(umDistance, true); return true; }
        } else if (menu.open || envMenu.open) return true;
        if (ev.button == 1 && !ev.press && dragging) { dragging = false; editParameter(umDistance, false); return true; }
        if (surf.mouse(ev.button, ev.press, x, y, ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = drawScale();
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (menu.motion(x, y) || envMenu.motion(x, y)) { repaint(); return true; }
        if (dragging) {
            const float d = (float)((y - kNearY) / (kFarY - kNearY)) * 100.f;
            vals[umDistance] = std::fmax(0.f, std::fmin(100.f, d));
            setParameterValue(umDistance, vals[umDistance]); surf.setValue(umDistance, vals[umDistance]);
            rematch(); repaint(); return true;
        }
        const bool h = onListener(x, y);
        if (h != hoverListener) { hoverListener = h; repaint(); }
        if (surf.motion(x, y, ev.mod)) { repaint(); return true; }
        return false;
    }
    bool onScroll(const ScrollEvent& ev) override
    {
        const double sc = drawScale();
        if (menu.open || envMenu.open) return true;
        if (surf.scroll(ev.pos.getX() / sc, ev.pos.getY() / sc, ev.delta.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }

private:
    Surface surf;
    PresetMenu menu, envMenu;
    float vals[kUpmixParamCount] = {}, defs[kUpmixParamCount] = {};
    bool settable[kUpmixParamCount] = {};
    float lvl[6] = { -60, -60, -60, -60, -60, -60 };
    bool dragging = false, hoverListener = false;

    double drawScale() const
    {
        const Window& w = getWindow();
        const double sx = w.getWidth() / double(kW), sy = w.getHeight() / double(kH);
        const double s = sx < sy ? sx : sy;
        return s > 0.1 ? s : 1.0;
    }

    int env() const { return std::max(0, std::min(kEnvCount - 1, (int)std::lround(vals[umEnv]))); }
    float listenerY() const { return kNearY + (kFarY - kNearY) * vals[umDistance] * 0.01f; }
    float listenerX() const { return kVX + kVW * 0.5f; }
    bool onListener(double x, double y) const {
        const double dx = x - listenerX(), dy = y - listenerY();
        return dx * dx + dy * dy < 30.0 * 30.0;
    }

    void rematch() { menu.match(vals, defs, settable, kUpmixParamCount); envMenu.current = env(); }

    void setValue(uint32_t p, float v)
    {
        vals[p] = v; editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
        surf.setValue(p, v); rematch();
    }
    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < kUpmixParamCount; ++p) {
            if (!settable[p]) continue;
            setValue(p, PresetMenu::valueFor(pr, p, defs[p]));
        }
        rematch();
    }

    // ---------- the space ----------
    void drawSpace()
    {
        Surface::screen(*this, kVX, kVY, kVW, kVH, 18.f);
        const int e = env();
        const bool outdoor = e >= 7;
        const float cx = kVX + kVW * 0.5f;
        save(); intersectScissor(kVX + 2, kVY + 2, kVW - 4, kVH - 4);

        if (!outdoor) {
            // room outline: wider rooms look wider; the stage sits along the front wall
            static const float aspect[7] = { 0.80f, 0.86f, 0.72f, 0.67f, 0.62f, 0.75f, 0.42f };
            const float rh = kVH - 70, rw = std::fmin(kVW - 60, rh * aspect[e] * 1.5f);
            const float rx = cx - rw * 0.5f, ry = kVY + 40;
            beginPath(); roundedRect(rx, ry, rw, rh, 10.f);
            fillColor(withAlpha(T.accent, 0.06f + 0.10f * vals[umRoom] * 0.01f)); fill();
            strokeColor(withAlpha(T.ink, 0.35f)); strokeWidth(2.f); stroke();
            if (e == 6) {   // church: a nave with an apse at the back
                beginPath(); arc(cx, ry + rh, rw * 0.5f, 3.14159f, 0.f, CW); strokeColor(withAlpha(T.ink, 0.25f)); stroke();
            }
        } else if (e == 9) {   // street: buildings either side
            for (int s = 0; s < 2; ++s) {
                const float bx = s ? kVX + kVW - 120 : kVX + 20;
                for (int k = 0; k < 4; ++k) {
                    beginPath(); rect(bx + (k & 1) * 8, kVY + 24 + k * 98, 92, 86);
                    fillColor(withAlpha(T.ink, 0.10f)); fill(); strokeColor(withAlpha(T.ink, 0.25f)); strokeWidth(1.f); stroke();
                }
            }
        } else if (e == 11) {   // stadium: the bowl of stands
            beginPath(); ellipse(cx, kVY + kVH * 0.5f, kVW * 0.46f, kVH * 0.46f); strokeColor(withAlpha(T.ink, 0.30f)); strokeWidth(16.f); stroke();
            beginPath(); ellipse(cx, kVY + kVH * 0.5f, kVW * 0.46f, kVH * 0.46f); strokeColor(withAlpha(T.ink, 0.18f)); strokeWidth(1.f); stroke();
        } else if (e == 12) {   // canyon: rock walls
            for (int s = 0; s < 2; ++s) {
                beginPath();
                const float base = s ? kVX + kVW : kVX, dir = s ? -1.f : 1.f;
                moveTo(base, kVY);
                for (int k = 0; k <= 10; ++k) lineTo(base + dir * (34 + 22 * std::sin(k * 1.7f + s)), kVY + k * kVH / 10.f);
                lineTo(base, kVY + kVH); closePath();
                fillColor(withAlpha(T.accent2, 0.16f)); fill();
            }
        } else if (e == 8 || e == 10) {   // park / forest: trees
            uint32_t seed = 99u + (uint32_t)e * 31u;
            auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return (seed >> 8) / 16777216.f; };
            const int n = e == 8 ? 9 : 34;
            for (int k = 0; k < n; ++k) {
                const float tx = kVX + 20 + rnd() * (kVW - 40), ty = kVY + 20 + rnd() * (kVH - 40);
                if (std::fabs(tx - cx) < 80 && ty < kFarY + 30) continue;   // keep the middle clear
                const float tr = 9 + rnd() * 10;
                beginPath(); circle(tx, ty, tr); fillColor(withAlpha(Color(60, 200, 120), 0.25f)); fill();
                beginPath(); circle(tx, ty, tr * 0.3f); fillColor(withAlpha(Color(60, 200, 120), 0.45f)); fill();
            }
        }
        if (outdoor) {   // a ground grid gives open spaces a floor
            for (int k = 0; k < 6; ++k) {
                const float yy = kVY + 60 + k * 66;
                beginPath(); moveTo(kVX + 40, yy); lineTo(kVX + kVW - 40, yy); strokeColor(withAlpha(T.ink, 0.05f)); strokeWidth(1.f); stroke();
            }
        }

        // stage and its two sources
        beginPath(); roundedRect(cx - 120, kStageY - 16, 240, 32, 10);
        fillPaint(linearGradient(cx - 120, kStageY, cx + 120, kStageY, withAlpha(T.accent, 0.35f), withAlpha(T.accent2, 0.35f))); fill();
        Surface::text(*this, cx, kStageY + 1, "STAGE", 11, T.ink, true);
        for (int s = 0; s < 2; ++s) { beginPath(); circle(cx + (s ? 90.f : -90.f), kStageY, 5); fillColor(T.ink); fill(); }

        // reflections: faint rays from the stage to the listener's surroundings, stronger with Room
        const float lx = listenerX(), ly = listenerY();
        const float roomA = vals[umRoom] * 0.01f;
        if (roomA > 0.01f) {
            for (int k = 0; k < 8; ++k) {
                const float a = -2.4f + k * 0.68f;
                const float ex = lx + std::sin(a) * 150, ey = ly - std::cos(a) * 120;
                beginPath(); moveTo(cx + (k < 4 ? -90.f : 90.f), kStageY); lineTo(ex, ey); lineTo(lx, ly);
                strokeColor(withAlpha(T.accent, 0.10f * roomA + 0.03f)); strokeWidth(1.f); stroke();
            }
        }

        // speakers around the listener: L C R Rs Ls
        static const float sAng[5] = { -30.f, 0.f, 30.f, 110.f, -110.f };
        static const int sMeter[5] = { 0, 2, 1, 5, 4 };
        static const char* sLab[5] = { "L", "C", "R", "Rs", "Ls" };
        const float R = 74.f;
        beginPath(); circle(lx, ly, R); strokeColor(withAlpha(T.ink, 0.12f)); strokeWidth(1.f); stroke();
        for (int k = 0; k < 5; ++k) {
            const float a = sAng[k] * 0.0174533f, sx = lx + std::sin(a) * R, sy = ly - std::cos(a) * R;
            const float m = std::fmax(0.f, std::fmin(1.f, (lvl[sMeter[k]] + 48.f) / 48.f));
            if (m > 0.02f) { beginPath(); circle(sx, sy, 26); fillPaint(radialGradient(sx, sy, 4, 26, withAlpha(T.accent, 0.55f * m), withAlpha(T.accent, 0.f))); fill(); }
            save(); translate(sx, sy); rotate(a);
            beginPath(); roundedRect(-11, -8, 22, 16, 4); fillColor(Color(T.knob, T.accent, 0.25f + 0.6f * m)); fill();
            strokeColor(withAlpha(T.white, 0.35f)); strokeWidth(1.f); stroke();
            beginPath(); circle(0, 0, 4.5f); fillColor(withAlpha(T.white, 0.7f)); fill();
            restore();
            Surface::text(*this, lx + std::sin(a) * (R + 22), ly - std::cos(a) * (R + 22), sLab[k], 11, T.inkSoft, true);
        }
        // LFE: a sub box next to the listener
        {
            const float m = std::fmax(0.f, std::fmin(1.f, (lvl[3] + 48.f) / 48.f));
            const float bx = lx + 40, by = ly - 50;
            beginPath(); roundedRect(bx, by, 18, 18, 3); fillColor(Color(T.knob, T.accent2, 0.2f + 0.7f * m)); fill();
            beginPath(); circle(bx + 9, by + 9, 5); fillColor(withAlpha(T.white, 0.6f)); fill();
        }
        // the listener (drag me)
        const bool hot = hoverListener || dragging;
        beginPath(); circle(lx, ly + 3, 22); fillPaint(radialGradient(lx, ly + 3, 10, 24, Color(0, 0, 0, 0.5f), Color(0, 0, 0, 0.f))); fill();
        beginPath(); circle(lx, ly, hot ? 17.f : 15.f); fillPaint(radialGradient(lx - 5, ly - 6, 1, 20, T.white, Color(190, 186, 222))); fill();
        beginPath(); moveTo(lx - 5, ly - 13); lineTo(lx, ly - 21); lineTo(lx + 5, ly - 13); fillColor(Color(190, 186, 222)); fill();   // nose: facing the stage
        restore();

        // captions
        char cap[64];
        std::snprintf(cap, sizeof cap, "%s", kEnvNames[e]);
        Surface::text(*this, kVX + 20, kVY + kVH - 20, cap, 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kVX + kVW - 20, kVY + kVH - 20, hot ? "drag up or down" : "drag yourself closer or further back", 12, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    void drawMeters()
    {
        Surface::well(*this, kMX, kMY, kMW, kMH, 18.f);
        static const char* lab[6] = { "L", "C", "R", "Ls", "Rs", "LFE" };
        static const int idx[6] = { 0, 2, 1, 4, 5, 3 };
        const float cw = (kMW - 40) / 6.f;
        for (int k = 0; k < 6; ++k) {
            const float x = kMX + 20 + k * cw, y = kMY + 42;
            const float db = lvl[idx[k]];
            Surface::text(*this, x, kMY + 24, lab[k], 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
            char v[16]; if (db <= -59.f) std::snprintf(v, sizeof v, "silent"); else std::snprintf(v, sizeof v, "%.1f dB", db);
            Surface::text(*this, x + cw - 18, kMY + 24, v, 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
            Surface::inset(*this, x, y, cw - 18, 12, 6, T.well);
            const float n = std::fmax(0.f, std::fmin(1.f, (db + 60.f) / 60.f));
            if (n > 0.005f) {
                beginPath(); roundedRect(x + 2, y + 2, (cw - 22) * n, 8, 4);
                fillPaint(linearGradient(x, y, x + cw, y, T.accent, db > -3.f ? T.onAir : T.accent2)); fill();
            }
        }
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIUpmixer)
};

UI* createUI() { return new UIUpmixer(); }

END_NAMESPACE_DISTRHO
