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
#include <fstream>
#include <sys/stat.h>
#include <sstream>

START_NAMESPACE_DISTRHO

using namespace uikit;

static constexpr int kHidden = 99;   // a page that never shows

static Desc roomDesc(uint32_t i) {
    const RoomParamInfo p = getRoomParamInfo(i);
    return { p.min, p.max, p.def, false, p.toggle, i == rMaxCut ? "dB-" : p.unit };
}

enum ButtonId : uint32_t { kBtnMeasure = 1000, kBtnResetEq = 1001, kBtnLoadCal = 1002, kBtnClearCal = 1003, kBtnExportApo = 1004, kBtnAddSpot = 1005 };

static constexpr float kSwX = 772, kSwY = 22, kSwW = 160, kSwH = 32;
// mic picker (step 1) and its pop-up list
static constexpr float kPickY = 124, kPickW = 256, kPickH = 32, kItemH = 30, kListW = 340;
static constexpr float kMicPickX = 44, kSpkPickX = 352;
// simple-view chart
static constexpr float kChX = 24, kChY = 216, kChW = 912, kChH = 262;
// target picker (simple view, bottom left)
static constexpr float kTgX = 92, kTgY = 488, kTgW = 270, kTgH = 30;
// detailed-view sliders
static constexpr float kEqX = 74.f, kEqStep = 27.4f, kEqY = 250.f, kEqH = 270.f;

class UIRoomEQ : public UI
{
public:
    UIRoomEQ()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true)   // scale with Windows display scaling
    {
        loadFonts(*this);

        surf.onSet    = [this](uint32_t p, float v) {
            if (p < kRoomParamCount) vals[p] = v;
            if (p == rTestNoise && selfMode()) { sm()->setTestNoise(v > 0.5f); repaint(); return; }
            setParameterValue(p, v); repaint();
        };
        surf.onEdit   = [this](uint32_t p, bool s)  { editParameter(p, s); };
        surf.onButton = [this](uint32_t id) { buttonPressed(id); };

        // always visible
        surf.add(kToggle, rEqOn, 600, 26, 150, 24, "Correction on", roomDesc(rEqOn), T.band[1], 0);

        // ---- simple view ----
        surf.add(kToggle, rTestNoise, 352, 162, 200, 26, "Play test noise", roomDesc(rTestNoise), T.onAir, 1);
        surf.add(kButton, kBtnMeasure, 662, 132, 250, 42, "Measure my room", roomDesc(rMeasure), T.ink, 1);
        surf.add(kButton, kBtnAddSpot, 806, 90, 112, 26, "+ Add a spot", roomDesc(rMeasure), T.band[1], kHidden);
        surf.add(kKnob, rAmount,     420, 532, 22, 0, "Strength", roomDesc(rAmount), T.band[1], 1);
        surf.add(kKnob, rOutputTrim, 540, 532, 22, 0, "Output",   roomDesc(rOutputTrim), T.ink, 1);
        surf.add(kButton, kBtnExportApo, 788, 514, 148, 32, "Use in all of Windows", roomDesc(rEqOn), T.ink, 1);
        surf.add(kButton, kBtnResetEq, 788, 554, 148, 28, "Clear correction", roomDesc(rEqOn), T.inkSoft, 1);

        // ---- detailed view ----
        float x = 84.f; const float y = 124.f, dx = 124.f;
        surf.add(kKnob, rNoiseLevel,  x, y, 18, 0, "Noise level",  roomDesc(rNoiseLevel), T.onAir, 2); x += dx;
        surf.add(kKnob, rMeasureTime, x, y, 18, 0, "Measure for",  roomDesc(rMeasureTime), T.onAir, 2); x += dx;
        surf.add(kKnob, rLowLimit,    x, y, 18, 0, "Lowest note",  roomDesc(rLowLimit), T.ink, 2); x += dx;
        surf.add(kKnob, rHighLimit,   x, y, 18, 0, "Highest note", roomDesc(rHighLimit), T.ink, 2); x += dx;
        surf.add(kKnob, rMaxBoost,    x, y, 18, 0, "Max boost",    roomDesc(rMaxBoost), T.band[1], 2); x += dx;
        surf.add(kKnob, rMaxCut,      x, y, 18, 0, "Max cut",      roomDesc(rMaxCut), T.band[1], 2);
        surf.add(kButton, kBtnLoadCal,  764, 86, 156, 30, "Load mic calibration", roomDesc(rEqOn), T.ink, 2);
        surf.add(kButton, kBtnClearCal, 764, 150, 156, 24, "Remove calibration", roomDesc(rEqOn), T.inkSoft, 2);
        for (int k = 0; k < kRoomBands; ++k)
            surf.add(kVSlider, rBandBase + k, kEqX + k * kEqStep - 8, kEqY, 16, kEqH, "", roomDesc(rBandBase + k), T.band[1], 2);

        for (uint32_t i = 0; i < kRoomParamCount; ++i) {
            const RoomParamInfo p = getRoomParamInfo(i);
            if (!p.output) { surf.setValue(i, p.def); vals[i] = p.def; }
        }
    }

protected:
    void parameterChanged(uint32_t index, float value) override
    {
        const bool hostOutput = index == rStatus || index == rProgress || index == rMicLevel || index == rDevStatus ||
                                (index >= (uint32_t)rMeasuredBase && index < (uint32_t)rDevStatus);
        if (hostOutput && selfMode()) return;   // in self mode these are read straight from the plugin
        if (index < kRoomParamCount) vals[index] = value;
        if (index >= (uint32_t)rMeasuredBase && index < (uint32_t)rDevStatus) {
            measured[index - rMeasuredBase] = value; repaint(); return;
        }
        switch (index) {
        case rStatus: {
            const int st = (int)std::lround(value);
            if (st == kStatusDone && status == kStatusMeasuring) { pendingApply = true; idleTicks = 0; }
            setStatus(st);
            repaint(); return;
        }
        case rProgress: progress = value; repaint(); return;
        case rMicLevel: micLvl = value; repaint(); return;
        case rDevStatus: devStatus = (int)std::lround(value); repaint(); return;
        default:
            if (surf.setValue(index, value)) repaint();
        }
    }

    void stateChanged(const char* key, const char* value) override
    {
        if (std::strcmp(key, "mic_device") == 0) { micDevice = value ? value : ""; repaint(); return; }
        if (std::strcmp(key, "out_device") == 0) { outDevice = value ? value : ""; repaint(); return; }
        if (std::strcmp(key, "room_meas") == 0) {
            spots = afx::roommeas::decode(value);
            avgMeas = afx::roommeas::average(spots);
            haveMeasurement = !spots.empty();
            updateAddSpot();
            repaint(); return;
        }
        if (std::strcmp(key, "mic_cal") != 0) return;
        std::string name; float v[kRoomBands];
        calName = miccal::decode(value, name, v) ? name : std::string();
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
        float v[kRoomBands];
        const auto pts = miccal::parse(ss.str());
        if (!f || !miccal::toBands(pts, v)) {
            calError = "Not a calibration file. Try the .txt from Dayton.";
            repaint(); return;
        }
        calName = miccal::baseName(filename);
        calError.clear();
        setState("mic_cal", miccal::encode(calName, v).c_str());
        repaint();
    }

    void uiIdle() override
    {
        if (selfMode()) {
            SelfMeasure* m = sm();
            const int st = m->status();
            const float pr = m->progress(), ml = m->micLevel();
            const int ds = m->micStatus(), ss = m->speakerStatus();
            bool changed = st != status || std::fabs(pr - progress) > 0.002f || std::fabs(ml - micLvl) > 0.3f || ds != devStatus || ss != spkStatus;
            if (st == kStatusDone && status == kStatusMeasuring) { m->getMeasured(measured); pendingApply = true; idleTicks = 99; }
            setStatus(st); progress = pr; micLvl = ml; devStatus = ds; spkStatus = ss;
            if (changed) repaint();
        }
        // give the measured values a moment to arrive after the status flips, then apply them
        if (pendingApply && ++idleTicks >= 4) {
            pendingApply = false;
            afx::roommeas::Bands b;
            for (int k = 0; k < kRoomBands; ++k) b[k] = measured[k];
            if (!addingSpot) spots.clear();
            if ((int)spots.size() < afx::roommeas::kMaxSpots) spots.push_back(b);
            addingSpot = false;
            setState("room_meas", afx::roommeas::encode(spots).c_str());
            applyFromSpots();
            if (!selfMode()) setParameterValue(rMeasure, 0.f);
            repaint();
        }
    }

    void onNanoDisplay() override
    {
        const float W = DISTRHO_UI_DEFAULT_WIDTH, H = DISTRHO_UI_DEFAULT_HEIGHT;
        beginPath(); rect(0, 0, W, H); fillColor(T.plate); fill();
        Surface::text(*this, 32, 39, "Room EQ", 26, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        Surface::chromeBadge(*this, 138, 42, 17);
        Surface::segmented(*this, kSwX, kSwY, kSwW, kSwH, "Simple", "Detailed", surf.page == 2 ? 1 : 0);

        if (surf.page == 1) drawSimple(); else drawDetailed();
        surf.draw(*this);
        if (surf.page == 1) drawMeasureProgress();
        if (surf.page == 1 && openPicker >= 0) drawPickerList(openPicker);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const double sc = drawScale();   // our own handlers get unscaled window pixels
        const double x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (openPicker >= 0) {                   // the list takes every click while it's open
            if (ev.press && ev.button == 1) {
                const int k = openPicker;
                const int i = pickerItemAt(k, x, y);
                if (i >= 0) choose(k, i == 0 ? std::string() : lists[k][i - 1]);
                openPicker = -1; repaint();
            }
            return true;
        }
        if (surf.page == 1 && ev.press && ev.button == 1 && y >= kPickY && y <= kPickY + kPickH) {
            if (x >= kMicPickX && x <= kMicPickX + kPickW) {
                lists[0] = MicCapture::listDevices(); openPicker = 0; repaint(); return true;
            }
            if (selfMode() && x >= kSpkPickX && x <= kSpkPickX + kPickW) {
                lists[1] = SpeakerOutput::listDevices(); openPicker = 1; repaint(); return true;
            }
        }
        if (surf.page == 1 && ev.press && ev.button == 1 && x >= kTgX && x <= kTgX + kTgW && y >= kTgY && y <= kTgY + kTgH) {
            setTarget(std::min(2, (int)((x - kTgX) / (kTgW / 3.0))));
            return true;
        }
        if (ev.press && ev.button == 1 && x >= kSwX && x <= kSwX + kSwW && y >= kSwY && y <= kSwY + kSwH) {
            surf.page = (x < kSwX + kSwW * 0.5) ? 1 : 2;
            repaint(); return true;
        }
        if (surf.mouse(ev.button, ev.press, x, y, ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = drawScale();
        if (surf.motion(ev.pos.getX() / sc, ev.pos.getY() / sc, ev.mod)) { repaint(); return true; }
        return false;
    }
    bool onScroll(const ScrollEvent& ev) override
    {
        const double sc = drawScale();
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
    float measured[kRoomBands] = {};
    bool haveMeasurement = false, pendingApply = false;
    std::vector<afx::roommeas::Bands> spots;   // one per measured spot, saved with the project
    afx::roommeas::Bands avgMeas{};            // their power average
    bool addingSpot = false;                   // the running measurement adds a spot instead of starting over
    int status = kStatusIdle, idleTicks = 0;
    float progress = 0.f, micLvl = -90.f;
    std::string calName, calError;
    bool browsingExport = false;        // the open file dialog is the export (save) dialog
    std::string exportMsg; bool exportOk = false;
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

    // Fit the correction to the averaged spots and the chosen target, and set the 32 sliders
    void applyFromSpots()
    {
        if (spots.empty()) return;
        avgMeas = afx::roommeas::average(spots);
        afx::roommeas::Settings st;
        st.lowLimit = vals[rLowLimit]; st.highLimit = vals[rHighLimit];
        st.maxBoost = vals[rMaxBoost]; st.maxCut = vals[rMaxCut];
        st.target = (int)std::lround(vals[rTarget]);
        float g[kRoomBands];
        afx::roommeas::computeCorrection(avgMeas, st, g);
        for (int k = 0; k < kRoomBands; ++k) {
            editParameter(rBandBase + k, true);
            setParameterValue(rBandBase + k, g[k]);
            editParameter(rBandBase + k, false);
            surf.setValue(rBandBase + k, g[k]);
            vals[rBandBase + k] = g[k];
        }
        haveMeasurement = true;
        setStatus(status);   // refresh the button labels
    }

    void updateAddSpot()
    {
        if (Control* b = surf.findButton(kBtnAddSpot))
            b->page = (!spots.empty() && (int)spots.size() < afx::roommeas::kMaxSpots && status != kStatusMeasuring) ? 1 : kHidden;
    }

    void setTarget(int t)
    {
        if (t == (int)std::lround(vals[rTarget])) return;
        vals[rTarget] = (float)t;
        editParameter(rTarget, true); setParameterValue(rTarget, (float)t); editParameter(rTarget, false);
        if (!spots.empty()) applyFromSpots();
        else if (anyCorrection()) { exportMsg = "Measure again to use the new target."; exportOk = false; }
        repaint();
    }

    void setStatus(int st)
    {
        status = st;
        if (Control* b = surf.findButton(kBtnMeasure)) {
            b->label = st == kStatusMeasuring ? "Stop" : (!spots.empty() ? "Start over" : "Measure my room");
            b->color = st == kStatusMeasuring ? T.onAir : T.ink;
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

    void drawPicker(int k)
    {
        const float px = pickerX(k);
        beginPath(); roundedRect(px, kPickY, kPickW, kPickH, 8); fillColor(T.white); fill();
        beginPath(); roundedRect(px + 0.5f, kPickY + 0.5f, kPickW - 1, kPickH - 1, 8);
        strokeColor(Color(T.ink, T.white, 0.8f)); strokeWidth(1.f); stroke();
        const std::string label = current(k).empty() ? firstItem(k) : ellipsize(current(k), 32);
        Surface::text(*this, px + 12, kPickY + kPickH * 0.5f + 1, label.c_str(), 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        const float cx = px + kPickW - 16, cy = kPickY + kPickH * 0.5f;
        beginPath(); moveTo(cx - 5, cy - 2); lineTo(cx, cy + 3); lineTo(cx + 5, cy - 2);
        strokeColor(T.ink); strokeWidth(2.f); lineCap(ROUND); lineJoin(ROUND); stroke();
    }

    void drawPickerList(int k)
    {
        const float top = kPickY + kPickH + 6, px = pickerX(k);
        const std::vector<std::string>& items = lists[k];
        const int n = (int)items.size() + 1;
        const float h = n * kItemH + (items.empty() ? kItemH : 0);
        beginPath(); roundedRect(px, top + 3, kListW, h, 10); fillColor(Color(0, 0, 0, 0.16f)); fill();
        beginPath(); roundedRect(px, top, kListW, h, 10); fillColor(T.white); fill();
        for (int i = 0; i < n; ++i) {
            const std::string name = i == 0 ? firstItem(k) : ellipsize(items[i - 1], 44);
            const bool sel = (i == 0 && current(k).empty()) || (i > 0 && items[i - 1] == current(k));
            const float y = top + i * kItemH;
            if (sel) { beginPath(); roundedRect(px + 4, y + 3, kListW - 8, kItemH - 6, 6); fillColor(Color(T.band[1], T.white, 0.85f)); fill(); }
            Surface::text(*this, px + 14, y + kItemH * 0.5f + 1, name.c_str(), 13, T.ink, sel, ALIGN_LEFT | ALIGN_MIDDLE);
            if (i == 0) {
                beginPath(); moveTo(px + 10, y + kItemH - 0.5f); lineTo(px + kListW - 10, y + kItemH - 0.5f);
                strokeColor(Color(T.ink, T.white, 0.88f)); strokeWidth(1.f); stroke();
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
        beginPath(); circle(x + 28, 104, 13); fillColor(done ? T.band[2] : T.ink); fill();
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

        if (!calName.empty())
            Surface::text(*this, 304, 104, "Calibrated", 12, T.band[2], true, ALIGN_RIGHT | ALIGN_MIDDLE);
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

        // step 2
        if (selfMode()) {
            drawPicker(1);   // which speakers the plugin plays the noise through
            if (spkStatus == MicCapture::kFailed)
                Surface::text(*this, 608, 175, "Can't open", 12, T.onAir, true, ALIGN_RIGHT | ALIGN_MIDDLE);
            else
                Surface::text(*this, 608, 175, "Start quiet", 12, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        } else {
            Surface::text(*this, 352, 134, "Start low, then raise your speakers", 13, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
            Surface::text(*this, 352, 151, "until the noise is comfortably loud.", 13, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        }

        // step 3 text
        const char* msg = "About 10 seconds. Keep the room quiet.";
        Color mc = T.inkSoft;
        if (status == kStatusMeasuring) { msg = "Listening... keep the room quiet."; mc = T.onAir; }
        else if (status == kStatusNoMic) { msg = "Couldn't hear the mic. Check step 1."; mc = T.onAir; }
        else if (!spots.empty()) {
            static char sm[80];
            if (spots.size() <= 1) std::snprintf(sm, sizeof sm, "Done. Move the mic a little and add a spot.");
            else if ((int)spots.size() < afx::roommeas::kMaxSpots) std::snprintf(sm, sizeof sm, "%d spots averaged. Add more for a smoother fix.", (int)spots.size());
            else std::snprintf(sm, sizeof sm, "%d spots averaged. That's plenty.", (int)spots.size());
            msg = sm; mc = T.band[2];
        }
        char tmsg[64];
        if (spots.empty() && status != kStatusMeasuring && status != kStatusNoMic) { std::snprintf(tmsg, sizeof tmsg, "About %.0f seconds. Keep the room quiet.", vals[rMeasureTime] + 1.f); msg = tmsg; }
        Surface::text(*this, 662, 186, msg, 12, mc, status != kStatusIdle, ALIGN_LEFT | ALIGN_MIDDLE);

        drawChart();

        // bottom row
        Surface::text(*this, 32, kTgY + kTgH * 0.5f + 1, "Target", 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        drawTargetPicker();
        Surface::text(*this, 32, 540, "Bypass Room EQ when you export a mix.", 13, T.inkSoft, false, ALIGN_LEFT | ALIGN_MIDDLE);
        if (!exportMsg.empty())
            Surface::text(*this, 32, 562, exportMsg.c_str(), 12, exportOk ? T.band[2] : T.onAir, true, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    void drawTargetPicker()
    {
        static const char* names[3] = { "Flat", "Natural", "Warm" };
        const int sel = (int)std::lround(vals[rTarget]);
        const float sw = kTgW / 3.f;
        beginPath(); roundedRect(kTgX, kTgY, kTgW, kTgH, kTgH * 0.5f); fillColor(T.well); fill();
        beginPath(); roundedRect(kTgX + 2 + sel * sw, kTgY + 2, sw - 4, kTgH - 4, (kTgH - 4) * 0.5f); fillColor(T.ink); fill();
        for (int i = 0; i < 3; ++i)
            Surface::text(*this, kTgX + sw * (i + 0.5f), kTgY + kTgH * 0.5f + 1, names[i], 13, i == sel ? T.white : T.inkSoft, true);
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

    void drawChart()
    {
        Surface::well(*this, kChX, kChY, kChW, kChH, 18.f);
        // grid: dB lines and decade marks
        for (int db = -12; db <= 12; db += 6) {
            const float y = dy((float)db);
            beginPath(); moveTo(fx(20), y); lineTo(fx(20000), y);
            strokeColor(db == 0 ? Color(T.ink, T.well, 0.55f) : Color(T.ink, T.well, 0.88f)); strokeWidth(1.f); stroke();
            char b[8]; std::snprintf(b, sizeof b, db == 0 ? "0" : "%+d", db);
            Surface::text(*this, fx(20) - 10, y, b, 11, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
        static const double marks[] = { 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000 };
        static const char* mlab[] = { "20", "50", "100", "200", "500", "1k", "2k", "5k", "10k", "20k" };
        for (int i = 0; i < 10; ++i)
            Surface::text(*this, fx(marks[i]), kChY + kChH - 20, mlab[i], 11, T.inkSoft);

        const bool show = haveMeasurement || anyCorrection();
        if (!show) {
            Surface::text(*this, kChX + kChW * 0.5f, kChY + kChH * 0.5f - 14, "Your room will show up here", 17, T.ink, true);
            Surface::text(*this, kChX + kChW * 0.5f, kChY + kChH * 0.5f + 10,
                          "After measuring you'll see what your speakers and room do to the sound, and the fix.", 13, T.inkSoft);
            return;
        }
        // "your room": what the mic heard (averaged over the spots). Projects saved before
        // measurements were kept only have the correction, so fall back to its inverse.
        const bool real = !spots.empty();
        float room[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k)
            room[k] = std::fmax(-15.f, std::fmin(15.f, real ? avgMeas[k] : -vals[rBandBase + k]));
        const float amt = vals[rEqOn] > 0.5f ? vals[rAmount] * 0.01f : 0.f;
        beginPath();
        moveTo(fx(roomBandFreq(0)), dy(0));
        for (int k = 0; k < kRoomBands; ++k) lineTo(fx(roomBandFreq(k)), dy(room[k]));
        lineTo(fx(roomBandFreq(kRoomBands - 1)), dy(0));
        closePath();
        fillColor(Color(T.ink, T.well, 0.80f)); fill();
        beginPath();
        for (int k = 0; k < kRoomBands; ++k) {
            const float x = fx(roomBandFreq(k)), y = dy(room[k]);
            if (k == 0) moveTo(x, y); else lineTo(x, y);
        }
        strokeColor(Color(T.ink, T.well, 0.45f)); strokeWidth(1.5f); stroke();
        // target curve (only when it isn't flat), dashed
        const int tg = (int)std::lround(vals[rTarget]);
        if (tg != afx::roommeas::kTargetFlat) {
            double t[kRoomBands];
            for (int k = 0; k < kRoomBands; ++k) t[k] = afx::roommeas::targetDb(tg, roomBandFreq(k));
            const double ta = afx::roommeas::refAverage(t);
            for (int i = 0; i < 120; i += 2) {
                const double f0 = 20.0 * std::pow(1000.0, i / 120.0), f1 = 20.0 * std::pow(1000.0, (i + 1) / 120.0);
                beginPath();
                moveTo(fx(f0), dy((float)(afx::roommeas::targetDb(tg, f0) - ta)));
                lineTo(fx(f1), dy((float)(afx::roommeas::targetDb(tg, f1) - ta)));
                strokeColor(T.ink); strokeWidth(1.5f); stroke();
            }
        }
        // correction curve: what the 32 filters add up to (neighbouring bands overlap,
        // so this is deeper than any single slider)
        float g[kRoomBands];
        for (int k = 0; k < kRoomBands; ++k) g[k] = vals[rBandBase + k] * amt;
        beginPath();
        for (int i = 0; i <= 120; ++i) {
            const double f = 20.0 * std::pow(1000.0, i / 120.0);
            const float x = fx(f), y = dy(std::fmax(-15.f, std::fmin(15.f, (float)afx::roommeas::eqResponseDb(g, f))));
            if (i == 0) moveTo(x, y); else lineTo(x, y);
        }
        strokeColor(T.band[1]); strokeWidth(3.f); lineJoin(ROUND); stroke();

        // legend, plain words
        beginPath(); roundedRect(kChX + 64, kChY + 18, 18, 8, 3); fillColor(Color(T.ink, T.well, 0.6f)); fill();
        Surface::text(*this, kChX + 88, kChY + 22, "Your room", 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        beginPath(); roundedRect(kChX + 170, kChY + 19, 18, 5, 2); fillColor(T.band[1]); fill();
        Surface::text(*this, kChX + 194, kChY + 22, amt > 0.f ? "Correction" : "Correction (off)", 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        if (tg != afx::roommeas::kTargetFlat) {
            for (int i = 0; i < 3; ++i) { beginPath(); moveTo(kChX + 310 + i * 7, kChY + 22); lineTo(kChX + 314 + i * 7, kChY + 22); strokeColor(T.ink); strokeWidth(1.5f); stroke(); }
            Surface::text(*this, kChX + 336, kChY + 22, "Target", 12, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        if (real && spots.size() > 1) {
            char b[32]; std::snprintf(b, sizeof b, "Average of %d spots", (int)spots.size());
            Surface::text(*this, kChX + kChW - 24, kChY + 22, b, 12, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
        }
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
        Surface::text(*this, 44, 228, "Correction per band. Drag to adjust; double-click a band to zero it.", 13, T.ink, true, ALIGN_LEFT | ALIGN_MIDDLE);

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
                fillColor(Color(T.ink, T.well, 0.93f)); fill();
            }
            char lbl[12]; roomFreqLabel(k, lbl, sizeof lbl);
            Surface::text(*this, xx, kEqY + kEqH + (k % 2 ? 36 : 22), lbl, 10, T.inkSoft);
        }
        Surface::text(*this, 916, 228, "Shaded bands are outside your speakers' range.", 12, T.inkSoft, false, ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    void buttonPressed(uint32_t id)
    {
        if (id == kBtnMeasure && selfMode()) {
            SelfMeasure* m = sm();
            if (status == kStatusMeasuring) { m->cancelMeasure(); return; }
            m->setTestNoise(false); surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f;
            addingSpot = false;
            m->requestMeasure();
            repaint(); return;
        }
        if (id == kBtnMeasure) {
            if (status == kStatusMeasuring) { setParameterValue(rMeasure, 0.f); return; }
            if (vals[rTestNoise] > 0.5f) { surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f; setParameterValue(rTestNoise, 0.f); }
            addingSpot = false;
            setParameterValue(rMeasure, 0.f);   // fresh 0 -> 1 edge
            setParameterValue(rMeasure, 1.f);
        } else if (id == kBtnAddSpot) {
            if (status == kStatusMeasuring) return;
            if (vals[rTestNoise] > 0.5f) { surf.setValue(rTestNoise, 0.f); vals[rTestNoise] = 0.f; setParameterValue(rTestNoise, 0.f); }
            if (selfMode()) { sm()->setTestNoise(false); sm()->requestMeasure(); }
            else { setParameterValue(rMeasure, 0.f); setParameterValue(rMeasure, 1.f); }
            addingSpot = true;   // set after the request: the "Stop/Start over" path clears it
        } else if (id == kBtnLoadCal) {
            DISTRHO_NAMESPACE::FileBrowserOptions opts;
            opts.title = "Choose your mic calibration file (.txt)";
            openFileBrowser(opts);
        } else if (id == kBtnExportApo) {
            if (!anyCorrection()) { exportMsg = "Measure your room first."; exportOk = false; repaint(); return; }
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
            for (int k = 0; k < kRoomBands; ++k) {
                editParameter(rBandBase + k, true);
                setParameterValue(rBandBase + k, 0.f);
                editParameter(rBandBase + k, false);
                surf.setValue(rBandBase + k, 0.f);
                vals[rBandBase + k] = 0.f;
            }
            haveMeasurement = false;
            spots.clear(); avgMeas = {};
            setState("room_meas", "");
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
        const std::string cfg = afx::eqapo::makeConfig(g, vals[rAmount], vals[rOutputTrim], calName.c_str());
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f << cfg;
        f.close();
        exportOk = (bool)f;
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
