// Shared interface for the SI effect plugins: header (logo, presets), glass-screen body drawn
// by the plugin, knobs from the engine's parameter table, mouse routing and preset matching.
// Include after DistrhoUI.hpp, UiKit.hpp and the engine header.
#pragma once
#include <functional>

START_NAMESPACE_DISTRHO

using namespace uikit;

class FxUIBase : public UI
{
public:
    static const uint32_t kMaxParams = 128;

    FxUIBase(uint32_t count, const FxParam& (*infoFn)(uint32_t), Color a1, Color a2,
             const char* first, const char* second, Glyph glyph, bool joined = false)
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT, true),
          count_(count), info_(infoFn), first_(first), second_(second), glyph_(glyph), joined_(joined)
    {
        T.accent = a1; T.accent2 = a2;
        loadFonts(*this);
        surf.page = 1;
        surf.onSet = [this](uint32_t p, float v) {
            if (info_(p).flags & fxInt) v = std::round(v);
            vals[p] = v; setParameterValue(p, v); valueChanged(p); rematch(); repaint();
        };
        surf.onEdit = [this](uint32_t p, bool s) { editParameter(p, s); };
        for (uint32_t i = 0; i < count_ && i < kMaxParams; ++i) {
            const FxParam& in = info_(i);
            defs[i] = in.def; settable[i] = !(in.flags & fxOut); presetable[i] = settable[i];
            if (settable[i]) { vals[i] = in.def; }
        }
    }

protected:
    Surface surf;
    PresetMenu menu;
    float vals[kMaxParams] = {}, defs[kMaxParams] = {};
    bool settable[kMaxParams] = {};
    bool presetable[kMaxParams] = {};   // settable, and changed by presets (routing settings are left alone)
    void keepOutOfPresets(uint32_t p) { if (p < kMaxParams) presetable[p] = false; }

    // ---- building blocks for the plugin's constructor ----
    Desc desc(uint32_t i) const {
        const FxParam& p = info_(i);
        Desc d = { p.min, p.max, p.def, (p.flags & fxLog) != 0, (p.flags & fxBool) != 0, p.unit, p.names, p.nameCount };
        if (std::string(p.unit) == "s") d.unit = "sec";
        if ((p.flags & fxInt) && !p.names && !(p.flags & fxBool) && p.unit[0] == 0) d.unit = "int";
        return d;
    }
    Control& knob(uint32_t p, float x, float y, float r, const char* label, Color c, int page = 0) {
        Control& k = surf.add(kKnob, p, x, y, r, 0, label, desc(p), c, page);
        k.value = vals[p];
        return k;
    }
    Control& toggle(uint32_t p, float x, float y, float w, const char* label) {
        Control& t = surf.add(kToggle, p, x, y, w, 26, label, desc(p), T.accent);
        t.value = vals[p];
        return t;
    }
    void presets(std::vector<Preset> list, float x, float w = 270.f) {
        menu.list = list; menu.place(x, 22, w, 36, 420);
        if (x + 420 > DISTRHO_UI_DEFAULT_WIDTH - 10) menu.alignRight = true;
        rematch();
    }
    void finish() { for (uint32_t i = 0; i < count_; ++i) if (settable[i]) surf.setValue(i, vals[i]); rematch(); }

    // set a value from the plugin's own drawing (e.g. a dragged node)
    void setValue(uint32_t p, float v, bool gesture = true) {
        const FxParam& in = info_(p);
        v = std::fmax(in.min, std::fmin(in.max, v));
        if (in.flags & fxInt) v = std::round(v);
        vals[p] = v;
        if (gesture) editParameter(p, true);
        setParameterValue(p, v);
        if (gesture) editParameter(p, false);
        surf.setValue(p, v); valueChanged(p); rematch(); repaint();
    }
    static float follow(float cur, float v, float fall = 0.85f) { return v > cur ? v : cur * fall + v * (1.f - fall); }

    // ---- hooks ----
    virtual void drawBody() = 0;                         // panels and screen graphics, before the controls
    virtual void drawOverlay() {}                        // after the controls
    virtual void onMeter(uint32_t, float) {}
    virtual void valueChanged(uint32_t) {}
    virtual bool bodyPress(double, double, uint32_t) { return false; }
    virtual bool bodyRelease() { return false; }
    virtual bool bodyMotion(double, double) { return false; }
    virtual bool bodyScroll(double, double, double) { return false; }

    void parameterChanged(uint32_t index, float value) override
    {
        if (index >= count_) return;
        if (!settable[index]) { onMeter(index, value); repaint(); return; }
        vals[index] = value; surf.setValue(index, value); valueChanged(index); rematch(); repaint();
    }

    void onNanoDisplay() override
    {
        const float W = DISTRHO_UI_DEFAULT_WIDTH, H = DISTRHO_UI_DEFAULT_HEIGHT;
        background(*this, W, H);
        surf.grain(*this);
        pluginLogo(*this, 16, 40, first_, second_, glyph_, 44.f, joined_);
        drawBody();
        surf.draw(*this);
        menu.draw(*this);
        drawOverlay();
        menu.drawList(*this);
    }

    bool onMouse(const MouseEvent& ev) override
    {
        const double sc = drawScale(), x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (ev.button == 1 && ev.press) {
            const int r = menu.press(x, y);
            if (r >= 0) applyPreset(r);
            if (r != -2) { repaint(); return true; }
            if (bodyPress(x, y, ev.time)) { repaint(); return true; }
        } else if (menu.open) return true;
        if (ev.button == 1 && !ev.press && bodyRelease()) { repaint(); return true; }
        if (surf.mouse(ev.button, ev.press, x, y, ev.mod, ev.time)) { repaint(); return true; }
        return false;
    }
    bool onMotion(const MotionEvent& ev) override
    {
        const double sc = drawScale(), x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (menu.motion(x, y)) { repaint(); return true; }
        if (bodyMotion(x, y)) { repaint(); return true; }
        if (surf.motion(x, y, ev.mod)) { repaint(); return true; }
        return false;
    }
    bool onScroll(const ScrollEvent& ev) override
    {
        const double sc = drawScale(), x = ev.pos.getX() / sc, y = ev.pos.getY() / sc;
        if (menu.open) return true;
        if (bodyScroll(x, y, ev.delta.getY())) { repaint(); return true; }
        if (surf.scroll(x, y, ev.delta.getY(), ev.mod)) { repaint(); return true; }
        return false;
    }

    double drawScale() const
    {
        const Window& w = getWindow();
        const double sx = w.getWidth() / double(DISTRHO_UI_DEFAULT_WIDTH), sy = w.getHeight() / double(DISTRHO_UI_DEFAULT_HEIGHT);
        const double s = sx < sy ? sx : sy;
        return s > 0.1 ? s : 1.0;
    }

private:
    uint32_t count_;
    const FxParam& (*info_)(uint32_t);
    const char* first_; const char* second_;
    Glyph glyph_; bool joined_;

    void rematch() { menu.match(vals, defs, presetable, count_); }
    void applyPreset(int i)
    {
        const Preset& pr = menu.list[i];
        for (uint32_t p = 0; p < count_; ++p) {
            if (!presetable[p]) continue;
            const float v = PresetMenu::valueFor(pr, p, defs[p]);
            vals[p] = v; editParameter(p, true); setParameterValue(p, v); editParameter(p, false);
            surf.setValue(p, v); valueChanged(p);
        }
        rematch();
    }
};

END_NAMESPACE_DISTRHO
