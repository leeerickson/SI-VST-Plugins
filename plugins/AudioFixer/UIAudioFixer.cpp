// Audio Fixer - UI
// Simple view: Weight / Air on either side of a live "band sculpture",
// Glue / Tone / Width / Volume underneath. Detailed view: every per-band setting.
#include "DistrhoUI.hpp"
#include "Params.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc descFor(uint32_t i) {
    const ParamInfo p = getParamInfo(i);
    return { p.min, p.max, p.def, p.log, p.toggle, i == pTone ? "tilt" : p.unit };
}

// stage (band sculpture) geometry
static constexpr float kStageX = 262, kStageY = 92, kStageW = 436, kStageH = 268;
// view switch geometry
static constexpr float kSwX = 772, kSwY = 22, kSwW = 160, kSwH = 32;

// Suggested starting points. Level target index: 0 = -14, 1 = -16, 2 = -18, 3 = -23 LUFS.
// Anything a preset doesn't list goes back to its default; Input and Volume are left alone.
static std::vector<Preset> fixerPresets() {
    return {
        { "Podcast Master",      "clear voices, -16 LUFS",  { {pGlue,60}, {pTone,5}, {pWidthAll,90}, {pClean,30}, {pSmooth,40}, {pLevel,60}, {pLevelTarget,1} } },
        { "Livestream Mix",      "music + talk, -14 LUFS",  { {pGlue,55}, {pWidthAll,125}, {pSubAmount,20}, {pAirAmount,15}, {pLevel,50}, {pLevelTarget,0} } },
        { "YouTube Loud",        "punchy and bright",       { {pGlue,75}, {pSubAmount,25}, {pAirAmount,25}, {pTone,10}, {pWidthAll,115}, {pLevel,70}, {pLevelTarget,0}, {pCeiling,-1} } },
        { "Live Voice",          "mic on air, -18 LUFS",    { {pGlue,60}, {pWidthAll,70}, {pClean,50}, {pSmooth,50}, {pLevel,60}, {pLevelTarget,2} } },
        { "Gentle Music Master", "light glue and air",      { {pGlue,45}, {pWidthAll,110}, {pAirAmount,10}, {pCeiling,-1} } },
        { "Bass Boost",          "deeper, fuller lows",     { {pSubAmount,45}, {pGlue,55}, {pTone,-15} } },
        { "Bright and Airy",     "sparkle on top",          { {pAirAmount,45}, {pTone,25}, {pWidthAll,120} } },
        { "Broadcast -23",       "EBU R128 TV level",       { {pGlue,55}, {pLevel,70}, {pLevelTarget,3}, {pCeiling,-1} } },
        { "Lo-fi Warm",          "dark, narrow, squeezed",  { {pTone,-40}, {pWidthAll,60}, {pGlue,65} } },
        // AI-generated songs (Suno, Higgsfield) tend to have a harsh, fizzy top: darken a touch, smooth the
        // S sounds, light glue, -14 LUFS (after the bitwize-music mastering defaults, CC0)
        { "AI Song Polish",      "Suno-style track, -14 LUFS", { {pGlue,50}, {pTone,-8}, {pSmooth,35}, {pWidthAll,105}, {pLevel,55}, {pLevelTarget,0}, {pCeiling,-1} } },
        { "Start Fresh",         "back to defaults",        { } },
    };
}

class UIAudioFixer : public UI
{
public:
    UIAudioFixer()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)   // scale with Windows display scaling
    {
        // this plugin's signature colour (orange), set before any control copies it
        T.accent = Color(255, 138, 61); T.accent2 = Color(226, 62, 160);
        loadFonts(*this);

        surf.onSet  = [this](uint32_t p, float v) {
            if (p < kParamCount) vals[p] = v;        // keep our own copy current (shapes, hints)
            setParameterValue(p, v);
            if (p == pLevel) updateLevelHint();
            rematch();
            repaint();
        };
        menu.list = fixerPresets();
        menu.place(350, 20, 260, 36, 400);
        for (uint32_t i = 0; i < kParamCount; ++i) { const ParamInfo in = getParamInfo(i); defs[i] = in.def; settable[i] = !in.output; }
        settable[pInputGain] = settable[pOutputGain] = false;   // presets leave your gain staging alone
        surf.onEdit = [this](uint32_t p, bool s)  { editParameter(p, s); };

        // ---- simple view ----
        auto& w = surf.add(kKnob, pSubAmount, 132, 214, 56, 0, "Weight", descFor(pSubAmount), T.band[0], 1);
        w.hint = "Deepens and fills out your bass";
        auto& a = surf.add(kKnob, pAirAmount, 828, 214, 56, 0, "Air", descFor(pAirAmount), T.band[3], 1);
        a.hint = "Adds sparkle and air to your highs";

        const float by = 462;
        auto& g = surf.add(kKnob, pGlue, 150, by, 40, 0, "Glue", descFor(pGlue), T.ink, 1);
        g.hint = "Evens out loud and quiet parts";
        auto& t = surf.add(kKnob, pTone, 370, by, 40, 0, "Tone", descFor(pTone), T.ink, 1);
        t.hint = "Tilts the overall balance"; t.lo = "Darker"; t.hi = "Brighter";
        auto& wd = surf.add(kKnob, pWidthAll, 590, by, 40, 0, "Width", descFor(pWidthAll), T.ink, 1);
        wd.hint = "Spreads the stereo image";
        auto& v = surf.add(kKnob, pOutputGain, 810, by, 40, 0, "Volume", descFor(pOutputGain), T.onAir, 1);
        v.hint = "Peaks are held under the ceiling";

        // live row
        const float ly = 650;
        auto& cl = surf.add(kKnob, pClean,  150, ly, 40, 0, "Clean",  descFor(pClean),  T.accent, 1);
        cl.hint = "Removes rumble, hum and room noise";
        auto& sm = surf.add(kKnob, pSmooth, 370, ly, 40, 0, "Smooth", descFor(pSmooth), T.accent, 1);
        sm.hint = "Softens harsh S sounds";
        auto& lv = surf.add(kKnob, pLevel,  590, ly, 40, 0, "Level",  descFor(pLevel),  T.accent, 1);
        lv.hint = "Keeps your loudness on target";

        // ---- detailed view ----
        const float ry = 128;
        float x = 68;
        const float dx = 94;
        surf.add(kKnob, pInputGain, x, ry, 18, 0, "Input",      descFor(pInputGain), T.ink, 2); x += dx;
        surf.add(kKnob, pSubFreq,   x, ry, 18, 0, "Weight from", descFor(pSubFreq),  T.band[0], 2); x += dx;
        surf.add(kKnob, pDepth,     x, ry, 18, 0, "Depth",      descFor(pDepth),     T.band[0], 2).hint = "Bass harmonics for small speakers"; x += dx;
        surf.add(kKnob, pAirFreq,   x, ry, 18, 0, "Air from",   descFor(pAirFreq),   T.band[3], 2); x += dx;
        surf.add(kKnob, pXover1,    x, ry, 18, 0, "Split 1",    descFor(pXover1),    T.ink, 2); x += dx;
        surf.add(kKnob, pXover2,    x, ry, 18, 0, "Split 2",    descFor(pXover2),    T.ink, 2); x += dx;
        surf.add(kKnob, pXover3,    x, ry, 18, 0, "Split 3",    descFor(pXover3),    T.ink, 2); x += dx;
        surf.add(kKnob, pCeiling,   x, ry, 18, 0, "Ceiling",    descFor(pCeiling),   T.onAir, 2); x += 92;
        surf.add(kToggle, pLimiterOn, x - 18, ry - 12, 110, 24, "Limiter", descFor(pLimiterOn), T.onAir, 2);

        for (uint32_t b = 0; b < 4; ++b) {
            const float cx = colX(b);
            const float c1 = cx + 56, c2 = cx + 142;
            const float r1 = 300, r2 = 398, r3 = 496;
            surf.add(kKnob, bandParam(b, bThresh),  c1, r1, 18, 0, "Threshold", descFor(bandParam(b, bThresh)),  T.band[b], 2);
            surf.add(kKnob, bandParam(b, bRatio),   c2, r1, 18, 0, "Ratio",     descFor(bandParam(b, bRatio)),   T.band[b], 2);
            surf.add(kKnob, bandParam(b, bAttack),  c1, r2, 18, 0, "Attack",    descFor(bandParam(b, bAttack)),  T.band[b], 2);
            surf.add(kKnob, bandParam(b, bRelease), c2, r2, 18, 0, "Release",   descFor(bandParam(b, bRelease)), T.band[b], 2);
            surf.add(kKnob, bandParam(b, bGain),    c1, r3, 18, 0, "Level",     descFor(bandParam(b, bGain)),    T.band[b], 2);
            surf.add(kKnob, bandParam(b, bWidth),   c2, r3, 18, 0, "Width",     descFor(bandParam(b, bWidth)),   T.band[b], 2);
        }

        // live tools (detailed)
        const float ty = 664;
        surf.add(kKnob, pLowCutFreq,  72,  ty, 18, 0, "Low cut",      descFor(pLowCutFreq),  T.accent, 2);
        surf.add(kKnob, pGateThresh,  332, ty, 18, 0, "Gate opens at", descFor(pGateThresh), T.accent, 2);
        surf.add(kKnob, pGateRelease, 432, ty, 18, 0, "Gate release", descFor(pGateRelease), T.accent, 2);
        surf.add(kKnob, pDeessFreq,   552, ty, 18, 0, "S sounds at",  descFor(pDeessFreq),   T.accent, 2);
        surf.add(kKnob, pLevelSpeed,  672, ty, 18, 0, "Level speed",  descFor(pLevelSpeed),  T.accent, 2);

        for (uint32_t i = 0; i < kParamCount; ++i) {
            const ParamInfo p = getParamInfo(i);
            if (!p.output) { surf.setValue(i, p.def); vals[i] = p.def; }
        }
        rematch();
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index < kParamCount) vals[index] = value;
        switch (index) {
        case pGR1: case pGR2: case pGR3: case pGR4: {
            float& m = gr[index - pGR1];
            m = value > m ? value : m * 0.82f + value * 0.18f;
            repaint(); return;
        }
        case pBandLvl1: case pBandLvl2: case pBandLvl3: case pBandLvl4: {
            float& m = lvl[index - pBandLvl1];
            m = value > m ? m * 0.4f + value * 0.6f : m * 0.88f + value * 0.12f;
            repaint(); return;
        }
        case pOutLevel: outLvl = value > outLvl ? value : outLvl * 0.85f + value * 0.15f; repaint(); return;
        case pGateGR:    gateGr  = value > gateGr  ? value : gateGr  * 0.8f + value * 0.2f; repaint(); return;
        case pDeessGR:   deessGr = value > deessGr ? value : deessGr * 0.8f + value * 0.2f; repaint(); return;
        case pRiderGain: rider = value; updateLevelHint(); repaint(); return;
        case pLoudness:  lufs = value; repaint(); return;
        case pInLevel: return;
        default:
            surf.setValue(index, value);
            rematch();
            repaint();
        }
    }

    void onNanoDisplay() override
    {
        const float W = DISTRHO_UI_DEFAULT_WIDTH, H = DISTRHO_UI_DEFAULT_HEIGHT;
        background(*this, W, H);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, "AUDIO", "FIXER", kGlyphFixer);
        Surface::segmented(*this, kSwX, kSwY, kSwW, kSwH, "Simple", "Detailed", surf.page == 2 ? 1 : 0);

        if (surf.page == 1) { drawSimple(); Surface::glass(*this, kStageX, kStageY, kStageW, kStageH, 18.f); } else drawDetailed();
        surf.draw(*this);
        if (surf.page == 1) drawLoudness(); else drawLiveDetail();
        menu.draw(*this);
        menu.drawList(*this);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const double sc = drawScale();   // our own handlers get unscaled window pixels
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (ev.button == 1 && ev.press) {
            const int r = menu.press(x, y);
            if (r >= 0) applyPreset(r);
            if (r != -2) { repaint(); return true; }
        } else if (menu.open) return true;
        if (ev.press && ev.button == 1 && x >= kSwX && x <= kSwX + kSwW && y >= kSwY && y <= kSwY + kSwH) {
            surf.page = (x < kSwX + kSwW * 0.5) ? 1 : 2;
            repaint(); return true;
        }
        if (ev.press && ev.button == 1) {
            if (surf.page == 1) {
                const int k = segAt(kTgtX, kTgtY, kTgtW, kTgtH, 4, x, y);
                if (k >= 0) { setChoice(pLevelTarget, (float)k); return true; }
            } else {
                const int k = segAt(kHumX, kHumY, kHumW, kHumH, 3, x, y);
                if (k >= 0) { setChoice(pHumFreq, (float)k); return true; }
            }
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
    // The exact factor DPF draws with: real window size over our layout size
    // (same formula as DPF's autoScaleFactor). Used to map clicks back to layout pixels.
    double drawScale() const
    {
        const Window& w = getWindow();
        const double sx = w.getWidth()  / double(DISTRHO_UI_DEFAULT_WIDTH);
        const double sy = w.getHeight() / double(DISTRHO_UI_DEFAULT_HEIGHT);
        const double s = sx < sy ? sx : sy;
        return s > 0.1 ? s : 1.0;
    }

    Surface surf;
    float vals[kParamCount] = {};
    float gr[4] = { 0, 0, 0, 0 };
    float lvl[4] = { -60.f, -60.f, -60.f, -60.f };
    float outLvl = -60.f;

    float gateGr = 0.f, deessGr = 0.f, rider = 0.f, lufs = -70.f;

    PresetMenu menu;
    float defs[kParamCount] = {};
    bool settable[kParamCount] = {};

    void rematch() { menu.match(vals, defs, settable, kParamCount); }

    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < kParamCount; ++p) {
            if (!settable[p]) continue;
            const float v = PresetMenu::valueFor(pr, p, defs[p]);
            editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
            vals[p] = v; surf.setValue(p, v);
        }
        updateLevelHint();
        rematch();
    }

    // segmented pickers
    static constexpr float kTgtX = 736, kTgtY = 662, kTgtW = 184, kTgtH = 30;   // loudness target (simple)
    static constexpr float kHumX = 136, kHumY = 650, kHumW = 132, kHumH = 28;   // hum (detailed)

    static int segAt(float sx, float sy, float sw, float sh, int n, double x, double y) {
        if (x < sx || x > sx + sw || y < sy || y > sy + sh) return -1;
        return std::min(n - 1, (int)((x - sx) / (sw / n)));
    }
    void drawSegN(float sx, float sy, float sw, float sh, const char* const* labels, int n, int sel) {
        Surface::inset(*this, sx, sy, sw, sh, sh * 0.5f, T.wellDeep);
        const float cw = sw / n;
        Surface::raised(*this, sx + 3 + cw * sel, sy + 3, cw - 6, sh - 6, (sh - 6) * 0.5f, T.accent);
        for (int i = 0; i < n; ++i)
            Surface::text(*this, sx + cw * (i + 0.5f), sy + sh * 0.5f + 1, labels[i], 12, i == sel ? textOn(T.accent) : T.inkSoft, true);
    }
    void setChoice(uint32_t p, float v) {
        vals[p] = v;
        editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
        rematch();
        repaint();
    }
    void updateLevelHint() {
        Control* c = surf.find(pLevel);
        if (!c) return;
        char b[40];
        if (vals[pLevel] > 0.5f && std::fabs(rider) > 0.05f) std::snprintf(b, sizeof b, "Riding %+.1f dB", rider);
        else std::snprintf(b, sizeof b, "Keeps your loudness on target");
        c->hint = b;
    }

    void drawLoudness()
    {
        // divider marks the live row

        Surface::well(*this, 716, 588, 220, 156, 16.f);
        const float tgt = kLevelTargets[std::max(0, std::min(3, (int)std::lround(vals[pLevelTarget])))];
        Surface::text(*this, 736, 612, "Loudness", 13, T.inkSoft, true, ALIGN_LEFT | ALIGN_MIDDLE);
        char v[24];
        if (lufs <= -69.f) std::snprintf(v, sizeof v, "--"); else std::snprintf(v, sizeof v, "%.1f", lufs);
        const bool onTarget = lufs > -69.f && std::fabs(lufs - tgt) <= 1.f;
        Surface::text(*this, 736, 641, v, 30, onTarget ? T.band[2] : T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, 920, 645, "LUFS", 12, T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        static const char* labels[4] = { "-14", "-16", "-18", "-23" };
        drawSegN(kTgtX, kTgtY, kTgtW, kTgtH, labels, 4, (int)std::lround(vals[pLevelTarget]));
    }

    void drawLiveDetail()
    {
        static const char* labels[3] = { "Off", "50 Hz", "60 Hz" };
        drawSegN(kHumX, kHumY, kHumW, kHumH, labels, 3, (int)std::lround(vals[pHumFreq]));
        Surface::text(*this, kHumX + kHumW * 0.5f, 705, "Hum", 12, T.ink, true);
        // live meters
        char b[32];
        auto row = [&](float y, const char* name, const char* val) {
            Surface::text(*this, 790, y, name, 12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
            Surface::text(*this, 916, y, val, 12, T.ink, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        };
        auto cut = [&](float v) { if (v < 0.05f) std::snprintf(b, sizeof b, "0.0 dB"); else std::snprintf(b, sizeof b, "-%.1f dB", v); };
        cut(gateGr);  row(642, "Gate", b);
        cut(deessGr); row(664, "S sounds", b);
        std::snprintf(b, sizeof b, "%+.1f dB", rider); row(686, "Level ride", b);
        if (lufs <= -69.f) std::snprintf(b, sizeof b, "--"); else std::snprintf(b, sizeof b, "%.1f LUFS", lufs);
        row(708, "Loudness", b);
        (void)0;
    }

    static float colX(uint32_t b) { return 32.f + b * 226.f; }

    float effWidth(int b) const {
        const float w = vals[bandParam(b, bWidth)] * 0.01f, k = vals[pWidthAll] * 0.01f;
        return b == 0 ? w * std::fmin(1.f, k) : std::fmin(2.5f, w * k);
    }

    void bandRange(int b, char* out, size_t n) const {
        const float x1 = vals[pXover1], x2 = vals[pXover2], x3 = vals[pXover3];
        const float lo[4] = { 20.f, x1, x2, x3 }, hi[4] = { x1, x2, x3, 20000.f };
        auto f = [](float v, char* s, size_t m) { if (v >= 1000.f) std::snprintf(s, m, "%.1fk", v / 1000.f); else std::snprintf(s, m, "%.0f", v); };
        char a[12], c[12]; f(lo[b], a, sizeof a); f(hi[b], c, sizeof c);
        std::snprintf(out, n, "%s to %s Hz", a, c);
    }

    // The band sculpture: one shape per band. Width = stereo width, height = level,
    // and compression presses the shape down from a lid, leaving an outline of what was taken.
    void drawSimple()
    {
        Surface::screen(*this, kStageX, kStageY, kStageW, kStageH, 18.f);
        static const char* names[4] = { "Lows", "Low mids", "High mids", "Highs" };
        const float slot = kStageW / 4.f;
        const float baseY = kStageY + kStageH - 46.f;     // floor of the shapes
        const float maxH = kStageH - 78.f;

        // floor line
        beginPath(); moveTo(kStageX + 16, baseY + 0.5f); lineTo(kStageX + kStageW - 16, baseY + 0.5f);
        strokeColor(Color(T.ink, T.well, 0.75f)); strokeWidth(1.f); stroke();

        for (int b = 0; b < 4; ++b) {
            const float cx = kStageX + slot * (b + 0.5f);
            const float wn = std::fmin(1.f, effWidth(b) / 2.f);               // 0..1 of 200%
            const float shapeW = 8.f + (slot - 22.f) * wn;
            const float levelN = std::fmax(0.f, std::fmin(1.f, (lvl[b] + 48.f) / 50.f));
            const float grN = std::fmin(1.f, gr[b] / 18.f);
            const float fullH = 14.f + maxH * levelN;
            const float pressed = std::fmin(fullH - 8.f, maxH * 0.6f * grN);
            const float h = fullH - pressed;
            const float r = std::fmin(shapeW * 0.5f, 12.f);

            // what compression took away: dashed outline above the shape
            if (pressed > 1.f) {
                // the lid
                softShadow(*this, cx - shapeW * 0.5f - 6, baseY - h - 5, shapeW + 12, 4, 2, 4.f, 2.f, 0.5f);
                beginPath(); roundedRect(cx - shapeW * 0.5f - 6, baseY - h - 5, shapeW + 12, 4, 2);
                fillPaint(linearGradient(0, baseY - h - 5, 0, baseY - h - 1, T.white, Color(196, 192, 224))); fill();
            }
            // raised, top-lit band shape with a soft shadow
            softShadow(*this, cx - shapeW * 0.5f, baseY - h, shapeW, h, r, 10.f, 5.f, 0.45f);
            beginPath(); roundedRect(cx - shapeW * 0.5f, baseY - h, shapeW, h, r);
            fillPaint(linearGradient(cx - shapeW * 0.5f, 0, cx + shapeW * 0.5f, 0, lighter(T.band[b], 0.18f), darker(T.band[b], 0.18f))); fill();
            beginPath(); roundedRect(cx - shapeW * 0.5f + 0.5f, baseY - h + 0.5f, shapeW - 1, h - 1, r);
            strokePaint(linearGradient(0, baseY - h, 0, baseY, Color(255, 255, 255, 0.40f), Color(0, 0, 0, 0.25f))); strokeWidth(1.f); stroke();

            Surface::text(*this, cx, baseY + 17, names[b], 14, T.ink, true);
        }

        // output readout, top-right of the stage
        char out[32];
        if (outLvl <= -59.f) std::snprintf(out, sizeof out, "Output  silent");
        else std::snprintf(out, sizeof out, "Output  %.1f dB", outLvl);
        Surface::text(*this, kStageX + kStageW - 16, kStageY + 20, out, 12,
                      outLvl > vals[pCeiling] - 0.6f ? T.onAir : T.inkSoft, true, ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    void drawDetailed()
    {
        Surface::well(*this, 24, 600, 912, 144, 16.f);
        Surface::well(*this, 24, 70, 912, 112, 16.f);
        static const char* names[4] = { "Lows", "Low mids", "High mids", "Highs" };
        for (int b = 0; b < 4; ++b) {
            const float x = colX(b);
            Surface::well(*this, x - 8, 222, 218, 362, 16.f);
            beginPath(); circle(x + 8, 244, 5); fillColor(T.band[b]); fill();
            Surface::text(*this, x + 20, 244, names[b], 15, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
            char rng[32]; bandRange(b, rng, sizeof rng);
            Surface::text(*this, x + 200, 244, rng, 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
            // compression bar under the header
            const float gw = 192.f, gn = std::fmin(1.f, gr[b] / 18.f);
            beginPath(); roundedRect(x + 4, 258, gw, 4, 2); fillColor(T.tickOff); fill();
            if (gn > 0.005f) { beginPath(); roundedRect(x + 4, 258, gw * gn, 4, 2); fillColor(T.ink); fill(); }
        }
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIAudioFixer)
};

UI* createUI()
{
    return new UIAudioFixer();
}

END_NAMESPACE_DISTRHO
