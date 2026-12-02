// Audio Fixer - UI
#include "DistrhoUI.hpp"
#include "Params.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc descFor(uint32_t i) {
    const ParamInfo p = getParamInfo(i);
    return { p.min, p.max, p.def, p.log, p.toggle, p.unit };
}

class UIAudioFixer : public UI
{
public:
    UIAudioFixer()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        loadSharedResources();

        surf.onSet  = [this](uint32_t p, float v) { setParameterValue(p, v); repaint(); };
        surf.onEdit = [this](uint32_t p, bool s)  { editParameter(p, s); };

        const Color sub(255, 140, 60), air(120, 200, 255);
        // Harmonic repair
        surf.add(kKnob, pSubAmount, 70,  110, 26, 0, "SUB OCTAVE", descFor(pSubAmount), sub);
        surf.add(kKnob, pSubFreq,   170, 110, 26, 0, "SUB SOURCE", descFor(pSubFreq),   sub);
        surf.add(kKnob, pAirAmount, 280, 110, 26, 0, "AIR OCTAVE", descFor(pAirAmount), air);
        surf.add(kKnob, pAirFreq,   380, 110, 26, 0, "AIR SOURCE", descFor(pAirFreq),   air);
        // Input + crossovers
        surf.add(kKnob, pInputGain, 510, 110, 26, 0, "INPUT",       descFor(pInputGain));
        surf.add(kKnob, pXover1,    640, 110, 26, 0, "LOW | LOWMID", descFor(pXover1), T.dim);
        surf.add(kKnob, pXover2,    760, 110, 26, 0, "LOWMID | HIMID", descFor(pXover2), T.dim);
        surf.add(kKnob, pXover3,    880, 110, 26, 0, "HIMID | HIGH", descFor(pXover3), T.dim);

        // Bands
        static const Color bandCol[4] = { Color(255, 120, 90), Color(255, 200, 80), Color(110, 220, 140), Color(100, 180, 255) };
        for (uint32_t b = 0; b < 4; ++b) {
            const float px = 12 + b * 208.f;
            const float c1 = px + 52, c2 = px + 130;
            const float r1 = 270, r2 = 375, r3 = 480;
            surf.add(kKnob, bandParam(b, bThresh),  c1, r1, 23, 0, "THRESHOLD", descFor(bandParam(b, bThresh)),  bandCol[b]);
            surf.add(kKnob, bandParam(b, bRatio),   c2, r1, 23, 0, "RATIO",     descFor(bandParam(b, bRatio)),   bandCol[b]);
            surf.add(kKnob, bandParam(b, bAttack),  c1, r2, 23, 0, "ATTACK",    descFor(bandParam(b, bAttack)),  bandCol[b]);
            surf.add(kKnob, bandParam(b, bRelease), c2, r2, 23, 0, "RELEASE",   descFor(bandParam(b, bRelease)), bandCol[b]);
            surf.add(kKnob, bandParam(b, bGain),    c1, r3, 23, 0, "GAIN / EQ", descFor(bandParam(b, bGain)),    bandCol[b]);
            surf.add(kKnob, bandParam(b, bWidth),   c2, r3, 23, 0, "WIDTH",     descFor(bandParam(b, bWidth)),   bandCol[b]);
        }

        // Output
        surf.add(kKnob,   pOutputGain, 880, 270, 26, 0, "OUTPUT",  descFor(pOutputGain));
        surf.add(kKnob,   pCeiling,    880, 375, 26, 0, "CEILING", descFor(pCeiling), T.warn);
        surf.add(kToggle, pLimiterOn,  848, 440, 64, 22, "LIMITER", descFor(pLimiterOn), T.good);

        for (uint32_t i = 0; i < kParamCount; ++i) {
            const ParamInfo p = getParamInfo(i);
            if (!p.output) surf.setValue(i, p.def);
        }
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        switch (index) {
        case pGR1: case pGR2: case pGR3: case pGR4: {
            float& m = gr[index - pGR1];
            m = value > m ? value : m * 0.8f + value * 0.2f;   // fast rise, smooth fall
            repaint();
            return;
        }
        case pInLevel:  inLvl  = value > inLvl  ? value : inLvl  * 0.85f + value * 0.15f; repaint(); return;
        case pOutLevel: outLvl = value > outLvl ? value : outLvl * 0.85f + value * 0.15f; repaint(); return;
        default:
            if (surf.setValue(index, value)) repaint();
        }
    }

    void onNanoDisplay() override
    {
        const float W = getWidth(), H = getHeight();
        beginPath(); rect(0, 0, W, H); fillColor(T.bg); fill();
        fontFace(NANOVG_DEJAVU_SANS_TTF);

        // header
        Surface::label(*this, 16, 24, "AUDIO FIXER", 20, T.text, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::label(*this, 170, 25, "multiband dynamics  \xC2\xB7  stereo width  \xC2\xB7  octave repair", 12, T.dim, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::label(*this, W - 16, 25, "StreamingIdiot", 12, T.dim, ALIGN_RIGHT | ALIGN_MIDDLE);

        Surface::panel(*this, 12, 50, 420, 136, "HARMONIC REPAIR  (octave down + octave up, added to the mix)");
        Surface::panel(*this, 444, 50, 544, 136, "INPUT  /  CROSSOVERS");

        static const char* names[4] = { "LOW", "LOW MID", "HIGH MID", "HIGH" };
        static const Color bandCol[4] = { Color(255, 120, 90), Color(255, 200, 80), Color(110, 220, 140), Color(100, 180, 255) };
        for (int b = 0; b < 4; ++b) {
            const float px = 12 + b * 208.f;
            Surface::panel(*this, px, 198, 200, 392, names[b], bandCol[b]);
            // band range text
            char rng[48];
            const float x1 = getVal(pXover1), x2 = getVal(pXover2), x3 = getVal(pXover3);
            const float lo[4] = { 20.f, x1, x2, x3 }, hi[4] = { x1, x2, x3, 20000.f };
            std::snprintf(rng, sizeof rng, "%s - %s", fmtHz(lo[b]).c_str(), fmtHz(hi[b]).c_str());
            Surface::label(*this, px + 188, 212, rng, 10, T.dim, ALIGN_RIGHT | ALIGN_MIDDLE);
            // gain reduction meter (0..24 dB)
            Surface::meter(*this, px + 174, 236, 12, 330, gr[b] / 24.f, bandCol[b], true);
            Surface::label(*this, px + 180, 578, "GR", 9, T.dim);
            char grs[16]; if (gr[b] < 0.05f) std::snprintf(grs, sizeof grs, "0.0"); else std::snprintf(grs, sizeof grs, "-%.1f", gr[b]);
            Surface::label(*this, px + 180, 228, grs, 9, T.text);
        }

        Surface::panel(*this, 844, 198, 144, 392, "OUTPUT");
        // in/out meters (-60..+6 dB)
        Surface::meter(*this, 862, 480, 14, 86, (inLvl + 60.f) / 66.f, T.accent, false);
        Surface::meter(*this, 884, 480, 14, 86, (outLvl + 60.f) / 66.f, outLvl > -0.5f ? T.warn : T.good, false);
        Surface::label(*this, 869, 578, "IN", 9, T.dim);
        Surface::label(*this, 891, 578, "OUT", 9, T.dim);
        char lv[24]; std::snprintf(lv, sizeof lv, "%.1f", outLvl);
        Surface::label(*this, 940, 523, lv, 12, T.text);
        Surface::label(*this, 940, 538, "dBFS", 9, T.dim);

        surf.draw(*this);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        if (surf.mouse(ev.button, ev.press, ev.pos.getX(), ev.pos.getY(), ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        if (surf.motion(ev.pos.getX(), ev.pos.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }
    bool onScroll(const ScrollEvent& ev) override
    {
        if (surf.scroll(ev.pos.getX(), ev.pos.getY(), ev.delta.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }

private:
    Surface surf;
    float gr[4] = { 0, 0, 0, 0 };
    float inLvl = -60.f, outLvl = -60.f;

    float getVal(uint32_t p) { Control* c = surf.find(p); return c ? c->value : getParamInfo(p).def; }
    static std::string fmtHz(float f) {
        char b[16];
        if (f >= 1000.f) std::snprintf(b, sizeof b, "%.1fk", f / 1000.f); else std::snprintf(b, sizeof b, "%.0f", f);
        return b;
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIAudioFixer)
};

UI* createUI()
{
    return new UIAudioFixer();
}

END_NAMESPACE_DISTRHO
