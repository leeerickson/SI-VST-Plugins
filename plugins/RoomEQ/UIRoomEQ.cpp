// Room EQ - UI
// Simple view: three steps (mic, level, measure) above a "your room vs correction" chart.
// Detailed view: measurement settings and the 32 band sliders.
#include "DistrhoUI.hpp"
#include "RoomParams.hpp"
#include "UiKit.hpp"
#include "MicCal.hpp"
#include "MicCapture.hpp"
#include "SelfMeasure.hpp"
#include "EqApoExport.hpp"
#include "RoomMeasure.hpp"
#include "RoomFit.hpp"
#include "RoomEqDSP.hpp"
#include <fstream>
#include <sys/stat.h>
#include <chrono>
#include <sstream>
#include <algorithm>

START_NAMESPACE_DISTRHO

using namespace uikit;

static constexpr int kHidden = 99;   // a page that never shows

static Desc roomDesc(uint32_t i) {
    const RoomParamInfo p = getRoomParamInfo(i);
    return { p.min, p.max, p.def, false, p.toggle, i == rMaxCut ? "dB-" : p.unit };
}

enum ButtonId : uint32_t { kBtnMeasure = 1000, kBtnResetEq = 1001, kBtnLoadCal = 1002, kBtnClearCal = 1003, kBtnExportApo = 1004, kBtnAddSpot = 1005, kBtnFlipCal = 1006, kBtnVerify = 1007 };

using afx::sweep::kGridN;
namespace rf = afx::roomfit;

static constexpr float kSwX = 738, kSwY = 22, kSwW = 198, kSwH = 32;   // Simple / Detailed / Surround
// Surround page: the room picture (left) and the controls (right)
static constexpr float kSrX = 24, kSrY = 70, kSrW = 584, kSrH = 514;
static constexpr float kSpX = 624, kSpY = 70, kSpW = 312, kSpH = 514;
static constexpr float kSeatX = 648, kSeatY = 404, kSeatW = 264, kSeatH = 30;
// mic picker (step 1) and its pop-up list
static constexpr float kPickY = 124, kPickW = 256, kPickH = 32, kItemH = 30, kListW = 340;
static constexpr float kMicPickX = 44, kSpkPickX = 352;
// simple-view chart
static constexpr float kChX = 24, kChY = 216, kChW = 912, kChH = 262;
// target picker (simple view, bottom left)
static constexpr float kTgX = 92, kTgY = 488, kTgW = 228, kTgH = 30;
// bottom-left messages wrap at this many characters, to stay clear of the knobs
static constexpr size_t kMsgChars = 44;
// detailed-view sliders
static constexpr float kEqX = 74.f, kEqStep = 27.4f, kEqY = 272.f, kEqH = 256.f;

// Suggested starting points for how the correction is fitted (target 0 Flat, 1 Natural, 2 Warm).
// They don't touch the measured curve; after a measurement the correction is re-fitted at once.
static std::vector<Preset> roomPresets() {
    return {
        { "Studio Monitors",       "flat, full range",        { {rTarget,0}, {rLowLimit,30},  {rHighLimit,18000}, {rMaxBoost,6}, {rMaxCut,12}, {rAmount,100} } },
        { "Desk Speakers",         "natural, small woofers",  { {rTarget,1}, {rLowLimit,60},  {rHighLimit,16000}, {rMaxBoost,4}, {rMaxCut,12}, {rAmount,100} } },
        { "Laptop / Tiny Speakers","no bass chasing",         { {rTarget,1}, {rLowLimit,120}, {rHighLimit,14000}, {rMaxBoost,3}, {rMaxCut,12}, {rAmount,80} } },
        { "Living Room Hi-Fi",     "warm, full lows",         { {rTarget,2}, {rLowLimit,30},  {rHighLimit,16000}, {rMaxBoost,6}, {rMaxCut,15}, {rAmount,100}, {rBassShelf,2} } },
        { "Boomy Room Fix",        "tames bass build-up",     { {rTarget,1}, {rLowLimit,25},  {rHighLimit,16000}, {rMaxBoost,2}, {rMaxCut,18}, {rAmount,100}, {rDecay,100} } },
        { "Cuts Only",             "never boosts, safest",    { {rTarget,1}, {rMaxBoost,0}, {rMaxCut,12} } },
        { "Gentle Touch",          "light correction",        { {rTarget,1}, {rMaxBoost,3}, {rMaxCut,8}, {rAmount,60} } },
        { "Start Fresh",           "back to defaults",        { } },
    };
}

class UIRoomEQ : public UI
{
public:
    UIRoomEQ()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)   // scale with Windows display scaling
    {
        // this plugin's signature colour (cyan), set before any control copies it
        T.accent = Color(63, 211, 245); T.accent2 = Color(84, 64, 232);
        loadFonts(*this);

        surf.onSet    = [this](uint32_t p, float v) {
            if (p < kRoomParamCount) vals[p] = v;
            if (p == rTestNoise && selfMode()) { sm()->setTestNoise(v > 0.5f); repaint(); return; }
            setParameterValue(p, v); rematch();
            if (affectsFit(p)) refit();
            repaint();
        };
        menu.list = roomPresets();
        menu.place(300, 22, 280, 36, 400);
        for (uint32_t i = 0; i < kRoomParamCount; ++i) defs[i] = getRoomParamInfo(i).def;
        for (uint32_t p : { (uint32_t)rTarget, (uint32_t)rLowLimit, (uint32_t)rHighLimit, (uint32_t)rMaxBoost, (uint32_t)rMaxCut, (uint32_t)rAmount, (uint32_t)rBassShelf, (uint32_t)rDecay })
            settable[p] = true;
        surf.onEdit   = [this](uint32_t p, bool s)  { editParameter(p, s); };
        surf.onButton = [this](uint32_t id) { buttonPressed(id); };

        // always visible
        surf.add(kToggle, rEqOn, 586, 26, 146, 24, "Correction on", roomDesc(rEqOn), T.accent, 0);

        // ---- surround page ----
        surf.add(kKnob, rWrap,       kSpX + kSpW * 0.5f, 168, 34, 0, "Surround Wrap", roomDesc(rWrap), T.accent2, 3);
        surf.add(kKnob, rWrapRear,   kSpX + 62,  300, 22, 0, "Behind", roomDesc(rWrapRear), T.accent, 3);
        surf.add(kKnob, rWrapHeight, kSpX + 156, 300, 22, 0, "Above", roomDesc(rWrapHeight), T.accent, 3);
        surf.add(kKnob, rSpkAngle,   kSpX + 250, 300, 22, 0, "Speaker angle", roomDesc(rSpkAngle), T.ink, 3);

        // ---- simple view ----
        surf.add(kToggle, rTestNoise, 352, 162, 200, 26, "Play test noise", roomDesc(rTestNoise), T.onAir, 1);
        surf.add(kButton, kBtnMeasure, 662, 132, 250, 42, "Measure my room", roomDesc(rMeasure), T.accent, 1);
        surf.add(kButton, kBtnAddSpot, 806, 90, 112, 26, "+ Add a spot", roomDesc(rMeasure), T.accent, kHidden);
        surf.add(kKnob, rDecay,      356, 532, 22, 0, "Bass decay", roomDesc(rDecay), T.accent, 1);
        surf.add(kKnob, rBassShelf,  432, 532, 22, 0, "Extra bass", roomDesc(rBassShelf), T.accent, 1);
        surf.add(kKnob, rAmount,     508, 532, 22, 0, "Strength", roomDesc(rAmount), T.accent, 1);
        surf.add(kKnob, rOutputTrim, 584, 532, 22, 0, "Output",   roomDesc(rOutputTrim), T.ink, 1);
        surf.add(kButton, kBtnVerify, 620, 514, 156, 32, "Check result", roomDesc(rVerify), T.accent, 1);
        surf.add(kButton, kBtnExportApo, 788, 514, 148, 32, "Use in all of Windows", roomDesc(rEqOn), T.accent, 1);
        surf.add(kButton, kBtnResetEq, 788, 554, 148, 28, "Clear correction", roomDesc(rEqOn), T.quiet, 1);

        // ---- detailed view ----
        float x = 84.f; const float y = 124.f, dx = 124.f;
        surf.add(kKnob, rNoiseLevel,  x, y, 18, 0, "Test level",   roomDesc(rNoiseLevel), T.onAir, 2); x += dx;
        surf.add(kKnob, rMeasureTime, x, y, 18, 0, "Sweep length", roomDesc(rMeasureTime), T.onAir, 2); x += dx;
        surf.add(kKnob, rLowLimit,    x, y, 18, 0, "Lowest note",  roomDesc(rLowLimit), T.ink, 2); x += dx;
        surf.add(kKnob, rHighLimit,   x, y, 18, 0, "Highest note", roomDesc(rHighLimit), T.ink, 2); x += dx;
        surf.add(kKnob, rMaxBoost,    x, y, 18, 0, "Max boost",    roomDesc(rMaxBoost), T.accent, 2); x += dx;
        surf.add(kKnob, rMaxCut,      x, y, 18, 0, "Max cut",      roomDesc(rMaxCut), T.accent, 2);
        surf.add(kButton, kBtnLoadCal,  764, 86, 156, 30, "Load mic file", roomDesc(rEqOn), T.accent, 2);
        surf.add(kButton, kBtnClearCal, 764, 150, 74, 24, "Remove", roomDesc(rEqOn), T.quiet, 2);
        surf.add(kButton, kBtnFlipCal,  846, 150, 74, 24, "Flip sign", roomDesc(rEqOn), T.quiet, 2);
        surf.add(kToggle, rAlign, 764, 222, 170, 24, "Align speakers", roomDesc(rAlign), T.accent, 2);
        for (int k = 0; k < kRoomBands; ++k)
            surf.add(kVSlider, rBandBase + k, kEqX + k * kEqStep - 8, kEqY, 16, kEqH, "", roomDesc(rBandBase + k), T.accent, 2);

        for (uint32_t i = 0; i < kRoomParamCount; ++i) {
            const RoomParamInfo p = getRoomParamInfo(i);
            if (!p.output) { surf.setValue(i, p.def); vals[i] = p.def; }
        }
        rematch();
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        const bool hostOutput = index == rStatus || index == rProgress || index == rMicLevel || index == rDevStatus ||
                                (index >= (uint32_t)rMeasuredBase && index < (uint32_t)rDevStatus);
        if (hostOutput && selfMode()) return;   // in self mode these are read straight from the plugin
        if (index < kRoomParamCount) vals[index] = value;
        if (index >= (uint32_t)rMeasuredBase && index < (uint32_t)rDevStatus) return;
        switch (index) {
        case rStatus: setStatus((int)std::lround(value)); repaint(); return;
        case rProgress: progress = value; repaint(); return;
        case rMicLevel: micLvl = value; repaint(); return;
        case rDevStatus: devStatus = (int)std::lround(value); repaint(); return;
        default:
            surf.setValue(index, value);
            if (index < kRoomParamCount && settable[index]) rematch();
            if (affectsFit(index) && !spots.empty()) refit();
            repaint();
        }
    }

    void stateChanged(const char* key, const char* value) override
    {
        if (std::strcmp(key, "mic_device") == 0) { micDevice = value ? value : ""; repaint(); return; }
        if (std::strcmp(key, "out_device") == 0) { outDevice = value ? value : ""; repaint(); return; }
        if (std::strcmp(key, "room_meas") == 0) {
            spots = rf::decodeSpots(value);
            legacyMeas = spots.empty() && value && value[0] == '1' && value[1] == '|';
            haveVerify = false;
            reanalyse();
            updateAddSpot();
            repaint(); return;
        }
        if (std::strcmp(key, "room_fit") == 0) {
            if (!rf::decodeFit(value, fit)) fit = rf::Fit();
            repaint(); return;
        }
        if (std::strcmp(key, "mic_cal") != 0) return;
        std::string name; float v[kGridN];
        calName = miccal::decode(value, name, v) ? name : std::string();
        if (!calName.empty()) for (int i = 0; i < kGridN; ++i) calVals[i] = v[i];
        calError.clear();
        repaint();
    }

    void uiFileBrowserSelected(const char* filename) override
    {
        const bool exporting = browsingExport;
        browsingExport = false;
        if (!filename) return;
        if (exporting) { writeApoFile(filename); return; }
        std::ifstream f(filename, std::ios::binary);
        std::stringstream ss; ss << f.rdbuf();
        float v[kGridN];
        const auto pts = miccal::parse(ss.str());
        if (!f || !miccal::toGrid(pts, v)) {
            calError = "Not a calibration file. Try the .txt from Dayton.";
            repaint(); return;
        }
        calName = miccal::baseName(filename);
        for (int i = 0; i < kGridN; ++i) calVals[i] = v[i];
        calError.clear();
        setState("mic_cal", miccal::encode(calName, v).c_str());
        repaint();
    }

    void uiIdle() override
    {
        if (reveal < 1.f) {
            const double t = (animTime() - revealStart) / 0.9;   // 0.9 s sweep
            reveal = (float)std::fmin(1.0, 1.0 - std::pow(1.0 - std::fmax(0.0, t), 3.0));
            repaint();
        }
        if (status == kStatusMeasuring) repaint();   // keep the sweep and pulse moving
        if (selfMode()) {
            SelfMeasure* m = sm();
            const int st = m->status();
            const float pr = m->progress(), ml = m->micLevel();
            const int ds = m->micStatus(), ss = m->speakerStatus();
            bool changed = st != status || std::fabs(pr - progress) > 0.002f || std::fabs(ml - micLvl) > 0.3f || ds != devStatus || ss != spkStatus;
            setStatus(st); progress = pr; micLvl = ml; devStatus = ds; spkStatus = ss;
            if (changed) repaint();
        }
        if (status == kStatusAnalysing) repaint();
        if (surf.page == 3 && vals[rWrap] > 0.f) repaint();   // the virtual speakers pulse
        pollResults();
    }

    void onNanoDisplay() override
    {
        const float W = DISTRHO_UI_DEFAULT_WIDTH, H = DISTRHO_UI_DEFAULT_HEIGHT;
        background(*this, W, H);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, "ROOM", "EQ", kGlyphRoom);
        drawViewSwitch();

        if (surf.page == 1) drawSimple(); else if (surf.page == 2) drawDetailed(); else drawSurround();
        surf.draw(*this);
        if (surf.page == 1) drawMeasureProgress();
        if (surf.page == 1 && openPicker >= 0) drawPickerList(openPicker);
        menu.draw(*this);
        menu.drawList(*this);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const double sc = drawScale();   // our own handlers get unscaled window pixels
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (openPicker < 0) {
            if (ev.button == 1 && ev.press) {
                const int r = menu.press(x, y);
                if (r >= 0) applyPreset(r);
                if (r != -2) { repaint(); return true; }
            } else if (menu.open) return true;
        }
        if (openPicker >= 0) {                   // the list takes every click while it's open
            if (ev.press && ev.button == 1) {
                const int k = openPicker;
                const int i = pickerItemAt(k, x, y);
                if (i >= 0) choose(k, i == 0 ? std::string() : lists[k][i - 1]);
                openPicker = -1; repaint();
            }
            return true;
        }
        if (surf.page == 1 && ev.press && ev.button == 1 && x >= kCalLinkX0 && x <= kCalLinkX1 && y >= kCalLinkY0 && y <= kCalLinkY1) {
            browsingExport = false;
            openCalBrowser();
            return true;
        }
        if (surf.page == 1 && ev.press && ev.button == 1 && y >= kPickY && y <= kPickY + kPickH) {
            if (x >= kMicPickX && x <= kMicPickX + kPickW) {
                lists[0] = MicCapture::listDevices(); openPicker = 0; repaint(); return true;
            }
            if (x >= kSpkPickX && x <= kSpkPickX + kPickW) {
                if (selfMode()) { lists[1] = SpeakerOutput::listDevices(); openPicker = 1; }
                else { exportMsg = "To pick speakers here, choose your mic in step 1."; exportOk = false; msgIsHint = true; }
                repaint(); return true;
            }
        }
        if (surf.page == 1 && ev.press && ev.button == 1 && an.valid && x >= vcX() && x <= vcX() + kVcW && y >= vcY() && y <= vcY() + kVcH) {
            chView = std::min(2, (int)((x - vcX()) / (kVcW / 3.0)));
            repaint(); return true;
        }
        if (surf.page == 1 && ev.press && ev.button == 1 && x >= kTgX && x <= kTgX + kTgW && y >= kTgY && y <= kTgY + kTgH) {
            setTarget(std::min(2, (int)((x - kTgX) / (kTgW / 3.0))));
            return true;
        }
        if (ev.press && ev.button == 1 && x >= kSwX && x <= kSwX + kSwW && y >= kSwY && y <= kSwY + kSwH) {
            surf.page = 1 + std::min(2, (int)((x - kSwX) / (kSwW / 3.0)));
            repaint(); return true;
        }
        if (surf.page == 3 && ev.press && ev.button == 1 && x >= kSeatX && x <= kSeatX + kSeatW && y >= kSeatY && y <= kSeatY + kSeatH) {
            const int v = std::min(2, (int)((x - kSeatX) / (kSeatW / 3.0)));
            vals[rSeat] = (float)v;
            editParameter(rSeat, true); setParameterValue(rSeat, (float)v); editParameter(rSeat, false);
            repaint(); return true;
        }
        if (surf.mouse(ev.button, ev.press, x, y, ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = drawScale();
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (menu.motion(x, y)) { repaint(); return true; }
        const bool hot = surf.page == 1 && openPicker < 0 && x >= kCalLinkX0 && x <= kCalLinkX1 && y >= kCalLinkY0 && y <= kCalLinkY1;
        if (hot != calLinkHot) { calLinkHot = hot; repaint(); }
        if (surf.motion(x, y, ev.mod)) { repaint(); return true; }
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
    float vals[kRoomParamCount] = {};
    PresetMenu menu;
    float defs[kRoomParamCount] = {};
    bool settable[kRoomParamCount] = {};

    void rematch() { menu.match(vals, defs, settable, kRoomParamCount); }

    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < kRoomParamCount; ++p) {
            if (!settable[p]) continue;
            const float v = PresetMenu::valueFor(pr, p, defs[p]);
            editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
            vals[p] = v; surf.setValue(p, v);
        }
        if (!spots.empty()) refit();
        else if (anyCorrection()) { exportMsg = "Measure again to use the new preset."; exportOk = false; msgIsHint = true; }
        rematch();
    }
    bool haveMeasurement = false;
    std::vector<rf::Spot> spots;               // one per measured spot, saved with the project
    rf::Analysis an;                           // their average, the target and what can't be fixed
    rf::Fit fit;                               // the correction (saved as "room_fit")
    bool legacyMeas = false;                   // the project holds an old 32-band measurement
    bool haveVerify = false, verifyRunning = false;
    float verify[2][kGridN] = {};              // Check result: measured through the correction (spots averaged)
    std::vector<rf::Spot> verifySpots;
    float verifyDev = 0.f;
    uint32_t seenSerial = 0; bool serialKnown = false;
    int chView = 0;                            // chart: 0 both speakers, 1 left, 2 right
    bool addingSpot = false;
    float reveal = 1.f;                        // 0..1 sweep-in of the curves after a measurement
    double revealStart = -1.0;
    std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();                   // the running measurement adds a spot instead of starting over
    int status = kStatusIdle, idleTicks = 0;
    float progress = 0.f, micLvl = -90.f;
    std::string calName, calError;
    float calVals[kGridN] = {};
    // step 1's "Add mic file" link
    static constexpr float kCalLinkX0 = 206, kCalLinkX1 = 308, kCalLinkY0 = 92, kCalLinkY1 = 116;
    bool calLinkHot = false;
    void openCalBrowser() {
        DISTRHO_NAMESPACE::FileBrowserOptions opts;
        opts.title = "Choose your mic's calibration file (.txt, .cal, .frd, .csv)";
        openFileBrowser(opts);
    }
    bool browsingExport = false;        // the open file dialog is the export (save) dialog
    std::string exportMsg; bool exportOk = false, msgIsHint = false;
    std::string micDevice;               // "" = DAW sidechain
    std::string outDevice;               // "" = default speakers
    std::vector<std::string> lists[2];   // 0: microphones, 1: speakers
    int openPicker = -1;
    int devStatus = 0, spkStatus = 0;
    SelfMeasure* selfPtr = nullptr;

    SelfMeasure* sm()
    {
        if (!selfPtr) selfPtr = SelfMeasure::lookup(getPluginInstancePointer());
        return selfPtr;
    }
    bool selfMode() { SelfMeasure* m = sm(); return m && !micDevice.empty() && m->active(); }

    static bool affectsFit(uint32_t p)
    {
        return p == rTarget || p == rLowLimit || p == rHighLimit || p == rMaxBoost || p == rMaxCut || p == rBassShelf || p == rAlign || p == rDecay;
    }

    rf::Settings fitSettings() const
    {
        rf::Settings st;
        st.lowLimit = vals[rLowLimit]; st.highLimit = vals[rHighLimit];
        st.maxBoost = vals[rMaxBoost]; st.maxCut = vals[rMaxCut];
        st.target = (int)std::lround(vals[rTarget]);
        st.bassShelfDb = vals[rBassShelf];
        st.align = vals[rAlign] > 0.5f;
        st.decay = vals[rDecay] * 0.01f;
        return st;
    }

    void reanalyse()
    {
        an = spots.empty() ? rf::Analysis() : rf::analyse(spots, fitSettings());
        haveMeasurement = !spots.empty();
    }

    // Fit the correction to the measured spots and the chosen settings, and send it to the plugin
    void refit()
    {
        if (spots.empty()) return;
        reanalyse();
        fit = rf::fit(an, spots, fitSettings());
        setState("room_fit", rf::encodeFit(fit).c_str());
        haveVerify = false;   // a Check result measured the old correction
        verifySpots.clear();
        setStatus(status);
    }

    // where finished measurements appear (the plugin's own engine, or the one SelfMeasure runs)
    const afx::RoomEqEngine* resultsEngine()
    {
        SelfMeasure* m = sm();
        return m ? m->results() : nullptr;
    }

    void pollResults()
    {
        const afx::RoomEqEngine* e = resultsEngine();
        if (!e) return;
        const uint32_t ser = e->resultSerial();
        if (!serialKnown) { seenSerial = ser; serialKnown = true; return; }   // don't re-add what was there when we opened
        if (ser == seenSerial || status == kStatusMeasuring || status == kStatusAnalysing) return;
        seenSerial = ser;
        afx::sweep::Result r;
        e->latest(r);
        if (!selfMode()) { setParameterValue(rMeasure, 0.f); setParameterValue(rVerify, 0.f); }
        if (r.problem != afx::sweep::kOk) { addingSpot = false; repaint(); return; }
        if (r.verify) {
            if (an.valid) {
                if (!haveVerify) verifySpots.clear();   // a fresh check after a new correction
                if ((int)verifySpots.size() < rf::kMaxSpots) verifySpots.push_back(rf::spotFrom(r));
                rf::levelVerify(an, rf::averageSpots(verifySpots), verify);
                const double lo = std::max<double>(vals[rLowLimit], 25.0), hi = vals[rHighLimit];
                verifyDev = std::max(rf::deviation(an, verify[0], 0, lo, hi), rf::deviation(an, verify[1], 1, lo, hi));
                haveVerify = true;
            }
            setStatus(status);   // button: "Check another spot"
            repaint(); return;
        }
        if (legacyMeas) {   // the old 32-band correction is in the sliders: clear it before the new one goes in
            for (int k = 0; k < kRoomBands; ++k) setBand(k, 0.f);
            legacyMeas = false;
        }
        if (!addingSpot) spots.clear();
        if ((int)spots.size() < rf::kMaxSpots) spots.push_back(rf::spotFrom(r));
        addingSpot = false;
        setState("room_meas", rf::encodeSpots(spots).c_str());
        refit();
        reveal = 0.f; revealStart = animTime();
        repaint();
    }

    void setBand(int k, float g)
    {
        editParameter(rBandBase + k, true);
        setParameterValue(rBandBase + k, g);
        editParameter(rBandBase + k, false);
        surf.setValue(rBandBase + k, g);
        vals[rBandBase + k] = g;
    }

    void updateAddSpot()
    {
        if (Control* b = surf.findButton(kBtnAddSpot))
            b->page = (!spots.empty() && (int)spots.size() < rf::kMaxSpots && status != kStatusMeasuring && status != kStatusAnalysing) ? 1 : kHidden;
        if (Control* b = surf.findButton(kBtnVerify)) {
            const bool busy = status == kStatusMeasuring || status == kStatusAnalysing;
            b->label = busy && verifyRunning ? "Checking..." : (haveVerify && (int)verifySpots.size() < rf::kMaxSpots ? "Check another spot" : "Check result");
            b->color = !fit.empty() && !busy ? T.accent : T.quiet;
        }
    }

    void setTarget(int t)
    {
        if (t == (int)std::lround(vals[rTarget])) return;
        vals[rTarget] = (float)t;
        editParameter(rTarget, true); setParameterValue(rTarget, (float)t); editParameter(rTarget, false);
        if (!spots.empty()) refit();
        else if (anyCorrection()) { exportMsg = "Measure again to use the new target."; exportOk = false; msgIsHint = true; }
        rematch();
        repaint();
    }

    void setStatus(int st)
    {
        status = st;
        if (Control* b = surf.findButton(kBtnMeasure)) {
            b->label = st == kStatusMeasuring ? "Stop" : (st == kStatusAnalysing ? "Working..." : (!spots.empty() ? "Start over" : "Measure my room"));
            b->color = st == kStatusMeasuring ? T.onAir : T.accent;
        }
        updateAddSpot();
    }

    static float pickerX(int k) { return k == 0 ? kMicPickX : kSpkPickX; }
    const char* firstItem(int k) const { return k == 0 ? "DAW sidechain input" : "Default speakers"; }
    const std::string& current(int k) const { return k == 0 ? micDevice : outDevice; }

    void choose(int k, const std::string& name)
    {
        if (k == 0) { micDevice = name; setState("mic_device", name.c_str()); }
        else        { outDevice = name; setState("out_device", name.c_str()); }
    }

    int pickerItemAt(int k, double x, double y) const
    {
        const float top = kPickY + kPickH + 6, px = pickerX(k);
        if (x < px || x > px + kListW || y < top) return -1;
        const int i = (int)((y - top) / kItemH);
        return i <= (int)lists[k].size() ? i : -1;
    }

    static std::string ellipsize(const std::string& s, size_t n)
    {
        return s.size() <= n ? s : s.substr(0, n - 1) + "\xE2\x80\xA6";
    }

    // enabled = false draws it greyed out (speakers in DAW sidechain mode: the DAW's output is used)
    void drawPicker(int k, bool enabled = true, const char* disabledLabel = nullptr)
    {
        const float px = pickerX(k);
        const Color fg = enabled ? T.ink : T.inkSoft;
        Surface::inset(*this, px, kPickY, kPickW, kPickH, 8, enabled ? T.wellDeep : Color(T.wellDeep, T.well, 0.6f));
        const std::string label = !enabled && disabledLabel ? std::string(disabledLabel)
                                : (current(k).empty() ? firstItem(k) : ellipsize(current(k), 32));
        Surface::text(*this, px + 12, kPickY + kPickH * 0.5f + 1, label.c_str(), 13, fg, enabled, ALIGN_LEFT | ALIGN_MIDDLE);
        const float cx = px + kPickW - 16, cy = kPickY + kPickH * 0.5f;
        beginPath(); moveTo(cx - 5, cy - 2); lineTo(cx, cy + 3); lineTo(cx + 5, cy - 2);
        strokeColor(enabled ? T.ink : Color(T.inkSoft, T.well, 0.4f)); strokeWidth(2.f); lineCap(ROUND); lineJoin(ROUND); stroke();
    }

    void drawPickerList(int k)
    {
        const float top = kPickY + kPickH + 6, px = pickerX(k);
        const std::vector<std::string>& items = lists[k];
        const int n = (int)items.size() + 1;
        const float h = n * kItemH + (items.empty() ? kItemH : 0);
        beginPath(); roundedRect(px, top + 3, kListW, h, 10); fillColor(Color(0, 0, 0, 0.16f)); fill();
        softShadow(*this, px, top, kListW, h, 10, 18.f, 10.f, 0.6f);
        beginPath(); roundedRect(px, top, kListW, h, 10); fillPaint(linearGradient(px, top, px, top + h, lighter(T.wellDeep, 0.06f), T.wellDeep)); fill();
        for (int i = 0; i < n; ++i) {
            const std::string name = i == 0 ? firstItem(k) : ellipsize(items[i - 1], 44);
            const bool sel = (i == 0 && current(k).empty()) || (i > 0 && items[i - 1] == current(k));
            const float y = top + i * kItemH;
            if (sel) { beginPath(); roundedRect(px + 4, y + 3, kListW - 8, kItemH - 6, 6); fillColor(Color(T.accent, T.wellDeep, 0.72f)); fill(); }
            Surface::text(*this, px + 14, y + kItemH * 0.5f + 1, name.c_str(), 13, T.ink, sel, ALIGN_LEFT | ALIGN_MIDDLE);
            if (i == 0) {
                beginPath(); moveTo(px + 10, y + kItemH - 0.5f); lineTo(px + kListW - 10, y + kItemH - 0.5f);
                strokeColor(Color(T.ink, T.wellDeep, 0.85f)); strokeWidth(1.f); stroke();
            }
        }
        if (items.empty())
            Surface::text(*this, px + 14, top + kItemH * 1.5f, k == 0 ? "No microphones found. Is it plugged in?" : "No speakers found.",
                          12, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    bool anyCorrection() const {
        for (int k = 0; k < kRoomBands; ++k) if (std::fabs(vals[rBandBase + k]) > 0.05f) return true;
        return false;
    }

    // ---------- simple view ----------
    void stepCard(float x, int n, const char* title, bool done) {
        Surface::well(*this, x, 76, 296, 124, 16.f);
        {
            const Color cc = done ? T.band[2] : T.quiet;
            beginPath(); circle(x + 28, 106, 15); fillPaint(radialGradient(x + 28, 106, 9, 16, Color(0, 0, 0, 0.45f), Color(0, 0, 0, 0.f))); fill();
            beginPath(); circle(x + 28, 104, 13); fillPaint(linearGradient(x, 91, x, 117, lighter(cc, 0.18f), darker(cc, 0.15f))); fill();
        }
        char num[4]; std::snprintf(num, sizeof num, "%d", n);
        Surface::text(*this, x + 28, 105, num, 14, T.white, true);
        Surface::text(*this, x + 50, 104, title, 17, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    void drawSimple()
    {
        const bool micOk = micLvl > -70.f, micHot = micLvl > -6.f;
        const bool levelSet = vals[rTestNoise] > 0.5f || status == kStatusDone;
        stepCard(24,  1, "Choose your mic", micOk || status == kStatusDone);
        stepCard(332, 2, "Set the volume", levelSet);
        stepCard(640, 3, "Measure", status == kStatusDone);

        // mic calibration: one click from step 1
        if (!calName.empty())
            Surface::text(*this, 304, 104, calLinkHot ? "Change file" : "Calibrated", 12, T.band[2], true, ALIGN_RIGHT | ALIGN_MIDDLE);
        else {
            Surface::text(*this, 304, 104, "Add mic file", 12, calLinkHot ? T.ink : T.accent, true, ALIGN_RIGHT | ALIGN_MIDDLE);
            beginPath(); moveTo(304 - 61, 112.5f); lineTo(304, 112.5f);
            strokeColor(calLinkHot ? T.ink : Color(T.accent, T.well, 0.4f)); strokeWidth(1.f); stroke();
        }
        // step 1: mic meter
        drawPicker(0);
        const float mn = std::fmax(0.f, std::fmin(1.f, (micLvl + 80.f) / 80.f));
        beginPath(); roundedRect(44, 170, 180, 10, 5); fillColor(T.tickOff); fill();
        if (mn > 0.01f) { beginPath(); roundedRect(44, 170, 180 * mn, 10, 5); fillColor(micHot ? T.onAir : (micOk ? T.band[2] : T.inkSoft)); fill(); }
        if (devStatus == MicCapture::kFailed)
            Surface::text(*this, 236, 175, "Can't open", 12, T.onAir, true, ALIGN_LEFT | ALIGN_MIDDLE);
        else
            Surface::text(*this, 236, 175, micHot ? "Too loud" : (micOk ? "Hearing you" : "No signal"), 12,
                          micHot ? T.onAir : (micOk ? T.band[2] : T.inkSoft), true, ALIGN_LEFT | ALIGN_MIDDLE);

        // step 2: which speakers the test noise plays through. With a mic chosen in the plugin,
        // Room EQ opens them itself; with the DAW sidechain, the noise goes out the DAW's output.
        const bool self = selfMode();
        drawPicker(1, self, "Your DAW's output");
        if (self && spkStatus == MicCapture::kFailed)
            Surface::text(*this, 608, 175, "Can't open", 12, T.onAir, true, ALIGN_RIGHT | ALIGN_MIDDLE);
        else
            (void)0;

        // step 3 text
        const char* msg = "";
        Color mc = T.inkSoft;
        static char sm[96];
        if (status == kStatusMeasuring) {
            // where the sequence is: silence, left sweep, right sweep
            const double sw = vals[rMeasureTime], total = 0.6 + 2 * (sw + 1.5), t = progress * total;
            msg = verifyRunning ? (t < 0.6 ? "Checking. Quiet, please..." : (t < 0.6 + sw + 1.5 ? "Checking the left speaker..." : "Checking the right speaker..."))
                                : (t < 0.6 ? "Quiet, please..." : (t < 0.6 + sw + 1.5 ? "Left speaker..." : "Right speaker..."));
            mc = T.onAir;
        }
        else if (status == kStatusAnalysing) { msg = "Working it out..."; mc = T.onAir; }
        else if (status == kStatusNoMic) { msg = "Too quiet. Turn the speakers up a little."; mc = T.onAir; }
        else if (status == kStatusTooLoud) { msg = "Too loud: the mic clipped. Turn it down."; mc = T.onAir; }
        else if (!spots.empty()) {
            if (spots.size() <= 1) std::snprintf(sm, sizeof sm, "Done. Move the mic a little and add a spot.");
            else if ((int)spots.size() < 5) std::snprintf(sm, sizeof sm, "%d spots averaged. 5 or more is best.", (int)spots.size());
            else if ((int)spots.size() < rf::kMaxSpots) std::snprintf(sm, sizeof sm, "%d spots averaged. Looking good.", (int)spots.size());
            else std::snprintf(sm, sizeof sm, "%d spots averaged. That's plenty.", (int)spots.size());
            msg = sm; mc = T.band[2];
        }
        else if (legacyMeas) { msg = "Measure again for the new, more accurate fix."; mc = T.ink; }
        Surface::text(*this, 662, 186, msg, 12, mc, status != kStatusIdle, ALIGN_LEFT | ALIGN_MIDDLE);

        drawChart();
        Surface::glass(*this, kChX - Surface::kBezel, kChY - Surface::kBezel, kChW + 2 * Surface::kBezel, kChH + 2 * Surface::kBezel, 22.f);

        // bottom row
        Surface::text(*this, 32, kTgY + kTgH * 0.5f + 1, "Target", 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        drawTargetPicker();
        if (!exportMsg.empty())
            drawMessage(exportMsg, msgIsHint ? T.ink : (exportOk ? T.band[2] : T.onAir), true);
        else {
            bool warn = false;
            const std::string a = advice(warn);
            if (!a.empty()) drawMessage(a, warn ? T.onAir : T.ink, false);
        }
    }

    // A message under the target picker, in up to three short lines (a sentence break preferred),
    // the first one bold, so it stays clear of the knobs
    void drawMessage(const std::string& a, Color c, bool allBold)
    {
        std::vector<std::string> lines;
        std::string rest = a;
        while (!rest.empty() && lines.size() < 3) {
            if (rest.size() <= kMsgChars || lines.size() == 2) { lines.push_back(rest); break; }
            size_t cut = rest.rfind(". ", kMsgChars);
            if (cut != std::string::npos && cut > kMsgChars / 2) cut += 1;
            else { cut = rest.rfind(' ', kMsgChars); if (cut == std::string::npos) cut = kMsgChars; }
            lines.push_back(rest.substr(0, cut));
            rest = cut < rest.size() ? rest.substr(cut + 1) : "";
        }
        const float lh = 15.f, y0 = 556.f - 0.5f * lh * (float)(lines.size() - 1);
        for (size_t i = 0; i < lines.size(); ++i)
            Surface::text(*this, 32, y0 + lh * (float)i, lines[i].c_str(), 12, i == 0 || allBold ? c : Color(c, T.well, 0.25f), i == 0 || allBold, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // The most useful thing to say about the measurement, most important first
    std::string advice(bool& warn) const
    {
        warn = true;
        if (!an.valid) return "";
        char b[128];
        if (an.polarityMismatch) return "One speaker seems wired backwards (+ and - swapped). Check its cable.";
        if (an.worstSnr < 25.f) return "The room was noisy. Measure again when it's quieter, or turn the test level up.";
        if (an.worstThd > 10.f) return "The speakers distorted during the sweep. Turn the test level down and measure again.";
        warn = false;
        if (!an.skipped.empty()) {
            // count each dip once, even when both speakers have it
            std::vector<float> fs;
            for (const rf::Skipped& k : an.skipped) {
                bool dup = false;
                for (float g : fs) if (std::fabs(std::log2(k.f / g)) < 1.0 / 12) dup = true;
                if (!dup) fs.push_back(k.f);
            }
            const float f = *std::min_element(fs.begin(), fs.end());
            if (fs.size() == 1) std::snprintf(b, sizeof b, "Left one dip alone (%.0f Hz). Moving the speakers or your seat fixes it; EQ can't.", f);
            else std::snprintf(b, sizeof b, "Left %d dips alone (lowest %.0f Hz). Moving the speakers or your seat fixes those; EQ can't.", (int)fs.size(), f);
            return b;
        }
        if (!an.decay.empty()) {
            // the worst one (longest ringing before)
            const rf::DecayFix* w = &an.decay[0];
            for (const rf::DecayFix& k : an.decay) if (k.before > w->before) w = &k;
            int n = 0; std::vector<float> fs;
            for (const rf::DecayFix& k : an.decay) {
                bool dup = false;
                for (float g : fs) if (std::fabs(k.f / g - 1) < 0.03f) dup = true;
                if (!dup) { fs.push_back(k.f); ++n; }
            }
            if (n == 1) std::snprintf(b, sizeof b, "Bass decay: the %.0f Hz boom rang %.2f s. Now about %.2f s.", w->f, w->before, w->after);
            else std::snprintf(b, sizeof b, "Bass decay: %d booming notes shortened. Worst: %.0f Hz, %.2f s to %.2f s.", n, w->f, w->before, w->after);
            return b;
        }
        const float d = an.arrivalDiffMs;
        if (std::fabs(d) > 0.15f) {
            std::snprintf(b, sizeof b, "The %s speaker is %.0f cm farther away%s.", d > 0 ? "right" : "left", std::fabs(d) * 34.3f,
                          vals[rAlign] > 0.5f ? (d > 0 ? ", so the left is delayed to match" : ", so the right is delayed to match") : "");
            return b;
        }
        if (!an.modeData && vals[rDecay] > 0.5f) return "Measure again to use Bass decay (older measurement).";
        return "";
    }

    // One line for the detailed view: what the correction does and how good the measurement was
    std::string report() const
    {
        if (!an.valid) return legacyMeas ? "This project has an older measurement. Measure again to use per-speaker correction." : "";
        char b[200];
        std::string s;
        std::snprintf(b, sizeof b, "Left %d filters, right %d.", fit.n[0], fit.n[1]); s += b;
        if (!an.decay.empty()) { std::snprintf(b, sizeof b, " Bass decay: %d of them.", (int)an.decay.size()); s += b; }
        if (std::fabs(an.balanceDb) >= 0.3f) { std::snprintf(b, sizeof b, " %s %.1f dB louder (evened out).", an.balanceDb > 0 ? "Left" : "Right", std::fabs(an.balanceDb)); s += b; }
        if (fit.delayMs[0] > 0 || fit.delayMs[1] > 0) {
            std::snprintf(b, sizeof b, " %s delayed %.2f ms.", fit.delayMs[0] > 0 ? "Left" : "Right", std::max(fit.delayMs[0], fit.delayMs[1])); s += b;
        }
        std::snprintf(b, sizeof b, " Noise margin %.0f dB, distortion %.1f%%.", an.worstSnr, an.worstThd); s += b;
        return s;
    }

    void drawTargetPicker()
    {
        static const char* names[3] = { "Flat", "Natural", "Warm" };
        const int sel = (int)std::lround(vals[rTarget]);
        const float sw = kTgW / 3.f;
        Surface::inset(*this, kTgX, kTgY, kTgW, kTgH, kTgH * 0.5f, T.well);
        Surface::raised(*this, kTgX + 3 + sel * sw, kTgY + 3, sw - 6, kTgH - 6, (kTgH - 6) * 0.5f, T.accent);
        for (int i = 0; i < 3; ++i)
            Surface::text(*this, kTgX + sw * (i + 0.5f), kTgY + kTgH * 0.5f + 1, names[i], 13, i == sel ? textOn(T.accent) : T.inkSoft, true);
    }

    void drawMeasureProgress()
    {
        if (status != kStatusMeasuring) return;
        // progress fills under the measure button
        beginPath(); roundedRect(662, 178, 250, 4, 2); fillColor(T.tickOff); fill();
        beginPath(); roundedRect(662, 178, 250 * progress, 4, 2); fillColor(T.onAir); fill();
    }

    static float fx(double f) { return kChX + 56 + (kChW - 80) * (float)(std::log10(f / 20.0) / 3.0); }
    static float dy(float db) { return kChY + 30 + (kChH - 66) * (1.f - (db + 15.f) / 30.f); }

    // ---- analyzer screen colours ----
    static Color scrTop()   { return Color(46, 43, 88); }     // in step with the lighter theme
    static Color scrBot()   { return Color(30, 28, 60); }
    static Color scrGrid()  { return Color(255, 255, 255, 0.09f); }
    static Color scrText()  { return Color(190, 186, 226); }
    static Color hot()      { return Color(255, 146, 64); }     // room too loud
    static Color cold()     { return Color(140, 112, 255); }    // room too quiet
    static Color corrCol()  { return Color(92, 150, 255); }
    static Color afterCol() { return Color(90, 240, 196); }
    static Color verCol()   { return Color(255, 214, 102); }   // measured through the correction
    static Color decayCol() { return Color(255, 150, 214); }   // Bass decay markers (pink)

    // Both / Left / Right, top right of the chart
    static constexpr float kVcW = 156, kVcH = 22;
    static float vcX() { return kChX + kChW - 24 - kVcW; }
    static float vcY() { return kChY + 9; }
    void drawViewChips()
    {
        static const char* names[3] = { "Both", "Left", "Right" };
        const float x = vcX(), y = vcY(), sw = kVcW / 3.f;
        beginPath(); roundedRect(x, y, kVcW, kVcH, kVcH * 0.5f); fillColor(Color(0, 0, 0, 0.28f)); fill();
        beginPath(); roundedRect(x + 2 + chView * sw, y + 2, sw - 4, kVcH - 4, (kVcH - 4) * 0.5f); fillColor(Color(T.accent, scrBot(), 0.35f)); fill();
        for (int i = 0; i < 3; ++i)
            Surface::text(*this, x + sw * (i + 0.5f), y + kVcH * 0.5f + 1, names[i], 11, i == chView ? Color(255, 255, 255) : scrText(), i == chView);
    }

    static constexpr int kPts = 180;   // curve resolution across 20 Hz - 20 kHz
    static double ptFreq(int i) { return 20.0 * std::pow(1000.0, i / double(kPts - 1)); }

    // smooth (Catmull-Rom) interpolation of 32 band values at frequency f
    static float bandsAt(const float* v, double f)
    {
        const double t = std::fmax(0.0, std::fmin(kRoomBands - 1.0, (kRoomBands - 1) * std::log10(f / 20.0) / 3.0));
        const int i = std::min(kRoomBands - 2, (int)t);
        const double u = t - i;
        const double p0 = v[std::max(0, i - 1)], p1 = v[i], p2 = v[i + 1], p3 = v[std::min(kRoomBands - 1, i + 2)];
        return (float)(0.5 * (2 * p1 + (-p0 + p2) * u + (2 * p0 - 5 * p1 + 4 * p2 - p3) * u * u + (-p0 + 3 * p1 - 3 * p2 + p3) * u * u * u));
    }
    static float clampDb(float v) { return std::fmax(-15.f, std::fmin(15.f, v)); }

    void curvePath(const float* y)
    {
        beginPath();
        for (int i = 0; i < kPts; ++i) { if (i == 0) moveTo(fx(ptFreq(i)), dy(y[i])); else lineTo(fx(ptFreq(i)), dy(y[i])); }
    }
    // a line with a soft glow under it
    void glowLine(const float* y, Color c, float width, float glow)
    {
        lineJoin(ROUND); lineCap(ROUND);
        if (glow > 0.f) {
            curvePath(y); strokeColor(Color(c.red, c.green, c.blue, 0.07f * glow)); strokeWidth(width * 6.f); stroke();
            curvePath(y); strokeColor(Color(c.red, c.green, c.blue, 0.16f * glow)); strokeWidth(width * 3.f); stroke();
        }
        curvePath(y); strokeColor(c); strokeWidth(width); stroke();
    }

    void drawChart()
    {
        const float x0 = fx(20), x1 = fx(20000), y0 = dy(15), y1 = dy(-15), zy = dy(0);
        // the screen: the shared glass display, its bezel just outside the chart area
        Surface::screen(*this, kChX - Surface::kBezel, kChY - Surface::kBezel, kChW + 2 * Surface::kBezel, kChH + 2 * Surface::kBezel, 22.f);

        // bands outside the speakers' range: darker, left alone
        const float lo = vals[rLowLimit], hi = vals[rHighLimit];
        beginPath(); rect(x0, y0 - 6, fx(lo) - x0, y1 - y0 + 12); rect(fx(hi), y0 - 6, x1 - fx(hi), y1 - y0 + 12);
        fillColor(Color(0, 0, 0, 0.22f)); fill();

        // grid
        for (int db = -12; db <= 12; db += 6) {
            const float y = dy((float)db);
            beginPath(); moveTo(x0, y); lineTo(x1, y);
            strokeColor(db == 0 ? Color(255, 255, 255, 0.20f) : scrGrid()); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, db == 0 ? "0" : "%+d", db);
            Surface::text(*this, x0 - 12, y, b, 11, scrText(), false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        static const double marks[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        static const char* mlab[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
        for (int i = 0; i < 10; ++i) {
            beginPath(); moveTo(fx(marks[i]), y0 - 6); lineTo(fx(marks[i]), y1 + 6);
            strokeColor(scrGrid()); strokeWidth(1.f); stroke();
            Surface::text(*this, fx(marks[i]), kChY + kChH - 18, mlab[i], 11, scrText());
        }

        const bool measuring = status == kStatusMeasuring;
        const bool show = haveMeasurement || anyCorrection();
        if (!show && !measuring) {
            Surface::text(*this, kChX + kChW * 0.5f, kChY + kChH * 0.5f, "Your room will show up here", 17, Color(235, 239, 247), true);
        }

        if (show) {
            // curves: the averaged spots per speaker (or, for an old project, the inverse of its sliders)
            const bool real = !spots.empty() && an.valid;
            const float amt = vals[rEqOn] > 0.5f ? vals[rAmount] * 0.01f : 0.f;
            float g[kRoomBands];
            for (int k = 0; k < kRoomBands; ++k) g[k] = vals[rBandBase + k] * amt;
            float room[kPts], corr[kPts], after[kPts], tgt[kPts], ver[kPts];
            const int c0 = chView == 2 ? 1 : 0, c1 = chView == 1 ? 0 : 1;   // which speakers to show
            // drawn at the correction's own resolution: full detail in the bass, 1/3 octave in the treble
            float pred[2][kGridN] = {}, rm[2][kGridN] = {}, vf[2][kGridN] = {};
            if (real) {
                float tmp[2][kGridN];
                rf::predicted(an, fit, tmp, amt);
                for (int ch = 0; ch < 2; ++ch) {
                    rf::smooth(tmp[ch], pred[ch], rf::smoothWidth);
                    rf::smooth(an.room[ch], rm[ch], rf::smoothWidth);
                    if (haveVerify) rf::smooth(verify[ch], vf[ch], rf::smoothWidth);
                }
            }
            const int tg = (int)std::lround(vals[rTarget]);
            for (int i = 0; i < kPts; ++i) {
                const double f = ptFreq(i);
                double r = 0, c = 0, v = 0, a = 0;
                for (int ch = c0; ch <= c1; ++ch) {
                    r += real ? afx::sweep::gridAt(rm[ch], f) : -afx::roommeas::eqResponseDb(vals + rBandBase, f);
                    c += rf::fitDb(fit, ch, f, amt);
                    if (real) a += afx::sweep::gridAt(pred[ch], f);
                    if (haveVerify) v += afx::sweep::gridAt(vf[ch], f);
                }
                const int nc = c1 - c0 + 1;
                const double bands = afx::roommeas::eqResponseDb(g, f);
                r /= nc; c = c / nc + bands; v /= nc; a = a / nc + bands;
                room[i] = clampDb((float)r); corr[i] = clampDb((float)c);
                after[i] = clampDb((float)(real ? a : r + c));
                ver[i] = clampDb((float)v);
                tgt[i] = real ? (float)afx::sweep::gridAt(an.target, f) : (float)rf::targetDb(tg, f, vals[rBassShelf]);
            }
            const bool showTarget = tg != rf::kTargetFlat || vals[rBassShelf] > 0.05f;

            // reveal sweep after a new measurement; dimmed while a new one runs
            const float rx = x0 + (x1 - x0) * reveal;
            save();
            scissor(kChX, kChY, rx - kChX, kChH);
            if (measuring) globalAlpha(0.25f);

            // room: warm where it's too loud, cool where it's too quiet
            const float* rel = room;
            beginPath(); moveTo(x0, zy);
            for (int i = 0; i < kPts; ++i) lineTo(fx(ptFreq(i)), dy(rel[i]));
            lineTo(x1, zy); closePath();
            save(); intersectScissor(kChX, y0 - 10, kChW, zy - y0 + 10);
            fillPaint(linearGradient(0, dy(9.f), 0, zy, Color(hot().red, hot().green, hot().blue, 0.85f), Color(hot().red, hot().green, hot().blue, 0.12f))); fill();
            restore();
            beginPath(); moveTo(x0, zy);
            for (int i = 0; i < kPts; ++i) lineTo(fx(ptFreq(i)), dy(rel[i]));
            lineTo(x1, zy); closePath();
            save(); intersectScissor(kChX, zy, kChW, y1 - zy + 10);
            fillPaint(linearGradient(0, zy, 0, dy(-9.f), Color(cold().red, cold().green, cold().blue, 0.12f), Color(cold().red, cold().green, cold().blue, 0.85f))); fill();
            restore();
            glowLine(room, Color(255, 255, 255, 0.38f), 1.2f, 0.f);

            // dips left alone: a soft hatched column and a marker on the curve
            int nSkipped = 0;
            if (real)
                for (const rf::Skipped& sk : an.skipped) {
                    if (sk.ch < c0 || sk.ch > c1) continue;
                    ++nSkipped;
                    const float sx = fx(sk.f), w = fx(sk.f * 1.09) - fx(sk.f / 1.09);
                    beginPath(); rect(sx - w * 0.5f, y0 - 6, w, y1 - y0 + 12);
                    fillColor(Color(255, 255, 255, 0.05f)); fill();
                    for (float hy = y0 - 6; hy < y1 + 6; hy += 7) {
                        beginPath(); moveTo(sx - w * 0.5f, hy + 6); lineTo(sx + w * 0.5f, hy);
                        strokeColor(Color(255, 255, 255, 0.07f)); strokeWidth(1.f); stroke();
                    }
                }

            // Bass decay: a marker at each mode it shortens, with the ringing time before and after
            int nDecay = 0;
            if (real && amt > 0.f) {
                std::vector<const rf::DecayFix*> shown;
                for (const rf::DecayFix& d : an.decay) {
                    if (d.ch < c0 || d.ch > c1) continue;
                    bool dup = false;
                    for (const rf::DecayFix* o : shown) if (std::fabs(d.f / o->f - 1) < 0.03f) dup = true;
                    if (!dup) shown.push_back(&d);
                }
                std::sort(shown.begin(), shown.end(), [](const rf::DecayFix* a, const rf::DecayFix* b) { return a->f < b->f; });
                float lastX = -1e9f; int row = 0;
                for (const rf::DecayFix* d : shown) {
                    ++nDecay;
                    const float mx = fx(d->f);
                    for (float yy = y0 + 18; yy < y1; yy += 6) {
                        beginPath(); moveTo(mx, yy); lineTo(mx, yy + 3);
                        strokeColor(Color(decayCol(), scrBot(), 0.35f)); strokeWidth(1.2f); stroke();
                    }
                    row = mx - lastX < 92 ? row ^ 1 : 0;   // stagger labels that would touch
                    lastX = mx;
                    char lb[32]; std::snprintf(lb, sizeof lb, "%.2f \xE2\x86\x92 %.2f s", d->before, d->after);
                    const float ly2 = y0 + 4 + row * 20, lw = 84;
                    beginPath(); roundedRect(mx - lw * 0.5f, ly2, lw, 17, 8.5f); fillColor(Color(10, 13, 21, 0.82f)); fill();
                    strokeColor(Color(decayCol(), scrBot(), 0.2f)); strokeWidth(1.f); stroke();
                    Surface::text(*this, mx, ly2 + 9, lb, 11, decayCol(), true, ALIGN_CENTER | ALIGN_MIDDLE);
                }
            }

            if (showTarget) {
                for (int i = 0; i + 1 < kPts; i += 3) {
                    beginPath(); moveTo(fx(ptFreq(i)), dy(tgt[i])); lineTo(fx(ptFreq(i + 1)), dy(tgt[i + 1]));
                    strokeColor(Color(255, 255, 255, 0.55f)); strokeWidth(1.5f); lineCap(ROUND); stroke();
                }
            }
            glowLine(corr, amt > 0.f ? corrCol() : Color(corrCol(), Color(120, 130, 150), 0.6f), 2.5f, amt > 0.f ? 1.f : 0.f);
            if (real && amt > 0.f) glowLine(after, haveVerify ? Color(afterCol(), scrBot(), 0.55f) : afterCol(), haveVerify ? 1.6f : 2.2f, haveVerify ? 0.f : 1.f);
            if (haveVerify) glowLine(ver, verCol(), 2.2f, 1.f);

            // bright leading edge while revealing
            if (reveal < 1.f) {
                beginPath(); rect(rx - 40, y0 - 6, 40, y1 - y0 + 12);
                fillPaint(linearGradient(rx - 40, 0, rx, 0, Color(90, 240, 196, 0.f), Color(afterCol().red, afterCol().green, afterCol().blue, 0.25f))); fill();
            }
            restore();

            // legend
            float lx = kChX + 64; const float ly = kChY + 20;
            auto swatch = [&](Color c, const char* label, bool line) {
                beginPath();
                if (line) roundedRect(lx, ly - 1.5f, 16, 3, 1.5f); else roundedRect(lx, ly - 4, 16, 8, 3);
                fillColor(c); fill();
                Surface::text(*this, lx + 22, ly + 1, label, 12, Color(225, 230, 240), true, ALIGN_LEFT | ALIGN_MIDDLE);
                lx += 22 + std::strlen(label) * 6.6f + 18;
            };
            swatch(hot(), "Too loud", false);
            swatch(cold(), "Too quiet", false);
            swatch(corrCol(), amt > 0.f ? "Correction" : "Correction (off)", true);
            if (real && amt > 0.f) swatch(afterCol(), haveVerify ? "Predicted" : "After correction", true);
            if (haveVerify) swatch(verCol(), "Measured after", true);
            if (showTarget) swatch(Color(255, 255, 255, 0.55f), "Target", true);
            if (nSkipped) swatch(Color(255, 255, 255, 0.16f), "Left alone", false);
            if (nDecay) swatch(decayCol(), "Bass decay (s)", true);

            // accuracy: measured if checked, otherwise predicted
            if (real) {
                char b[64];
                const double lo = std::max<double>(vals[rLowLimit], 25.0), hi = vals[rHighLimit];
                float dev = verifyDev;
                if (!haveVerify) {
                    float raw[2][kGridN];
                    rf::predicted(an, fit, raw, amt);
                    dev = 0;
                    for (int ch = 0; ch < 2; ++ch) dev = std::max(dev, rf::deviation(an, raw[ch], ch, lo, hi));
                }
                char lo_s[16], hi_s[16];
                std::snprintf(lo_s, sizeof lo_s, "%.0f Hz", lo);
                if (hi >= 1000) std::snprintf(hi_s, sizeof hi_s, "%.0f kHz", hi / 1000.0); else std::snprintf(hi_s, sizeof hi_s, "%.0f Hz", hi);
                if (haveVerify && verifySpots.size() > 1)
                    std::snprintf(b, sizeof b, "Measured (%d spots) \xC2\xB1%.1f dB, %s to %s", (int)verifySpots.size(), dev, lo_s, hi_s);
                else
                    std::snprintf(b, sizeof b, "%s \xC2\xB1%.1f dB, %s to %s", haveVerify ? "Measured here" : "Predicted", dev, lo_s, hi_s);
                Surface::text(*this, kChX + kChW - 24, kChY + 48, b, 13, haveVerify ? verCol() : scrText(), haveVerify, ALIGN_RIGHT | ALIGN_MIDDLE);
                if (spots.size() > 1) {
                    std::snprintf(b, sizeof b, "Average of %d spots", (int)spots.size());
                    Surface::text(*this, kChX + kChW - 24, kChY + 66, b, 11, scrText(), false, ALIGN_RIGHT | ALIGN_MIDDLE);
                }
                drawViewChips();
            }
        }

        // measuring: a scanning sweep across the screen
        if (measuring) {
            const float sx = x0 + (x1 - x0) * progress;
            beginPath(); rect(x0, y0 - 6, sx - x0, y1 - y0 + 12);
            fillPaint(linearGradient(x0, 0, sx, 0, Color(255, 70, 90, 0.f), Color(255, 70, 90, 0.16f))); fill();
            beginPath(); moveTo(sx, y0 - 6); lineTo(sx, y1 + 6);
            strokeColor(Color(255, 90, 110, 0.9f)); strokeWidth(2.f); stroke();
            const float pulse = 0.5f + 0.5f * (float)std::sin(animTime() * 6.0);
            beginPath(); roundedRect(kChX + kChW * 0.5f - 80, kChY + kChH * 0.5f - 18, 160, 36, 18); fillColor(Color(10, 13, 21, 0.85f)); fill();
            beginPath(); circle(kChX + kChW * 0.5f - 64, kChY + kChH * 0.5f, 5);
            fillColor(Color(255, 70, 90, 0.4f + 0.6f * pulse)); fill();
            Surface::text(*this, kChX + kChW * 0.5f - 52, kChY + kChH * 0.5f, "LISTENING", 18, Color(255, 235, 238), true, ALIGN_LEFT | ALIGN_MIDDLE);
        }
    }

    // seconds since the UI opened, for animation
    double animTime() const
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    }

    // Simple / Detailed / Surround
    void drawViewSwitch()
    {
        static const char* names[3] = { "Simple", "Detailed", "Surround" };
        const int sel = surf.page - 1;
        const float sw = kSwW / 3.f, wall = std::fmin(3.f, (kSwH - 6) * 0.12f);
        Surface::inset(*this, kSwX, kSwY, kSwW, kSwH, kSwH * 0.5f, T.well);
        Surface::raised(*this, kSwX + 3 + sel * sw, kSwY + 3, sw - 6, kSwH - 6, (kSwH - 6) * 0.5f, T.accent);
        for (int i = 0; i < 3; ++i)
            Surface::text(*this, kSwX + sw * (i + 0.5f), kSwY + (kSwH - wall) * 0.5f + 1, names[i], 12.5f, i == sel ? textOn(T.accent) : T.inkSoft, true);
    }

    // ---------- surround page ----------
    // A top-down picture: you, your two speakers at the angle you set, and the virtual speakers
    // beside, behind and above you, glowing as strongly as each is fed.
    void drawSurround()
    {
        Surface::well(*this, kSrX, kSrY, kSrW, kSrH, 16.f);
        Surface::well(*this, kSpX, kSpY, kSpW, kSpH, 16.f);
        const float amt = vals[rWrap] * 0.01f, rear = vals[rWrapRear] * 0.01f, up = vals[rWrapHeight] * 0.01f;
        const float norm = 1.f / std::sqrt(1.f + rear * rear + up * up);
        const float cx = kSrX + kSrW * 0.5f, cy = kSrY + kSrH * 0.56f, R = 190.f;
        const double t = animTime();

        Surface::text(*this, kSrX + 22, kSrY + 26, "Your seat, from above", 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kSrX + 22, kSrY + 46, amt > 0.f ? "Wide sounds and room ambience now come from around you." : "Turn up Surround Wrap to place sound around you.",
                      11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);

        // rings
        for (int i = 1; i <= 3; ++i) {
            beginPath(); circle(cx, cy, R * i / 3.f);
            strokeColor(Color(255, 255, 255, 0.05f + 0.02f * i)); strokeWidth(1.f); stroke();
        }
        // a direction (degrees, 0 = ahead, positive = left) on the circle, ahead = up
        auto at = [&](double deg, float r, float& x, float& y) { const double a = deg * afx::kPi / 180; x = cx - r * (float)std::sin(a); y = cy - r * (float)std::cos(a); };

        // virtual speakers: beside, behind, above (smaller, raised, dotted ring)
        struct V { double az; float lvl; bool above; const char* name; };
        const V vs[3] = { { 90, norm, false, "Beside" }, { 110, rear * norm, false, "Behind" }, { 60, up * norm, true, "Above" } };
        for (const V& v : vs)
            for (int side = -1; side <= 1; side += 2) {
                float x, y; at(v.az * side, v.above ? R * 0.62f : R, x, y);
                const float lv = amt * v.lvl;
                const float pulse = 0.5f + 0.5f * (float)std::sin(t * 2.2 + v.az * 0.05 + side);
                if (lv > 0.01f) {
                    beginPath(); circle(x, y, 18 + 10 * lv + 4 * pulse * lv);
                    fillPaint(radialGradient(x, y, 4, 28 + 10 * lv, withAlpha(Color(T.accent2, Color(255, 255, 255), 0.2f), 0.55f * lv), Color(T.accent2.red, T.accent2.green, T.accent2.blue, 0.f)));
                    fill();
                    // a faint line from you to it
                    beginPath(); moveTo(cx, cy); lineTo(x, y);
                    strokeColor(Color(T.accent2.red, T.accent2.green, T.accent2.blue, 0.10f + 0.25f * lv)); strokeWidth(1.f); stroke();
                }
                beginPath(); roundedRect(x - 10, y - 10, 20, 20, 5);
                fillColor(lv > 0.01f ? Color(Color(60, 40, 90), T.accent2, 0.3f + 0.6f * lv) : Color(255, 255, 255, 0.06f)); fill();
                strokeColor(lv > 0.01f ? Color(T.accent2, Color(255, 255, 255), 0.4f) : Color(255, 255, 255, 0.25f)); strokeWidth(1.2f); stroke();
                if (v.above) {   // an "up" mark
                    beginPath(); moveTo(x - 4, y + 2); lineTo(x, y - 3); lineTo(x + 4, y + 2);
                    strokeColor(T.white); strokeWidth(1.6f); lineCap(ROUND); stroke();
                }
                if (side == 1) {
                    float lx, ly; at(v.az, (v.above ? R * 0.62f : R) + 30, lx, ly);
                    Surface::text(*this, lx, ly, v.name, 11, lv > 0.01f ? T.ink : T.inkSoft, lv > 0.01f);
                }
            }

        // the real speakers, at the angle set
        const float ang = vals[rSpkAngle];
        for (int side = -1; side <= 1; side += 2) {
            float x, y; at(ang * side, R * 0.86f, x, y);
            save(); translate(x, y); rotate((float)(-ang * side * afx::kPi / 180));
            beginPath(); roundedRect(-14, -18, 28, 36, 5); fillColor(Color(28, 26, 52)); fill();
            strokeColor(Color(T.accent, T.white, 0.3f)); strokeWidth(1.5f); stroke();
            beginPath(); circle(0, 4, 8); strokeColor(T.accent); strokeWidth(2.f); stroke();
            beginPath(); circle(0, -10, 3); fillColor(T.accent); fill();
            restore();
        }
        {
            char b[48]; std::snprintf(b, sizeof b, "Speakers %.0f\xC2\xB0 each side of centre", ang);
            Surface::text(*this, cx, kSrY + kSrH - 24, b, 11, T.inkSoft, false);
        }

        // you, facing ahead
        beginPath(); ellipse(cx, cy, 26, 30); fillColor(Color(T.well, T.white, 0.12f)); fill();
        strokeColor(Color(255, 255, 255, 0.5f)); strokeWidth(1.5f); stroke();
        beginPath(); moveTo(cx - 6, cy - 28); lineTo(cx, cy - 38); lineTo(cx + 6, cy - 28); closePath(); fillColor(Color(255, 255, 255, 0.6f)); fill();
        for (int side = -1; side <= 1; side += 2) { beginPath(); ellipse(cx - side * 27, cy, 4, 8); fillColor(Color(255, 255, 255, 0.35f)); fill(); }
        // the seat: how far you can move before it falls apart
        const int seat = (int)std::lround(vals[rSeat]);
        const float sw = seat == 0 ? 40.f : (seat == 1 ? 60.f : 90.f);
        beginPath(); roundedRect(cx - sw, cy + 44, 2 * sw, 10, 5);
        fillColor(Color(T.band[2].red, T.band[2].green, T.band[2].blue, amt > 0 ? 0.35f : 0.12f)); fill();
        Surface::text(*this, cx, cy + 68, "Sweet spot", 11, T.inkSoft, false);

        // ---- controls ----
        Surface::text(*this, kSpX + 22, kSpY + 26, "Surround Wrap", 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::text(*this, kSpX + 22, kSpY + 44, "Virtual surround on two speakers", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        {
            char b[24];
            if (amt > 0.f) std::snprintf(b, sizeof b, "%.0f%%", vals[rWrap]); else std::snprintf(b, sizeof b, "Off");
            Surface::text(*this, kSpX + kSpW * 0.5f, 258, b, 12, amt > 0.f ? T.ink : T.inkSoft, amt > 0.f);
        }
        Surface::text(*this, kSeatX, kSeatY - 16, "Seat", 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        static const char* seats[3] = { "Focused", "Normal", "Wide" };
        const float segW = kSeatW / 3.f;
        Surface::inset(*this, kSeatX, kSeatY, kSeatW, kSeatH, kSeatH * 0.5f, T.well);
        Surface::raised(*this, kSeatX + 3 + seat * segW, kSeatY + 3, segW - 6, kSeatH - 6, (kSeatH - 6) * 0.5f, T.accent);
        for (int i = 0; i < 3; ++i)
            Surface::text(*this, kSeatX + segW * (i + 0.5f), kSeatY + kSeatH * 0.5f + 1, seats[i], 12.5f, i == seat ? textOn(T.accent) : T.inkSoft, true);
        static const char* seatNote[3] = { "Strongest, for one head kept still.", "A good balance.", "Gentler, and it holds up if you lean." };
        Surface::text(*this, kSeatX, kSeatY + kSeatH + 16, seatNote[seat], 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        const char* notes[3] = { "Sit centred between the speakers,", "facing them. Centred voices and mono", "stay as they are." };
        for (int i = 0; i < 3; ++i)
            Surface::text(*this, kSpX + 22, kSpY + kSpH - 62 + 16 * i, notes[i], 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // ---------- detailed view ----------
    void drawDetailed()
    {
        Surface::well(*this, 24, 70, 912, 120, 16.f);
        Surface::well(*this, 24, 206, 912, 378, 16.f);
        {
            char line[96];
            if (!calError.empty()) Surface::text(*this, 842, 134, calError.c_str(), 10, T.onAir, false);
            else {
                if (calName.empty()) std::snprintf(line, sizeof line, "No calibration loaded");
                else std::snprintf(line, sizeof line, "Using %s", calName.c_str());
                Surface::text(*this, 842, 134, line, 11, calName.empty() ? T.inkSoft : T.band[2], !calName.empty());
            }
        }

        {
            const std::string rep = report();
            Surface::text(*this, 44, 226, "Your adjustments", 14, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
            Surface::text(*this, 186, 226, "(on top of the automatic correction)", 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
            if (!rep.empty()) Surface::text(*this, 44, 244, rep.c_str(), 11, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        const float x0 = kEqX - 16, x1 = kEqX + (kRoomBands - 1) * kEqStep + 16;
        auto ydb = [](float db) { return kEqY + kEqH * (1.f - (db + 24.f) / 36.f); };
        for (int db = -24; db <= 12; db += 6) {
            const float y = ydb((float)db);
            beginPath(); moveTo(x0, y); lineTo(x1, y);
            strokeColor(db == 0 ? Color(T.ink, T.well, 0.55f) : Color(T.ink, T.well, 0.88f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, db == 0 ? "0" : "%+d", db);
            Surface::text(*this, x0 - 8, y, b, 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        const float lo = vals[rLowLimit], hi = vals[rHighLimit];
        for (int k = 0; k < kRoomBands; ++k) {
            const float xx = kEqX + k * kEqStep;
            const double f = roomBandFreq(k);
            if (f < lo || f > hi) {   // outside the speakers' range: left alone
                beginPath(); roundedRect(xx - kEqStep * 0.5f + 1, kEqY - 8, kEqStep - 2, kEqH + 16, 6);
                fillColor(Color(0, 0, 0, 0.28f)); fill();
            }
            char lbl[12]; roomFreqLabel(k, lbl, sizeof lbl);
            Surface::text(*this, xx, kEqY + kEqH + (k % 2 ? 36 : 22), lbl, 10, T.inkSoft);
        }
    }

    void buttonPressed(uint32_t id)
    {
        if (id == kBtnMeasure && selfMode()) {
            SelfMeasure* m = sm();
            if (status == kStatusMeasuring) { m->cancelMeasure(); return; }
            if (status == kStatusAnalysing) return;
            m->setTestNoise(false); surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f;
            addingSpot = false; verifyRunning = false;
            m->requestMeasure();
            repaint(); return;
        }
        if (id == kBtnMeasure) {
            if (status == kStatusMeasuring) { setParameterValue(verifyRunning ? rVerify : rMeasure, 0.f); return; }
            if (status == kStatusAnalysing) return;
            if (vals[rTestNoise] > 0.5f) { surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f; setParameterValue(rTestNoise, 0.f); }
            addingSpot = false; verifyRunning = false;
            setParameterValue(rVerify, 0.f);
            setParameterValue(rMeasure, 0.f);   // fresh 0 -> 1 edge
            setParameterValue(rMeasure, 1.f);
        } else if (id == kBtnAddSpot) {
            if (status == kStatusMeasuring || status == kStatusAnalysing) return;
            if (vals[rTestNoise] > 0.5f) { surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f; setParameterValue(rTestNoise, 0.f); }
            verifyRunning = false;
            if (selfMode()) { sm()->setTestNoise(false); sm()->requestMeasure(); }
            else { setParameterValue(rVerify, 0.f); setParameterValue(rMeasure, 0.f); setParameterValue(rMeasure, 1.f); }
            addingSpot = true;   // set after the request: the "Stop/Start over" path clears it
        } else if (id == kBtnVerify) {
            if (status == kStatusMeasuring || status == kStatusAnalysing) return;
            if (fit.empty()) { exportMsg = "Measure your room first, then check the result."; exportOk = false; msgIsHint = true; repaint(); return; }
            if (vals[rTestNoise] > 0.5f) { surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f; setParameterValue(rTestNoise, 0.f); }
            addingSpot = false; verifyRunning = true;
            if (selfMode()) { sm()->setTestNoise(false); sm()->requestMeasure(true); }
            else { setParameterValue(rMeasure, 0.f); setParameterValue(rVerify, 0.f); setParameterValue(rVerify, 1.f); }
        } else if (id == kBtnLoadCal) {
            browsingExport = false;
            openCalBrowser();
        } else if (id == kBtnFlipCal) {
            // Some makers publish the correction instead of the mic's response; flip it if highs come out wrong
            if (!calName.empty()) {
                for (int i = 0; i < kGridN; ++i) calVals[i] = -calVals[i];
                const std::string tag = " (flipped)";
                if (calName.size() > tag.size() && calName.compare(calName.size() - tag.size(), tag.size(), tag) == 0)
                    calName.erase(calName.size() - tag.size());
                else calName += tag;
                setState("mic_cal", miccal::encode(calName, calVals).c_str());
            }
        } else if (id == kBtnExportApo) {
            if (!anyCorrection() && fit.empty()) { exportMsg = "Measure your room first."; exportOk = false; msgIsHint = true; repaint(); return; }
            DISTRHO_NAMESPACE::FileBrowserOptions opts;
            opts.saving = true;
            opts.defaultName = afx::eqapo::kDefaultFileName;
            opts.title = "Save for Equalizer APO (its config folder)";
            struct stat st;
            if (stat(afx::eqapo::kWindowsConfigDir, &st) == 0) opts.startDir = afx::eqapo::kWindowsConfigDir;
            browsingExport = true;
            if (!openFileBrowser(opts)) browsingExport = false;
        } else if (id == kBtnClearCal) {
            if (!calName.empty()) { calName.clear(); calError.clear(); setState("mic_cal", ""); }
        } else if (id == kBtnResetEq) {
            for (int k = 0; k < kRoomBands; ++k) setBand(k, 0.f);
            haveMeasurement = false; legacyMeas = false; haveVerify = false;
            spots.clear(); an = rf::Analysis(); fit = rf::Fit();
            setState("room_meas", "");
            setState("room_fit", "");
            setStatus(status);
        }
        repaint();
    }

    void writeApoFile(std::string path)
    {
        const size_t slash = path.find_last_of("/\\");
        if (path.find('.', slash == std::string::npos ? 0 : slash) == std::string::npos) path += ".txt";
        float g[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k) g[k] = vals[rBandBase + k];
        const std::string cfg = afx::eqapo::makeConfig(g, fit, vals[rAlign] > 0.5f, vals[rAmount], vals[rOutputTrim], calName.c_str());
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f << cfg;
        f.close();
        exportOk = (bool)f; msgIsHint = false;
        if (exportOk) exportMsg = "Saved. Now turn it on in Equalizer APO.";
        else          exportMsg = "Couldn't save there. Try Documents.";
        repaint();
    }

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(UIRoomEQ)
};

UI* createUI()
{
    return new UIRoomEQ();
}

END_NAMESPACE_DISTRHO
