// SPDX-License-Identifier: GPL-3.0-only
//
// The coffee window's and the cup's pictures, for PillTaskbar's picture host (its tools/panel-host.h and
// tools/build-panel-host.sh). Compiled right after mod/keep-awake.wh.cpp, in the same unit. Nothing is started:
// the session is filled in by hand.

#include "panel-openings.h"

namespace {

// A session of `minutes` (0: until turned off) with `left` milliseconds to go, or none.
void Pretend(bool on, int minutes, int64_t left, bool display = true) {
    g_s = {};
    g_s.on = on;
    g_s.display = display;
    g_s.minutes = minutes;
    g_s.deadline = minutes ? GetTickCount64() + uint64_t(left) : 0;
    g_s.untilUnixMs = minutes ? NowUnixMs() + left : 0;
}

// The window for that session; `typed`: with minutes typed in; `room`: the height its screen has for it.
panel::Shot Window(bool on,
                   int minutes = 0,
                   int64_t left = 0,
                   bool typed = false,
                   bool display = true,
                   double room = INFINITY) {
    Pretend(on, minutes, left, display);
    g_panel = std::make_unique<PanelState>();
    g_panel->dark = DarkOn(nullptr);
    g_panel->custom = typed;
    g_panel->room = room;
    BuildPanel();
    const bloom::Look& look = LookOf(g_panel->dark);
    return {g_panel->bubble, ui::ShadowInk(look), ui::ShadowForm(look)};
}

// The cup on a strip of taskbar, `column`: of one at the screen's side.
panel::Shot Tray(bool on, int minutes = 0, int64_t left = 0, bool hover = false, bool column = false) {
    static std::unique_ptr<Widget> widget;
    Pretend(on, minutes, left);
    widget = BuildWidget(nullptr);
    widget->hover = hover;
    widget->column = column;
    PaintWidget(*widget, true);
    wuxc::Border strip;
    strip.Width(column ? 48 : 140);
    strip.Height(48);
    strip.Background(ui::Brush(LookOf(DarkOn(nullptr)).solid));
    widget->root.HorizontalAlignment(wux::HorizontalAlignment::Center);
    strip.Child(widget->root);
    return {strip};
}

constexpr int64_t kMinuteMs = 60000;
constexpr int64_t kLeft = 48 * kMinuteMs + 40 * 1000 - 500;  // reads 48:40, and stays there a moment
constexpr int64_t kLong = 23 * 60 * kMinuteMs - 500;

// Only Custom changes the page without asking the system to stay awake.
panel::Shot ChooseCustom() {
    panel::Front front;
    auto flyout = ui::BareFlyout(Window(false).element);
    flyout.ShowAt(front.anchor);
    if (!panel::PumpUntil(3000, [&] { return flyout.IsOpen(); }))
        throw winrt::hresult_error(E_FAIL, L"the coffee window did not open");
    panel::PumpUntil(200, nullptr);
    auto custom = g_panel->choices.s->keys.back();
    auto power = g_panel->power;
    if (g_panel->field.Visibility() != wux::Visibility::Collapsed)
        throw winrt::hresult_error(E_FAIL, L"the custom field is already open");
    if (!custom.Focus(wux::FocusState::Keyboard)) throw winrt::hresult_error(E_FAIL, L"Custom did not take focus");
    custom.IsChecked(true);
    panel::PumpUntil(150, nullptr);
    if (!flyout.IsOpen() || !g_panel->takeTyped || g_s.on || g_panel->power != power ||
        g_panel->field.Visibility() != wux::Visibility::Visible || g_panel->choices.s->keys.back() != custom ||
        custom.FocusState() != wux::FocusState::Keyboard)
        throw winrt::hresult_error(E_FAIL, L"Custom lost the field or the focus");
    flyout.Hide();
    if (!panel::PumpUntil(3000, [&] { return !flyout.IsOpen(); }))
        throw winrt::hresult_error(E_FAIL, L"the coffee window did not close");
    ClosePanel();
    return Window(false, 0, 0, true);
}

panel::Shot Opened() {
    panel::Front front;
    panel::Openings(
        front, "coffee", [] { return ui::BareFlyout(Window(true, 45, 44 * kMinuteMs, true).element); }, ClosePanel);
    return Window(false);
}

}  // namespace

void panel::Restyle() {
    g_look = ReadLook();
    g_config = ReadConfig();
    MixTones();
    RefreshAccent();
}

std::vector<panel::Scene> panel::Scenes() {
    std::vector<Scene> scenes{
        {L"running", [] { return Window(true, 60, kLeft); }},
        {L"until-off", [] { return Window(true); }},
        {L"off", [] { return Window(false); }},
        {L"typed", [] { return Window(true, 45, 44 * kMinuteMs, true); }},
        {L"system-only", [] { return Window(true, 60, kLeft, false, false); }},
        {L"ending", [] { return Window(true, 30, kMinuteMs - 500); }},
        {L"low-screen", [] { return Window(true, 60, kLeft, false, true, 340); }},
        {L"long", [] { return Window(true, 24 * 60, kLong, true); }},
        {L"hours", [] { return Window(true, 120, 65 * kMinuteMs - 500); }},
        {L"tray-on", [] { return Tray(true, 60, kLeft); }},
        {L"tray-ending", [] { return Tray(true, 30, kMinuteMs - 500); }},
        {L"tray-hover", [] { return Tray(true, 60, kLeft, true); }},
        {L"tray-until-off", [] { return Tray(true); }},
        {L"tray-column", [] { return Tray(true, 60, kLeft, false, true); }},
        {L"tray-off", [] { return Tray(false); }},
    };
    if (wcsstr(GetCommandLineW(), L"openings")) scenes.push_back({L"openings", Opened});
    if (wcsstr(GetCommandLineW(), L"choose-custom")) scenes.push_back({L"choose-custom", ChooseCustom});
    return scenes;
}
