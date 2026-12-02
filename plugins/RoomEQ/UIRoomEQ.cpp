// Room EQ - UI
#include "DistrhoUI.hpp"
#include "RoomParams.hpp"
#include "UiKit.hpp"

START_NAMESPACE_DISTRHO

using namespace uikit;

static Desc roomDesc(uint32_t i) {
    const RoomParamInfo p = getRoomParamInfo(i);
    return { p.min, p.max, p.def, false, p.toggle, i == rMaxCut ? "dB-" : p.unit };
}

enum ButtonId : uint32_t { kBtnMeasure = 1000, kBtnResetEq = 1001 };

static constexpr float kEqX = 40.f, kEqStep = 29.5f, kEqY = 222.f, kEqH = 236.f;

class UIRoomEQ : public UI
{
public:
    UIRoomEQ()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        loadSharedResources();

        surf.onSet    = [this](uint32_t p, float v) { setParameterValue(p, v); repaint(); };
        surf.onEdit   = [this](uint32_t p, bool s)  { editParameter(p, s); };
        surf.onButton = [this](uint32_t id) { buttonPressed(id); };

        surf.add(kButton, kBtnMeasure, 28, 74, 130, 36, "MEASURE", roomDesc(rMeasure), T.accent2);
        surf.add(kToggle, rTestNoise,  28, 124, 130, 22, "TEST NOISE", roomDesc(rTestNoise), T.accent2);

        float x = 240.f; const float y = 112.f, dx = 92.f;
        surf.add(kKnob, rNoiseLevel,  x, y, 22, 0, "NOISE LEVEL", roomDesc(rNoiseLevel), T.accent2); x += dx;
        surf.add(kKnob, rMeasureTime, x, y, 22, 0, "MEASURE TIME", roomDesc(rMeasureTime), T.accent2); x += dx;
        surf.add(kKnob, rLowLimit,    x, y, 22, 0, "LOW LIMIT",   roomDesc(rLowLimit)); x += dx;
        surf.add(kKnob, rHighLimit,   x, y, 22, 0, "HIGH LIMIT",  roomDesc(rHighLimit)); x += dx;
        surf.add(kKnob, rMaxBoost,    x, y, 22, 0, "MAX BOOST",   roomDesc(rMaxBoost)); x += dx;
        surf.add(kKnob, rMaxCut,      x, y, 22, 0, "MAX CUT",     roomDesc(rMaxCut)); x += dx;
        surf.add(kKnob, rAmount,      x, y, 22, 0, "AMOUNT",      roomDesc(rAmount), T.good); x += dx;
        surf.add(kKnob, rOutputTrim,  x, y, 22, 0, "OUTPUT TRIM", roomDesc(rOutputTrim), T.good);

        surf.add(kToggle, rEqOn,       830, 186, 64, 20, "EQ ON", roomDesc(rEqOn), T.good);
        surf.add(kButton, kBtnResetEq, 904, 186, 76, 20, "RESET EQ", roomDesc(rEqOn), T.dim);

        for (int k = 0; k < kRoomBands; ++k)
            surf.add(kVSlider, rBandBase + k, kEqX + k * kEqStep - 9, kEqY, 18, kEqH, "", roomDesc(rBandBase + k), T.accent);

        for (uint32_t i = 0; i < kRoomParamCount; ++i) {
            const RoomParamInfo p = getRoomParamInfo(i);
            if (!p.output) surf.setValue(i, p.def);
        }
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        if (index >= (uint32_t)rMeasuredBase && index < (uint32_t)kRoomParamCount) {
            measured[index - rMeasuredBase] = value; haveMeasurement = true; repaint(); return;
        }
        switch (index) {
        case rStatus: {
            const int st = (int)std::lround(value);
            if (st == kStatusDone && status == kStatusMeasuring) { pendingApply = true; idleTicks = 0; }
            status = st; repaint(); return;
        }
        case rProgress: progress = value; repaint(); return;
        case rMicLevel: micLvl = value; repaint(); return;
        default:
            if (surf.setValue(index, value)) repaint();
        }
    }

    void uiIdle() override
    {
        // give the measured values a moment to arrive after the status flips, then apply them
        if (pendingApply && ++idleTicks >= 4) {
            pendingApply = false;
            for (int k = 0; k < kRoomBands; ++k) {
                editParameter(rBandBase + k, true);
                setParameterValue(rBandBase + k, measured[k]);
                editParameter(rBandBase + k, false);
                surf.setValue(rBandBase + k, measured[k]);
            }
            setParameterValue(rMeasure, 0.f);
            repaint();
        }
    }

    void onNanoDisplay() override
    {
        const float W = getWidth(), H = getHeight();
        beginPath(); rect(0, 0, W, H); fillColor(T.bg); fill();
        fontFace(NANOVG_DEJAVU_SANS_TTF);

        Surface::label(*this, 16, 24, "ROOM EQ", 20, T.text, ALIGN_LEFT | ALIGN_MIDDLE);

        // status + progress + mic meter in the header
        const char* msg = "Ready: route your measurement mic into the sidechain, then press MEASURE";
        Color mcol = T.dim;
        if (status == kStatusMeasuring) { msg = "Measuring... keep the room quiet"; mcol = T.accent2; }
        else if (status == kStatusDone) { msg = "Done: correction applied to the EQ"; mcol = T.good; }
        else if (status == kStatusNoMic) { msg = "No mic signal on the sidechain input. Check routing."; mcol = T.warn; }
        Surface::label(*this, 760, 25, msg, 12, mcol, ALIGN_RIGHT | ALIGN_MIDDLE);
        Surface::meter(*this, 776, 18, 120, 14, 0, T.track, false);
        beginPath(); roundedRect(776, 18, 120 * (status == kStatusMeasuring ? progress : (status == kStatusDone ? 1.f : 0.f)), 14, 3);
        fillColor(T.accent2); fill();
        // mic level (horizontal, -90..0)
        const float mic = std::fmax(0.f, std::fmin(1.f, (micLvl + 90.f) / 90.f));
        beginPath(); roundedRect(906, 18, 80, 14, 3); fillColor(T.track); fill();
        beginPath(); roundedRect(906, 18, 80 * mic, 14, 3); fillColor(micLvl > -6.f ? T.warn : T.good); fill();
        Surface::label(*this, 946, 40, "MIC", 9, T.dim);

        Surface::panel(*this, 12, 50, 976, 120, "MEASUREMENT");
        Surface::panel(*this, 12, 178, 976, 330, "32-BAND CORRECTION EQ   (drag bands to adjust by hand, orange line = last measurement)");

        // grid
        const float x0 = kEqX - 14, x1 = kEqX + (kRoomBands - 1) * kEqStep + 14;
        for (int db = -24; db <= 12; db += 6) {
            const float yy = dbToY((float)db);
            beginPath(); moveTo(x0, yy); lineTo(x1, yy);
            strokeColor(db == 0 ? T.dim : T.track); strokeWidth(db == 0 ? 1.2f : 0.8f); stroke();
            char b[8]; std::snprintf(b, sizeof b, "%+d", db);
            Surface::label(*this, x0 - 4, yy, b, 9, T.dim, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        for (int k = 0; k < kRoomBands; ++k) {
            char lbl[12]; roomFreqLabel(k, lbl, sizeof lbl);
            Surface::label(*this, kEqX + k * kEqStep, kEqY + kEqH + 16, lbl, 9, T.dim);
            Control* c = surf.find(rBandBase + k);
            char v[12]; std::snprintf(v, sizeof v, "%.1f", c ? c->value : 0.f);
            Surface::label(*this, kEqX + k * kEqStep, kEqY + kEqH + 30, v, 9, T.text);
        }
        // limits shading (bands outside the speaker range)
        const float lo = surfVal(rLowLimit), hi = surfVal(rHighLimit);
        for (int k = 0; k < kRoomBands; ++k) {
            const double f = roomBandFreq(k);
            if (f < lo || f > hi) {
                beginPath(); rect(kEqX + k * kEqStep - kEqStep * 0.5f, kEqY - 6, kEqStep, kEqH + 12);
                fillColor(Color(0, 0, 0, 0.25f)); fill();
            }
        }

        surf.draw(*this);

        // measured curve overlay
        if (haveMeasurement) {
            beginPath();
            for (int k = 0; k < kRoomBands; ++k) {
                const float xx = kEqX + k * kEqStep, yy = dbToY(measured[k]);
                if (k == 0) moveTo(xx, yy); else lineTo(xx, yy);
            }
            strokeColor(Color(255, 160, 64, 0.85f)); strokeWidth(2.f); stroke();
        }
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
    float measured[kRoomBands] = {};
    bool haveMeasurement = false, pendingApply = false;
    int status = kStatusIdle, idleTicks = 0;
    float progress = 0.f, micLvl = -90.f;

    float surfVal(uint32_t p) { Control* c = surf.find(p); return c ? c->value : getRoomParamInfo(p).def; }
    static float dbToY(float db) { return kEqY + kEqH * (1.f - (db + 24.f) / 36.f); }

    void buttonPressed(uint32_t id)
    {
        if (id == kBtnMeasure) {
            if (status == kStatusMeasuring) { setParameterValue(rMeasure, 0.f); return; }   // cancel
            setParameterValue(rMeasure, 0.f);   // make sure the plugin sees a fresh 0 -> 1 edge
            setParameterValue(rMeasure, 1.f);
        } else if (id == kBtnResetEq) {
            for (int k = 0; k < kRoomBands; ++k) {
                editParameter(rBandBase + k, true);
                setParameterValue(rBandBase + k, 0.f);
                editParameter(rBandBase + k, false);
                surf.setValue(rBandBase + k, 0.f);
            }
        }
        repaint();
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIRoomEQ)
};

UI* createUI()
{
    return new UIRoomEQ();
}

END_NAMESPACE_DISTRHO
