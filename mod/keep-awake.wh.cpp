// ==WindhawkMod==
// @id              keep-awake
// @name            Coffee
// @description     A coffee cup next to the taskbar clock keeps the computer and the screen awake
// @version         0.1.7
// @author          Hyeon
// @include         explorer.exe
// @architecture    x86-64
// @compilerOptions -lcomctl32 -ldwmapi -lgdi32 -lole32 -loleaut32 -lpowrprof -lruntimeobject -lshell32 -lshlwapi -luuid
// ==/WindhawkMod==

// SPDX-License-Identifier: GPL-3.0-only
// Source code is published under The GNU General Public License v3.0.
// Third-party sources and licenses: THIRD_PARTY.md in the repository root.

// Windhawk reads the readme and the settings below line by line (the settings as YAML): never rewrapped.
// clang-format off
// ==WindhawkModReadme==
/*
# Coffee

A coffee cup next to the taskbar clock. Right-clicking it keeps the computer awake, and
with it the screen if you like; right-clicking again lets it sleep. Clicking it opens a
small window to pick how long: until turned off, 30 minutes, 1 hour, 2 hours or a number
of minutes, and whether the screen stays on too. While on, the cup is filled with the accent
picked in Bloom. The window is drawn in Bloom's two themes: Default and Glass.

The request is held by one thread of its own, so it ends with the mod. After Explorer
restarts, a running session carries on with the time it had left.
*/
// ==/WindhawkModReadme==

// ==WindhawkModSettings==
/*
- awake:
  - display: display
    $name: 깨우기 방식
    $description: 켤 때 화면도 켜 둘지, 시스템만 깨어 있게 할지
    $options:
    - display: 화면도 켜 두기
    - system: 시스템만 깨우기
  - duration: always
    $name: 기본 시간
    $description: 커피 아이콘을 오른쪽 클릭해 켤 때 얼마나 켜 둘지
    $options:
    - always: 끌 때까지
    - m30: 30분
    - h1: 1시간
    - h2: 2시간
    - custom: 직접 입력
  - minutes: 45
    $name: 직접 입력 시간(분)
    $description: 기본 시간이 직접 입력일 때의 분. 창의 직접 입력 칸도 이 값에서 시작합니다
  $name: 커피
- pill:
  - theme: system
    $name: 테마
    $description: 위젯과 창의 라이트와 다크 테마입니다. Bloom 애드온으로 쓰면 Bloom의 테마를 따릅니다
    $options:
    - system: Windows 작업표시줄 테마
    - dark: 다크
    - light: 라이트
  - glass: true
    $name: 유리 효과
    $description: 끄면 창이 블러 없이 테마 색으로 칠해집니다
  - uiStyle: default
    $name: 스타일
    $options:
    - default: 기본
    - dew: 글래스
  $name: 모양
*/
// ==/WindhawkModSettings==
// clang-format on

#include <windows.h>

#include <dwmapi.h>
#include <powrprof.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#undef GetCurrentTime

#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Input.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.ViewManagement.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Controls.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Interop.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <winrt/Windows.UI.Xaml.Shapes.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/base.h>

#ifdef BLOOM_WIDGET
#include "widget_api.h"
#else
#include <windhawk_utils.h>
#endif

#include "awake_time.h"
#include "bloom_settings.h"
#include "bloom_xaml.h"
#ifndef BLOOM_WIDGET
#include "tray_thread.h"
#endif

namespace wf = winrt::Windows::Foundation;
namespace wdj = winrt::Windows::Data::Json;
namespace wux = winrt::Windows::UI::Xaml;
namespace wuxc = winrt::Windows::UI::Xaml::Controls;
namespace wuxm = winrt::Windows::UI::Xaml::Media;
namespace wuxs = winrt::Windows::UI::Xaml::Shapes;
namespace ui = bloom::ui;

namespace {

// ============================================================================
// Basics: unloading, language, paths, files
// ============================================================================

std::atomic<bool> g_unloading;

bool g_korean = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_KOREAN;
PCWSTR T(PCWSTR ko, PCWSTR en) {
    return g_korean ? ko : en;
}

std::wstring Format(PCWSTR format, ...) {
    wchar_t buffer[512];
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(buffer, _TRUNCATE, format, args);
    va_end(args);
    return buffer;
}

std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR path = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

// The add-on's data folder, which Bloom also writes values.json into.
std::wstring DataDir() {
#ifdef BLOOM_WIDGET
    return bloom::widget::folder;
#else
    return KnownFolder(FOLDERID_LocalAppData) + L"\\Bloom\\addons\\keep-awake";
#endif
}

HINSTANCE ModuleInstance() {
    HMODULE module = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)&ModuleInstance, &module);
    return module;
}

std::optional<std::wstring> ReadText(const std::wstring& path, DWORD maxBytes = 64 * 1024) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return std::nullopt;
    LARGE_INTEGER size{};
    std::string bytes;
    bool ok = GetFileSizeEx(file, &size) && size.QuadPart <= maxBytes;
    if (ok) {
        bytes.resize(size_t(size.QuadPart));
        DWORD read = 0;
        ok = bytes.empty() || (ReadFile(file, bytes.data(), DWORD(bytes.size()), &read, nullptr) && read == bytes.size());
    }
    CloseHandle(file);
    if (!ok) return std::nullopt;
    int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), int(bytes.size()), nullptr, 0);
    std::wstring text(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, bytes.data(), int(bytes.size()), text.data(), n);
    return text;
}

// Whole or not at all: a temporary file, then a rename over the old one.
bool WriteText(const std::wstring& path, const std::wstring& text) {
    int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
    std::string bytes(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), bytes.data(), n, nullptr, nullptr);
    std::wstring temp = path + L".tmp";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(file, bytes.data(), DWORD(bytes.size()), &written, nullptr) && written == bytes.size();
    CloseHandle(file);
    return ok && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::optional<wdj::JsonObject> ParseObject(const std::optional<std::wstring>& text) {
    wdj::JsonObject object{nullptr};
    if (!text || !wdj::JsonObject::TryParse(*text, object)) return std::nullopt;
    return object;
}

// A value of another type (a file edited by hand) reads as `fallback`, as a missing one does:
// GetNamedNumber, GetNamedBoolean and GetNamedString throw on it.
double PrefNumber(const wdj::JsonObject& obj, PCWSTR name, double fallback) {
    auto value = obj.TryLookup(name);
    return value && value.ValueType() == wdj::JsonValueType::Number ? value.GetNumber() : fallback;
}
bool PrefBool(const wdj::JsonObject& obj, PCWSTR name, bool fallback) {
    auto value = obj.TryLookup(name);
    return value && value.ValueType() == wdj::JsonValueType::Boolean ? value.GetBoolean() : fallback;
}
// A number held to lo..hi before it becomes an integer, which one beyond the integer's range
// would not survive; NaN reads as `fallback`. lo and hi stay within ±2^53, which a double
// holds exactly.
int64_t PrefInt(const wdj::JsonObject& obj, PCWSTR name, int64_t fallback, int64_t lo, int64_t hi) {
    double value = PrefNumber(obj, name, double(fallback));
    return std::isnan(value) ? fallback : int64_t(std::clamp(value, double(lo), double(hi)));
}

// Milliseconds since 1970 (UTC) on the wall clock.
int64_t NowUnixMs() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    int64_t t = (int64_t(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return (t - 116444736000000000LL) / 10000;
}

// When this boot began, by the wall clock; tells an Explorer restart from a new boot.
int64_t BootUnixMs() {
    return NowUnixMs() - int64_t(GetTickCount64());
}

// The sign-in Explorer runs in: the same when Explorer restarts, new at every sign-in. A
// shutdown that Fast Startup turns into a hibernation keeps the boot's clock going, so the
// boot alone cannot tell it from a restart; the sign-in after it can. 0 when unreadable.
uint64_t LogonId() {
    HANDLE token;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 0;
    TOKEN_STATISTICS stats{};
    DWORD size = 0;
    bool read = GetTokenInformation(token, TokenStatistics, &stats, sizeof(stats), &size);
    CloseHandle(token);
    if (!read) return 0;
    return (uint64_t(uint32_t(stats.AuthenticationId.HighPart)) << 32) | stats.AuthenticationId.LowPart;
}

// ============================================================================
// Settings, as Bloom sets them (values.json, read through the runtime)
// ============================================================================

constexpr int kMaxMinutes = 24 * 60;

struct Config {
    bool display = true;  // else the system only
    int minutes = 0;      // what a click starts with; 0: until turned off
    int custom = 45;      // the typed-in minutes
};
Config g_config;  // taskbar thread

Config ReadConfig() {
    Config c;
    PCWSTR display = Wh_GetStringSetting(L"awake.display");
    c.display = !display || wcscmp(display, L"system") != 0;
    Wh_FreeStringSetting(display);
    c.custom = std::clamp(Wh_GetIntSetting(L"awake.minutes"), 1, kMaxMinutes);
    PCWSTR duration = Wh_GetStringSetting(L"awake.duration");
    c.minutes = !duration                       ? 0
                : !wcscmp(duration, L"m30")     ? 30
                : !wcscmp(duration, L"h1")      ? 60
                : !wcscmp(duration, L"h2")      ? 120
                : !wcscmp(duration, L"custom")  ? c.custom
                                                : 0;
    Wh_FreeStringSetting(duration);
    return c;
}

// ============================================================================
// Look: light or dark, glass and style, as Bloom hands them to its add-ons
// ============================================================================

// ---- the accent ---------------------------------------------------------------
// Bloom keeps its accent in its settings.json and does not hand it to add-ons, so it is read
// from there (bloom_accent.h). Where Bloom has no settings file the Windows accent is used.

using bloom::AccentPair;

std::optional<AccentPair> AskWindowsAccent() {
    try {
        winrt::Windows::UI::ViewManagement::UISettings ui;
        auto argb = [](winrt::Windows::UI::Color c) { return uint32_t(c.A) << 24 | c.R << 16 | c.G << 8 | c.B; };
        return AccentPair{argb(ui.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::AccentLight2)),
                          argb(ui.GetColorValue(winrt::Windows::UI::ViewManagement::UIColorType::AccentDark1))};
    } catch (...) {
        return std::nullopt;
    }
}

// The shades Windows keeps of its accent, as a stamp of it: they change when the accent does.
struct AccentStamp {
    BYTE bytes[64];
    DWORD size = 0;  // 0: not there to read
    bool operator==(const AccentStamp& o) const { return size == o.size && memcmp(bytes, o.bytes, size) == 0; }
};

AccentStamp ReadAccentStamp() {
    AccentStamp stamp;
    DWORD size = sizeof(stamp.bytes);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, nullptr, stamp.bytes, &size) == ERROR_SUCCESS)
        stamp.size = size;
    return stamp;
}

// How long an answer of Windows' stands while its stamp stays the same: with the stamp there
// to read this only catches a change the stamp would not show, without it this is all that
// asks again.
constexpr uint64_t kWindowsAccentMs = 10 * 60 * 1000, kWindowsAccentBlindMs = 30 * 1000;

// The Windows accent, for when Bloom's settings are not there; that is looked at every few
// seconds (Tick). Asking Windows makes a UISettings, a WinRT object, so the answer is kept
// and asked for again only once the stamp changed or the time above passed; a failed answer
// is not kept. Taskbar thread.
AccentPair WindowsAccent() {
    static std::optional<AccentPair> known;
    static AccentStamp seen;
    static uint64_t askedAt = 0;
    AccentStamp stamp = ReadAccentStamp();
    uint64_t now = GetTickCount64();
    if (known && stamp == seen && now - askedAt < (stamp.size ? kWindowsAccentMs : kWindowsAccentBlindMs))
        return *known;
    known = AskWindowsAccent();
    seen = stamp;
    askedAt = now;
    return known.value_or(bloom::kDefaultAccent);
}

// ---- the look -----------------------------------------------------------------

// The add-on's own settings (pill.theme, pill.glass, pill.uiStyle), which Bloom sets
// to its theme and its glass.
struct Appearance {
    bool known = false;  // the theme is from Bloom; else the taskbar's own
    bool dark = true;
    bool glass = true;
    bloom::Style style = bloom::Style::kDefault;
};
Appearance g_look;  // taskbar thread

Appearance ReadLook() {
    Appearance look;
    PCWSTR theme = Wh_GetStringSetting(L"pill.theme");
    if (theme && (!wcscmp(theme, L"dark") || !wcscmp(theme, L"light"))) {
        look.known = true;
        look.dark = !wcscmp(theme, L"dark");
    }
    Wh_FreeStringSetting(theme);
    look.glass = Wh_GetIntSetting(L"pill.glass") != 0;
    PCWSTR style = Wh_GetStringSetting(L"pill.uiStyle");
    look.style = bloom::StyleOf(std::wstring_view(style ? style : L""));
    Wh_FreeStringSetting(style);
    return look;
}

// With the theme "system" the widget and its window follow the taskbar they are on.
bool DarkOn(const wux::FrameworkElement& onTaskbar) {
    return g_look.known ? g_look.dark : !onTaskbar || onTaskbar.ActualTheme() != wux::ElementTheme::Light;
}

// Bloom's transparency for the glass, and the style shown with its glass at it, for the light theme and the dark one.
int g_see = bloom::kOwnSee, g_cards = bloom::kOwnCards;
bloom::Look g_looks[2];

const bloom::Look& LookOf(bool dark) {
    return g_looks[dark];
}

// What follows the accent in the style shown, for the light theme and the dark one. Kept, as
// it takes a search to work out: MixTones is called when the accent, the glass or the style changes.
AccentPair g_accent = bloom::kDefaultAccent;
bloom::Tones g_tones[2];

void MixTones() {
    for (bool dark : {false, true}) {
        g_looks[dark] = bloom::LookFor(g_look.style, dark);
        if (g_look.glass) g_looks[dark] = bloom::GlassAt(g_looks[dark], g_see, g_cards);
        g_tones[dark] = bloom::TonesFor(g_looks[dark], g_accent);
    }
}

// The taskbar thread reads Bloom's settings only on a change. Without the file the accent still follows Windows.
bloom::PrefsFile g_bloom;
bool RefreshAccent() {
    bool changed = false;
    AccentPair accent = g_accent;
    if (g_bloom.Changed()) {
        auto prefs = g_bloom.Read();
        if (!prefs) return false;
        bloom::SetAnimation(prefs->animation);
        bloom::g_language = prefs->language;
        bool korean = prefs->language == bloom::Language::kKorean;
        bool gauge = bloom::g_gauge.exchange(prefs->gauge) != prefs->gauge;
        changed = korean != g_korean || prefs->see != g_see || prefs->cards != g_cards || gauge;
        g_korean = korean;
        g_see = prefs->see;
        g_cards = prefs->cards;
        accent = prefs->accent;
    }
    if (!g_bloom.Found()) accent = WindowsAccent();
    if (!changed && accent == g_accent) return false;
    g_accent = accent;
    MixTones();
    return true;
}

#ifdef BLOOM_WIDGET
using bloom::widget::Taskbars;
using bloom::widget::TrayPanel;
#else
// ============================================================================
// Taskbar windows and their XAML (CTaskBand::GetTaskbarHost)
// ============================================================================

void* CTaskBand_ITaskListWndSite_vftable;
void* CSecondaryTaskBand_ITaskListWndSite_vftable;
using GetTaskbarHost_t = void*(WINAPI*)(void* pThis, void** result);
GetTaskbarHost_t CTaskBand_GetTaskbarHost_Original;
GetTaskbarHost_t CSecondaryTaskBand_GetTaskbarHost_Original;
void* TaskbarHost_FrameHeight_Original;
using Decref_t = void(WINAPI*)(void* pThis);
Decref_t std__Ref_count_base__Decref_Original;

bool HookTaskbarDll() {
    HMODULE module = LoadLibraryExW(L"taskbar.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module) return false;
    WindhawkUtils::SYMBOL_HOOK hooks[] = {
        {{LR"(const CTaskBand::`vftable'{for `ITaskListWndSite'})"}, &CTaskBand_ITaskListWndSite_vftable},
        {{LR"(const CSecondaryTaskBand::`vftable'{for `ITaskListWndSite'})"}, &CSecondaryTaskBand_ITaskListWndSite_vftable},
        {{LR"(public: virtual class std::shared_ptr<class TaskbarHost> __cdecl CTaskBand::GetTaskbarHost(void)const )"},
         &CTaskBand_GetTaskbarHost_Original},
        {{LR"(public: virtual class std::shared_ptr<class TaskbarHost> __cdecl CSecondaryTaskBand::GetTaskbarHost(void)const )"},
         &CSecondaryTaskBand_GetTaskbarHost_Original},
        {{LR"(public: int __cdecl TaskbarHost::FrameHeight(void)const )"}, &TaskbarHost_FrameHeight_Original},
        {{LR"(public: void __cdecl std::_Ref_count_base::_Decref(void))"}, &std__Ref_count_base__Decref_Original},
    };
    return WindhawkUtils::HookSymbols(module, hooks, ARRAYSIZE(hooks));
}

bool IsSecondary(HWND hwnd) {
    wchar_t cls[32];
    return GetClassNameW(hwnd, cls, ARRAYSIZE(cls)) && _wcsicmp(cls, L"Shell_SecondaryTrayWnd") == 0;
}

std::vector<HWND> Taskbars() {
    std::vector<HWND> list;
    for (PCWSTR cls : {L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd"}) {
        HWND hwnd = nullptr;
        while ((hwnd = FindWindowExW(nullptr, hwnd, cls, nullptr))) {
            DWORD pid = 0;
            if (GetWindowThreadProcessId(hwnd, &pid) && pid == GetCurrentProcessId()) list.push_back(hwnd);
        }
    }
    return list;
}

HWND PrimaryTaskbar() {
    auto list = Taskbars();
    return list.empty() || IsSecondary(list[0]) ? nullptr : list[0];
}

// Taskbar thread.
wux::FrameworkElement TaskbarElement(HWND hwnd) {
    bool secondary = IsSecondary(hwnd);
    void* vftable = secondary ? CSecondaryTaskBand_ITaskListWndSite_vftable : CTaskBand_ITaskListWndSite_vftable;
    auto getHost = secondary ? CSecondaryTaskBand_GetTaskbarHost_Original : CTaskBand_GetTaskbarHost_Original;
    if (!vftable || !getHost || !TaskbarHost_FrameHeight_Original || !std__Ref_count_base__Decref_Original)
        return nullptr;
    HWND band = secondary ? FindWindowExW(hwnd, nullptr, L"WorkerW", nullptr) : (HWND)GetPropW(hwnd, L"TaskbandHWND");
    void* site = band ? (void*)GetWindowLongPtrW(band, 0) : nullptr;
    for (int i = 0; site && *(void**)site != vftable; i++) {
        if (i == 20) return nullptr;
        site = (void**)site + 1;
    }
    if (!site) return nullptr;
    void* host[2]{};  // std::shared_ptr<TaskbarHost>
    getHost(site, host);
    if (!host[0]) {
        if (host[1]) std__Ref_count_base__Decref_Original(host[1]);
        return nullptr;
    }
    // 48:83EC 28 | sub rsp,28 ; 48:83C1 48 | add rcx,48 <- the element's offset in TaskbarHost.
    // On any other prologue the offset is unknown, and AddRef on a guessed slot could crash
    // explorer, so there is no element.
    const BYTE* b = (const BYTE*)TaskbarHost_FrameHeight_Original;
    if (!(b[0] == 0x48 && b[1] == 0x83 && b[2] == 0xEC && b[4] == 0x48 && b[5] == 0x83 && b[6] == 0xC1 && b[7] <= 0x7F)) {
        std__Ref_count_base__Decref_Original(host[1]);
        return nullptr;
    }
    size_t offset = b[7];
    wux::FrameworkElement element{nullptr};
    winrt::copy_from_abi(element, *(void**)((BYTE*)host[0] + offset));
    std__Ref_count_base__Decref_Original(host[1]);
    return element;
}

#endif
wux::FrameworkElement Parent(const wux::FrameworkElement& e) {
    return wuxm::VisualTreeHelper::GetParent(e).try_as<wux::FrameworkElement>();
}

template <class F>
wux::FrameworkElement FindDescendant(const wux::FrameworkElement& e, F&& visit, int depth) {
    if (!e || depth <= 0) return nullptr;
    int n = wuxm::VisualTreeHelper::GetChildrenCount(e);
    for (int i = 0; i < n; i++) {
        auto child = wuxm::VisualTreeHelper::GetChild(e, i).try_as<wux::FrameworkElement>();
        if (!child) continue;
        if (visit(child)) return child;
        if (auto found = FindDescendant(child, visit, depth - 1)) return found;
    }
    return nullptr;
}

#ifndef BLOOM_WIDGET
// The tray's panel: icons, then the clock (NotificationCenterButton). It is a StackPanel on
// the Windows builds whose taskbar can stand at a side and a Grid with a column for each
// part on the ones before. Null for anything else: its layout is not known here.
wuxc::Panel TrayPanel(HWND hwnd) {
    auto element = TaskbarElement(hwnd);
    auto root = element ? element.XamlRoot() : nullptr;
    auto content = root ? root.Content().try_as<wux::FrameworkElement>() : nullptr;
    auto frame = FindDescendant(
        content, [](auto& e) { return winrt::get_class_name(e) == L"SystemTray.SystemTrayFrame"; }, 8);
    auto panel = FindDescendant(frame, [](auto& e) { return e.Name() == L"SystemTrayFrameGrid"; }, 2);
    if (!panel) return nullptr;
    auto grid = panel.try_as<wuxc::Grid>();
    if (panel.try_as<wuxc::StackPanel>() || (grid && grid.ColumnDefinitions().Size() > 0))
        return panel.try_as<wuxc::Panel>();
    static bool logged = false;
    if (!std::exchange(logged, true)) Wh_Log(L"unsupported tray panel %s", winrt::get_class_name(panel).c_str());
    return nullptr;
}
#endif

// As a column is made (`by` 1) or taken (`by` -1) at `column` of a Grid: the children from
// there on move with it, and one lying across it grows or shrinks.
void ShiftColumns(const wuxc::Grid& grid, int column, int by) {
    for (auto child : grid.Children()) {
        auto e = child.try_as<wux::FrameworkElement>();
        if (!e) continue;
        int start = wuxc::Grid::GetColumn(e), span = wuxc::Grid::GetColumnSpan(e);
        if (by > 0 ? start >= column : start > column)
            wuxc::Grid::SetColumn(e, start + by);
        else if (start < column && start + span > column)
            wuxc::Grid::SetColumnSpan(e, std::max(1, span + by));
    }
}

// Puts `element` in the tray right before its child at `index`, or at the end past the
// last one. A StackPanel takes it by order; a Grid gets a column of the element's own
// width there.
void InsertInTray(const wuxc::Panel& tray, uint32_t index, const wux::FrameworkElement& element) {
    auto children = tray.Children();
    auto grid = tray.try_as<wuxc::Grid>();
    if (!grid) {
        children.InsertAt(std::min(index, children.Size()), element);
        return;
    }
    auto columns = grid.ColumnDefinitions();
    auto before = index < children.Size() ? children.GetAt(index).try_as<wux::FrameworkElement>() : nullptr;
    int column = before ? std::clamp(wuxc::Grid::GetColumn(before), 0, int(columns.Size())) : int(columns.Size());
    wuxc::ColumnDefinition definition;
    definition.Width(wux::GridLengthHelper::Auto());
    columns.InsertAt(column, definition);
    ShiftColumns(grid, column, 1);
    wuxc::Grid::SetColumn(element, column);
    children.Append(element);
}

// Takes `element` out of the tray; a Grid loses the column made for it.
void TakeFromTray(const wux::FrameworkElement& element) {
    auto tray = Parent(element).try_as<wuxc::Panel>();
    uint32_t index;
    if (!tray || !tray.Children().IndexOf(element, index)) return;
    tray.Children().RemoveAt(index);
    auto grid = tray.try_as<wuxc::Grid>();
    if (!grid) return;
    int column = wuxc::Grid::GetColumn(element);
    auto columns = grid.ColumnDefinitions();
    if (column < 0 || column >= int(columns.Size())) return;
    columns.RemoveAt(column);
    ShiftColumns(grid, column, -1);
}

// Other Bloom add-ons find this widget by name. The row reads coffee, brightness, RAM,
// clock: the brightness widget goes right before the memory-clean one, which goes right
// before the clock, so this one goes before the first of the three it finds. A Grid tray
// keeps its children in the order they were put in, so there the first is the one in the
// leftmost column.
constexpr PCWSTR kWidgetName = L"BloomAddon.keep-awake";
constexpr PCWSTR kBrightnessWidgetName = L"BloomAddon.brightness";
constexpr PCWSTR kMemoryWidgetName = L"BloomAddon.memory-clean";

uint32_t InsertIndex(const wuxc::Panel& tray) {
    auto children = tray.Children();
    bool grid = tray.try_as<wuxc::Grid>() != nullptr;
    uint32_t n = children.Size(), first = n;
    int firstColumn = 0;
    for (uint32_t i = 0; i < n; i++) {
        auto child = children.GetAt(i).try_as<wux::FrameworkElement>();
        if (!child) continue;
        auto name = child.Name();
        if (name == kBrightnessWidgetName || name == kMemoryWidgetName || name == L"NotificationCenterButton" ||
            FindDescendant(child, [](auto& e) { return e.Name() == L"NotificationCenterButton"; }, 3)) {
            if (!grid) return i;
            int column = wuxc::Grid::GetColumn(child);
            if (first == n || column < firstColumn) {
                first = i;
                firstColumn = column;
            }
        }
    }
    return first;
}

// Where the taskbar stands on its monitor. An auto-hidden one keeps only a sliver on its own
// monitor and reaches into a monitor stacked beside it, which MonitorFromWindow would pick: its
// monitor is the one it covers least (a shown one covers one alone). work is that monitor's work area.
struct TaskbarLook {
    RECT bar;
    RECT monitor;
    RECT work;
    LONG least;
};

TaskbarLook LookAtTaskbar(HWND taskbar) {
    TaskbarLook look{{}, {}, {}, LONG_MAX};
    if (!GetWindowRect(taskbar, &look.bar)) return look;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR hm, HDC, LPRECT rc, LPARAM param) -> BOOL {
            auto& l = *(TaskbarLook*)param;
            RECT part;
            if (IntersectRect(&part, &l.bar, rc)) {
                LONG area = (part.right - part.left) * (part.bottom - part.top);
                if (area < l.least) {
                    l.least = area;
                    l.monitor = *rc;
                    MONITORINFO mi{sizeof(mi)};
                    l.work = GetMonitorInfoW(hm, &mi) ? mi.rcWork : *rc;
                }
            }
            return TRUE;
        },
        (LPARAM)&look);
    return look;
}

// Whether the taskbar is at its monitor's top.
bool TaskbarOnTop(HWND taskbar) {
    auto look = LookAtTaskbar(taskbar);
    return look.least != LONG_MAX && look.bar.top + look.bar.bottom < look.monitor.top + look.monitor.bottom;
}

// -1 when the taskbar stands along its monitor's left edge, 1 along its right edge, 0 when it
// lies along the top or bottom (Windows' own always does).
int TaskbarSide(const TaskbarLook& look) {
    if (look.least == LONG_MAX || look.bar.right - look.bar.left >= look.bar.bottom - look.bar.top) return 0;
    return look.bar.left + look.bar.right < look.monitor.left + look.monitor.right ? -1 : 1;
}

// ---- running work on the taskbar thread ---------------------------------------

using bloom::tray::HoldTaskbar;

// Work posted to the taskbar thread from any thread, and the last run on it at unload.
[[clang::no_destroy]] bloom::TaskbarThread g_thread{g_unloading};

// ============================================================================
// The awake thread: the only thread that calls SetThreadExecutionState
// ============================================================================
// ES_CONTINUOUS holds only while the calling thread lives, so one thread of the mod's own
// holds it and lets go when told to, when its time is up, or when the mod unloads. The
// taskbar thread owns the session; this thread only follows what it was last told.

struct AwakeOrder {
    bool on = false;
    bool display = false;
    uint64_t deadline = 0;  // GetTickCount64 time to stop at; 0: until told
    uint64_t session = 0;   // which session this is, so a late "time is up" can be told apart
    bool quit = false;
};

std::mutex g_awakeLock;
AwakeOrder g_order;  // under g_awakeLock
HANDLE g_awakeEvent, g_awakeThread;
std::atomic<bool> g_resumed;  // the computer woke since the awake thread last looked

void OnTimeUp(uint64_t session);  // taskbar thread
void ShowTimeLeft();              // taskbar thread

// Windows calls this on a thread of its own as the computer goes to sleep and wakes.
ULONG CALLBACK OnPower(void*, ULONG type, void*) {
    if (type == PBT_APMRESUMEAUTOMATIC) {
        g_resumed = true;
        SetEvent(g_awakeEvent);
    }
    return ERROR_SUCCESS;
}

DWORD WINAPI AwakeMain(void*) {
    // DEVICE_NOTIFY_CALLBACK and its parameters, which MinGW's headers do not have.
    constexpr DWORD kNotifyCallback = 2;
    static struct {
        ULONG(CALLBACK* callback)(void* context, ULONG type, void* setting);
        void* context;
    } parameters{OnPower, nullptr};
    HPOWERNOTIFY notice = nullptr;
    if (DWORD error = PowerRegisterSuspendResumeNotification(kNotifyCallback, &parameters, &notice)) {
        notice = nullptr;
        Wh_Log(L"no notice of the computer waking: %u", error);
    }
    EXECUTION_STATE held = 0;
    for (;;) {
        bool resumed = g_resumed.exchange(false);
        AwakeOrder order;
        {
            std::lock_guard lock(g_awakeLock);
            order = g_order;
        }
        if (order.quit) break;
        uint64_t now = GetTickCount64();
        bool timeUp = order.on && order.deadline && now >= order.deadline;
        EXECUTION_STATE want =
            order.on && !timeUp ? ES_SYSTEM_REQUIRED | (order.display ? ES_DISPLAY_REQUIRED : 0) : 0;
        if (want != held) {
            if (SetThreadExecutionState(ES_CONTINUOUS | want)) held = want;
            else Wh_Log(L"execution state %08X refused", want);
        }
        if (timeUp) {
            {
                std::lock_guard lock(g_awakeLock);
                if (g_order.session == order.session) g_order.on = false;
            }
            uint64_t session = order.session;
            g_thread.Post([session] { OnTimeUp(session); });
            continue;
        }
        // The taskbar thread's timers stood still while the computer slept.
        if (resumed && order.on && order.deadline) g_thread.Post(ShowTimeLeft);
        // Waits do not run on during sleep, the tick count does. OnPower ends this one when the
        // computer wakes; it is cut into pieces all the same, so that a wake OnPower was not told
        // of costs no more than a minute.
        DWORD wait = want && order.deadline ? DWORD(std::min<uint64_t>(order.deadline - now, 60000)) : INFINITE;
        WaitForSingleObject(g_awakeEvent, wait);
    }
    if (held) SetThreadExecutionState(ES_CONTINUOUS);
    return notice ? PowerUnregisterSuspendResumeNotification(notice) : ERROR_SUCCESS;
}

void StartAwakeThread() {
    if (g_awakeThread) return;
    g_awakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (g_awakeEvent) g_awakeThread = CreateThread(nullptr, 0, AwakeMain, nullptr, 0, nullptr);
    if (!g_awakeThread) {
        Wh_Log(L"awake thread not started: %u", GetLastError());
        if (g_awakeEvent) CloseHandle(std::exchange(g_awakeEvent, nullptr));
    }
}

// Until the first session there is no execution state to hold and no need for a
// thread, its event or a power notification. A restored session takes the same path.
void Order(bool on, bool display, uint64_t deadline, uint64_t session) {
    std::lock_guard lock(g_awakeLock);
    if (g_order.quit) return;
    g_order.on = on;
    g_order.display = display;
    g_order.deadline = deadline;
    g_order.session = session;
    if (on && !g_awakeThread && !g_unloading) StartAwakeThread();
    if (g_awakeEvent) SetEvent(g_awakeEvent);
}

// Before the DLL goes. Letting go of the notice waits for a call to OnPower under way, and none
// comes after it. If that fails or the thread does not end, the DLL and the event they use stay.
void StopAwakeThread() {
    {
        std::lock_guard lock(g_awakeLock);
        g_order.quit = true;
    }
    if (!g_awakeThread) return;
    SetEvent(g_awakeEvent);
    DWORD status;
    if (WaitForSingleObject(g_awakeThread, 3000) != WAIT_OBJECT_0 || !GetExitCodeThread(g_awakeThread, &status) ||
        status != ERROR_SUCCESS) {
        Wh_Log(L"awake thread or power notice still there");
        bloom::HoldForGood();
        return;
    }
    for (HANDLE* handle : {&g_awakeThread, &g_awakeEvent})
        if (*handle) CloseHandle(std::exchange(*handle, nullptr));
}

// ============================================================================
// The session: on or off, how long, and whether the screen stays on (taskbar thread)
// ============================================================================

struct Session {
    bool on = false;
    bool display = true;
    int minutes = 0;          // what was picked; 0: until turned off
    uint64_t deadline = 0;    // GetTickCount64 time it ends; 0: until turned off
    int64_t untilUnixMs = 0;  // the same by the wall clock, for the state file
    uint64_t id = 0;
};
Session g_s;

void PaintWidgets(bool force = false);
void RefreshPanel();
void UpdateTicker();

std::wstring StatePath() {
    return DataDir() + L"\\awake.json";
}

// awake.json is there but could not be read yet: Tick reads it again, and until then only a
// session started here is written over it. Taskbar thread.
bool g_stateUnread = false;

// awake.json lets a session outlive an Explorer restart; it is written on every change.
void SaveState() {
    if (g_stateUnread && !g_s.on) return;
    g_stateUnread = false;
    wdj::JsonObject obj;
    obj.SetNamedValue(L"v", wdj::JsonValue::CreateNumberValue(1));
    obj.SetNamedValue(L"on", wdj::JsonValue::CreateBooleanValue(g_s.on));
    obj.SetNamedValue(L"display", wdj::JsonValue::CreateBooleanValue(g_s.display));
    obj.SetNamedValue(L"minutes", wdj::JsonValue::CreateNumberValue(g_s.minutes));
    obj.SetNamedValue(L"until", wdj::JsonValue::CreateNumberValue(double(g_s.on ? g_s.untilUnixMs : 0)));
    obj.SetNamedValue(L"boot", wdj::JsonValue::CreateNumberValue(double(BootUnixMs())));
    obj.SetNamedValue(L"logon", wdj::JsonValue::CreateNumberValue(double(LogonId())));
    SHCreateDirectoryExW(nullptr, DataDir().c_str(), nullptr);
    if (!WriteText(StatePath(), std::wstring(obj.Stringify()))) Wh_Log(L"state not written: %u", GetLastError());
}

void Apply() {
    Order(g_s.on, g_s.display, g_s.on ? g_s.deadline : 0, g_s.id);
    SaveState();
    PaintWidgets(true);
    RefreshPanel();
    UpdateTicker();
}

void TurnOn(int minutes, bool display) {
    minutes = std::clamp(minutes, 0, kMaxMinutes);
    g_s.on = true;
    g_s.display = display;
    g_s.minutes = minutes;
    g_s.deadline = minutes ? GetTickCount64() + uint64_t(minutes) * 60000 : 0;
    g_s.untilUnixMs = minutes ? NowUnixMs() + int64_t(minutes) * 60000 : 0;
    g_s.id++;
    Wh_Log(L"on: %d min, display %d", minutes, display);
    Apply();
}

void TurnOff() {
    if (!g_s.on) return;
    g_s.on = false;
    g_s.display = g_config.display;
    g_s.id++;
    Wh_Log(L"off");
    Apply();
}

void Toggle() {
    if (g_s.on) TurnOff();
    else TurnOn(g_config.minutes, g_config.display);
}

void SetDisplay(bool display) {
    if (g_s.display == display) return;
    g_s.display = display;
    Apply();
}

void OnTimeUp(uint64_t session) {
    if (g_s.on && g_s.id == session) {
        Wh_Log(L"time is up");
        TurnOff();
    }
}

// Milliseconds left; -1 when on until turned off, 0 when off.
int64_t Left() {
    if (!g_s.on) return 0;
    if (!g_s.deadline) return -1;
    uint64_t now = GetTickCount64();
    return now >= g_s.deadline ? 0 : int64_t(g_s.deadline - now);
}

// A session running when Explorer went away carries on for the time it had left, in the
// same boot and sign-in only. A file that names no sign-in, or a sign-in that cannot be
// read now, goes by the boot alone.
void RestoreState() {
    auto text = ReadText(StatePath());
    g_stateUnread = !text && PathFileExistsW(StatePath().c_str());
    auto o = ParseObject(text);
    if (!o || !PrefBool(*o, L"on", false)) return;
    constexpr int64_t kFar = int64_t(1) << 53;  // milliseconds far past any time read here
    int64_t boot = PrefInt(*o, L"boot", 0, -kFar, kFar);
    if (std::llabs(boot - BootUnixMs()) > 120000) return;
    double logon = PrefNumber(*o, L"logon", 0);
    uint64_t current = LogonId();
    if (logon && current && logon != double(current)) return;
    int64_t until = PrefInt(*o, L"until", 0, -kFar, kFar);
    int64_t now = NowUnixMs();
    if (until && until <= now + 1000) return;
    // A hand-edited file cannot keep the PC awake past the longest choice.
    until = std::min(until, now + int64_t(kMaxMinutes) * 60000);
    g_s.on = true;
    g_s.display = PrefBool(*o, L"display", g_config.display);
    g_s.minutes = int(PrefInt(*o, L"minutes", 0, 0, kMaxMinutes));
    g_s.untilUnixMs = until;
    g_s.deadline = until ? GetTickCount64() + uint64_t(until - now) : 0;
    g_s.id++;
    Wh_Log(L"restored, %lld s left", until ? (until - now) / 1000 : -1LL);
}

// "1시간 23분", "45분", "1분 미만".
std::wstring Duration(int64_t ms) {
    int64_t minutes = (ms + 59999) / 60000;
    if (ms < 60000) return T(L"1분 미만", L"< 1 min");
    int64_t h = minutes / 60, m = minutes % 60;
    if (!h) return Format(T(L"%lld분", L"%lld min"), m);
    if (!m) return Format(T(L"%lld시간", L"%lld h"), h);
    return Format(T(L"%lld시간 %lld분", L"%lld h %lld min"), h, m);
}

std::wstring ModeName(bool display) {
    return display ? T(L"화면도 켜 둠", L"Keeping screen on") : T(L"시스템만 깨움", L"Keeping system awake");
}

// ============================================================================
// The widget: a coffee cup, filled while on
// ============================================================================

// The neighbours' line (1.3) and body height (0.95 to 14.25 of 18), with the box only as wide
// as the cup's ink plus their 0.5 edge, so the space between the drawings matches theirs.
constexpr double kW = 20, kH = 18, kStroke = 1.3;
// A little of the handle balances the heavier body, but its full extent would push the cup left.
constexpr double kCupShift = 1;
// A path from figures written as start point and segments.
struct PathBuilder {
    wuxm::PathGeometry geometry;
    wuxm::PathFigure figure{nullptr};
    PathBuilder& Move(double x, double y, bool closed = false) {
        figure = wuxm::PathFigure();
        figure.StartPoint({float(x), float(y)});
        figure.IsClosed(closed);
        figure.IsFilled(closed);
        geometry.Figures().Append(figure);
        return *this;
    }
    PathBuilder& Line(double x, double y) {
        wuxm::LineSegment s;
        s.Point({float(x), float(y)});
        figure.Segments().Append(s);
        return *this;
    }
    PathBuilder& Arc(double x, double y, double r) {  // clockwise, the short way
        wuxm::ArcSegment s;
        s.Point({float(x), float(y)});
        s.Size({float(r), float(r)});
        s.SweepDirection(wuxm::SweepDirection::Clockwise);
        figure.Segments().Append(s);
        return *this;
    }
    PathBuilder& Curve(double x1, double y1, double x2, double y2, double x, double y) {
        wuxm::BezierSegment s;
        s.Point1({float(x1), float(y1)});
        s.Point2({float(x2), float(y2)});
        s.Point3({float(x), float(y)});
        figure.Segments().Append(s);
        return *this;
    }
    wuxs::Path Path(double stroke) {
        wuxs::Path p;
        p.Data(geometry);
        p.StrokeThickness(stroke);
        p.StrokeStartLineCap(wuxm::PenLineCap::Round);
        p.StrokeEndLineCap(wuxm::PenLineCap::Round);
        p.StrokeLineJoin(wuxm::PenLineJoin::Round);
        return p;
    }
};

// One drawing of the cup: a body, a handle on the right and a saucer, outlined like the
// neighbours' screen and RAM module; while on, the cup is filled with the accent.
struct CupIcon {
    wuxc::Canvas canvas{nullptr};
    wuxs::Path body{nullptr}, handle{nullptr};
    wuxs::Rectangle saucer{nullptr};

    // `stroke` in the drawing's own units, for a drawing that is scaled.
    void Build(double stroke = kStroke) {
        canvas = wuxc::Canvas();
        canvas.Width(kW);
        canvas.Height(kH);
        body = PathBuilder()
                   .Move(1.15, 0.95, true)
                   .Line(15.85, 0.95)
                   .Line(15.85, 10.05)
                   .Arc(11.65, 14.25, 4.2)
                   .Line(5.35, 14.25)
                   .Arc(1.15, 10.05, 4.2)
                   .Path(stroke);
        handle = PathBuilder().Move(15.85, 3.3).Arc(15.85, 9.2, 2.95).Path(stroke);
        saucer = wuxs::Rectangle();
        saucer.Width(16);
        saucer.Height(stroke);
        saucer.RadiusX(stroke / 2);
        saucer.RadiusY(stroke / 2);
        wuxc::Canvas::SetLeft(saucer, 0.5);
        wuxc::Canvas::SetTop(saucer, kH - 1.45 - stroke / 2);
        for (wux::UIElement e : {wux::UIElement(handle), wux::UIElement(body), wux::UIElement(saucer)})
            canvas.Children().Append(e);
    }

    // The outline in `line`, the cup filled with `fill` (0: empty).
    void Paint(uint32_t line, uint32_t fill) {
        auto ink = ui::Brush(line);
        body.Stroke(ink);
        body.Fill(ui::Brush(fill));
        handle.Stroke(ink);
        saucer.Fill(ink);
    }
};

// The cup's outline `width` wide, its line as thick as in the taskbar.
wuxc::Viewbox CupOutline(double width, uint32_t ink) {
    CupIcon cup;
    cup.Build(kStroke * kW / width);
    cup.Paint(ink, 0);
    wuxc::Viewbox box;
    box.Width(width);
    box.Height(width * kH / kW);
    double shift = kCupShift * width / kW;
    box.Margin({shift, 0, -shift, 0});
    box.Child(cup.canvas);
    return box;
}

struct Widget {
    HWND taskbar = nullptr;
    wuxc::Grid root{nullptr};     // as tall as the tray's own icons, so a press at the screen's edge lands on it
    wuxc::Border plate{nullptr};  // lit in it under the pointer
    wuxc::Button button{nullptr};
    wuxc::Border rail{nullptr};
    ui::Bar level;
    double share = -1;
    CupIcon icon;
    int shown = -1;  // the on state last painted
    std::wstring tip;
    const bloom::Look* look = nullptr;  // painted with
    bool hover = false, fitted = false;
    bool column = false;  // fitted to a tray that is a column
    // XAML may keep the root after it leaves the tray; its handlers live in this DLL.
    wux::UIElement::PointerEntered_revoker entered;
    wux::UIElement::PointerExited_revoker exited;
    ui::Handlers clicks;
    wux::UIElement::ContextRequested_revoker context;
    wux::UIElement::RightTapped_revoker rightTapped;
};
std::vector<std::unique_ptr<Widget>> g_widgets;  // taskbar thread
void TogglePanel(Widget& w);
void ToggleFromMenu();

// ---- fitting the taskbar ----------------------------------------------------------
// How the widget and its window sit on the taskbar, kept the same as the brightness and
// memory-clean add-ons: the widget's height and hover, and where the window opens.

// A tray that stacks its parts in a column, as the taskbar's does at a screen's side.
bool IsColumn(const wux::FrameworkElement& tray) {
    auto stack = tray.try_as<wuxc::StackPanel>();
    return stack && stack.Orientation() == wuxc::Orientation::Vertical;
}

// In a column every add-on's widget is one cell of this, as each memory-clean icon is,
// whatever the tray's own icons measure there (it changes as the taskbar turns), so the
// icons stand on one pitch.
constexpr double kColumnCell = 32;

// The tallest a plate under the pointer is: that of the app buttons beside the tray.
constexpr double kPlateMost = 40;

// In a row, the height of the tray's own icons, so the hover box lines up with theirs.
bool FitToTray(Widget& w, const wuxc::Panel& tray) {
    w.column = IsColumn(tray);
    if (w.column) {
        w.root.Height(kColumnCell);
        w.plate.Height(kColumnCell);
        return true;
    }
    auto icon = FindDescendant(
        tray,
        [](auto& e) {
            auto cls = winrt::get_class_name(e);
            return (cls == L"SystemTray.ChevronIconView" || cls == L"SystemTray.NotifyIconView") &&
                   e.ActualHeight() > 0;
        },
        8);
    if (!icon) return false;
    auto grid = FindDescendant(icon, [](auto& e) { return e.Name() == L"ContainerGrid"; }, 2).try_as<wuxc::Grid>();
    double height = grid && grid.ActualHeight() > 0 ? grid.ActualHeight() : icon.ActualHeight();
    if (height < 16 || height > 64) return false;
    w.root.Height(height);
    w.plate.Height(std::min(height, kPlateMost));
    return true;
}

// Opens the window on the screen's side of a taskbar along the monitor's left (side -1) or right
// (side 1) edge, kGap clear of the taskbar's edge as for a taskbar along the top or bottom.
// Along the taskbar it is centred on the widget but kept kGap inside the monitor's work area.
void ShowFlyoutBeside(Widget& w, const wuxc::Flyout& flyout, const TaskbarLook& look, int side) {
    constexpr double kGap = 8;
    double toEdge = 0, shift = 0;
    try {
        if (auto root = w.root.XamlRoot()) {
            auto box = w.root.TransformToVisual(nullptr).TransformBounds(
                {0, 0, float(w.root.ActualWidth()), float(w.root.ActualHeight())});
            toEdge = std::max(0.0, side < 0 ? root.Size().Width - (box.X + box.Width) : double(box.X));
            double scale = root.RasterizationScale();
            auto content = flyout.Content().try_as<wux::FrameworkElement>();
            if (content && scale > 0) {
                content.Measure({float(content.Width()), INFINITY});
                double center = look.bar.top / scale + box.Y + box.Height / 2,
                       half = content.DesiredSize().Height / 2;
                double top = look.work.top / scale + kGap, bottom = look.work.bottom / scale - kGap;
                if (center + half > bottom) shift = bottom - (center + half);
                if (center + shift - half < top) shift = top - (center - half);
            }
        }
    } catch (...) {
    }
    wuxc::Primitives::FlyoutShowOptions options;
    options.Placement(side < 0 ? wuxc::Primitives::FlyoutPlacementMode::Right
                               : wuxc::Primitives::FlyoutPlacementMode::Left);
    options.Position(wf::IReference<wf::Point>(wf::Point{
        float(side < 0 ? w.root.ActualWidth() + toEdge + kGap : -(toEdge + kGap)),
        float(w.root.ActualHeight() / 2 + shift)}));
    flyout.ShowAt(w.root, options);
}

// Opens the window over the widget, or under it when the taskbar is at the top, kGap clear
// of the taskbar's edge rather than of the widget in its middle: the widget's distance to
// that edge is measured in the taskbar's XAML root. Sideways it is centred on the widget but
// kept kGap inside the monitor, as Windows' tray windows are near the screen's corner.
void ShowFlyout(Widget& w, const wuxc::Flyout& flyout) {
    auto look = LookAtTaskbar(w.taskbar);
    if (int side = TaskbarSide(look)) {
        ShowFlyoutBeside(w, flyout, look, side);
        return;
    }
    constexpr double kGap = 8;
    bool below = TaskbarOnTop(w.taskbar);
    double toEdge = 0, shift = 0;
    try {
        if (auto root = w.root.XamlRoot()) {
            auto box = w.root.TransformToVisual(nullptr).TransformBounds(
                {0, 0, float(w.root.ActualWidth()), float(w.root.ActualHeight())});
            toEdge = std::max(0.0, below ? root.Size().Height - (box.Y + box.Height) : double(box.Y));
            RECT bar{};
            MONITORINFO mi{sizeof(mi)};
            double scale = root.RasterizationScale();
            auto content = flyout.Content().try_as<wux::FrameworkElement>();
            if (content && scale > 0 && GetWindowRect(w.taskbar, &bar) &&
                GetMonitorInfoW(MonitorFromWindow(w.taskbar, MONITOR_DEFAULTTONEAREST), &mi)) {
                double center = bar.left / scale + box.X + box.Width / 2, half = content.Width() / 2;
                double left = mi.rcMonitor.left / scale + kGap, right = mi.rcMonitor.right / scale - kGap;
                if (center + half > right) shift = right - (center + half);
                if (center + shift - half < left) shift = left - (center - half);
            }
        }
    } catch (...) {
    }
    wuxc::Primitives::FlyoutShowOptions options;
    options.Placement(below ? wuxc::Primitives::FlyoutPlacementMode::Bottom : wuxc::Primitives::FlyoutPlacementMode::Top);
    options.Position(wf::IReference<wf::Point>(wf::Point{
        float(w.root.ActualWidth() / 2 + shift),
        float(below ? w.root.ActualHeight() + toEdge + kGap : -(toEdge + kGap))}));
    flyout.ShowAt(w.root, options);
}

std::wstring Tip() {
    if (!g_s.on)
        return T(L"커피 꺼짐\n클릭으로 시간과 방식, 오른쪽 클릭으로 켜기",
                 L"Coffee off\nClick for duration and mode, right-click to turn on");
    int64_t left = Left();
    std::wstring when = left < 0 ? std::wstring(T(L"끌 때까지", L"Until turned off"))
                                 : Format(T(L"%s 남음", L"%s left"), Duration(left).c_str());
    return Format(T(L"커피 켜짐, %s", L"Coffee on, %s"), when.c_str()) + L"\n" + ModeName(g_s.display) + L"\n" +
           T(L"클릭으로 시간과 방식, 오른쪽 클릭으로 끄기", L"Click for duration and mode, right-click to turn off");
}

void PaintWidget(Widget& w, bool force) {
    bool dark = DarkOn(w.root);
    const bloom::Look& look = LookOf(dark);
    bool repaint = force || w.shown != int(g_s.on) || w.look != &look;
    bool timed = g_s.on && g_s.deadline;
    if (!repaint && !timed) return;
    if (repaint) {
        if (timed) {
            auto ink = g_tones[dark].accent;
            w.level = ui::WidgetLevel(look, ink, kW);
            w.rail.Child(w.level.root);
            w.share = -1;
        }
        w.rail.Visibility(timed ? wux::Visibility::Visible : wux::Visibility::Collapsed);
        w.shown = int(g_s.on);
        w.look = &look;
        w.icon.Paint(bloom::BarInkOf(look).text, g_s.on ? g_tones[dark].accent : 0);
        double corner = bloom::Corner(look, float(w.plate.Height()));
        w.plate.CornerRadius(ui::Round(corner));
        ui::FocusRing(w.button, look, corner, 0);
        w.plate.Background(ui::Brush(w.hover ? look.plane1 : 0));
    }
    if (timed) {
        // Reuse the existing clock and ticks. No countdown runs just for this strip.
        double share = awake::ShareLeft(Left(), g_s.minutes);
        if (share != w.share) w.level.Set(w.share = share);
    }
    std::wstring tip = Tip();
    if (repaint || tip != w.tip) {
        w.tip = tip;
        ui::SetTip(look, w.button, tip);
    }
#ifdef BLOOM_WIDGET
    bloom::widget::Invalidate();
#endif
}

void PaintWidgets(bool force) {
    for (auto& w : g_widgets) PaintWidget(*w, force);
}

// The mouse came over the widget or left it: only the fill behind the cup changes. The cup
// is drawn again, with new brushes, only if it is no longer what was drawn (PaintWidget
// sees to that and to the tooltip's time).
void HoverWidget(Widget& w, bool hover) {
    w.hover = hover;
    w.plate.Background(ui::Brush(hover ? LookOf(DarkOn(w.root)).plane1 : 0));
    PaintWidget(w, false);
}

std::unique_ptr<Widget> BuildWidget(HWND taskbar) {
    auto w = std::make_unique<Widget>();
    w->taskbar = taskbar;
    w->root = wuxc::Grid();
    w->root.Name(kWidgetName);
    w->root.Height(32);
    w->root.Margin({2, 0, 2, 0});
    w->root.VerticalAlignment(wux::VerticalAlignment::Center);
    w->root.Background(ui::Brush(0));
    w->plate = wuxc::Border();
    w->plate.VerticalAlignment(wux::VerticalAlignment::Center);
    w->plate.Height(32);
    w->root.Children().Append(w->plate);
    w->icon.Build();
    w->icon.canvas.Margin({kCupShift, 0, -kCupShift, 0});
    w->rail = wuxc::Border();
    w->rail.Width(kW);
    w->rail.Margin({0, ui::kWidgetGap, 0, 0});
    auto content = ui::VStack(0);
    content.Background(ui::Brush(0));
#ifdef BLOOM_WIDGET
    // RenderTargetBitmap clips at the stack edge, including the optically offset handle.
    content.Padding({kCupShift, 0, kCupShift, 0});
#endif
    content.Children().Append(w->icon.canvas);
    content.Children().Append(w->rail);
    wuxc::Viewbox fit;
    fit.StretchDirection(wuxc::StretchDirection::DownOnly);
    fit.VerticalAlignment(wux::VerticalAlignment::Center);
    fit.HorizontalAlignment(wux::HorizontalAlignment::Center);
    fit.Margin({5, 0, 5, 0});
    fit.Child(content);
    w->button = ui::impl::Plain<wuxc::Button>(w->clicks, LookOf(DarkOn(nullptr)), fit, 0);
    w->root.Children().Append(w->button);
    Widget* raw = w.get();
    w->entered = w->root.PointerEntered(winrt::auto_revoke, [raw](auto&&, auto&&) { HoverWidget(*raw, true); });
    w->exited = w->root.PointerExited(winrt::auto_revoke, [raw](auto&&, auto&&) { HoverWidget(*raw, false); });
    ui::OnClick(w->clicks, w->button, [raw] { TogglePanel(*raw); });
    // A right click turns it on or off at once, instead of the taskbar's own menu.
    w->context = w->root.ContextRequested(winrt::auto_revoke, [](auto&&, wux::Input::ContextRequestedEventArgs const& args) {
        args.Handled(true);
        ToggleFromMenu();
    });
    w->rightTapped = w->root.RightTapped(winrt::auto_revoke, [](auto&&, wux::Input::RightTappedRoutedEventArgs const& args) {
        args.Handled(true);
        ToggleFromMenu();
    });
    return w;
}

void RemoveWidget(Widget& w) {
    if (w.root) TakeFromTray(w.root);
}

// For a widget going for good: its handlers first, then off the tray, which may itself be on its
// way out as Explorer makes its taskbar anew.
void DropWidget(Widget& w) {
    w.entered.revoke();
    w.exited.revoke();
    w.clicks.clear();
    w.context.revoke();
    w.rightTapped.revoke();
    try {
        RemoveWidget(w);
    } catch (...) {
        Wh_Log(L"widget not taken off the tray: %08X", winrt::to_hresult());
    }
}

// Every taskbar gets one; ones whose tray was rebuilt go in again.
void PlaceWidgets() {
    auto taskbars = Taskbars();
    std::erase_if(g_widgets, [&](auto& w) {
        bool gone = std::ranges::find(taskbars, w->taskbar) == taskbars.end();
        if (gone) DropWidget(*w);
        return gone;
    });
    for (HWND hwnd : taskbars) {
        auto it = std::ranges::find_if(g_widgets, [&](auto& w) { return w->taskbar == hwnd; });
        auto parent = it != g_widgets.end() ? Parent((*it)->root) : nullptr;
        if (parent && (*it)->root.IsLoaded()) {
            // Fitted again when the taskbar turned between a row and a column.
            if (auto tray = parent.try_as<wuxc::Panel>(); tray && (!(*it)->fitted || IsColumn(tray) != (*it)->column)) {
                (*it)->fitted = FitToTray(**it, tray);
                PaintWidget(**it, true);
            }
            continue;
        }
        auto tray = TrayPanel(hwnd);
        if (!tray) continue;
        if (it == g_widgets.end()) {
            g_widgets.push_back(BuildWidget(hwnd));
            it = g_widgets.end() - 1;
        } else {
            RemoveWidget(**it);
        }
        // A widget of an earlier load of this mod would be a stranger now.
        for (uint32_t i = tray.Children().Size(); i-- > 0;)
            if (auto e = tray.Children().GetAt(i).try_as<wux::FrameworkElement>(); e && e.Name() == kWidgetName)
                TakeFromTray(e);
        InsertInTray(tray, InsertIndex(tray), (*it)->root);
        (*it)->fitted = FitToTray(**it, tray);
        PaintWidget(**it, true);
        Wh_Log(L"widget placed on %p", hwnd);
    }
}

// ============================================================================
// The window: on or off, the time left, how long and how
// ============================================================================

ui::Handlers g_keep;  // the open page's

// Drops the page's handlers once the event that asked for it has finished.
void ReleaseHandlers() {
    if (g_keep.empty()) return;
    auto old = std::make_shared<std::vector<std::shared_ptr<void>>>(std::move(g_keep));
    g_keep.clear();
    if (!g_thread.Post([old] { old->clear(); })) old->clear();
}

// One window of Bloom's add-ons at a time.
constexpr PCWSTR kFlyoutClass = L"Bloom.Addon.keep-awake.Flyout";
ui::FlyoutRule g_rule;  // taskbar thread

// The choices in the window, as minutes; 0 runs until turned off, -1 is typed in.
constexpr int kChoices[] = {0, 30, 60, 120, -1};

struct PanelState {
    HWND taskbar = nullptr;
    bool dark = true;
    wuxc::Flyout flyout{nullptr};
    wuxc::Border bubble{nullptr}, pageHost{nullptr};
    double room = INFINITY;  // the tallest the window may be on its monitor
    wuxc::Primitives::ToggleButton power{nullptr}, display{nullptr};
    wuxc::Border seat{nullptr};
    wuxc::Grid screen{nullptr}, countdown{nullptr};
    wux::FrameworkElement field{nullptr};
    wuxc::TextBlock state{nullptr};
    wuxc::TextBlock time{nullptr};  // the time left
    wuxc::TextBlock end{nullptr};   // the clock time it ends at, beside it
    ui::Meter meter;                // the time left with its gauge
    ui::Segment choices;            // the radio buttons hold only a weak reference to the choice
    double share = -1;              // what the gauge shows; below 0 before the first
    bool custom = false;            // minutes typed in are what is, or will be, run
    int typed = 45;
    std::function<void()> takeTyped;  // reads the minutes field, while there is one
    // Revoked before Hide: Closed comes after it, by when an unload may have freed the handler.
    wuxc::Primitives::FlyoutBase::Opened_revoker opened;
    wuxc::Primitives::FlyoutBase::Closing_revoker closing;
    wuxc::Primitives::FlyoutBase::Closed_revoker closed;
    bloom::DewShade shade;  // the window's shadows, while the flyout is open
};
std::unique_ptr<PanelState> g_panel;

void CALLBACK ShadeMoved(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG, DWORD, DWORD) {
    if (object == OBJID_WINDOW && g_panel && window == g_panel->shade.popup) g_panel->shade.Follow();
}

// Lays the shadows round the open window, in its theme's colours.
void ShowShade() {
    auto& p = *g_panel;
    const bloom::Look& look = LookOf(p.dark);
    p.shade.Show(p.bubble, p.taskbar, ui::ShadowInk(look), ShadeMoved, g_thread.Queue(), ui::ShadowForm(look));
}

uint64_t g_panelClosedAt = 0, g_menuAt = 0;

bool IsChoice(int minutes) {
    return std::ranges::find(kChoices, minutes) != std::end(kChoices);
}

// Which choice is lit: the running session's, or 직접 while its field is open; else none.
int ChoiceIndex() {
    constexpr int kTyped = int(std::size(kChoices)) - 1;
    if (g_panel->custom) return kTyped;
    if (!g_s.on) return -1;
    if (!IsChoice(g_s.minutes)) return kTyped;
    return int(std::ranges::find(kChoices, g_s.minutes) - std::begin(kChoices));
}

std::wstring StatusLine() {
    return g_s.on ? ModeName(g_s.display) : std::wstring(T(L"꺼짐", L"Off"));
}

// Shows how much is left of the session. `move`: come there from what was shown, after
// something was picked; a second going by just shows the next.
void ShowShare(bool move) {
    auto& p = *g_panel;
    double from = p.share, share = g_s.on ? awake::ShareLeft(Left(), g_s.minutes) : 0;
    constexpr double kSeen = 0.001;  // of the whole, under a DIP on the gauge
    if (!move && from >= 0 && std::abs(share - from) < kSeen) return;
    p.share = share;
    if (move && from >= 0)
        p.meter.bar.Move(from, share);
    else
        p.meter.bar.Set(share);
}

// "13:00에 꺼짐"; empty without an end. Counted from the time left, so it also holds after the
// clock or the time zone was changed. A shift of less than a second is the two counters' own.
std::wstring EndWords() {
    if (!g_s.on || !g_s.deadline) return {};
    int64_t end = NowUnixMs() + Left();
    if (std::llabs(end - g_s.untilUnixMs) >= 1000) g_s.untilUnixMs = end;
    return Format(T(L"%s에 꺼짐", L"Off at %s"), awake::TimeOfDay(g_s.untilUnixMs).c_str());
}

// The time left changes every second; the rest only when something was picked.
void RefreshTime() {
    if (!g_panel || !g_panel->time || !g_s.on || !g_s.deadline) return;
    g_panel->time.Text(awake::Countdown(Left()));
    if (auto words = EndWords(); g_panel->end.Text() != words) g_panel->end.Text(words);
    ShowShare(false);
}

// ---- what the window says and does ------------------------------------------------------

PCWSTR CoffeeName() {
    return T(L"커피", L"Coffee");
}

PCWSTR TimeTitle() {
    return T(L"시간", L"Duration");
}

std::vector<std::wstring> TimeNames() {
    return {T(L"계속", L"Indefinitely"), T(L"30분", L"30 min"), T(L"1시간", L"1 hr"), T(L"2시간", L"2 hr"),
            T(L"직접", L"Custom")};
}

PCWSTR MinutesLabel() {
    return T(L"몇 분 동안", L"How long");
}

PCWSTR MinutesUnit() {
    return T(L"분", L"min");
}

PCWSTR StartLabel() {
    return T(L"시작", L"Start");
}

PCWSTR ScreenLabel() {
    return T(L"화면도 켜 두기", L"Keep screen on");
}

PCWSTR ModeNote() {
    return g_s.display ? T(L"화면이 꺼지거나 잠기지 않고, PC도 잠들지 않습니다.",
                           L"Prevents the screen from turning off or locking, and keeps your PC awake.")
                       : T(L"PC는 잠들지 않지만 화면은 평소처럼 꺼질 수 있습니다.",
                           L"Keeps your PC awake, while allowing the screen to turn off as usual.");
}

// A press need not move the focus out of the field, so take what is typed even without LostFocus.
void TakeTyped() {
    if (g_panel && g_panel->custom && g_panel->takeTyped) g_panel->takeTyped();
}

void PowerTurned(bool on) {
    if (!g_panel) return;
    TakeTyped();
    if (on)
        TurnOn(g_panel->custom ? g_panel->typed : g_config.minutes, g_s.display);
    else
        TurnOff();
}

// How long: picking one starts it, or starts it again from now.
void TimePicked(int i) {
    if (!g_panel) return;
    g_panel->custom = kChoices[i] < 0;
    if (g_panel->custom) {
        bool reveal = g_panel->choices.s->keys[i].FocusState() != wux::FocusState::Keyboard;
        RefreshPanel();
        if (reveal && bloom::Moves()) {
            wuxm::TranslateTransform shift;
            g_panel->field.RenderTransform(shift);
            ui::Glide(shift, L"Y", -bloom::motion::kStep, 0);
        }
    } else {
        TurnOn(kChoices[i], g_s.display);
    }
}

// Starts with the minutes in the field; nothing when it was left empty.
void StartTyped() {
    TakeTyped();
    if (g_panel && g_panel->custom) TurnOn(g_panel->typed, g_s.display);
}

// How: the screen too, or the system only. Applies to the running session; the next one
// starts from the setting in Bloom again.
void ScreenTurned(bool on) {
    TakeTyped();
    SetDisplay(on);
}

// ---- the page ---------------------------------------------------------------------------

// The countdown and its end time share a baseline. Without a deadline a state takes their place.
ui::Meter TimeMeter(const bloom::Look& look, const bloom::Tones& tones) {
    auto& p = *g_panel;
    const auto& type = look.type.figure;
    p.countdown = ui::Columns({0, -1}, 8);
    p.time = ui::Figure(awake::Countdown(Left()), type);
    p.time.Measure({INFINITY, INFINITY});
    double line = std::max<double>(type.size, std::ceil(p.time.DesiredSize().Height));
    p.countdown.Children().Append(p.time);
    p.end = ui::Unit(L"", look.type.aside, line);
    wuxc::Border end;
    end.Height(line);
    end.VerticalAlignment(wux::VerticalAlignment::Center);
    end.Child(p.end);
    p.countdown.Children().Append(ui::InColumn(end, 1));
    // Keep the wall-clock time with the countdown even at the longest duration and large text scales.
    wuxc::Viewbox fit;
    fit.StretchDirection(wuxc::StretchDirection::DownOnly);
    fit.HorizontalAlignment(wux::HorizontalAlignment::Left);
    fit.Child(p.countdown);
    auto meter = ui::MakeMeter(look, tones.accent, fit, std::max<double>(look.size.figureRow, line));
    p.state = ui::Text(L"", look.type.state);
    meter.root.Children().Append(p.state);
    return meter;
}

// The minutes to type, a row that 직접 opens.
wux::FrameworkElement MinutesField(const bloom::Look& look, const bloom::Tones& tones) {
    auto& p = *g_panel;
    ui::NumberSpec spec{.value = p.typed, .lo = 1, .hi = kMaxMinutes, .unit = MinutesUnit(), .height = look.size.main};
    spec.changed = [](int v) {
        if (g_panel) g_panel->typed = v;
    };
    spec.enter = StartTyped;
    auto field = ui::MakeNumberField(g_keep, look, tones, spec);
    wux::Automation::AutomationProperties::SetName(field.box, MinutesLabel());
    p.takeTyped = field.take;
    auto row = ui::Columns({-1, 0, 0}, 8);
    row.Children().Append(ui::Text(MinutesLabel(), look.type.label));
    row.Children().Append(ui::InColumn(field.root, 1));
    auto start = ui::MakeButton(g_keep, look, tones, ui::Kind::kPlain, L"", StartLabel(), StartTyped, spec.height);
    row.Children().Append(ui::InColumn(start.root, 2));
    return row;
}

// Each name takes its own width and the same share of the room left over. In particular, "Indefinitely" needs
// more than a fifth of a row, while the two hours need much less.
ui::Segment TimeChoices(const bloom::Look& look) {
    int on = ChoiceIndex();
    // Checked changes the duration immediately. The Click from that same activation is
    // not a second request to restart it. Arrow navigation can raise Checked without Click.
    auto changed = std::make_shared<int>(-1);
    auto pick = [changed](int i) {
        if (kChoices[i] > 0) {
            *changed = i;
            g_thread.Post([changed] { *changed = -1; });
        }
        TimePicked(i);
    };
    auto choices = ui::MakeSegment(g_keep, look, TimeNames(), on, pick, {.pad = 0});
    auto columns = choices.root.ColumnDefinitions();
    double width = ui::Inner(look, look.size.window) - 2 * look.size.segWell;
    double words = 0;
    for (auto column : columns) words += column.MinWidth();
    // Leave some air even at large text scales, without shrinking the targets or cutting a name.
    double scale = words > 0 ? std::min(1.0, (width - 6 * columns.Size()) / words) : 1;
    double extra = (width - words * scale) / columns.Size();
    for (uint32_t i = 0; i < columns.Size(); ++i) {
        auto column = columns.GetAt(i);
        double share = column.MinWidth() * scale + extra;
        if (scale < 1) {
            auto label = choices.s->labels[i];
            label.FontSize(label.FontSize() * scale);
            column.MinWidth(0);
        }
        column.Width({share, wux::GridUnitType::Star});
    }

    for (int i = 0; i < int(std::size(kChoices)); ++i) {
        if (kChoices[i] <= 0) continue;
        ui::OnClick(g_keep, choices.s->keys[i], [changed, i] {
            if (std::exchange(*changed, -1) != i && g_panel && ChoiceIndex() == i) TimePicked(i);
        });
    }
    ui::SetTip(look, choices.root, TimeTitle());
    return choices;
}

// Keep the controls and their keyboard focus alive through a change. A new page would
// replace the switch thumb and the moving choice before either had a chance to travel.
void RefreshPanel() {
    if (!g_panel) return;
    auto& p = *g_panel;
    const bloom::Look& look = LookOf(p.dark);
    const bloom::Tones& tones = g_tones[p.dark];
    p.power.IsChecked(g_s.on);
    p.display.IsChecked(g_s.display);
    ui::SetTip(look, p.power, StatusLine());
    wux::Automation::AutomationProperties::SetName(p.power, CoffeeName());
    wux::Automation::AutomationProperties::SetHelpText(p.power, StatusLine());
    ui::SetTip(look, p.screen, ModeNote());
    wux::Automation::AutomationProperties::SetHelpText(p.display, ModeNote());
    auto cup = CupOutline(look.size.headIcon, g_s.on ? tones.onInk : look.text);
    p.seat.Child(ui::Seat(look, cup, g_s.on ? tones.on : 0));
    int choice = ChoiceIndex();
    if (p.choices.s->on != choice) p.choices.Select(choice, true);
    p.field.Visibility(p.custom ? wux::Visibility::Visible : wux::Visibility::Collapsed);

    bool timed = g_s.on && g_s.deadline;
    p.countdown.Visibility(timed ? wux::Visibility::Visible : wux::Visibility::Collapsed);
    p.state.Visibility(timed ? wux::Visibility::Collapsed : wux::Visibility::Visible);
    p.meter.bar.root.Opacity(timed ? 1 : 0);  // reserve the same space for a state with no deadline
    if (timed) {
        p.time.Text(awake::Countdown(Left()));
        p.end.Text(EndWords());
    } else {
        p.state.Text(g_s.on ? T(L"계속 켜 둠", L"Until turned off") : T(L"꺼짐", L"Off"));
    }
    ui::FitBubble(look, g_look.glass, p.bubble);
    ShowShare(true);
}

void BuildPage() {
    auto& p = *g_panel;
    const bloom::Look& look = LookOf(p.dark);
    const bloom::Tones& tones = g_tones[p.dark];
    ReleaseHandlers();
    p.power = ui::Switch(g_keep, look, tones, g_s.on, PowerTurned);
    p.seat = wuxc::Border();
    p.meter = TimeMeter(look, tones);
    auto how = ui::VStack(0);
    p.choices = TimeChoices(look);
    how.Children().Append(p.choices.root);
    p.field = MinutesField(look, tones);
    p.field.Margin({0, look.size.apart, 0, 0});
    how.Children().Append(p.field);
    p.display = ui::Switch(g_keep, look, tones, g_s.display, ScreenTurned, ScreenLabel());
    p.screen = ui::OptionRow(look, nullptr, ScreenLabel(), L"", {p.display});
    p.screen.Margin({0, look.size.apart, 0, 0});
    p.screen.Background(ui::Brush(0));  // so the tooltip shows anywhere on the row
    how.Children().Append(p.screen);

    auto body = ui::Groups(look, {{.content = p.meter.root}, {.content = how, .title = TimeTitle(), .flush = true}});
    auto page = ui::VStack(0);  // the head, and what scrolls where the screen is too low for it
    page.Children().Append(ui::Head(look, p.seat, CoffeeName(), {p.power}));
    // Measure with the custom field visible so revealing it never outgrows the screen.
    page.Children().Append(ui::FitRoom(look, body, ui::Inner(look, look.size.window), ui::PageRoom(look, p.room)));
    p.pageHost.Child(page);
    RefreshPanel();
}

// The window's content for the state in g_panel and g_s.
void BuildPanel() {
    auto& p = *g_panel;
    const bloom::Look& look = LookOf(p.dark);
    p.pageHost = wuxc::Border();
    p.bubble = ui::Bubble(look, g_look.glass, look.size.window, p.pageHost);
    BuildPage();
}

// Draws the open window again in the other theme. Its size stays, so it does not move.
void TurnPanel(bool dark) {
    TakeTyped();
    auto& p = *g_panel;
    p.dark = dark;
    BuildPanel();
    p.flyout.Content(p.bubble);
    if (!p.shade.window) return;  // still opening, or already on its way out
    p.bubble.UpdateLayout();
    ShowShade();
}

void ClosePanel() {
    if (!g_panel) return;
    auto panel = std::move(g_panel);
    g_panelClosedAt = GetTickCount64();
    HoldTaskbar(nullptr);
    ReleaseHandlers();
    UpdateTicker();
    panel->opened.revoke();
    panel->closing.revoke();
    panel->closed.revoke();
    panel->shade.Drop();
    try {
        if (panel->flyout) panel->flyout.Hide();
    } catch (...) {
    }
}

void TogglePanel(Widget& w) {
    if (g_panel) {
        ClosePanel();
        return;
    }
    if (GetTickCount64() - g_panelClosedAt < 300) return;  // the press that just closed it
    if (!g_s.on) RefreshAccent();
    g_rule.CloseOthers();
    HoldTaskbar(w.taskbar);
    g_panel = std::make_unique<PanelState>();
    auto& p = *g_panel;
    p.taskbar = w.taskbar;
    p.dark = DarkOn(w.root);
    p.custom = g_s.on && !IsChoice(g_s.minutes);
    p.typed = p.custom ? g_s.minutes : g_config.custom;
    auto bar = LookAtTaskbar(w.taskbar);
    p.room = ui::FlyoutRoom(w.root, bar.monitor, bar.work, bar.bar, TaskbarSide(bar) != 0);
    BuildPanel();
    p.flyout = ui::BareFlyout(p.bubble);
    p.opened = p.flyout.Opened(winrt::auto_revoke, [](auto&&, auto&&) {
        ui::AllowHostBackdrop();
        if (g_panel) ShowShade();
    });
    // The shadows go as the window starts to: Closed comes only once it has faded out.
    p.closing = p.flyout.Closing(winrt::auto_revoke, [](wf::IInspectable const& sender, auto&&) {
        if (g_panel && g_panel->flyout == sender.try_as<wuxc::Flyout>()) g_panel->shade.Drop();
    });
    p.closed = p.flyout.Closed(winrt::auto_revoke, [](wf::IInspectable const& sender, auto&&) {
        if (g_panel && g_panel->flyout == sender.try_as<wuxc::Flyout>()) {
            g_panel.reset();
            g_panelClosedAt = GetTickCount64();
            HoldTaskbar(nullptr);
            ReleaseHandlers();
            UpdateTicker();
        }
    });
    ShowFlyout(w, p.flyout);
    UpdateTicker();
}

// A right click raises both ContextRequested and RightTapped; the second is the same press.
void ToggleFromMenu() {
    uint64_t now = GetTickCount64();
    if (now - g_menuAt < 300) return;
    g_menuAt = now;
    if (!g_s.on && !g_panel) RefreshAccent();
    Toggle();
}

// ============================================================================
// The ticker, the tick that keeps the widget in place, start and stop
// ============================================================================

// While on for a set time: the time left in the open window and beside the cup, which count
// seconds, and in the tooltip, which counts minutes. So the ticker runs once a second only
// while one of the first two shows; else each tick is set for the moment the tooltip's minute
// changes.
winrt::Windows::System::DispatcherQueueTimer g_ticker{nullptr};
winrt::Windows::System::DispatcherQueueTimer g_timer{nullptr};
winrt::Windows::System::DispatcherQueueTimer::Tick_revoker g_tickerTick, g_timerTick;
bool g_tickerEachSecond = false;  // the ticker is set to repeat each second

// Milliseconds until the tooltip's time reads differently (Duration): just past the next
// whole minute left, or the end when that comes first. With no time left the session is
// about to be turned off (OnTimeUp), and the ticker idles at a second as it used to.
int64_t UntilNextMinute() {
    int64_t left = Left();
    if (left <= 0) return 1000;
    int64_t rem = left % 60000;
    return rem == 0 ? std::min<int64_t>(60000, left) : std::min(rem + 1, left);
}

// Called whenever the session or the window changed, and after each tick set for a minute.
void UpdateTicker() {
    if (!g_ticker) return;
    if (!(g_s.on && g_s.deadline)) {
        g_ticker.Stop();
        g_tickerEachSecond = false;
        return;
    }
    if (g_panel) {
        if (!g_tickerEachSecond) {
            g_ticker.Stop();
            g_ticker.Interval(std::chrono::seconds(1));
            g_tickerEachSecond = true;
        }
        g_ticker.Start();
        return;
    }
    g_tickerEachSecond = false;
    g_ticker.Stop();
    g_ticker.Interval(std::chrono::milliseconds(UntilNextMinute()));
    g_ticker.Start();
}

// Shows the time left wherever one shows.
void ShowTimeLeft() {
    PaintWidgets();
    RefreshTime();
    if (!g_tickerEachSecond) UpdateTicker();  // for the next minute
}

// With the theme "system" Windows may have changed between light and dark since the last look:
// a widget drawn in the other theme is painted again, and so is the open window.
void FollowTheme() {
    PaintWidgets();
    if (!g_panel) return;
    auto w = std::ranges::find_if(g_widgets, [](auto& w) { return w->taskbar == g_panel->taskbar; });
    if (w == g_widgets.end()) return;
    if (bool dark = DarkOn((*w)->root); dark != g_panel->dark) TurnPanel(dark);
}

void RestyleCoffee() {
    PaintWidgets(true);
    TakeTyped();
    if (g_panel) ui::Repage(g_panel->pageHost, [] { BuildPage(); });
}

void Tick() {
    if (g_unloading) return;
    if (g_stateUnread) {
        RestoreState();
        if (g_s.on) Apply();
    }
    if (RefreshAccent()) RestyleCoffee();
    PlaceWidgets();
    FollowTheme();
    if (g_panel) g_panel->shade.Follow();
}

void Start() {
    if (!g_thread.Take()) {
        Wh_Log(L"no dispatcher queue on the taskbar thread");
        return;
    }
    g_look = ReadLook();
    MixTones();
    RefreshAccent();
    g_config = ReadConfig();
    g_s.display = g_config.display;
    if (!g_rule.Start(ModuleInstance(), kFlyoutClass, [] {
            if (!g_unloading) ClosePanel();
        }))
        Wh_Log(L"flyout window not created: %u", GetLastError());
    RestoreState();
    auto queue = g_thread.Queue();
    g_ticker = queue.CreateTimer();
    g_ticker.Interval(std::chrono::seconds(1));
    g_tickerTick = g_ticker.Tick(winrt::auto_revoke, [](auto&&, auto&&) {
        if (!g_unloading) ShowTimeLeft();
    });
    PlaceWidgets();
    if (g_s.on) Apply();
    g_timer = queue.CreateTimer();
    g_timer.Interval(std::chrono::seconds(5));
    g_timerTick = g_timer.Tick(winrt::auto_revoke, [](auto&&, auto&&) { Tick(); });
    g_timer.Start();
}

// A clean unload (the add-on turned off, Bloom gone, an update) ends the session for good:
// the add-on turned on again later starts asleep. An Explorer that crashes or restarts never
// gets here, so its session is picked up by the next Explorer.
void Stop() {
    for (auto* tick : {&g_timerTick, &g_tickerTick}) tick->revoke();
    for (auto* timer : {&g_timer, &g_ticker}) {
        if (*timer) {
            timer->Stop();
            *timer = nullptr;
        }
    }
    ClosePanel();
    for (auto& w : g_widgets) DropWidget(*w);
    g_widgets.clear();
    g_rule.Stop();
    if (g_s.on) {
        g_s.on = false;
        g_s.id++;
        Order(false, false, 0, g_s.id);
        SaveState();
    }
}

}  // namespace

#ifndef BLOOM_WIDGET
BOOL Wh_ModInit() {
    Wh_Log(L">");
    if (!HookTaskbarDll()) {
        Wh_Log(L"taskbar symbols missing");
        return FALSE;
    }
    return TRUE;
}

void Wh_ModAfterInit() {
    Wh_Log(L">");
    bloom::tray::StartOn<Start>(PrimaryTaskbar());
}

void Wh_ModBeforeUninit() {
    Wh_Log(L">");
    g_unloading = true;
    g_thread.Finish(Stop);
}

void Wh_ModUninit() {
    Wh_Log(L">");
    StopAwakeThread();
    g_thread.Drain(3000);
}
#endif

BOOL Wh_ModSettingsChanged(BOOL* bReload) {
    *bReload = FALSE;
    Appearance look = ReadLook();
    Config config = ReadConfig();
    g_thread.Post([look, config] {
        bool display = config.display != g_config.display;
        bool restyled = look.style != g_look.style || look.glass != g_look.glass;
        g_look = look;
        if (restyled) MixTones();
        g_config = config;
        ClosePanel();  // the window opens again in the new look
        // A new way of keeping awake applies to the running session too; its time stays.
        if (display && g_s.on)
            SetDisplay(config.display);
        else if (!g_s.on)
            g_s.display = config.display;
        PaintWidgets(true);
    });
    return TRUE;
}
