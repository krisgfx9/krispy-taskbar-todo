// To-do (Todo.exe): a small to-do list in the tray. The icon is a checklist with the number of open items on a badge.
// A click opens the list (type and press Enter to add; click an item to tick it off, the x to delete it, right-click
// for edit / move to top); the right-click menu on the icon lists the open items, and choosing one ticks it off. The
// list is a Markdown checklist in %APPDATA%\WirelessBattery\todo.md, so it can be edited anywhere. A widget on the
// taskbar shows the next item (shared/taskbar_widget.h): its circle ticks it off, the rest opens the list. Nothing
// runs while the list is closed but one timer for the next reminder (and, with the widget, its follow timer). Answers the other Krispy apps per shared/krispy_sync.h. See apps/todo/README.md.
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "i18n.h"
#include "krispy_sync.h"
#include "memory_trim.h"
#include "settings_page.h"
#include "taskbar_widget.h"
#include "todo_model.h"
#include "tray_basics.h"
#include "tray_draw.h"

// libstdc++'s default terminate handler prints the demangled exception type: ~55 KB of demangler this app does not
// need (as in the hub).
namespace __gnu_cxx {
void __verbose_terminate_handler() { std::abort(); }
}  // namespace __gnu_cxx

namespace {

constexpr krispy::AppId kSelf = krispy::AppId::Todo;
constexpr const wchar_t* kAppName = L"To-do";
constexpr const wchar_t* kRunValue = L"KrispyTodo";
constexpr UINT WM_TRAY = WM_APP + 1;
constexpr UINT WM_OPEN = WM_APP + 2;  // a second start of Todo.exe: open the list (wParam 1: the quick-add box)
constexpr UINT ICON_ID = 1;
constexpr UINT_PTR TIMER_PROMOTE = 2, TIMER_DUE = 3, TIMER_SAVE = 7, TIMER_RELOAD = 8, TIMER_WATCH = 9;  // 4: alert::TIMER_WAIT
constexpr int HOTKEY_ID = 1;
constexpr int kMenuItems = 15;  // open items listed in the tray menu
enum : UINT {
    ID_OPEN = 100, ID_CLEAR, ID_FILE, ID_AUTOSTART, ID_EXIT, ID_SOUND, ID_W_SHOW, ID_W_TIME, ID_W_COUNT, ID_W_HIDE,
    ID_WIDTH_FIRST = 150,    // + 0..2
    ID_WIDGET_FIRST = 900,   // + 0..63: taskbar_widget's position and look items
    ID_BADGE_FIRST = 170,    // + Badge
    ID_MORNING_FIRST = 180,  // + hour (..203)
    ID_QUICK = 210, ID_ALERT_CARD, ID_ALERT_NOTIFY, ID_NATURAL, ID_SETTINGS,
    ID_SNOOZE_FIRST = 220,   // + Snooze
    ID_HOTKEY_FIRST = 230,   // + index in kHotkeys
    ID_ITEM_FIRST = 1000,
};
// What the tray icon's badge counts.
enum Badge : int { kBadgeOpen = 0, kBadgeOverdue = 1, kBadgeOff = 2 };
constexpr int kWidths[] = { 160, 220, 300 };  // the most the widget grows to with its text (at 100 %): narrow, medium, wide
constexpr int kMornings[] = { 7, 8, 9, 10 };
// The quick-add shortcut: off, or one of these.
struct Hotkey { UINT mods, key; const wchar_t* name; };
constexpr Hotkey kHotkeys[] = { { 0, 0, L"" },
                                { MOD_CONTROL | MOD_ALT, 'T', L"Ctrl+Alt+T" },
                                { MOD_WIN | MOD_ALT, 'T', L"Win+Alt+T" },
                                { MOD_WIN | MOD_ALT, 'N', L"Win+Alt+N" } };
constexpr int kHotkeyCount = (int)(sizeof(kHotkeys) / sizeof(kHotkeys[0]));
// How long a snooze puts a reminder off.
enum Snooze : int { kSnooze10 = 0, kSnooze60 = 1, kSnoozeTomorrow = 2 };

HINSTANCE g_inst;
HWND g_hwnd;
UINT g_taskbarCreatedMsg;
bool g_light = false;
tray_basics::Tray g_tray;
HICON g_icon = nullptr;
int g_iconKey = -1;
int g_promoteTries = 0;

// ---- settings ------------------------------------------------------------------------------------

int g_badge = kBadgeOpen;
bool g_sound = true;  // the reminder notification's sound
bool g_card = true;   // reminders on a card of our own (Done / Snooze) rather than a Windows notification
int g_hotkey = -1;    // kHotkeys; -1 until chosen: the first one no other app has
bool g_hotkeyOk = false;  // registered (false: off, or taken by another app)
struct WidgetSettings {
    bool show = true;       // the next item on the taskbar
    bool time = true;       // its reminder
    bool count = true;      // "3 more"
    bool hideEmpty = false; // nothing shown when the list is empty
    int width = 1;          // kWidths
} g_w;

using tray_basics::LoadDword;
using tray_basics::SaveDword;

int Clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

void LoadSettings() {
    g_badge = Clamp((int)LoadDword(L"TodoBadge", kBadgeOpen), 0, 2);
    g_sound = LoadDword(L"TodoSound", 1) != 0;
    g_card = LoadDword(L"TodoReminderCard", 1) != 0;
    todo::NaturalDates() = LoadDword(L"TodoNaturalDates", 1) != 0;
    DWORD key = LoadDword(L"TodoHotkey", 0xFFFF);
    g_hotkey = key == 0xFFFF ? -1 : Clamp((int)key, 0, kHotkeyCount - 1);
    todo::MorningHour() = Clamp((int)LoadDword(L"TodoMorningHour", 9), 0, 23);
    g_w.show = LoadDword(L"TodoWidget", 1) != 0;
    g_w.time = LoadDword(L"TodoWidgetTime", 1) != 0;
    g_w.count = LoadDword(L"TodoWidgetCount", 1) != 0;
    g_w.hideEmpty = LoadDword(L"TodoWidgetHideEmpty", 0) != 0;
    g_w.width = Clamp((int)LoadDword(L"TodoWidgetWidth", 1), 0, 2);
}

void SaveSettings() {
    SaveDword(L"TodoBadge", (DWORD)g_badge);
    SaveDword(L"TodoSound", g_sound);
    SaveDword(L"TodoReminderCard", g_card);
    SaveDword(L"TodoNaturalDates", todo::NaturalDates());
    if (g_hotkey >= 0) SaveDword(L"TodoHotkey", (DWORD)g_hotkey);
    SaveDword(L"TodoMorningHour", (DWORD)todo::MorningHour());
    SaveDword(L"TodoWidget", g_w.show);
    SaveDword(L"TodoWidgetTime", g_w.time);
    SaveDword(L"TodoWidgetCount", g_w.count);
    SaveDword(L"TodoWidgetHideEmpty", g_w.hideEmpty);
    SaveDword(L"TodoWidgetWidth", (DWORD)g_w.width);
}

// ---- the list and its file ----------------------------------------------------------------------

std::vector<todo::Item> g_items;
FILETIME g_fileTime{};  // the file's last write time when we last read or wrote it
bool g_unread = false;  // the file is there but could not be read (locked, too big): never write over it meanwhile
int g_saveTries = 0;    // a save that failed (the file held by another app) is tried again a few times

std::wstring ListPath() {
    wchar_t appdata[MAX_PATH] = {};
    SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, appdata);  // needs no uuid library, unlike FOLDERID_*
    return std::wstring(appdata) + L"\\WirelessBattery\\todo.md";
}

bool FileTime(const std::wstring& path, FILETIME& t) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return false;
    t = a.ftLastWriteTime;
    return true;
}

namespace popup {
void Reloaded();
}

// A file that is there but cannot be read (another app has it locked while it saves, it is too big, a read fails)
// leaves the list as it was and is tried again: an empty list here would be written over the file by the next change.
void Load() {
    std::wstring path = ListPath();
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {  // no list yet, or it was deleted
            g_items.clear();
            g_fileTime = {};
            g_unread = false;
            popup::Reloaded();
        } else {
            g_unread = true;
            SetTimer(g_hwnd, TIMER_RELOAD, 1000, nullptr);
        }
        return;
    }
    LARGE_INTEGER size{};
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart >= 0 && size.QuadPart < 4 * 1024 * 1024;
    std::vector<todo::Item> items;
    if (ok && size.QuadPart > 0) {
        std::string bytes((size_t)size.QuadPart, '\0');
        DWORD got = 0;
        ok = ReadFile(f, bytes.data(), (DWORD)bytes.size(), &got, nullptr) != FALSE;
        if (ok) {
            bytes.resize(got);
            int n = MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
            std::wstring text((size_t)n, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, bytes.data(), (int)bytes.size(), text.data(), n);
            items = todo::Parse(text);
        }
    }
    CloseHandle(f);
    if (!ok) {
        g_unread = true;
        if (size.QuadPart < 4 * 1024 * 1024) SetTimer(g_hwnd, TIMER_RELOAD, 1000, nullptr);  // too big stays too big
        return;
    }
    g_items.swap(items);
    g_unread = false;
    KillTimer(g_hwnd, TIMER_RELOAD);
    FileTime(path, g_fileTime);
    popup::Reloaded();  // an open list shows the new items (its rows are indexes into g_items)
}

// Reads the file again when something else changed it (an editor, a sync tool).
void ReloadIfChanged() {
    if (g_unread) { Load(); return; }
    FILETIME t{};
    if (!FileTime(ListPath(), t)) {
        if (g_fileTime.dwLowDateTime || g_fileTime.dwHighDateTime) Load();  // deleted
        return;
    }
    if (CompareFileTime(&t, &g_fileTime) != 0) Load();
}

// Written to a temporary file first and moved over the list, so a crash or a full disk never leaves half a list.
void Save(bool retry = false) {
    if (!retry) g_saveTries = 0;
    if (g_unread) Load();  // try once more to read it first
    if (g_unread) return;  // the file we could not read stays as it is (the change shows until the app ends)
    std::wstring path = ListPath(), dir = path.substr(0, path.find_last_of(L'\\'));
    CreateDirectoryW(dir.c_str(), nullptr);
    std::wstring text = todo::Serialize(g_items);
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string bytes((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), bytes.data(), n, nullptr, nullptr);
    std::wstring tmp = path + L".tmp";
    HANDLE f = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD put = 0;
    if (f == INVALID_HANDLE_VALUE) {
        if (++g_saveTries <= 10) SetTimer(g_hwnd, TIMER_SAVE, 2000, nullptr);
        return;
    }
    bool ok = WriteFile(f, bytes.data(), (DWORD)bytes.size(), &put, nullptr) && put == bytes.size();
    ok = FlushFileBuffers(f) && ok;
    CloseHandle(f);
    if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        FileTime(path, g_fileTime);
        g_saveTries = 0;
        KillTimer(g_hwnd, TIMER_SAVE);
        return;
    }
    DeleteFileW(tmp.c_str());
    // Another app holds the file (an editor without delete sharing, a sync tool): try again shortly.
    if (++g_saveTries <= 10) SetTimer(g_hwnd, TIMER_SAVE, 2000, nullptr);
}

void OpenFile() {
    std::wstring path = ListPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) Save();
    // Notepad rather than the .md handler: one is always there and it opens instantly.
    ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}

// ---- times ---------------------------------------------------------------------------------------

std::int64_t Now() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return todo::Pack({ t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute });
}

// A reminder as people say it: "17:00" today, "Tomorrow 9:00", "Fri 9:00" this week, "24 Dec 9:00" later, and
// "30 Jan 2029 9:00" in another year (in the user's own time and date format).
std::wstring DueText(std::int64_t due, std::int64_t now) {
    todo::When w = todo::Unpack(due);
    SYSTEMTIME st{};
    st.wYear = (WORD)w.y, st.wMonth = (WORD)w.mo, st.wDay = (WORD)w.d, st.wHour = (WORD)w.h, st.wMinute = (WORD)w.mi;
    wchar_t time[64] = {}, date[64] = {};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, time, ARRAYSIZE(time));
    std::int64_t day = todo::DayOf(due), today = todo::DayOf(now);
    if (day == today) return time;
    if (day == todo::AddDays(today, 1)) return std::wstring(T(L"Tomorrow")) + L" " + time;
    if (day == todo::AddDays(today, -1)) return std::wstring(T(L"Yesterday")) + L" " + time;
    bool thisWeek = day > today && day < todo::AddDays(today, 7);
    const bool otherYear = w.y != todo::Unpack(now).y;
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, thisWeek ? L"ddd" : otherYear ? L"d MMM yyyy" : L"d MMM", date, ARRAYSIZE(date), nullptr);
    return std::wstring(date) + L" " + time;
}

// "daily", "weekdays", "weekly", "monthly" (empty: once).
std::wstring RepeatLabel(int r) {
    switch (r) {
        case todo::kDaily: return T(L"daily");
        case todo::kWeekdays: return T(L"weekdays");
        case todo::kWeekly: return T(L"weekly");
        case todo::kMonthly: return T(L"monthly");
        default: return L"";
    }
}

// An item's reminder as shown: "Tomorrow 9:00 AM", "Mon 9:30 AM, weekly".
std::wstring WhenText(std::int64_t due, int repeat, std::int64_t now) {
    std::wstring s = DueText(due, now);
    if (repeat != todo::kOnce) s += L", " + RepeatLabel(repeat);
    return s;
}
std::wstring ItemWhen(const todo::Item& it, std::int64_t now) { return WhenText(it.due, it.repeat, now); }

// ---- small things the windows share --------------------------------------------------------------

UINT MonitorDpi(HMONITOR mon) {
    using Fn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static HMODULE shcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    static Fn fn = shcore ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(shcore, "GetDpiForMonitor"))) : nullptr;
    UINT dx = 96, dy = 96;
    if (!fn || FAILED(fn(mon, 0, &dx, &dy)) || !dx) dx = 96;
    return dx;
}

void SaveSettings();

void RegisterQuickHotkey() {
    UnregisterHotKey(g_hwnd, HOTKEY_ID);
    if (g_hotkey < 0) {  // the first start: the first shortcut that is free, kept from then on
        for (int i = 1; i < kHotkeyCount && g_hotkey < 0; ++i)
            if (RegisterHotKey(g_hwnd, HOTKEY_ID, kHotkeys[i].mods | MOD_NOREPEAT, kHotkeys[i].key)) g_hotkey = i;
        g_hotkeyOk = g_hotkey > 0;
        if (g_hotkey < 0) g_hotkey = 1;
        SaveSettings();
        return;
    }
    const Hotkey& k = kHotkeys[g_hotkey];
    g_hotkeyOk = k.key && RegisterHotKey(g_hwnd, HOTKEY_ID, k.mods | MOD_NOREPEAT, k.key);
}

// Puts a reminder off: 10 minutes or an hour from now, or tomorrow morning.
void SnoozeItem(todo::Item& it, int kind) {
    std::int64_t now = Now();
    it.due = kind == kSnooze10 ? todo::AddMinutes(now, 10)
           : kind == kSnooze60 ? todo::AddMinutes(now, 60)
                               : todo::AtTime(todo::AddDays(todo::DayOf(now), 1), todo::MorningHour(), 0);
    it.done = false;
}

namespace alert {
void Sync();
void Add(const std::vector<int>& items);
}

// ---- tray icon -----------------------------------------------------------------------------------

void UpdateIcon(bool force = false);
void UpdateWidget();

// The checklist glyph; with open items, their number on a badge in the corner (cut out of the glyph): blue, or red
// while a reminder is overdue.
HICON DrawIcon(int S, int open, bool overdue) {
    // The badge counts the open items (red while one is overdue), or only the overdue ones, or nothing.
    if (g_badge == kBadgeOff) open = 0;
    tray_draw::Image img(S);
    tray_draw::Rgb fg = g_light ? tray_draw::Rgb{ 0, 0, 0 } : tray_draw::Rgb{ 255, 255, 255 };
    const wchar_t glyph[2] = { (wchar_t)0xE9D5, 0 };  // CheckList
    if (open <= 0) {
        img.Text(glyph, tray_draw::IconFace(), FW_NORMAL, 0, 0, (float)S, (float)S, fg);
        return img.ToIcon();
    }
    img.Text(glyph, tray_draw::IconFace(), FW_NORMAL, 0, 0, S * 0.86f, S * 0.86f, fg);
    std::wstring n = open > 99 ? L"99+" : std::to_wstring(open);
    float bw = n.size() == 1 ? S * 0.62f : S * 0.80f, bh = S * 0.62f;
    float x0 = S - bw, y0 = S - bh, cut = std::max(1.0f, S / 16.0f);
    // the gap around the badge
    img.Shape({}, 1, [&](float px, float py) {
        return tray_draw::Image::RoundDist(px, py, x0 - cut, y0 - cut, (float)S + cut, (float)S + cut, bh / 2 + cut) <= 0;
    }, true);
    img.FillRound(x0, y0, (float)S, (float)S, bh / 2, overdue ? tray_draw::Rgb{ 220, 38, 38 } : tray_draw::Rgb{ 0, 120, 212 });
    float pad = bh * 0.2f;
    img.Text(n.c_str(), L"Segoe UI", FW_BOLD, x0 + pad * 0.7f, y0 + pad, bw - pad * 1.4f, bh - pad * 2, { 255, 255, 255 });
    return img.ToIcon();
}

// The tooltip names the item to do next (the soonest reminder, else the oldest), then how many are open.
void UpdateIcon(bool force) {
    const int S = tray_basics::TrayIconSize();
    const std::int64_t now = Now();
    int open = todo::OpenCount(g_items), late = todo::OverdueCount(g_items, now);
    bool overdue = late > 0;
    int badge = g_badge == kBadgeOverdue ? late : open;
    int key = badge * 1000 + S * 4 + (overdue ? 2 : 0) + (g_light ? 1 : 0) + g_badge * 1000000;
    std::wstring tip = std::wstring(kAppName) + L"\n";
    int next = todo::Next(g_items);
    if (next >= 0) {
        const todo::Item& it = g_items[next];
        std::wstring line = it.text.size() > 60 ? it.text.substr(0, 59) + L"\x2026" : it.text;
        if (it.due) line += L" (" + ItemWhen(it, now) + L")";
        tip += TF(it.due && it.due <= now ? L"Overdue: {item}" : L"Next: {item}", { { L"item", line } }) + L"\n";
    }
    if (open == 0) tip += T(L"Nothing to do");
    else if (open == 1) tip += T(L"1 thing to do");
    else tip += TF(L"{count} things to do", { { L"count", std::to_wstring(open) } });
    UpdateWidget();
    alert::Sync();
    if (!force && g_tray.added && key == g_iconKey) {
        g_tray.Show(g_icon, tip);
        return;
    }
    HICON icon = DrawIcon(S, badge, overdue);
    g_tray.Show(icon, tip);
    if (g_icon) DestroyIcon(g_icon);
    g_icon = icon;
    g_iconKey = key;
}

// ---- reminders -----------------------------------------------------------------------------------
// One timer, set for the next reminder only (at most an hour ahead, so a changed clock or a sleep is caught up): no
// polling. When reminders come due, one Windows notification names them; clicking it opens the list.

std::vector<std::wstring> g_notified;  // "text|due" of reminders already announced in this run

void ScheduleDue() {
    KillTimer(g_hwnd, TIMER_DUE);
    std::int64_t now = Now(), next = todo::NextDueAfter(g_items, now);
    if (!next) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::int64_t ms = (todo::ToMinutes(next) - todo::ToMinutes(now)) * 60000 - (t.wSecond * 1000 + t.wMilliseconds);
    ms = std::max<std::int64_t>(500, std::min<std::int64_t>(ms + 200, 3600000));
    SetTimer(g_hwnd, TIMER_DUE, (UINT)ms, nullptr);
}

void CheckDue() {
    const std::int64_t now = Now();
    std::vector<int> fresh;
    for (int i : todo::DisplayOrder(g_items)) {
        const todo::Item& it = g_items[i];
        if (it.done || !it.due || it.due > now) continue;
        std::wstring key = it.text + L"|" + std::to_wstring(it.due);
        if (std::find(g_notified.begin(), g_notified.end(), key) != g_notified.end()) continue;
        g_notified.push_back(key);
        fresh.push_back(i);
    }
    if (!fresh.empty() && g_card) {
        alert::Add(fresh);
    } else if (!fresh.empty()) {
        std::wstring title = fresh.size() == 1 ? std::wstring(T(L"Reminder"))
                                               : TF(L"{count} reminders", { { L"count", std::to_wstring(fresh.size()) } });
        std::wstring text;
        for (size_t k = 0; k < fresh.size() && k < 3; ++k) {
            const todo::Item& it = g_items[fresh[k]];
            if (k) text += L"\n";
            text += it.text + L" (" + ItemWhen(it, now) + L")";
        }
        if (fresh.size() > 3) text += L"\n" + TF(L"and {count} more", { { L"count", std::to_wstring(fresh.size() - 3) } });
        g_tray.Notify(title, text, g_sound);
    }
    UpdateIcon();
    ScheduleDue();
}

// ---- the reminder picker -------------------------------------------------------------------------
// The quick reminders, as typed after "@": the bell next to a to-do box and the quick-add box's chips offer them.

struct QuickWhen { const wchar_t* token; const wchar_t* label; };
std::vector<QuickWhen> QuickWhens() {
    std::vector<QuickWhen> w = { { L"30m", L"In 30 minutes" }, { L"1h", L"In 1 hour" } };
    SYSTEMTIME t;
    GetLocalTime(&t);
    if (t.wHour < 17 || (t.wHour == 17 && t.wMinute < 30)) w.push_back({ L"18:00", L"This evening" });
    w.push_back({ L"tomorrow", L"Tomorrow morning" });
    w.push_back({ L"mon", L"Next Monday" });
    return w;
}

// The reminder in typed text (0: none).
std::int64_t TypedDue(const std::wstring& typed) {
    std::wstring text;
    std::int64_t due = 0;
    todo::ParseTyped(typed, Now(), text, due);
    return due;
}
// What the field's preview says: the reminder and how it repeats ("" for none).
std::wstring TypedPreview(const std::wstring& typed) {
    std::wstring text;
    std::int64_t due = 0;
    int repeat = todo::kOnce;
    todo::ParseTyped(typed, Now(), text, due, repeat);
    return due ? WhenText(due, repeat, Now()) : L"";
}

std::wstring WindowText(HWND w) {
    int len = GetWindowTextLengthW(w);
    std::wstring s((size_t)len + 1, L'\0');
    GetWindowTextW(w, s.data(), len + 1);
    s.resize((size_t)len);
    return s;
}

// Sets the edit control's reminder to `token` ("" removes it); the caret goes where typing continues.
void SetFieldWhen(HWND field, const std::wstring& token) {
    std::wstring s = todo::WithWhen(WindowText(field), token, Now());
    SetWindowTextW(field, s.c_str());
    SendMessageW(GetParent(field), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(field), EN_CHANGE), (LPARAM)field);  // a multi-line edit does not
    int caret = !s.empty() && s[0] == L' ' ? 0 : (int)s.size();
    SetFocus(field);
    SendMessageW(field, EM_SETSEL, caret, caret);
}

// The bell's menu: the quick reminders with their times, "Pick a date and time..." (`canPick`; true comes back when it
// is chosen) and "No reminder" when there is one.
bool PickWhen(HWND owner, HWND field, POINT at, bool canPick = false) {
    const std::int64_t now = Now(), had = TypedDue(WindowText(field));
    std::vector<QuickWhen> whens = QuickWhens();
    HMENU m = CreatePopupMenu();
    for (size_t k = 0; k < whens.size(); ++k) {
        std::int64_t t = 0;
        todo::ParseWhen(whens[k].token, now, t);
        std::wstring label = std::wstring(T(whens[k].label)) + L"\t" + DueText(t, now);
        AppendMenuW(m, MF_STRING | (t == had ? MF_CHECKED | MFT_RADIOCHECK : 0), k + 1, label.c_str());
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    if (canPick) AppendMenuW(m, MF_STRING, 200, T(L"Pick a date and time..."));
    AppendMenuW(m, MF_STRING | MF_DISABLED, 0, (todo::NaturalDates() ? T(L"Or type it: \"at 5pm\", \"fri 9:00\", \"30 Dec\"") : T(L"Or type @ and a time: @17:00, @fri 9:00")));
    if (had) AppendMenuW(m, MF_STRING, 100, T(L"No reminder"));
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | (i18n::Rtl() ? TPM_LAYOUTRTL | TPM_RIGHTALIGN : 0);
    UINT cmd = TrackPopupMenu(m, flags, at.x, at.y, 0, owner, nullptr);
    DestroyMenu(m);
    if (cmd == 200) return true;
    if (cmd == 100) SetFieldWhen(field, L"");
    else if (cmd >= 1 && cmd <= whens.size()) SetFieldWhen(field, whens[cmd - 1].token);
    return false;
}

// ---- the list window ----------------------------------------------------------------------------

namespace popup {

const wchar_t* kClass = L"KrispyTodoList";
constexpr int kWidth = 360, kPad = 14, kRow = 36, kVisibleRows = 9, kFieldTop = 48, kFieldH = 36, kFooterH = 34;
constexpr int IDC_FIELD = 10;

HWND g_wnd, g_field;
HFONT g_font, g_strike, g_title, g_small, g_glyph;
int g_dpi = 96;
ULONGLONG g_closedAt = 0;  // the click on the tray icon that closed it must not open it again
int g_top = 0;             // the first row shown (scrolled)
int g_hot = -1;            // row under the mouse
bool g_hotX = false;       // ... and its x
bool g_hotClear = false, g_hotFile = false, g_hotBell = false;
// Dragging a row: open items without a reminder can be put in another order among themselves (the ones with a
// reminder are always soonest first). g_dragRow: the row pressed; g_dropSlot: the row it goes before.
int g_dragRow = -1, g_dropSlot = -1;
bool g_dragging = false;
POINT g_downPt{};
int g_editing = -1;        // index into g_items whose text is in the field; -1: the field adds
todo::Item g_editItem;     // that item as it was when the edit began: found again when the file is read anew
std::vector<int> g_order;  // display order (indexes into g_items)
RECT g_clearRect{}, g_fileRect{};
std::wstring g_preview;    // the reminder typed in the field, as a time ("Tomorrow 9:00"), shown left of the bell
HBRUSH g_fieldBrush = nullptr;

struct Rgb { int r, g, b; };
struct Theme { Rgb bg, hover, field, fieldBorder, text, dim, accent, onAccent; } g_t;

int Px(int v) { return MulDiv(v, g_dpi, 96); }
COLORREF Ref(Rgb c) { return RGB(c.r, c.g, c.b); }

Rgb Accent(bool light) {
    BYTE pal[32]{};
    DWORD sz = sizeof(pal);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY,
                     nullptr, pal, &sz) == ERROR_SUCCESS && sz >= 32) {
        int i = light ? 4 : 1;  // SystemAccentColorDark1 / SystemAccentColorLight2, as Windows' own controls
        return { pal[i * 4], pal[i * 4 + 1], pal[i * 4 + 2] };
    }
    return light ? Rgb{ 0, 95, 184 } : Rgb{ 153, 235, 255 };
}

void LoadTheme() {
    bool light = g_light;
    if (light) g_t = { { 249, 249, 249 }, { 237, 237, 237 }, { 255, 255, 255 }, { 216, 216, 216 }, { 26, 26, 26 }, { 110, 110, 110 }, Accent(true), { 255, 255, 255 } };
    else g_t = { { 32, 32, 32 }, { 45, 45, 45 }, { 44, 44, 44 }, { 62, 62, 62 }, { 240, 240, 240 }, { 160, 160, 160 }, Accent(false), { 0, 0, 0 } };
    if (g_fieldBrush) DeleteObject(g_fieldBrush);
    g_fieldBrush = CreateSolidBrush(Ref(g_t.field));
}

HFONT MakeFont(int dip, int weight, bool strike, const wchar_t* face) {
    return CreateFontW(-Px(dip), 0, 0, 0, weight, 0, 0, strike, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, face);
}

const wchar_t* UiFace() {
    static const wchar_t* face = [] {
        HDC dc = CreateCompatibleDC(nullptr);
        HFONT probe = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI Variable Text");
        HGDIOBJ o = SelectObject(dc, probe);
        wchar_t got[LF_FACESIZE] = {};
        GetTextFaceW(dc, LF_FACESIZE, got);
        SelectObject(dc, o);
        DeleteObject(probe);
        DeleteDC(dc);
        return _wcsicmp(got, L"Segoe UI Variable Text") == 0 ? L"Segoe UI Variable Text" : L"Segoe UI";
    }();
    return face;
}

void LoadFonts() {
    for (HFONT f : { g_font, g_strike, g_title, g_small, g_glyph })
        if (f) DeleteObject(f);
    g_font = MakeFont(14, FW_NORMAL, false, UiFace());
    g_strike = MakeFont(14, FW_NORMAL, true, UiFace());
    g_title = MakeFont(16, FW_SEMIBOLD, false, UiFace());
    g_small = MakeFont(12, FW_NORMAL, false, UiFace());
    g_glyph = MakeFont(12, FW_NORMAL, false, tray_draw::IconFace());
}

int Rows() { return (int)g_order.size(); }
int ShownRows() { return std::min(std::max(Rows(), 1), kVisibleRows); }
// The field grows with what is typed: up to kMaxLines wrapped lines, and the reminder's time on a line of its own
// under them when it no longer fits beside the text.
constexpr int kLineH = 20, kMaxLines = 4, kPreviewLineH = 18;
int g_fieldLines = 1;
bool g_previewBelow = false;
int FieldH() { return Px(kFieldH) + (g_fieldLines - 1) * Px(kLineH) + (g_previewBelow ? Px(kPreviewLineH) : 0); }
int ListTop() { return Px(kFieldTop) + FieldH() + Px(10); }
RECT RowRect(int row) {  // row = index in g_order
    int y = ListTop() + (row - g_top) * Px(kRow);
    return { Px(kPad) - Px(6), y, Px(kWidth - kPad) + Px(6), y + Px(kRow) };
}
RECT XRect(const RECT& r) { return { r.right - Px(36), r.top, r.right - Px(4), r.bottom }; }
// The date picker ("Pick a date and time..." under the bell) takes the rows' place while it is open:
//   December 2026                  < >
//   Mo Tu We Th Fr Sa Su
//    .  .  1  2  3  4  5           days before today are dim; the chosen one is filled, today has a ring
//   ...
//   Time               (-) 9:00 AM (+)
//                   [Cancel] [Set reminder]
bool g_pick = false;
int g_pickY = 2026, g_pickM = 1, g_pickMin = 9 * 60, g_pickHot = 0;
std::int64_t g_pickDay = 0;  // yyyymmdd
enum { kPickPrev = 100, kPickNext, kPickMinus, kPickPlus, kPickCancel, kPickSet };  // 1..42: the day cells
int PickerH() { return Px(30 + 22 + 6 * 30 + 8 + 34 + 10 + 30 + 8); }
int RowsAreaH() { return g_pick ? std::max(ShownRows() * Px(kRow), PickerH()) : ShownRows() * Px(kRow); }
int Height() { return ListTop() + RowsAreaH() + Px(6) + Px(kFooterH) + Px(4); }
RECT FieldRect() {
    RECT c{};
    if (g_wnd) GetClientRect(g_wnd, &c);
    return { Px(kPad), Px(kFieldTop), c.right - Px(kPad), Px(kFieldTop) + FieldH() };
}
RECT BellRect() {  // at the top right, the height of one line
    RECT f = FieldRect();
    return { f.right - Px(34), f.top + Px(4), f.right - Px(4), f.top + Px(kFieldH) - Px(4) };
}

void ClampScroll() { g_top = std::max(0, std::min(g_top, Rows() - kVisibleRows)); }

bool Draggable(int row) { return row >= 0 && row < Rows() && !g_items[g_order[row]].done && !g_items[g_order[row]].due; }
// The rows a drag can drop into: the open items without a reminder, which follow each other in g_order.
void DragRange(int& lo, int& hi) {
    lo = hi = -1;
    for (int r = 0; r < Rows(); ++r)
        if (Draggable(r)) { if (lo < 0) lo = r; hi = r; }
}

// ---- painting: a pixel canvas so circles and corners get smooth edges ----

double Cover(int x, int y, int x0, int y0, int w, int h, int r) {
    if (x < x0 || y < y0 || x >= x0 + w || y >= y0 + h) return 0;
    double dx = x < x0 + r ? x0 + r - (x + 0.5) : (x >= x0 + w - r ? (x + 0.5) - (x0 + w - r) : 0);
    double dy = y < y0 + r ? y0 + r - (y + 0.5) : (y >= y0 + h - r ? (y + 0.5) - (y0 + h - r) : 0);
    if (dx <= 0 || dy <= 0) return 1;
    return std::min(1.0, std::max(0.0, r - std::sqrt(dx * dx + dy * dy) + 0.5));
}

struct Canvas {
    int w, h;
    uint32_t* px = nullptr;
    HDC dc = nullptr;
    HBITMAP bmp = nullptr;
    HGDIOBJ old = nullptr;
    Canvas(int w_, int h_) : w(w_), h(h_) {
        BITMAPINFO bi{};
        bi.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
        dc = CreateCompatibleDC(nullptr);
        bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, reinterpret_cast<void**>(&px), nullptr, 0);
        old = SelectObject(dc, bmp);
        SetBkMode(dc, TRANSPARENT);
    }
    ~Canvas() {
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    void Blend(int x, int y, Rgb c, double a) {
        if (!px || x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
        a = std::min(a, 1.0);
        uint32_t& p = px[(size_t)y * w + x];
        int r = (int)(((p >> 16) & 0xFF) * (1 - a) + c.r * a), g = (int)(((p >> 8) & 0xFF) * (1 - a) + c.g * a), b = (int)((p & 0xFF) * (1 - a) + c.b * a);
        p = (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
    void Fill(Rgb c) {
        if (!px) return;
        uint32_t v = (uint32_t)c.r << 16 | (uint32_t)c.g << 8 | (uint32_t)c.b;
        std::fill(px, px + (size_t)w * h, v);
    }
    void Round(RECT r, int rad, Rgb c, double a = 1) {
        for (int y = std::max(0, (int)r.top); y < std::min(h, (int)r.bottom); y++)
            for (int x = std::max(0, (int)r.left); x < std::min(w, (int)r.right); x++)
                Blend(x, y, c, a * Cover(x, y, r.left, r.top, r.right - r.left, r.bottom - r.top, rad));
    }
    void Ring(RECT r, int rad, int t, Rgb c, double a = 1) {
        int rw = r.right - r.left, rh = r.bottom - r.top;
        for (int y = std::max(0, (int)r.top); y < std::min(h, (int)r.bottom); y++)
            for (int x = std::max(0, (int)r.left); x < std::min(w, (int)r.right); x++) {
                double o = Cover(x, y, r.left, r.top, rw, rh, rad), i = Cover(x, y, r.left + t, r.top + t, rw - 2 * t, rh - 2 * t, std::max(0, rad - t));
                if (o > i) Blend(x, y, c, a * (o - i));
            }
    }
    // Text through GDI straight onto the opaque canvas (ClearType keeps it crisp).
    void Text(const std::wstring& s, RECT r, HFONT f, Rgb c, UINT flags) {
        GdiFlush();
        HGDIOBJ o = SelectObject(dc, f);
        SetTextColor(dc, Ref(c));
        DrawTextW(dc, s.c_str(), (int)s.size(), &r, flags | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, o);
        GdiFlush();
    }
};

// ---- the date picker ----

struct PickGeo {
    RECT title, prev, next, names, grid, time, minus, plus, cancel, set;
    int cellW, cellH;
};
PickGeo PickerGeo(const RECT& client) {
    PickGeo g;
    const int x0 = Px(kPad), x1 = client.right - Px(kPad), y0 = ListTop() + Px(2);
    g.title = { x0 + Px(4), y0, x1 - Px(70), y0 + Px(30) };
    g.prev = { x1 - Px(64), y0 + Px(2), x1 - Px(36), y0 + Px(28) };
    g.next = { x1 - Px(30), y0 + Px(2), x1 - Px(2), y0 + Px(28) };
    g.names = { x0, y0 + Px(30), x1, y0 + Px(52) };
    g.cellW = (x1 - x0) / 7, g.cellH = Px(30);
    g.grid = { x0, g.names.bottom, x0 + 7 * g.cellW, g.names.bottom + 6 * g.cellH };
    g.time = { x0, g.grid.bottom + Px(8), x1, g.grid.bottom + Px(42) };
    const int b = Px(28), cy = (g.time.top + g.time.bottom) / 2;
    g.plus = { x1 - b, cy - b / 2, x1, cy + b / 2 };
    g.minus = { g.plus.left - Px(96) - b, g.plus.top, g.plus.left - Px(96), g.plus.bottom };
    g.set = { x1 - Px(116), g.time.bottom + Px(10), x1, g.time.bottom + Px(40) };
    g.cancel = { g.set.left - Px(90), g.set.top, g.set.left - Px(6), g.set.bottom };
    return g;
}
// 0 Sunday .. 6 Saturday: the column the week starts with, from the user's settings.
int WeekStart() {
    wchar_t v[4] = {};
    if (!GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_IFIRSTDAYOFWEEK, v, 4)) return 1;
    return (v[0] - L'0' + 1) % 7;  // the setting counts from Monday
}
std::int64_t MonthDay(int y, int m, int d) { return (std::int64_t)y * 10000 + m * 100 + d; }
// The day shown in cell k (0..41) of the month on screen.
std::int64_t CellDay(int k) {
    std::int64_t first = MonthDay(g_pickY, g_pickM, 1);
    int lead = (todo::Weekday(todo::AtTime(first, 0, 0)) - WeekStart() + 7) % 7;
    return todo::AddDays(first, k - lead);
}
int PickerHit(POINT p) {
    RECT client;
    GetClientRect(g_wnd, &client);
    PickGeo g = PickerGeo(client);
    if (PtInRect(&g.prev, p)) return kPickPrev;
    if (PtInRect(&g.next, p)) return kPickNext;
    if (PtInRect(&g.minus, p)) return kPickMinus;
    if (PtInRect(&g.plus, p)) return kPickPlus;
    if (PtInRect(&g.cancel, p)) return kPickCancel;
    if (PtInRect(&g.set, p)) return kPickSet;
    if (PtInRect(&g.grid, p)) {
        int k = (p.y - g.grid.top) / g.cellH * 7 + (p.x - g.grid.left) / g.cellW;
        std::int64_t day = CellDay(k);
        if (day / 100 == MonthDay(g_pickY, g_pickM, 0) / 100 && day >= todo::DayOf(Now())) return k + 1;
    }
    return 0;
}
std::wstring PickTime() {
    SYSTEMTIME st{};
    st.wYear = 2000, st.wMonth = 1, st.wDay = 1, st.wHour = (WORD)(g_pickMin / 60), st.wMinute = (WORD)(g_pickMin % 60);
    wchar_t t[64] = {};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, t, ARRAYSIZE(t));
    return t;
}

void PaintPicker(Canvas& c, const RECT& client) {
    PickGeo g = PickerGeo(client);
    SYSTEMTIME st{};
    st.wYear = (WORD)g_pickY, st.wMonth = (WORD)g_pickM, st.wDay = 1;
    wchar_t month[64] = {};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &st, L"MMMM yyyy", month, ARRAYSIZE(month), nullptr);
    c.Text(month, g.title, g_font, g_t.text, DT_LEFT | DT_VCENTER);
    const std::int64_t today = todo::DayOf(Now());
    const bool canBack = MonthDay(g_pickY, g_pickM, 1) > today / 100 * 100;
    for (int k = 0; k < 2; ++k) {
        RECT r = k ? g.next : g.prev;
        bool on = k || canBack;
        if (g_pickHot == (k ? kPickNext : kPickPrev) && on) c.Round(r, Px(4), g_t.hover);
        c.Text(k ? L"\xE76C" : L"\xE76B", r, g_glyph, on ? g_t.text : g_t.dim, DT_CENTER | DT_VCENTER);  // ChevronRight / Left
    }
    const int start = WeekStart();
    for (int col = 0; col < 7; ++col) {
        int wd = (start + col) % 7;  // 0 Sunday
        wchar_t name[16] = {};
        GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, wd == 0 ? LOCALE_SSHORTESTDAYNAME7 : LOCALE_SSHORTESTDAYNAME1 + wd - 1, name, ARRAYSIZE(name));
        RECT r{ g.grid.left + col * g.cellW, g.names.top, g.grid.left + (col + 1) * g.cellW, g.names.bottom };
        c.Text(name, r, g_small, g_t.dim, DT_CENTER | DT_VCENTER);
    }
    for (int k = 0; k < 42; ++k) {
        std::int64_t day = CellDay(k);
        bool inMonth = day / 100 == MonthDay(g_pickY, g_pickM, 0) / 100, past = day < today;
        if (!inMonth) continue;
        RECT cell{ g.grid.left + k % 7 * g.cellW, g.grid.top + k / 7 * g.cellH, g.grid.left + (k % 7 + 1) * g.cellW, g.grid.top + (k / 7 + 1) * g.cellH };
        int d = std::min(g.cellW, g.cellH) - Px(4), cx = (cell.left + cell.right) / 2, cy = (cell.top + cell.bottom) / 2;
        RECT dot{ cx - d / 2, cy - d / 2, cx + d / 2, cy + d / 2 };
        bool chosen = day == g_pickDay;
        if (chosen) c.Round(dot, d / 2, g_t.accent);
        else if (g_pickHot == k + 1) c.Round(dot, d / 2, g_t.hover);
        if (day == today && !chosen) c.Ring(dot, d / 2, std::max(1, Px(1)), g_t.accent);
        c.Text(std::to_wstring(day % 100), cell, g_small, chosen ? g_t.onAccent : past ? g_t.dim : g_t.text, DT_CENTER | DT_VCENTER);
    }
    c.Text(T(L"Time"), { g.time.left + Px(4), g.time.top, g.minus.left, g.time.bottom }, g_font, g_t.text, DT_LEFT | DT_VCENTER);
    for (int k = 0; k < 2; ++k) {
        RECT r = k ? g.plus : g.minus;
        c.Round(r, (r.bottom - r.top) / 2, g_t.fieldBorder);
        c.Round({ r.left + 1, r.top + 1, r.right - 1, r.bottom - 1 }, (r.bottom - r.top) / 2 - 1, g_pickHot == (k ? kPickPlus : kPickMinus) ? g_t.hover : g_t.bg);
        c.Text(k ? L"\xE710" : L"\xE738", r, g_glyph, g_t.text, DT_CENTER | DT_VCENTER);  // Add / Remove
    }
    c.Text(PickTime(), { g.minus.right, g.time.top, g.plus.left, g.time.bottom }, g_font, g_t.text, DT_CENTER | DT_VCENTER);
    if (g_pickHot == kPickCancel) c.Round(g.cancel, Px(6), g_t.hover);
    c.Text(T(L"Cancel"), g.cancel, g_small, g_t.text, DT_CENTER | DT_VCENTER);
    c.Round(g.set, Px(6), g_t.accent, g_pickHot == kPickSet ? 0.85 : 1.0);
    c.Text(T(L"Set reminder"), g.set, g_small, g_t.onAccent, DT_CENTER | DT_VCENTER);
}

std::wstring Count() {
    int open = todo::OpenCount(g_items);
    if (open == 0) return g_items.empty() ? L"" : T(L"All done");
    return open == 1 ? std::wstring(T(L"1 left")) : TF(L"{count} left", { { L"count", std::to_wstring(open) } });
}

void Paint(HDC target) {
    RECT client;
    GetClientRect(g_wnd, &client);
    Canvas c(client.right, client.bottom);
    c.Fill(g_t.bg);
    const int pad = Px(kPad);

    RECT title{ pad, Px(12), client.right - pad, Px(12) + Px(28) };
    c.Text(T(L"To-do"), title, g_title, g_t.text, DT_LEFT | DT_VCENTER);
    c.Text(Count(), title, g_small, g_t.dim, DT_RIGHT | DT_VCENTER);

    // The field: a rounded box behind the edit control, its bottom edge in the accent colour while it has the focus.
    RECT field = FieldRect();
    bool focused = GetFocus() == g_field;
    c.Round(field, Px(6), g_t.fieldBorder);
    RECT inner{ field.left + 1, field.top + 1, field.right - 1, field.bottom - 1 };
    c.Round(inner, Px(5), g_t.field);
    if (focused) {
        RECT line{ field.left + Px(4), field.bottom - Px(2), field.right - Px(4), field.bottom };
        c.Round(line, Px(1), g_t.accent);
    }
    // The bell (pick a reminder), in the accent colour while the text has one; that time left of it.
    RECT bell = BellRect();
    if (g_hotBell) c.Round(bell, Px(4), g_t.hover);
    c.Text(L"\xEA8F", bell, g_glyph, !g_preview.empty() ? g_t.accent : g_hotBell ? g_t.text : g_t.dim, DT_CENTER | DT_VCENTER);  // Ringer
    if (!g_preview.empty() && g_previewBelow)  // under the text: "Remind me: 30 Jan 2029 2:00 PM"
        c.Text(TF(L"Remind me: {when}", { { L"when", g_preview } }),
               { field.left + Px(10), field.bottom - Px(kPreviewLineH) - Px(7), bell.left, field.bottom - Px(5) }, g_small, g_t.accent, DT_LEFT | DT_VCENTER);
    else if (!g_preview.empty())
        c.Text(g_preview, { field.left, field.top, bell.left - Px(6), field.top + Px(kFieldH) }, g_small, g_t.accent, DT_RIGHT | DT_VCENTER);

    // The rows.
    int listTop = ListTop(), listBottom = listTop + RowsAreaH();
    if (g_pick) PaintPicker(c, client);
    else if (g_order.empty()) {
        RECT r{ pad, listTop, client.right - pad, listBottom };
        c.Text(T(L"Nothing to do. Type above and press Enter."), r, g_small, g_t.dim, DT_CENTER | DT_VCENTER);
    }
    const std::int64_t now = Now();
    for (int row = g_top; !g_pick && row < Rows() && row < g_top + kVisibleRows; ++row) {
        const todo::Item& it = g_items[g_order[row]];
        RECT r = RowRect(row);
        bool editing = g_order[row] == g_editing;
        if (row == g_hot || editing) c.Round(r, Px(6), editing ? g_t.fieldBorder : g_t.hover);
        int cy = (r.top + r.bottom) / 2, d = Px(18), cx = pad + Px(4);
        RECT circle{ cx, cy - d / 2, cx + d, cy + d / 2 };
        if (it.done) {
            c.Round(circle, d / 2, g_t.accent);
            c.Text(L"\xE73E", circle, g_glyph, g_t.onAccent, DT_CENTER | DT_VCENTER);  // CheckMark
        } else {
            c.Ring(circle, d / 2, std::max(1, Px(1) + Px(1) / 2), row == g_hot && !g_hotX ? g_t.text : g_t.dim);
        }
        int right = r.right - Px(row == g_hot ? 38 : 10);
        if (it.due) {  // the reminder at the right, red once it is due
            std::wstring when = ItemWhen(it, now);
            SelectObject(c.dc, g_small);
            SIZE sz{};
            GetTextExtentPoint32W(c.dc, when.c_str(), (int)when.size(), &sz);
            bool late = !it.done && it.due <= now;
            RECT wr{ right - sz.cx - Px(2), r.top, right, r.bottom };
            c.Text(when, wr, g_small, late ? Rgb{ 232, 64, 64 } : g_t.dim, DT_RIGHT | DT_VCENTER);
            right = wr.left - Px(10);
        }
        RECT text{ circle.right + Px(12), r.top, right, r.bottom };
        c.Text(it.text, text, it.done ? g_strike : g_font, it.done ? g_t.dim : g_t.text, DT_LEFT | DT_VCENTER);
        if (row == g_hot) {
            RECT x = XRect(r);
            if (g_hotX) c.Round({ x.left + Px(4), x.top + Px(6), x.right - Px(4), x.bottom - Px(6) }, Px(4), g_light ? Rgb{ 222, 222, 222 } : Rgb{ 60, 60, 60 });
            c.Text(L"\xE711", x, g_glyph, g_hotX ? g_t.text : g_t.dim, DT_CENTER | DT_VCENTER);  // Cancel
        }
    }
    // Where a dragged row will go: a line in the accent colour between rows.
    if (g_dragging && g_dropSlot >= g_top && g_dropSlot <= g_top + kVisibleRows) {
        int y = ListTop() + (g_dropSlot - g_top) * Px(kRow);
        c.Round({ pad, y - Px(1), client.right - pad, y + Px(1) }, Px(1), g_t.accent);
        c.Round({ pad - Px(3), y - Px(3), pad + Px(3), y + Px(3) }, Px(3), g_t.accent);
    }
    // A thin scroll indicator when not every row fits.
    if (!g_pick && Rows() > kVisibleRows) {
        int track = listBottom - listTop, thumb = std::max(Px(20), track * kVisibleRows / Rows());
        int y = listTop + (track - thumb) * g_top / std::max(1, Rows() - kVisibleRows);
        c.Round({ client.right - Px(5), y, client.right - Px(2), y + thumb }, Px(2), g_t.dim, 0.6);
    }

    // The footer: "Clear completed (n)" and "Open the list file" as quiet links.
    int fy = listBottom + Px(6);
    int done = todo::DoneCount(g_items);
    g_clearRect = {};
    if (done) {
        std::wstring s = TF(L"Clear completed ({count})", { { L"count", std::to_wstring(done) } });
        g_clearRect = { pad - Px(4), fy, pad + Px(170), fy + Px(kFooterH) };
        c.Text(s, { pad, fy, pad + Px(170), fy + Px(kFooterH) }, g_small, g_hotClear ? g_t.text : g_t.accent, DT_LEFT | DT_VCENTER);
    }
    g_fileRect = { client.right - pad - Px(120), fy, client.right - pad + Px(4), fy + Px(kFooterH) };
    c.Text(T(L"Open the list file"), { client.right - pad - Px(150), fy, client.right - pad, fy + Px(kFooterH) }, g_small,
           g_hotFile ? g_t.text : g_t.dim, DT_RIGHT | DT_VCENTER);

    BitBlt(target, 0, 0, client.right, client.bottom, c.dc, 0, 0, SRCCOPY);
}

void Invalidate() {
    if (g_wnd) InvalidateRect(g_wnd, nullptr, FALSE);
}

int TextW(HFONT f, const std::wstring& t) {
    HDC dc = GetDC(g_wnd);
    HGDIOBJ o = SelectObject(dc, f);
    SIZE sz{};
    GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &sz);
    SelectObject(dc, o);
    ReleaseDC(g_wnd, dc);
    return sz.cx;
}

// Places the edit control: one line with the reminder's time beside it while the text fits, else wrapped onto
// more lines (the field and the window grow) with the time under them.
void LayoutField() {
    if (!g_field) return;
    const std::wstring text = WindowText(g_field);
    std::int64_t due = TypedDue(text);
    g_preview = due ? TypedPreview(text) : L"";
    RECT f = FieldRect(), b = BellRect();
    const int left = f.left + Px(10), full = std::max(Px(40), (int)b.left - Px(6) - left);
    const int previewW = g_preview.empty() ? 0 : TextW(g_small, g_preview) + Px(10);
    const int textW = TextW(g_font, text) + Px(8);
    const int oldH = FieldH();
    const bool oneLine = textW <= full - previewW;
    g_previewBelow = !g_preview.empty() && !oneLine;
    const int w = oneLine ? full - previewW : full;
    // how many lines it wraps to at that width
    SetWindowPos(g_field, nullptr, 0, 0, w, Px(kLineH) * kMaxLines, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_fieldLines = oneLine ? 1 : std::max(1, std::min(kMaxLines, (int)SendMessageW(g_field, EM_GETLINECOUNT, 0, 0)));
    const int h = g_fieldLines * Px(kLineH);
    SetWindowPos(g_field, nullptr, left, Px(kFieldTop) + (Px(kFieldH) - Px(kLineH)) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(g_field, EM_SCROLLCARET, 0, 0);
    if (FieldH() != oldH && g_wnd) {  // the list moves down or up: the window grows or shrinks at its top
        RECT wr;
        GetWindowRect(g_wnd, &wr);
        int nh = Height();
        SetWindowPos(g_wnd, nullptr, wr.left, wr.bottom - nh, wr.right - wr.left, nh, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    Invalidate();
}

// ---- changes ----

void SetCue() {
    SendMessageW(g_field, EM_SETCUEBANNER, TRUE,
                 (LPARAM)(g_editing >= 0 ? T(L"Change the to-do, then press Enter") : (todo::NaturalDates() ? T(L"Add a to-do (\"... at 5pm\", \"... fri\" to be reminded)") : T(L"Add a to-do (@17:00 to be reminded)"))));
}

void Changed() {
    Save();
    g_order = todo::DisplayOrder(g_items);
    ClampScroll();
    UpdateIcon();
    ScheduleDue();
    if (!g_wnd) return;
    RECT wr;
    GetWindowRect(g_wnd, &wr);
    int h = Height();
    if (wr.bottom - wr.top != h) SetWindowPos(g_wnd, nullptr, wr.left, wr.bottom - h, wr.right - wr.left, h, SWP_NOZORDER | SWP_NOACTIVATE);
    Invalidate();
}

void StopEditing() {
    g_editing = -1;
    if (!g_field) return;
    SetWindowTextW(g_field, L"");
    LayoutField();  // a multi-line edit sends no EN_CHANGE for text set from code
    SetCue();
    Invalidate();
}

// The file was read anew (changed elsewhere): the rows follow, a drag stops, and an edit goes on with its item if that
// is still there (found by its text and reminder), else it stops.
void Reloaded() {
    g_order = todo::DisplayOrder(g_items);
    ClampScroll();
    g_hot = -1;
    g_dragRow = g_dropSlot = -1;
    g_dragging = false;
    if (g_editing >= 0) {
        int found = -1;
        for (int i = 0; i < (int)g_items.size() && found < 0; ++i)
            if (g_items[i].text == g_editItem.text && g_items[i].due == g_editItem.due) found = i;
        if (found >= 0) g_editing = found;
        else StopEditing();
    }
    if (!g_wnd) return;
    if (GetCapture() == g_wnd) ReleaseCapture();
    RECT wr;
    GetWindowRect(g_wnd, &wr);
    int h = Height();
    if (wr.bottom - wr.top != h) SetWindowPos(g_wnd, nullptr, wr.left, wr.bottom - h, wr.right - wr.left, h, SWP_NOZORDER | SWP_NOACTIVATE);
    Invalidate();
}

void Submit() {
    int len = GetWindowTextLengthW(g_field);
    std::wstring s((size_t)len + 1, L'\0');
    GetWindowTextW(g_field, s.data(), len + 1);
    s.resize((size_t)len);
    std::wstring text;
    std::int64_t due = 0;
    int repeat = todo::kOnce;
    todo::ParseTyped(s, Now(), text, due, repeat);  // "Call mom @18:00": a reminder; "every day": a repeat
    if (g_editing >= 0 && g_editing < (int)g_items.size()) {
        if (!text.empty()) g_items[g_editing].text = text, g_items[g_editing].due = due, g_items[g_editing].repeat = repeat;
        StopEditing();
        Changed();
        return;
    }
    if (text.empty()) return;
    g_items.push_back({ text, false, due, repeat });
    SetWindowTextW(g_field, L"");
    LayoutField();  // a multi-line edit sends no EN_CHANGE for text set from code
    Changed();
    // bring the new item into view (with a reminder it may sort to the top)
    for (int row = 0; row < Rows(); ++row)
        if (g_order[row] == (int)g_items.size() - 1) {
            if (row < g_top) g_top = row;
            if (row >= g_top + kVisibleRows) g_top = row - kVisibleRows + 1;
        }
    Invalidate();
}

void RowMenu(int row, POINT screen) {
    int i = g_order[row];
    enum { kEdit = 1, kTop, kToggle, kDelete, kIn15, kIn60, kEvening, kTomorrow, kMonday, kNoReminder, kIn10, kRepeatFirst = 50 };
    const std::int64_t now = Now(), today = todo::DayOf(now);
    std::int64_t evening = todo::AtTime(today, 18, 0), tomorrow = todo::AtTime(todo::AddDays(today, 1), todo::MorningHour(), 0);
    int toMonday = (1 - todo::Weekday(now) + 7) % 7;
    std::int64_t monday = todo::AtTime(todo::AddDays(today, toMonday ? toMonday : 7), todo::MorningHour(), 0);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, kToggle, g_items[i].done ? T(L"Mark as not done") : T(L"Mark as done"));
    AppendMenuW(m, MF_STRING, kEdit, T(L"Edit"));
    HMENU remind = CreatePopupMenu();
    AppendMenuW(remind, MF_STRING, kIn10, T(L"In 10 minutes"));
    AppendMenuW(remind, MF_STRING, kIn15, T(L"In 15 minutes"));
    AppendMenuW(remind, MF_STRING, kIn60, T(L"In 1 hour"));
    if (evening > todo::AddMinutes(now, 30)) AppendMenuW(remind, MF_STRING, kEvening, (std::wstring(T(L"This evening")) + L"\t" + DueText(evening, now)).c_str());
    AppendMenuW(remind, MF_STRING, kTomorrow, (std::wstring(T(L"Tomorrow morning")) + L"\t" + DueText(tomorrow, now)).c_str());
    AppendMenuW(remind, MF_STRING, kMonday, (std::wstring(T(L"Next Monday")) + L"\t" + DueText(monday, now)).c_str());
    if (g_items[i].due) {
        AppendMenuW(remind, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(remind, MF_STRING, kNoReminder, T(L"Remove the reminder"));
    }
    std::wstring remindLabel = g_items[i].due ? TF(L"Remind me ({when})", { { L"when", DueText(g_items[i].due, now) } }) : std::wstring(T(L"Remind me"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)remind, remindLabel.c_str());
    HMENU again = CreatePopupMenu();
    const int had = g_items[i].due ? g_items[i].repeat : todo::kOnce;
    AppendMenuW(again, MF_STRING | (had == todo::kOnce ? MF_CHECKED | MFT_RADIOCHECK : 0), kRepeatFirst + todo::kOnce, T(L"Never"));
    for (int r = todo::kDaily; r < todo::kRepeats; ++r) {
        static const wchar_t* names[] = { L"", L"Every day", L"Every weekday (Mon to Fri)", L"Every week", L"Every month" };
        AppendMenuW(again, MF_STRING | (had == r ? MF_CHECKED | MFT_RADIOCHECK : 0), kRepeatFirst + r, T(names[r]));
    }
    std::wstring againLabel = had != todo::kOnce ? TF(L"Repeat ({how})", { { L"how", RepeatLabel(had) } }) : std::wstring(T(L"Repeat"));
    AppendMenuW(m, MF_POPUP, (UINT_PTR)again, againLabel.c_str());
    AppendMenuW(m, MF_STRING | (i == 0 ? MF_GRAYED : 0), kTop, T(L"Move to the top"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, kDelete, T(L"Delete"));
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | (i18n::Rtl() ? TPM_LAYOUTRTL | TPM_RIGHTALIGN : 0);
    UINT cmd = TrackPopupMenu(m, flags, screen.x, screen.y, 0, g_wnd, nullptr);
    DestroyMenu(m);
    std::int64_t set = -1;
    switch (cmd) {
        case kIn10: set = todo::AddMinutes(now, 10); break;
        case kIn15: set = todo::AddMinutes(now, 15); break;
        case kIn60: set = todo::AddMinutes(now, 60); break;
        case kEvening: set = evening; break;
        case kTomorrow: set = tomorrow; break;
        case kMonday: set = monday; break;
        case kNoReminder: set = 0; break;
    }
    if (set >= 0) {
        g_items[i].due = set;
        g_items[i].done = set ? false : g_items[i].done;
        if (!set) g_items[i].repeat = todo::kOnce;
        Changed();
        return;
    }
    if (cmd >= kRepeatFirst && cmd < kRepeatFirst + todo::kRepeats) {  // a repeat needs a time: tomorrow morning when it has none
        todo::Item& it = g_items[i];
        it.repeat = (int)(cmd - kRepeatFirst);
        if (it.repeat != todo::kOnce) {
            it.done = false;
            it.due = todo::FirstRepeat(it.due, it.repeat, -1, now);
        }
        Changed();
        return;
    }
    switch (cmd) {
        case kToggle: todo::Complete(g_items[i], now); Changed(); break;
        case kEdit:
            g_editing = i;
            g_editItem = g_items[i];
            // the reminder goes into the box too ("@2026-12-09 18:00"), so it can be changed or deleted
            SetWindowTextW(g_field, (g_items[i].text + (g_items[i].repeat != todo::kOnce && g_items[i].due ? std::wstring(L" ") + todo::RepeatWords(g_items[i].repeat) : L"") +
                                    (g_items[i].due ? L" @" + todo::StoredDue(g_items[i].due).substr(2, 16) : L"")).c_str());
            LayoutField();  // a multi-line edit sends no EN_CHANGE for text set from code
            SetCue();
            SetFocus(g_field);
            SendMessageW(g_field, EM_SETSEL, 0, -1);
            Invalidate();
            break;
        case kTop: todo::MoveToTop(g_items, i); if (g_editing >= 0) StopEditing(); Changed(); break;
        case kDelete:
            if (g_editing >= 0) StopEditing();
            g_items.erase(g_items.begin() + i);
            Changed();
            break;
    }
}

int HitRow(POINT p) {
    if (g_pick) return -1;
    int top = ListTop();
    if (p.y < top || p.y >= top + std::min(Rows() - g_top, kVisibleRows) * Px(kRow)) return -1;
    if (p.x < Px(kPad) - Px(6) || p.x >= Px(kWidth - kPad) + Px(6)) return -1;
    return g_top + (p.y - top) / Px(kRow);
}

void Hover(POINT p) {
    if (g_pick) {
        int hit = PickerHit(p);
        if (hit != g_pickHot) { g_pickHot = hit; Invalidate(); }
    }
    int row = HitRow(p);
    RECT xr = row >= 0 ? XRect(RowRect(row)) : RECT{};
    bool x = row >= 0 && PtInRect(&xr, p) != FALSE;
    bool clear = PtInRect(&g_clearRect, p) != FALSE, file = PtInRect(&g_fileRect, p) != FALSE;
    RECT br = BellRect();
    bool bell = PtInRect(&br, p) != FALSE;
    if (row != g_hot || x != g_hotX || clear != g_hotClear || file != g_hotFile || bell != g_hotBell) {
        g_hot = row, g_hotX = x, g_hotClear = clear, g_hotFile = file, g_hotBell = bell;
        SetCursor(LoadCursorW(nullptr, row >= 0 || clear || file || bell ? IDC_HAND : IDC_ARROW));
        Invalidate();
    }
}

void Close();

void Resize() {
    if (!g_wnd) return;
    RECT wr;
    GetWindowRect(g_wnd, &wr);
    int h = Height();
    if (wr.bottom - wr.top != h) SetWindowPos(g_wnd, nullptr, wr.left, wr.bottom - h, wr.right - wr.left, h, SWP_NOZORDER | SWP_NOACTIVATE);
    Invalidate();
}

// Opens the picker on the field's reminder, or tomorrow at the morning hour.
void OpenPicker() {
    std::int64_t due = TypedDue(WindowText(g_field)), now = Now();
    if (!due) due = todo::AtTime(todo::AddDays(todo::DayOf(now), 1), todo::MorningHour(), 0);
    todo::When w = todo::Unpack(due);
    g_pickDay = todo::DayOf(due), g_pickY = w.y, g_pickM = w.mo, g_pickMin = w.h * 60 + w.mi, g_pickHot = 0;
    g_pick = true;
    g_hot = -1;
    Resize();
}
void ClosePicker() {
    if (!g_pick) return;
    g_pick = false;
    g_pickHot = 0;
    Resize();
}
void PickMonth(int dir) {
    int m = g_pickM + dir, y = g_pickY;
    if (m < 1) m = 12, --y;
    if (m > 12) m = 1, ++y;
    if (MonthDay(y, m, 1) < todo::DayOf(Now()) / 100 * 100) return;  // no months before this one
    g_pickY = y, g_pickM = m;
}
void PickStep(int dir) { g_pickMin = ((g_pickMin + dir * 15) % 1440 + 1440) % 1440; }
void PickClick(int hit) {
    if (hit >= 1 && hit <= 42) g_pickDay = CellDay(hit - 1);
    else if (hit == kPickPrev) PickMonth(-1);
    else if (hit == kPickNext) PickMonth(+1);
    else if (hit == kPickMinus) PickStep(-1);
    else if (hit == kPickPlus) PickStep(+1);
    else if (hit == kPickCancel) { ClosePicker(); SetFocus(g_field); return; }
    else if (hit == kPickSet) {
        std::int64_t at = todo::AtTime(g_pickDay, g_pickMin / 60, g_pickMin % 60);
        std::wstring token = todo::StoredDue(at).substr(2, 16);  // "2026-12-30 14:00"
        ClosePicker();
        SetFieldWhen(g_field, token);
        return;
    }
    Invalidate();
}

// Pastes the clipboard's text as one line: a to-do has no line breaks.
void PastePlain(HWND edit) {
    if (!OpenClipboard(edit)) return;
    std::wstring t;
    if (HANDLE hd = GetClipboardData(CF_UNICODETEXT))
        if (auto* p = static_cast<const wchar_t*>(GlobalLock(hd))) { t = p; GlobalUnlock(hd); }
    CloseClipboard();
    for (wchar_t& ch : t)
        if (ch == L'\r' || ch == L'\n' || ch == L'\t') ch = L' ';
    SendMessageW(edit, EM_REPLACESEL, TRUE, (LPARAM)t.c_str());
}

LRESULT CALLBACK FieldProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && wp == VK_RETURN) { Submit(); return 0; }
    if (msg == WM_CHAR && wp == L'\t') return 0;
    if (msg == WM_CHAR && wp == 1) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }  // Ctrl+A
    if (msg == WM_PASTE) { PastePlain(h); return 0; }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
        if (g_pick) ClosePicker();
        else if (g_editing >= 0) StopEditing();
        else Close();
        return 0;
    }
    if (msg == WM_CHAR && (wp == L'\r' || wp == 27 || wp == L'\n')) return 0;  // no beep
    if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) Invalidate();
    return DefSubclassProc(h, msg, wp, lp);
}

LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            Paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_COMMAND:
            if (HIWORD(wp) == EN_CHANGE) LayoutField();
            return 0;
        case WM_CTLCOLOREDIT:
            SetTextColor((HDC)wp, Ref(g_t.text));
            SetBkColor((HDC)wp, Ref(g_t.field));
            return (LRESULT)g_fieldBrush;
        case WM_LBUTTONDOWN: {
            POINT p{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int row = HitRow(p);
            RECT xr = row >= 0 ? XRect(RowRect(row)) : RECT{};
            if (Draggable(row) && !PtInRect(&xr, p)) {
                g_dragRow = row, g_downPt = p, g_dragging = false;
                SetCapture(h);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            if ((HWND)lp != h && g_dragRow >= 0) { g_dragRow = g_dropSlot = -1; g_dragging = false; Invalidate(); }
            return 0;
        case WM_MOUSEMOVE: {
            POINT p{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (g_dragRow >= 0 && (wp & MK_LBUTTON)) {
                if (!g_dragging && std::abs(p.y - g_downPt.y) >= Px(5)) g_dragging = true;
                if (g_dragging) {
                    int lo, hi;
                    DragRange(lo, hi);
                    int slot = g_top + (p.y - ListTop() + Px(kRow) / 2) / Px(kRow);
                    if (p.y < ListTop()) slot = g_top;
                    slot = std::max(lo, std::min(slot, hi + 1));
                    if (slot != g_dropSlot || g_hot != g_dragRow) { g_dropSlot = slot; g_hot = g_dragRow; g_hotX = false; Invalidate(); }
                    SetCursor(LoadCursorW(nullptr, IDC_SIZENS));
                    return 0;
                }
            }
            Hover(p);
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE:
            g_hot = -1, g_hotX = g_hotClear = g_hotFile = g_hotBell = false;
            Invalidate();
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && (g_hot >= 0 || g_hotClear || g_hotFile || g_hotBell || g_pickHot)) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
            break;
        case WM_LBUTTONUP: {
            POINT p{ (short)LOWORD(lp), (short)HIWORD(lp) };
            if (g_dragRow >= 0) {
                const bool dragged = g_dragging;
                const int from = g_dragRow, slot = g_dropSlot;
                g_dragRow = g_dropSlot = -1;
                g_dragging = false;
                ReleaseCapture();
                if (dragged) {  // put it before the item at `slot`, or after the last one it can go among
                    int lo, hi;
                    DragRange(lo, hi);
                    if (slot >= lo && slot <= hi + 1 && slot != from && slot != from + 1) {
                        if (g_editing >= 0) StopEditing();
                        todo::MoveItem(g_items, g_order[from], slot <= hi ? g_order[slot] : g_order[hi] + 1);
                        Changed();
                    } else {
                        Invalidate();
                    }
                    Hover(p);
                    return 0;
                }
            }
            if (g_pick && PickerHit(p)) { PickClick(PickerHit(p)); return 0; }
            int row = HitRow(p);
            if (row >= 0) {
                int i = g_order[row];
                RECT xr = XRect(RowRect(row));
                if (PtInRect(&xr, p)) {
                    if (g_editing == i) StopEditing();
                    else if (g_editing > i) --g_editing;
                    g_items.erase(g_items.begin() + i);
                } else {
                    todo::Complete(g_items[i], Now());  // a repeating one moves on to its next time
                }
                Changed();
                Hover(p);
            } else if (g_hotBell) {
                RECT b = BellRect();
                POINT at{ b.left, b.bottom };
                ClientToScreen(h, &at);
                if (PickWhen(h, g_field, at, true)) OpenPicker();
            } else if (PtInRect(&g_clearRect, p)) {
                if (g_editing >= 0) StopEditing();
                todo::ClearDone(g_items);
                Changed();
            } else if (PtInRect(&g_fileRect, p)) {
                Close();
                OpenFile();
            }
            return 0;
        }
        case WM_RBUTTONUP: {
            POINT p{ (short)LOWORD(lp), (short)HIWORD(lp) };
            int row = HitRow(p);
            if (row >= 0) {
                ClientToScreen(h, &p);
                RowMenu(row, p);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (g_pick) {  // over the time: 15 minutes; elsewhere: a month
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(h, &p);
                RECT client;
                GetClientRect(h, &client);
                PickGeo g = PickerGeo(client);
                int dir = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
                if (p.y >= g.time.top && p.y < g.time.bottom) PickStep(dir);
                else PickMonth(-dir);
                Invalidate();
                return 0;
            }
            int before = g_top;
            g_top -= GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 2;
            ClampScroll();
            if (g_top != before) {
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(h, &p);
                g_hot = -1;
                Hover(p);
                Invalidate();
            }
            return 0;
        }
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) Close();
            return 0;
        case WM_SETTINGCHANGE:
            if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
                LoadTheme();
                Invalidate();
            }
            return 0;
        case WM_DESTROY:
            g_wnd = g_field = nullptr;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

bool IsOpen() { return g_wnd != nullptr; }

void Close() {
    if (!g_wnd) return;
    HWND w = g_wnd;
    g_editing = -1;
    g_pick = false;
    g_closedAt = GetTickCount64();
    ShowWindow(w, SW_HIDE);
    DestroyWindow(w);
    memory_trim::Soon();
}

// Opens above `anchor` (the widget), else above the tray icon (or next to the taskbar wherever it is), on the
// taskbar's monitor.
void Open(const RECT* anchor = nullptr) {
    if (g_wnd) { SetForegroundWindow(g_wnd); return; }
    ReloadIfChanged();
    g_order = todo::DisplayOrder(g_items);
    g_top = 0;
    g_hot = -1;
    g_editing = -1;
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = Proc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        registered = RegisterClassExW(&wc) != 0;
        INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
        InitCommonControlsEx(&icc);
    }
    RECT icon{};
    bool haveIcon = anchor ? (icon = *anchor, true) : g_tray.Rect(icon);
    POINT at;
    if (haveIcon) at = { (icon.left + icon.right) / 2, (icon.top + icon.bottom) / 2 };
    else GetCursorPos(&at);
    HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    g_dpi = (int)MonitorDpi(mon);
    LoadTheme();
    LoadFonts();
    int w = Px(kWidth), h = Height(), gap = Px(12);
    RECT work = mi.rcWork;
    int x = at.x - w / 2, y = work.bottom - h - gap;
    if (at.y < work.top) y = work.top + gap;                       // taskbar at the top
    if (at.x < work.left) x = work.left + gap, y = at.y - h / 2;    // on the left
    if (at.x >= work.right) x = work.right - w - gap, y = at.y - h / 2;  // on the right
    x = std::max((int)work.left + gap, std::min(x, (int)work.right - w - gap));
    y = std::max((int)work.top + gap, std::min(y, (int)work.bottom - h - gap));

    g_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, kAppName, WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, nullptr, nullptr, g_inst, nullptr);
    if (!g_wnd) return;
    DWORD round = 2;  // DWMWCP_ROUND: Windows 11 rounds the corners and draws the thin border
    DwmSetWindowAttribute(g_wnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    BOOL dark = !g_light;
    DwmSetWindowAttribute(g_wnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    if (i18n::Rtl()) SetWindowLongW(g_wnd, GWL_EXSTYLE, GetWindowLongW(g_wnd, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);

    int pad = Px(kPad), fh = Px(20);
    g_fieldLines = 1;
    g_pick = false;
    g_pickHot = 0;
    g_previewBelow = false;
    g_field = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL, pad + Px(10), Px(kFieldTop) + (Px(kFieldH) - fh) / 2,
                              w - pad * 2 - Px(20), fh, g_wnd, (HMENU)(INT_PTR)IDC_FIELD, g_inst, nullptr);
    SendMessageW(g_field, WM_SETFONT, (WPARAM)g_font, FALSE);
    SendMessageW(g_field, EM_SETLIMITTEXT, todo::kMaxText, 0);
    SetWindowSubclass(g_field, FieldProc, 1, 0);
    SetCue();
    g_preview.clear();
    LayoutField();

    ShowWindow(g_wnd, SW_SHOW);
    SetForegroundWindow(g_wnd);
    SetFocus(g_field);
}

// The tray icon's click: the click that just closed the list (by taking the focus) must not open it again.
void Toggle(const RECT* anchor = nullptr) {
    if (IsOpen()) Close();
    else if (GetTickCount64() - g_closedAt > 400) Open(anchor);
}

}  // namespace popup

// ---- shared by the quick-add box and the reminder card -------------------------------------------

HFONT UiFont(int dip, int dpi, int weight, const wchar_t* face = nullptr) {
    return CreateFontW(-MulDiv(dip, dpi, 96), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH, face ? face : popup::UiFace());
}

SIZE TextSize(HFONT f, const std::wstring& s) {
    HDC dc = GetDC(nullptr);
    HGDIOBJ o = SelectObject(dc, f);
    SIZE sz{};
    GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &sz);
    SelectObject(dc, o);
    ReleaseDC(nullptr, dc);
    return sz;
}

void RoundCorners(HWND w) {
    DWORD round = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(w, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &round, sizeof(round));
    BOOL dark = !g_light;
    DwmSetWindowAttribute(w, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    if (i18n::Rtl()) SetWindowLongW(w, GWL_EXSTYLE, GetWindowLongW(w, GWL_EXSTYLE) | WS_EX_LAYOUTRTL);
}

// ---- quick add -----------------------------------------------------------------------------------
// A box in the upper middle of the screen, opened by the shortcut (Win+Alt+T) from anywhere: type, press Enter, and it
// is gone. Chips under it set a reminder with one click; Shift+Enter adds and keeps it open for the next one.
//   [+  Call mom                                Tomorrow 9:00 ]
//   (bell) [In 30 minutes] [In 1 hour] [This evening] [Tomorrow morning] [Next Monday]
//   Enter: add  ·  Shift+Enter: add another  ·  Esc: close                       4 open

namespace quick {

const wchar_t* kClass = L"KrispyTodoQuick";
constexpr int kW = 560, kPad = 14, kFieldH = 48, kChipH = 28, kFootH = 20;
constexpr UINT_PTR TIMER_STATUS = 1;
using popup::Rgb;

HWND g_wnd, g_field;
HFONT g_big, g_small, g_glyph, g_bigGlyph;
int g_dpi = 96, g_hotChip = -1;
std::vector<QuickWhen> g_whens;
std::vector<RECT> g_chips;
std::wstring g_preview, g_status;
bool g_previewBelow = false;  // the time is at the end of the chips, the text being too long to share the field

int Px(int v) { return MulDiv(v, g_dpi, 96); }
// The field grows with long text, up to kMaxLines wrapped lines.
constexpr int kMaxLines = 4;
int g_lines = 1, g_lineH = 22;
RECT FieldRect() { return { Px(kPad), Px(kPad), Px(kW - kPad), Px(kPad + kFieldH) + (g_lines - 1) * g_lineH }; }
int ChipsTop() { return FieldRect().bottom + Px(12); }
int FootTop() { return ChipsTop() + Px(kChipH + 10); }
int Height() { return FootTop() + Px(kFootH) + Px(kPad - 2); }

void Close() {
    if (!g_wnd) return;
    HWND w = g_wnd;
    ShowWindow(w, SW_HIDE);
    DestroyWindow(w);
    memory_trim::Soon();
}

void Layout() {
    if (!g_field) return;
    g_preview = TypedPreview(WindowText(g_field));
    int previewW = g_preview.empty() ? 0 : TextSize(g_small, g_preview).cx + Px(14);
    RECT f = FieldRect();
    int eh = Px(26), left = f.left + Px(44), full = std::max(Px(60), (int)f.right - Px(12) - left);
    // beside the text while it fits; else the text gets the whole field and the time goes to the end of the chips
    g_previewBelow = previewW && TextSize(g_big, WindowText(g_field)).cx + Px(8) > full - previewW;
    const int ew = g_previewBelow ? full : full - previewW, oldLines = g_lines;
    g_lineH = TextSize(g_big, L"Ag").cy;
    SetWindowPos(g_field, nullptr, 0, 0, ew, g_lineH * kMaxLines, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    g_lines = std::max(1, std::min(kMaxLines, (int)SendMessageW(g_field, EM_GETLINECOUNT, 0, 0)));
    SetWindowPos(g_field, nullptr, left, f.top + (Px(kFieldH) - g_lineH) / 2, ew, std::max(eh, g_lines * g_lineH), SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(g_field, EM_SCROLLCARET, 0, 0);
    if (g_lines != oldLines) {  // grow or shrink downwards
        RECT wr;
        GetWindowRect(g_wnd, &wr);
        SetWindowPos(g_wnd, nullptr, 0, 0, wr.right - wr.left, Height(), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    // the chips, left to right after a bell
    g_chips.clear();
    int x = Px(kPad) + Px(26), y = ChipsTop(), end = Px(kW - kPad) - (g_previewBelow ? previewW + Px(6) : 0);
    for (const QuickWhen& w : g_whens) {
        int cw = TextSize(g_small, T(w.label)).cx + Px(24);
        if (x + cw > end) break;
        g_chips.push_back({ x, y, x + cw, y + Px(kChipH) });
        x += cw + Px(6);
    }
    InvalidateRect(g_wnd, nullptr, FALSE);
}

void Paint(HDC target) {
    RECT client;
    GetClientRect(g_wnd, &client);
    popup::Canvas c(client.right, client.bottom);
    const popup::Theme& t = popup::g_t;
    c.Fill(t.bg);
    RECT f = FieldRect();
    c.Round(f, Px(8), t.fieldBorder);
    c.Round({ f.left + 1, f.top + 1, f.right - 1, f.bottom - 1 }, Px(7), t.field);
    c.Round({ f.left + Px(6), f.bottom - Px(2), f.right - Px(6), f.bottom }, Px(1), t.accent);
    c.Text(L"\xE710", { f.left, f.top, f.left + Px(44), f.top + Px(kFieldH) }, g_bigGlyph, t.accent, DT_CENTER | DT_VCENTER);  // Add
    if (!g_preview.empty() && !g_previewBelow) c.Text(g_preview, { f.left, f.top, f.right - Px(14), f.top + Px(kFieldH) }, g_small, t.accent, DT_RIGHT | DT_VCENTER);
    if (!g_preview.empty() && g_previewBelow)
        c.Text(g_preview, { Px(kPad), ChipsTop(), Px(kW - kPad), ChipsTop() + Px(kChipH) }, g_small, t.accent, DT_RIGHT | DT_VCENTER);

    std::int64_t due = TypedDue(WindowText(g_field)), now = Now();
    c.Text(L"\xEA8F", { Px(kPad), ChipsTop(), Px(kPad) + Px(20), ChipsTop() + Px(kChipH) }, g_glyph, due ? t.accent : t.dim, DT_CENTER | DT_VCENTER);
    for (size_t k = 0; k < g_chips.size(); ++k) {
        std::int64_t at = 0;
        todo::ParseWhen(g_whens[k].token, now, at);
        bool on = due && at == due, hot = (int)k == g_hotChip;
        RECT r = g_chips[k];
        int rad = (r.bottom - r.top) / 2;
        if (on) c.Round(r, rad, t.accent);
        else {
            c.Round(r, rad, hot ? t.dim : t.fieldBorder);
            c.Round({ r.left + 1, r.top + 1, r.right - 1, r.bottom - 1 }, rad - 1, hot ? t.hover : t.bg);
        }
        c.Text(T(g_whens[k].label), r, g_small, on ? t.onAccent : hot ? t.text : t.dim, DT_CENTER | DT_VCENTER);
    }

    RECT foot{ Px(kPad) + Px(2), FootTop(), client.right - Px(kPad), FootTop() + Px(kFootH) };
    if (!g_status.empty()) c.Text(g_status, foot, g_small, t.accent, DT_LEFT | DT_VCENTER);
    else c.Text(T(L"Enter: add  \x00B7  Shift+Enter: add another  \x00B7  Esc: close"), foot, g_small, t.dim, DT_LEFT | DT_VCENTER);
    int open = todo::OpenCount(g_items);
    if (open) c.Text(TF(L"{count} open", { { L"count", std::to_wstring(open) } }), foot, g_small, t.dim, DT_RIGHT | DT_VCENTER);
    BitBlt(target, 0, 0, client.right, client.bottom, c.dc, 0, 0, SRCCOPY);
}

void Submit(bool another) {
    std::wstring text;
    std::int64_t due = 0;
    todo::ParseTyped(WindowText(g_field), Now(), text, due);
    if (text.empty()) return;
    ReloadIfChanged();
    g_items.push_back({ text, false, due });
    popup::Changed();
    if (!another) { Close(); return; }
    SetWindowTextW(g_field, L"");
    g_status = TF(L"Added: {item}", { { L"item", text } }) + (due ? L"  (" + DueText(due, Now()) + L")" : L"");
    SetTimer(g_wnd, TIMER_STATUS, 2500, nullptr);
    Layout();
}

// Ctrl+Backspace deletes the word before the caret (a plain edit control would type a box).
void DeleteWord(HWND h) {
    DWORD from = 0, to = 0;
    SendMessageW(h, EM_GETSEL, (WPARAM)&from, (LPARAM)&to);
    if (from != to) { SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L""); return; }
    std::wstring s = WindowText(h);
    size_t i = std::min<size_t>(from, s.size());
    while (i > 0 && s[i - 1] == L' ') --i;
    while (i > 0 && s[i - 1] != L' ') --i;
    SendMessageW(h, EM_SETSEL, i, from);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"");
}

LRESULT CALLBACK FieldProc(HWND h, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
    if (msg == WM_KEYDOWN && wp == VK_RETURN) { Submit(GetKeyState(VK_SHIFT) < 0); return 0; }
    if (msg == WM_KEYDOWN && wp == VK_ESCAPE) { Close(); return 0; }
    if (msg == WM_CHAR && wp == 0x7F) { DeleteWord(h); return 0; }
    if (msg == WM_CHAR && wp == L'\t') return 0;
    if (msg == WM_CHAR && wp == 1) { SendMessageW(h, EM_SETSEL, 0, -1); return 0; }  // Ctrl+A
    if (msg == WM_PASTE) { popup::PastePlain(h); return 0; }
    if (msg == WM_CHAR && (wp == L'\r' || wp == 27 || wp == L'\n')) return 0;  // no beep
    return DefSubclassProc(h, msg, wp, lp);
}

int HitChip(POINT p) {
    for (size_t k = 0; k < g_chips.size(); ++k)
        if (PtInRect(&g_chips[k], p)) return (int)k;
    return -1;
}

LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            Paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_COMMAND:
            if (HIWORD(wp) == EN_CHANGE) {
                if (!g_status.empty() && GetWindowTextLengthW(g_field)) g_status.clear();
                Layout();
            }
            return 0;
        case WM_CTLCOLOREDIT:
            SetTextColor((HDC)wp, popup::Ref(popup::g_t.text));
            SetBkColor((HDC)wp, popup::Ref(popup::g_t.field));
            return (LRESULT)popup::g_fieldBrush;
        case WM_MOUSEMOVE: {
            int k = HitChip({ (short)LOWORD(lp), (short)HIWORD(lp) });
            if (k != g_hotChip) { g_hotChip = k; InvalidateRect(h, nullptr, FALSE); }
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE: g_hotChip = -1; InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && g_hotChip >= 0) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
            break;
        case WM_LBUTTONUP: {
            int k = HitChip({ (short)LOWORD(lp), (short)HIWORD(lp) });
            if (k >= 0) {  // a second click on the chip that is on takes the reminder off
                std::int64_t at = 0, due = TypedDue(WindowText(g_field));
                todo::ParseWhen(g_whens[k].token, Now(), at);
                SetFieldWhen(g_field, due && at == due ? L"" : g_whens[k].token);
            } else {
                SetFocus(g_field);
            }
            return 0;
        }
        case WM_TIMER:
            if (wp == TIMER_STATUS) { KillTimer(h, wp); g_status.clear(); InvalidateRect(h, nullptr, FALSE); }
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) Close();
            else if (g_field) SetFocus(g_field);
            return 0;
        case WM_DESTROY:
            g_wnd = g_field = nullptr;
            for (HFONT* f : { &g_big, &g_small, &g_glyph, &g_bigGlyph })
                if (*f) DeleteObject(*f), *f = nullptr;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

void Open() {
    if (g_wnd) { SetForegroundWindow(g_wnd); SetFocus(g_field); return; }
    popup::Close();
    ReloadIfChanged();
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{ sizeof(wc) };
        wc.style = CS_DROPSHADOW;
        wc.lpfnWndProc = Proc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClass;
        registered = RegisterClassExW(&wc) != 0;
        INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES };
        InitCommonControlsEx(&icc);
    }
    POINT at;
    GetCursorPos(&at);
    HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST);  // the screen the mouse is on
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(mon, &mi);
    g_dpi = (int)MonitorDpi(mon);
    popup::LoadTheme();
    g_big = UiFont(16, g_dpi, FW_NORMAL);
    g_small = UiFont(12, g_dpi, FW_NORMAL);
    g_glyph = UiFont(13, g_dpi, FW_NORMAL, tray_draw::IconFace());
    g_bigGlyph = UiFont(16, g_dpi, FW_NORMAL, tray_draw::IconFace());
    g_whens = QuickWhens();
    g_status.clear();
    g_hotChip = -1;
    g_lines = 1;
    RECT work = mi.rcWork;
    int w = Px(kW), h = Height();
    int x = (work.left + work.right - w) / 2, y = work.top + (work.bottom - work.top) / 4;
    g_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kClass, kAppName, WS_POPUP | WS_CLIPCHILDREN, x, y, w, h, nullptr, nullptr, g_inst, nullptr);
    if (!g_wnd) return;
    RoundCorners(g_wnd);
    g_field = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL, 0, 0, 10, 10, g_wnd, nullptr, g_inst, nullptr);
    SendMessageW(g_field, WM_SETFONT, (WPARAM)g_big, FALSE);
    SendMessageW(g_field, EM_SETLIMITTEXT, todo::kMaxText, 0);
    SendMessageW(g_field, EM_SETCUEBANNER, TRUE, (LPARAM)(todo::NaturalDates() ? T(L"Add a to-do: \"Buy coffee at 2pm on 30 Dec\"") : T(L"Add a to-do (@17:00, @tomorrow, @fri 9:00 to be reminded)")));
    SetWindowSubclass(g_field, FieldProc, 1, 0);
    Layout();
    ShowWindow(g_wnd, SW_SHOW);
    SetForegroundWindow(g_wnd);
    SetFocus(g_field);
}

}  // namespace quick

// ---- the reminder card ---------------------------------------------------------------------------
// When a reminder comes due: a card at the corner of the screen, above the tray, that stays until it is answered.
//   (bell) Reminder                      1 of 2  (x)
//   Call mom
//   Due 5:28 PM
//   [ Done ] [ +10 min ] [ +1 hour ] [ Tomorrow ]
// Several at once queue up behind each other. While a game or a presentation is full screen it waits until that ends.
// It never takes the focus. Clicking the text opens the list.

namespace alert {

const wchar_t* kClass = L"KrispyTodoReminder";
constexpr int kW = 380, kPad = 16;
constexpr UINT_PTR TIMER_WAIT = 4;  // on the main window: try again after a full-screen app
enum Hit { kNone = -1, kDone = 0, kSnooze10Btn, kSnooze60Btn, kTomorrowBtn, kClose, kBody };
using popup::Rgb;

struct Entry { std::wstring text; std::int64_t due; };
std::vector<Entry> g_queue;
HWND g_wnd;
HFONT g_text, g_small, g_glyph;
int g_dpi = 96, g_hot = kNone;
bool g_ring = false;  // play the sound when it next shows
RECT g_btn[4]{}, g_close{}, g_body{};

int Px(int v) { return MulDiv(v, g_dpi, 96); }

int Find(const Entry& e) {
    for (size_t i = 0; i < g_items.size(); ++i)
        if (!g_items[i].done && g_items[i].due == e.due && g_items[i].text == e.text) return (int)i;
    return -1;
}

// A full-screen game or video, or presentation mode. Windows also says "busy" for any full-screen window, overlays
// that are always there included, so then the window in front must really cover its screen.
bool Busy() {
    QUERY_USER_NOTIFICATION_STATE st;
    if (FAILED(SHQueryUserNotificationState(&st))) return false;
    if (st == QUNS_RUNNING_D3D_FULL_SCREEN || st == QUNS_PRESENTATION_MODE) return true;
    if (st != QUNS_BUSY) return false;
    HWND fg = GetForegroundWindow();
    if (!fg || fg == GetShellWindow() || fg == GetDesktopWindow()) return false;
    wchar_t cls[32] = {};
    GetClassNameW(fg, cls, ARRAYSIZE(cls));
    if (!lstrcmpW(cls, L"WorkerW") || !lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"Shell_TrayWnd")) return false;
    RECT r{};
    MONITORINFO mi{ sizeof(mi) };
    if (!GetWindowRect(fg, &r) || !GetMonitorInfoW(MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right && r.bottom >= mi.rcMonitor.bottom;
}

void Close() {
    if (!g_wnd) return;
    HWND w = g_wnd;
    ShowWindow(w, SW_HIDE);
    DestroyWindow(w);
    memory_trim::Soon();
}

// Sizes the card for the first reminder in the queue and puts it in the corner above the tray.
void Layout() {
    const Entry& e = g_queue.front();
    int w = Px(kW), inner = w - 2 * Px(kPad);
    HDC dc = GetDC(nullptr);
    HGDIOBJ o = SelectObject(dc, g_text);
    RECT tr{ 0, 0, inner, 0 };
    DrawTextW(dc, e.text.c_str(), (int)e.text.size(), &tr, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, o);
    ReleaseDC(nullptr, dc);
    int textH = std::min((int)tr.bottom, (int)tm.tmHeight * 2);  // two lines at most
    int y = Px(kPad);
    g_close = { w - Px(kPad) - Px(24) + Px(6), y - Px(4), w - Px(kPad) + Px(6), y + Px(20) };
    y += Px(20) + Px(10);
    g_body = { Px(kPad), y, w - Px(kPad), y + textH + Px(4) + Px(18) };
    y = g_body.bottom + Px(14);
    int gap = Px(8), bw = (inner - 3 * gap) / 4;
    for (int k = 0; k < 4; ++k) g_btn[k] = { Px(kPad) + k * (bw + gap), y, Px(kPad) + k * (bw + gap) + bw, y + Px(32) };
    int h = y + Px(32) + Px(kPad);

    RECT icon{};
    POINT at{ 0, 0 };
    if (g_tray.Rect(icon)) at = { (icon.left + icon.right) / 2, (icon.top + icon.bottom) / 2 };
    MONITORINFO mi{ sizeof(mi) };
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY), &mi);
    RECT work = mi.rcWork;
    int gapS = Px(12);
    int x = work.right - w - gapS, top = work.bottom - h - gapS;
    if (at.y < work.top) top = work.top + gapS;   // taskbar at the top
    if (at.x < work.left) x = work.left + gapS;   // on the left
    SetWindowPos(g_wnd, HWND_TOPMOST, x, top, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(g_wnd, nullptr, FALSE);
}

void Paint(HDC target) {
    RECT client;
    GetClientRect(g_wnd, &client);
    popup::Canvas c(client.right, client.bottom);
    const popup::Theme& t = popup::g_t;
    c.Fill(t.bg);
    if (g_queue.empty()) { BitBlt(target, 0, 0, client.right, client.bottom, c.dc, 0, 0, SRCCOPY); return; }
    const Entry& e = g_queue.front();
    const std::int64_t now = Now();
    int pad = Px(kPad), y = Px(kPad);
    c.Text(L"\xEA8F", { pad, y, pad + Px(18), y + Px(20) }, g_glyph, t.accent, DT_LEFT | DT_VCENTER);  // Ringer
    c.Text(T(L"Reminder"), { pad + Px(24), y, client.right - pad, y + Px(20) }, g_small, t.dim, DT_LEFT | DT_VCENTER);
    if (g_hot == kClose) c.Round(g_close, Px(4), t.hover);
    c.Text(L"\xE711", g_close, g_glyph, g_hot == kClose ? t.text : t.dim, DT_CENTER | DT_VCENTER);  // Cancel
    if (g_queue.size() > 1)
        c.Text(TF(L"{n} of {count}", { { L"n", L"1" }, { L"count", std::to_wstring(g_queue.size()) } }),
               { pad, y, g_close.left - Px(8), y + Px(20) }, g_small, t.dim, DT_RIGHT | DT_VCENTER);

    RECT b = g_body;
    RECT tr{ b.left, b.top, b.right, b.bottom - Px(22) };
    GdiFlush();
    HGDIOBJ o = SelectObject(c.dc, g_text);
    SetTextColor(c.dc, popup::Ref(g_hot == kBody ? t.accent : t.text));
    DrawTextW(c.dc, e.text.c_str(), (int)e.text.size(), &tr, DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL | DT_END_ELLIPSIS);
    SelectObject(c.dc, o);
    GdiFlush();
    bool late = e.due < now;
    c.Text(TF(L"Due {when}", { { L"when", DueText(e.due, now) } }), { b.left, b.bottom - Px(18), b.right, b.bottom }, g_small,
           late ? Rgb{ 232, 64, 64 } : t.dim, DT_LEFT | DT_VCENTER);

    const wchar_t* labels[4] = { T(L"Done"), T(L"+10 min"), T(L"+1 hour"), T(L"Tomorrow") };
    for (int k = 0; k < 4; ++k) {
        RECT r = g_btn[k];
        bool hot = g_hot == k;
        if (k == kDone) {
            c.Round(r, Px(5), t.accent, hot ? 0.85 : 1);
            c.Text(labels[k], r, g_small, t.onAccent, DT_CENTER | DT_VCENTER);
        } else {
            c.Round(r, Px(5), t.fieldBorder);
            c.Round({ r.left + 1, r.top + 1, r.right - 1, r.bottom - 1 }, Px(5) - 1, hot ? t.hover : t.field);
            c.Text(labels[k], r, g_small, t.text, DT_CENTER | DT_VCENTER);
        }
    }
    BitBlt(target, 0, 0, client.right, client.bottom, c.dc, 0, 0, SRCCOPY);
}

int HitTest(POINT p) {
    for (int k = 0; k < 4; ++k)
        if (PtInRect(&g_btn[k], p)) return k;
    if (PtInRect(&g_close, p)) return kClose;
    if (PtInRect(&g_body, p)) return kBody;
    return kNone;
}

void Present();

LRESULT CALLBACK Proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            Paint(dc);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
        case WM_MOUSEMOVE: {
            int k = HitTest({ (short)LOWORD(lp), (short)HIWORD(lp) });
            if (k != g_hot) { g_hot = k; InvalidateRect(h, nullptr, FALSE); }
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_MOUSELEAVE: g_hot = kNone; InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && g_hot != kNone) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
            break;
        case WM_LBUTTONUP: {
            int k = HitTest({ (short)LOWORD(lp), (short)HIWORD(lp) });
            if (k == kNone || g_queue.empty()) return 0;
            if (k == kClose) {  // dismissed: it stays overdue on the list
                g_queue.erase(g_queue.begin());
                Present();
                return 0;
            }
            if (k == kBody) { popup::Open(); return 0; }
            ReloadIfChanged();
            int i = Find(g_queue.front());
            if (i < 0) { Sync(); return 0; }
            if (k == kDone) { if (!g_items[i].done) todo::Complete(g_items[i], Now()); }
            else SnoozeItem(g_items[i], k == kSnooze10Btn ? kSnooze10 : k == kSnooze60Btn ? kSnooze60 : kSnoozeTomorrow);
            popup::Changed();  // the answered one leaves the queue (Sync)
            return 0;
        }
        case WM_DESTROY:
            g_wnd = nullptr;
            for (HFONT* f : { &g_text, &g_small, &g_glyph })
                if (*f) DeleteObject(*f), *f = nullptr;
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// Shows the first reminder in the queue (or closes the card when there is none).
void Present() {
    if (g_queue.empty()) { Close(); return; }
    if (Busy()) {
        Close();
        SetTimer(g_hwnd, TIMER_WAIT, 30000, nullptr);
        return;
    }
    KillTimer(g_hwnd, TIMER_WAIT);
    if (!g_wnd) {
        static bool registered = false;
        if (!registered) {
            WNDCLASSEXW wc{ sizeof(wc) };
            wc.style = CS_DROPSHADOW;
            wc.lpfnWndProc = Proc;
            wc.hInstance = g_inst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = kClass;
            registered = RegisterClassExW(&wc) != 0;
        }
        RECT icon{};
        POINT at{ 0, 0 };
        if (g_tray.Rect(icon)) at = { icon.left, icon.top };
        g_dpi = (int)MonitorDpi(MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY));
        popup::LoadTheme();
        g_text = UiFont(15, g_dpi, FW_SEMIBOLD);
        g_small = UiFont(12, g_dpi, FW_NORMAL);
        g_glyph = UiFont(13, g_dpi, FW_NORMAL, tray_draw::IconFace());
        g_hot = kNone;
        g_wnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kClass, kAppName, WS_POPUP, 0, 0, 10, 10, nullptr, nullptr, g_inst, nullptr);
        if (!g_wnd) return;
        RoundCorners(g_wnd);
    }
    Layout();
    if (g_ring) {
        g_ring = false;
        if (g_sound) PlaySoundW(L"Notification.Reminder", nullptr, SND_ALIAS | SND_ASYNC | SND_NODEFAULT);
    }
}

void Add(const std::vector<int>& items) {
    bool added = false;
    for (int i : items) {
        Entry e{ g_items[i].text, g_items[i].due };
        bool have = false;
        for (const Entry& q : g_queue) have = have || (q.text == e.text && q.due == e.due);
        if (!have) g_queue.push_back(e), added = true;
    }
    if (added) g_ring = true;
    Present();
}

// After any change: drops reminders that were ticked off, snoozed or deleted.
void Sync() {
    size_t before = g_queue.size();
    g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(), [](const Entry& e) { return Find(e) < 0; }), g_queue.end());
    if (g_queue.size() == before) return;
    if (g_wnd || g_queue.empty()) Present();
}

}  // namespace alert


// ---- taskbar widget ------------------------------------------------------------------------------
// ( )  Call mom                 the next item: the soonest reminder, else the oldest open one
//      6:00 PM - 3 more         its reminder (red once due) and how many others are open

const wchar_t* kFont = L"Segoe UI";

struct WidgetView {
    std::wstring text, meta;
    bool late = false, empty = false;
};

WidgetView MakeView() {
    WidgetView v;
    const std::int64_t now = Now();
    int next = todo::Next(g_items), open = todo::OpenCount(g_items);
    if (next < 0) {
        v.text = T(L"Nothing to do");
        v.empty = true;
        return v;
    }
    const todo::Item& it = g_items[next];
    v.text = it.text;
    if (g_w.time && it.due) {
        v.meta = ItemWhen(it, now);
        v.late = it.due <= now;
    }
    if (g_w.count && open > 1) {
        if (!v.meta.empty()) v.meta += L" \x00B7 ";
        v.meta += TF(L"{count} more", { { L"count", std::to_wstring(open - 1) } });
    }
    return v;
}

struct WidgetLayout {
    int pad, circle, gap;
};
WidgetLayout MakeWidgetLayout(int dpi) { return { MulDiv(8, dpi, 96), MulDiv(16, dpi, 96), MulDiv(8, dpi, 96) }; }

// Text sizes, shared by WidgetSize and PaintWidget: one line, or the item over its reminder / count.
int WidgetPx(int dpi, bool twoLines, bool meta) { return MulDiv(twoLines ? (meta ? 11 : 12) : 13, dpi, 96); }

// As wide as its text needs (the longer of the two lines), from a short minimum up to the width chosen in the menu,
// past which the text ends in "...".
SIZE WidgetSize(int dpi, bool vertical, int thickness) {
    const int across = std::max(MulDiv(24, dpi, 96), thickness - MulDiv(8, dpi, 96));
    if (vertical) return { across, MulDiv(52, dpi, 96) };
    const WidgetLayout L = MakeWidgetLayout(dpi);
    const WidgetView v = MakeView();
    const bool two = !v.meta.empty();
    int textW = tray_draw::Image::Measure(v.text.c_str(), kFont, v.empty ? FW_NORMAL : FW_SEMIBOLD, WidgetPx(dpi, two, false));
    if (two) textW = std::max(textW, tray_draw::Image::Measure(v.meta.c_str(), kFont, FW_NORMAL, WidgetPx(dpi, true, true)));
    const int want = L.pad + L.circle + L.gap + textW + MulDiv(2, dpi, 96) + L.pad;
    const int lo = MulDiv(72, dpi, 96), hi = MulDiv(kWidths[g_w.width], dpi, 96);
    return { std::max(lo, std::min(want, hi)), std::min(across, MulDiv(40, dpi, 96)) };
}

int g_widgetDpi = 96;  // the DPI the widget was last painted at (for where its circle is)

// The circle and some room round it, from the widget's start (x, or y on a vertical taskbar).
int CircleReach(int dpi) { return MulDiv(34, dpi, 96); }

void PaintWidget(tray_draw::Image& img, int dpi, POINT hot) {
    g_widgetDpi = dpi;
    const bool light = taskbar_widget::LightTaskbar();
    const tray_draw::Rgb fg = light ? tray_draw::Rgb{ 0, 0, 0 } : tray_draw::Rgb{ 255, 255, 255 }, red{ 232, 64, 64 };
    const tray_draw::Rgb accent = light ? tray_draw::Rgb{ 0, 103, 192 } : tray_draw::Rgb{ 96, 205, 255 };
    const WidgetLayout L = MakeWidgetLayout(dpi);
    const WidgetView v = MakeView();
    const bool vertical = img.h > img.w;
    const bool overCircle = hot.x >= 0 && (vertical ? hot.y : hot.x) < CircleReach(dpi) && !v.empty;
    auto circle = [&](float cx, float cy) {
        const float r = L.circle / 2.0f;
        const wchar_t check[2] = { (wchar_t)0xE73E, 0 };
        if (v.empty) {  // all done: a check mark
            img.Text(check, tray_draw::IconFace(), FW_NORMAL, cx - r, cy - r, r * 2, r * 2, fg, 0.6f);
        } else if (overCircle) {  // what a click does: a filled circle with the check mark
            img.FillCircle(cx, cy, r, accent);
            const float g = r * 1.1f;
            img.Text(check, tray_draw::IconFace(), FW_BOLD, cx - g / 2, cy - g / 2, g, g, light ? tray_draw::Rgb{ 255, 255, 255 } : tray_draw::Rgb{ 0, 0, 0 });
        } else {
            img.Arc(cx, cy, r, std::max(1.5f, L.circle / 10.0f), 1, v.late ? red : fg, v.late ? 1.0f : 0.8f);
        }
    };
    if (vertical) {
        int y = MulDiv(5, dpi, 96);
        circle(img.w / 2.0f, y + L.circle / 2.0f);
        y += L.circle + MulDiv(4, dpi, 96);
        const int px = MulDiv(11, dpi, 96);
        img.Label(v.text.c_str(), kFont, FW_SEMIBOLD, px, MulDiv(2, dpi, 96), y, img.w - MulDiv(4, dpi, 96), px + MulDiv(6, dpi, 96), fg, DT_CENTER,
                  v.empty ? 0.6f : 1);
        return;
    }
    circle(L.pad + L.circle / 2.0f, img.h / 2.0f);
    const int x = L.pad + L.circle + L.gap, w = img.w - x - L.pad;
    if (v.meta.empty()) {
        img.Label(v.text.c_str(), kFont, v.empty ? FW_NORMAL : FW_SEMIBOLD, WidgetPx(dpi, false, false), x, 0, w, img.h, fg, DT_LEFT, v.empty ? 0.6f : 1);
        return;
    }
    const int pxT = WidgetPx(dpi, true, false), pxM = WidgetPx(dpi, true, true);
    const int lineT = pxT + MulDiv(4, dpi, 96), lineM = pxM + MulDiv(3, dpi, 96), top = (img.h - lineT - lineM) / 2;
    img.Label(v.text.c_str(), kFont, FW_SEMIBOLD, pxT, x, top, w, lineT, fg, DT_LEFT);
    img.Label(v.meta.c_str(), kFont, FW_NORMAL, pxM, x, top + lineT, w, lineM, v.late ? red : fg, DT_LEFT, v.late ? 1.0f : 0.75f);
}

// The circle ticks the item off; anywhere else opens (or closes) the list above the widget.
void WidgetClick(POINT at, RECT screen) {
    RECT client{ 0, 0, screen.right - screen.left, screen.bottom - screen.top };
    const bool vertical = client.bottom > client.right;
    const int next = todo::Next(g_items);
    const int w = CircleReach(g_widgetDpi);
    const bool onCircle = vertical ? at.y < w : at.x < w;
    if (onCircle && next >= 0 && !popup::IsOpen()) {
        todo::Complete(g_items[next], Now());
        popup::Changed();
        return;
    }
    popup::Toggle(&screen);
}

void ShowMenu();
void WidgetMenu() { ShowMenu(); }

void UpdateWidget() {
    const bool want = g_w.show && !(g_w.hideEmpty && todo::OpenCount(g_items) == 0);
    if (!want) {
        taskbar_widget::Show(false);
        return;
    }
    if (!taskbar_widget::On()) taskbar_widget::Show(true);
    else taskbar_widget::Refresh();
}

// ---- the hover card ----
//  To-do                       3 open · 1 overdue
//  ( ) Call mom                         5:17 PM     (red: overdue)
//  ( ) Dentist                   Tomorrow 8:30 AM
//  ( ) Buy milk
//  + 2 more
//  Circle: tick off the first · Click: open the list · Drag: move

constexpr int kCardRows = 6;

std::vector<int> CardItems() {
    std::vector<int> out;
    for (int i : todo::DisplayOrder(g_items))
        if (!g_items[i].done) out.push_back(i);
    return out;
}

SIZE CardSize(int dpi) {
    const int rows = std::min((int)CardItems().size(), kCardRows), more = (int)CardItems().size() > kCardRows ? 1 : 0;
    const int body = rows ? rows * 28 + more * 22 : 30;
    return { MulDiv(290, dpi, 96), MulDiv(28 + body + 8 + 18, dpi, 96) };
}

void CardPaint(tray_draw::Image& img, int dpi, RECT b) {
    auto P = [dpi](int v) { return MulDiv(v, dpi, 96); };
    const bool light = taskbar_widget::LightTaskbar();
    const tray_draw::Rgb fg = light ? tray_draw::Rgb{ 0, 0, 0 } : tray_draw::Rgb{ 255, 255, 255 }, red{ 232, 64, 64 };
    const std::int64_t now = Now();
    const std::vector<int> items = CardItems();
    const int late = todo::OverdueCount(g_items, now);
    const int x = b.left, w = b.right - b.left;
    int y = b.top;

    img.Label(kAppName, kFont, FW_SEMIBOLD, P(14), x, y, w, P(22), fg);
    std::wstring counts = items.size() == 1 ? std::wstring(T(L"1 open")) : TF(L"{count} open", { { L"count", std::to_wstring(items.size()) } });
    const int countsW = tray_draw::Image::Measure(counts.c_str(), kFont, FW_NORMAL, P(12));
    if (late) {
        std::wstring lateText = TF(L"{count} overdue", { { L"count", std::to_wstring(late) } });
        const int lateW = tray_draw::Image::Measure(lateText.c_str(), kFont, FW_SEMIBOLD, P(12));
        img.Label(lateText.c_str(), kFont, FW_SEMIBOLD, P(12), x, y, w, P(22), red, DT_RIGHT);
        img.Label((counts + L" \x00B7").c_str(), kFont, FW_NORMAL, P(12), x, y, w - lateW - P(4), P(22), fg, DT_RIGHT, 0.6f);
    } else {
        img.Label(counts.c_str(), kFont, FW_NORMAL, P(12), x + w - countsW - P(2), y, countsW + P(2), P(22), fg, DT_RIGHT, 0.6f);
    }
    y += P(28);

    if (items.empty()) {
        img.Label(T(L"Nothing to do. Click the widget to add something."), kFont, FW_NORMAL, P(12), x, y, w, P(30), fg, DT_LEFT, 0.6f);
        y += P(30);
    }
    for (int k = 0; k < (int)items.size() && k < kCardRows; ++k) {
        const todo::Item& it = g_items[items[k]];
        const bool isLate = it.due && it.due <= now;
        const float cy = y + P(14), r = (float)P(7);
        img.Arc(x + r, cy, r, std::max(1.2f, (float)P(1) * 1.4f), 1, isLate ? red : fg, isLate ? 1.0f : 0.7f);
        int right = x + w;
        if (it.due) {
            std::wstring when = ItemWhen(it, now);
            const int ww = tray_draw::Image::Measure(when.c_str(), kFont, FW_NORMAL, P(12)) + P(2);
            img.Label(when.c_str(), kFont, FW_NORMAL, P(12), right - ww, y, ww, P(28), isLate ? red : fg, DT_RIGHT, isLate ? 1.0f : 0.6f);
            right -= ww + P(10);
        }
        const int tx = x + P(24);
        img.Label(it.text.c_str(), kFont, k == 0 ? FW_SEMIBOLD : FW_NORMAL, P(13), tx, y, right - tx, P(28), fg);
        y += P(28);
    }
    if ((int)items.size() > kCardRows) {
        img.Label(TF(L"+ {count} more", { { L"count", std::to_wstring(items.size() - kCardRows) } }).c_str(), kFont, FW_NORMAL, P(12), x + P(24), y, w,
                  P(22), fg, DT_LEFT, 0.6f);
        y += P(22);
    }
    y += P(8);
    img.FillRound((float)x, (float)(y - P(4)), (float)(x + w), (float)(y - P(4) + 1), 0, fg, 0.1f);
    img.Label(T(L"Circle: tick off  \x00B7  Click: open the list  \x00B7  Drag: move"), kFont, FW_NORMAL, P(11), x, y, w, P(18), fg, DT_LEFT, 0.5f);
}

// ---- tray menu -----------------------------------------------------------------------------------

// ---- the settings window -------------------------------------------------------------------------
// Everything that can be set, on one page applied as it changes (shared/settings_page.h):
//   Reminders: card or notification, sound, plain-word dates, the morning time   Taskbar widget: show, its reminder,
//   Quick-add shortcut [None][Ctrl+Alt+T][Win+Alt+T][Win+Alt+N]                   the count, hide when empty, width
//   Number on the tray icon [Open][Overdue][None]                                 Start with Windows
// Opened from the menu ("Settings..."), by the hub, and with --settings.

namespace settings {

namespace sp = settings_page;
constexpr int kPad = 20, kCol = 330, kRow = 40;
enum Id { kSegAlert, kSwSound, kSwNatural, kSegMorning, kSegHotkey, kSegBadge, kSwShow, kSwTime, kSwCount, kSwHide, kSegWidth, kSwAutostart, kDone, kOpenList };

int Px(int v) { return sp::Px(v); }

std::wstring HourText(int h) {
    SYSTEMTIME st{};
    st.wYear = 2000, st.wMonth = 1, st.wDay = 1, st.wHour = (WORD)h;
    wchar_t t[32] = {};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, t, ARRAYSIZE(t));
    return t;
}

int Build() {
    const int pad = Px(kPad), colW = Px(kCol), left = pad, right = sp::Width() - pad - colW, r = Px(kRow);
    // ---- left: reminders, shortcut, tray icon ----
    int y = pad;
    sp::Heading(T(L"Reminders"), left, y, colW);
    y += Px(30);
    {
        RECT card{ left, y, left + colW, y + 4 * r };
        sp::Card(card);
        int ry = card.top;
        sp::SegmentRow({ card.left, ry, card.right, ry + r }, T(L"Show them"), Px(170), kSegAlert, { T(L"Card"), T(L"Notification") }, g_card ? 0 : 1);
        ry += r;
        sp::Divider(card, ry);
        sp::Switch({ card.left, ry, card.right, ry + r }, kSwSound, T(L"Play a sound"), g_sound);
        ry += r;
        sp::Divider(card, ry);
        sp::Switch({ card.left, ry, card.right, ry + r }, kSwNatural, T(L"Read dates in plain words"), todo::NaturalDates());
        ry += r;
        sp::Divider(card, ry);
        std::vector<std::wstring> hours;
        int cur = -1;
        for (int k = 0; k < (int)ARRAYSIZE(kMornings); ++k) {
            hours.push_back(HourText(kMornings[k]));
            if (kMornings[k] == todo::MorningHour()) cur = k;
        }
        sp::SegmentRow({ card.left, ry, card.right, ry + r }, T(L"Mornings at"), Px(190), kSegMorning, hours, cur);
        y = card.bottom + Px(6);
        sp::Note(todo::NaturalDates() ? T(L"Type \"buy coffee at 2pm on 30 Dec\" or \"water plants every day\".") : T(L"Type @17:00, @fri 9:00 or @tomorrow after a to-do."),
                 { left, y, left + colW, y + Px(18) });
        y += Px(18) + Px(18);
    }
    sp::Heading(T(L"Quick-add shortcut"), left, y, colW);
    y += Px(30);
    {
        std::vector<std::wstring> names;
        for (int k = 0; k < kHotkeyCount; ++k) names.push_back(k ? kHotkeys[k].name : T(L"None"));
        sp::Segments({ left, y, left + colW, y + Px(32) }, kSegHotkey, names, std::max(0, g_hotkey));
        y += Px(32) + Px(4);
        if (g_hotkey > 0 && !g_hotkeyOk) {
            sp::Label(T(L"Used by another app: pick another one."), FW_NORMAL, 12, { left, y, left + colW, y + Px(18) }, { 232, 64, 64 });
            y += Px(18);
        }
        y += Px(14);
    }
    sp::Heading(T(L"Number on the tray icon"), left, y, colW);
    y += Px(30);
    sp::Segments({ left, y, left + colW, y + Px(32) }, kSegBadge, { T(L"Open to-dos"), T(L"Overdue only"), T(L"None") }, g_badge);
    y += Px(32);
    const int leftBottom = y;

    // ---- right: the taskbar widget, startup ----
    y = pad;
    sp::Heading(T(L"Taskbar widget"), right, y, colW);
    y += Px(30);
    {
        RECT card{ right, y, right + colW, y + 5 * r };
        sp::Card(card);
        int ry = card.top;
        sp::Switch({ card.left, ry, card.right, ry + r }, kSwShow, T(L"Show the next to-do"), g_w.show);
        const int ids[3] = { kSwTime, kSwCount, kSwHide };
        const wchar_t* labels[3] = { T(L"Show its reminder"), T(L"Show how many more there are"), T(L"Hide it when the list is empty") };
        const bool vals[3] = { g_w.time, g_w.count, g_w.hideEmpty };
        for (int k = 0; k < 3; ++k) {
            ry += r;
            sp::Divider(card, ry);
            sp::Switch({ card.left, ry, card.right, ry + r }, ids[k], labels[k], vals[k], g_w.show);
        }
        ry += r;
        sp::Divider(card, ry);
        sp::SegmentRow({ card.left, ry, card.right, ry + r }, T(L"At most"), Px(200), kSegWidth, { T(L"Narrow"), T(L"Medium"), T(L"Wide") }, g_w.width, g_w.show);
        y = card.bottom + Px(6);
        sp::Note(T(L"It fits its text. Right-click it to move it."), { right, y, right + colW, y + Px(18) });
        y += Px(18) + Px(18);
    }
    sp::Heading(T(L"Startup"), right, y, colW);
    y += Px(30);
    {
        RECT card{ right, y, right + colW, y + r };
        sp::Card(card);
        sp::Switch(card, kSwAutostart, T(L"Start with Windows"), tray_basics::AutostartEnabled(kRunValue));
        y = card.bottom;
    }
    int bottom = std::max(leftBottom, y) + Px(24);

    // ---- footer ----
    RECT done{ sp::Width() - pad - Px(110), bottom, sp::Width() - pad, bottom + Px(32) };
    sp::Button(done, kDone, 0, T(L"Done"), true);
    RECT list{ done.left - Px(130), bottom, done.left - Px(10), bottom + Px(32) };
    sp::Button(list, kOpenList, 0, T(L"Open the list"), false);
    sp::Note(T(L"Changes apply right away."), { left, bottom, list.left - Px(12), bottom + Px(32) });
    return done.bottom + pad;
}

void Act(const sp::Ctl& c, bool) {
    switch (c.id) {
        case kSegAlert: g_card = c.sub == 0; if (!g_card) alert::Close(); break;
        case kSwSound: g_sound = !g_sound; break;
        case kSwNatural: todo::NaturalDates() = !todo::NaturalDates(); break;
        case kSegMorning: todo::MorningHour() = kMornings[c.sub]; break;
        case kSegHotkey: g_hotkey = c.sub; SaveSettings(); RegisterQuickHotkey(); return;
        case kSegBadge: g_badge = c.sub; break;
        case kSwShow: g_w.show = !g_w.show; break;
        case kSwTime: g_w.time = !g_w.time; break;
        case kSwCount: g_w.count = !g_w.count; break;
        case kSwHide: g_w.hideEmpty = !g_w.hideEmpty; break;
        case kSegWidth: g_w.width = c.sub; break;
        case kSwAutostart: tray_basics::SetAutostart(kRunValue, !tray_basics::AutostartEnabled(kRunValue)); return;
        case kOpenList: sp::Close(); popup::Open(); return;
        case kDone: sp::Close(); return;
        default: return;
    }
    SaveSettings();
    UpdateIcon(true);
    UpdateWidget();
}

void Open() {
    popup::Close();
    sp::Page page;
    page.cls = L"KrispyTodoSettings";
    page.title = T(L"To-do settings");
    page.width = 720;
    page.inst = g_inst;
    page.icon = LoadIconW(g_inst, MAKEINTRESOURCEW(1));
    page.rtl = i18n::Rtl();
    page.build = Build;
    page.act = Act;
    sp::Open(page);
}

}  // namespace settings

void ShowMenu() {
    ReloadIfChanged();
    popup::Close();
    HMENU m = CreatePopupMenu();
    const std::int64_t now = Now();
    std::vector<int> open;  // soonest reminder first, then the oldest
    for (int i : todo::DisplayOrder(g_items))
        if (!g_items[i].done) open.push_back(i);
    if (open.empty()) {
        AppendMenuW(m, MF_STRING | MF_DISABLED, 0, T(L"Nothing to do"));
    } else {
        AppendMenuW(m, MF_STRING | MF_DISABLED, 0, T(L"Choose one to tick it off:"));
        for (int k = 0; k < (int)open.size() && k < kMenuItems; ++k) {
            const todo::Item& it = g_items[open[k]];
            std::wstring label = todo::MenuLabel(it.text);
            if (it.due) label += L"\t" + std::wstring(it.due <= now ? L"\x23F0 " : L"") + ItemWhen(it, now);  // right-aligned; overdue: an alarm clock
            AppendMenuW(m, MF_STRING, ID_ITEM_FIRST + open[k], label.c_str());
            if (k == 0) SetMenuDefaultItem(m, ID_ITEM_FIRST + open[k], FALSE);  // the next one, in bold
        }
        if ((int)open.size() > kMenuItems)
            AppendMenuW(m, MF_STRING, ID_OPEN, TF(L"{count} more...", { { L"count", std::to_wstring(open.size() - kMenuItems) } }).c_str());
    }
    int late = todo::OverdueCount(g_items, now);
    if (late) {
        HMENU snooze = CreatePopupMenu();
        AppendMenuW(snooze, MF_STRING, ID_SNOOZE_FIRST + kSnooze10, T(L"10 minutes"));
        AppendMenuW(snooze, MF_STRING, ID_SNOOZE_FIRST + kSnooze60, T(L"1 hour"));
        AppendMenuW(snooze, MF_STRING, ID_SNOOZE_FIRST + kSnoozeTomorrow, T(L"Until tomorrow morning"));
        AppendMenuW(m, MF_POPUP, (UINT_PTR)snooze, TF(L"Snooze overdue ({count})", { { L"count", std::to_wstring(late) } }).c_str());
    }
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_OPEN, T(L"Open the list"));
    if (open.empty()) SetMenuDefaultItem(m, ID_OPEN, FALSE);
    std::wstring quickLabel = std::wstring(T(L"Quick add...")) + (g_hotkeyOk ? std::wstring(L"	") + kHotkeys[g_hotkey].name : L"");
    AppendMenuW(m, MF_STRING, ID_QUICK, quickLabel.c_str());
    int done = todo::DoneCount(g_items);
    AppendMenuW(m, MF_STRING | (done ? 0 : MF_GRAYED), ID_CLEAR, TF(L"Clear completed ({count})", { { L"count", std::to_wstring(done) } }).c_str());
    AppendMenuW(m, MF_STRING, ID_FILE, T(L"Open the list file"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    auto check = [](bool on) -> UINT { return MF_STRING | (on ? MF_CHECKED : 0); };
    auto radio = [](bool on) -> UINT { return MF_STRING | (on ? MF_CHECKED | MFT_RADIOCHECK : 0); };
    HMENU widget = CreatePopupMenu();
    AppendMenuW(widget, check(g_w.show), ID_W_SHOW, T(L"Show the next to-do on the taskbar"));
    const UINT on = g_w.show ? 0 : MF_GRAYED;
    AppendMenuW(widget, check(g_w.time) | on, ID_W_TIME, T(L"Show its reminder"));
    AppendMenuW(widget, check(g_w.count) | on, ID_W_COUNT, T(L"Show how many more there are"));
    AppendMenuW(widget, check(g_w.hideEmpty) | on, ID_W_HIDE, T(L"Hide it when the list is empty"));
    AppendMenuW(widget, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(widget, MF_STRING | MF_DISABLED, 0, T(L"Fits its text, at most:"));
    AppendMenuW(widget, radio(g_w.width == 0) | on, ID_WIDTH_FIRST + 0, T(L"Narrow"));
    AppendMenuW(widget, radio(g_w.width == 1) | on, ID_WIDTH_FIRST + 1, T(L"Medium"));
    AppendMenuW(widget, radio(g_w.width == 2) | on, ID_WIDTH_FIRST + 2, T(L"Wide"));
    AppendMenuW(widget, MF_SEPARATOR, 0, nullptr);
    taskbar_widget::AddMenu(widget, ID_WIDGET_FIRST);
    AppendMenuW(m, MF_POPUP, (UINT_PTR)widget, T(L"Taskbar widget"));
    AppendMenuW(m, MF_STRING, ID_SETTINGS, T(L"Settings..."));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, ID_EXIT, T(L"Exit"));

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(g_hwnd);
    UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | (i18n::Rtl() ? TPM_LAYOUTRTL | TPM_RIGHTALIGN : 0);
    UINT cmd = TrackPopupMenu(m, flags, pt.x, pt.y, 0, g_hwnd, nullptr);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
    if (taskbar_widget::Command(cmd)) { memory_trim::Soon(); return; }
    if (cmd >= ID_ITEM_FIRST && cmd < ID_ITEM_FIRST + g_items.size()) {
        if (!g_items[cmd - ID_ITEM_FIRST].done) todo::Complete(g_items[cmd - ID_ITEM_FIRST], Now());
        Save();
        UpdateIcon();
        ScheduleDue();
    }
    if (cmd >= ID_SNOOZE_FIRST && cmd <= ID_SNOOZE_FIRST + kSnoozeTomorrow) {
        std::int64_t at = Now();
        for (todo::Item& it : g_items)
            if (!it.done && it.due && it.due <= at) SnoozeItem(it, (int)(cmd - ID_SNOOZE_FIRST));
        popup::Changed();
    }
    if (cmd >= ID_HOTKEY_FIRST && cmd < ID_HOTKEY_FIRST + (UINT)kHotkeyCount) {
        g_hotkey = (int)(cmd - ID_HOTKEY_FIRST);
        SaveSettings();
        RegisterQuickHotkey();
    }
    switch (cmd) {
        case ID_OPEN: popup::Open(); break;
        case ID_QUICK: quick::Open(); break;
        case ID_SETTINGS: settings::Open(); break;
        case ID_ALERT_CARD: case ID_ALERT_NOTIFY: g_card = cmd == ID_ALERT_CARD; SaveSettings(); if (!g_card) alert::Close(); break;
        case ID_CLEAR: todo::ClearDone(g_items); Save(); UpdateIcon(); ScheduleDue(); break;
        case ID_FILE: OpenFile(); break;
        case ID_AUTOSTART: tray_basics::SetAutostart(kRunValue, !tray_basics::AutostartEnabled(kRunValue)); break;
        case ID_SOUND: g_sound = !g_sound; SaveSettings(); break;
        case ID_NATURAL: todo::NaturalDates() = !todo::NaturalDates(); SaveSettings(); break;
        case ID_W_SHOW: g_w.show = !g_w.show; SaveSettings(); UpdateWidget(); break;
        case ID_W_TIME: g_w.time = !g_w.time; SaveSettings(); UpdateWidget(); break;
        case ID_W_COUNT: g_w.count = !g_w.count; SaveSettings(); UpdateWidget(); break;
        case ID_W_HIDE: g_w.hideEmpty = !g_w.hideEmpty; SaveSettings(); UpdateWidget(); break;
        default:
            if (cmd >= ID_WIDTH_FIRST && cmd <= ID_WIDTH_FIRST + 2) g_w.width = (int)(cmd - ID_WIDTH_FIRST);
            else if (cmd >= ID_BADGE_FIRST && cmd <= ID_BADGE_FIRST + 2) g_badge = (int)(cmd - ID_BADGE_FIRST);
            else if (cmd >= ID_MORNING_FIRST && cmd < ID_MORNING_FIRST + 24) todo::MorningHour() = (int)(cmd - ID_MORNING_FIRST);
            else break;
            SaveSettings();
            UpdateIcon(true);
            break;
        case ID_EXIT: DestroyWindow(g_hwnd); return;
    }
    memory_trim::Soon();
}

// ---- main window ---------------------------------------------------------------------------------

LRESULT CALLBACK MainProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == g_taskbarCreatedMsg && msg != 0) {  // Explorer restarted
        g_tray.added = false;
        UpdateIcon(true);
        return 0;
    }
    if (msg == krispy::SyncMessage()) {
        switch (static_cast<krispy::Event>(wp)) {
            case krispy::Event::Quit: DestroyWindow(h); break;
            case krispy::Event::OpenSettings: settings::Open(); break;
            default: break;
        }
        return 0;
    }
    switch (msg) {
        case WM_TRAY:
            switch (LOWORD(lp)) {
                case NIN_SELECT:
                case NIN_KEYSELECT: popup::Toggle(); return 0;
                case NIN_BALLOONUSERCLICK: popup::Open(); return 0;
                case WM_CONTEXTMENU: ShowMenu(); return 0;
                case WM_MOUSEMOVE: {  // keep the badge right when the file was edited elsewhere (cheap: one stat)
                    static ULONGLONG last = 0;
                    if (GetTickCount64() - last > 2000) {
                        last = GetTickCount64();
                        ReloadIfChanged();
                        CheckDue();
                    }
                    return 0;
                }
            }
            return 0;
        case WM_OPEN: if (wp == 1) quick::Open(); else if (wp == 2) settings::Open(); else popup::Open(); return 0;
        case WM_HOTKEY:
            if (wp == HOTKEY_ID) quick::Open();
            return 0;
        case WM_TIMER:
            if (wp == alert::TIMER_WAIT) alert::Present();  // the full-screen app may have ended
            if (wp == TIMER_DUE) {
                ReloadIfChanged();
                CheckDue();
                popup::Invalidate();  // a time turned red
            }
            if (wp == TIMER_WATCH || wp == TIMER_RELOAD) {  // the folder changed (settled), or a read to try again
                KillTimer(h, wp);
                ReloadIfChanged();
                CheckDue();  // new reminders are scheduled, the badge and widget follow
            }
            if (wp == TIMER_SAVE) {  // a save another app blocked
                KillTimer(h, TIMER_SAVE);
                FILETIME t{};
                // Changed there meanwhile: what is in the file wins (as everywhere else); otherwise write ours again.
                if (FileTime(ListPath(), t) && CompareFileTime(&t, &g_fileTime) != 0) { ReloadIfChanged(); CheckDue(); }
                else Save(true);
            }
            if (wp == TIMER_PROMOTE && (tray_basics::PromoteIcon(ICON_ID) || ++g_promoteTries >= 20)) {
                KillTimer(h, TIMER_PROMOTE);
                tray_basics::SaveDword(L"TodoIconPromoted", 1);
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (lp && !lstrcmpW((LPCWSTR)lp, L"ImmersiveColorSet")) {
                bool light = tray_basics::LightTaskbar();
                if (light != g_light) {
                    g_light = light;
                    tray_basics::ApplyMenuTheme(light);
                    UpdateIcon(true);
                }
                taskbar_widget::Refresh();  // text colour of a light or dark taskbar
            }
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED: UpdateIcon(true); taskbar_widget::Refresh(); return 0;
        case WM_TIMECHANGE: CheckDue(); return 0;
        case WM_POWERBROADCAST:
            if (wp == PBT_APMRESUMEAUTOMATIC) CheckDue();  // reminders that came due while the PC slept
            return TRUE;
        case WM_ENDSESSION:
            if (wp) DestroyWindow(h);
            return 0;
        case WM_CLOSE: DestroyWindow(h); return 0;
        case WM_DESTROY:
            popup::Close();
            quick::Close();
            alert::Close();
            UnregisterHotKey(h, HOTKEY_ID);
            taskbar_widget::Show(false);
            g_tray.Delete();
            if (g_icon) { DestroyIcon(g_icon); g_icon = nullptr; }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR cmdLine, int) {
    if (cmdLine && wcsstr(cmdLine, L"--quit")) return tray_basics::QuitRunning(kSelf);

    // One instance: a second start opens the running one's list (it may take the foreground: we have it now).
    HANDLE mutex = CreateMutexW(nullptr, TRUE, L"Local\\KrispyTools.Todo");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS || krispy::Running(kSelf)) {
        if (HWND w = krispy::FindApp(kSelf)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid) AllowSetForegroundWindow(pid);
            PostMessageW(w, WM_OPEN, cmdLine && wcsstr(cmdLine, L"--quick") ? 1 : cmdLine && wcsstr(cmdLine, L"--settings") ? 2 : 0, 0);
        }
        if (mutex) CloseHandle(mutex);
        return 0;
    }
    g_inst = inst;
    i18n::Init();
    g_light = tray_basics::LightTaskbar();
    tray_basics::ApplyMenuTheme(g_light);
    g_taskbarCreatedMsg = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilter(g_taskbarCreatedMsg, MSGFLT_ADD);
    ChangeWindowMessageFilter(krispy::SyncMessage(), MSGFLT_ADD);
    ChangeWindowMessageFilter(WM_OPEN, MSGFLT_ADD);

    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = MainProc;
    wc.hInstance = inst;
    wc.lpszClassName = krispy::MainClass(kSelf);
    if (!RegisterClassExW(&wc)) return 1;
    g_hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, kAppName, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, inst, nullptr);
    if (!g_hwnd) return 1;
    g_tray.wnd = g_hwnd;
    g_tray.id = ICON_ID;
    g_tray.callback = WM_TRAY;

    tray_basics::RegisterInstall(kSelf);
    LoadSettings();
    taskbar_widget::Callbacks cb;
    cb.size = WidgetSize;
    cb.paint = PaintWidget;
    cb.click = WidgetClick;
    cb.menu = WidgetMenu;
    cb.cardSize = CardSize;
    cb.cardPaint = CardPaint;
    taskbar_widget::Init(inst, L"KrispyTodoWidget", L"TodoWidget", cb);
    Load();
    RegisterQuickHotkey();
    UpdateIcon(true);
    CheckDue();  // reminders that came due while it was not running: one notification
    if (!tray_basics::LoadDword(L"TodoIconPromoted", 0)) SetTimer(g_hwnd, TIMER_PROMOTE, 500, nullptr);
    if (cmdLine && wcsstr(cmdLine, L"--quick")) quick::Open();
    if (cmdLine && wcsstr(cmdLine, L"--settings")) settings::Open();
    krispy::PostAll(krispy::Event::Started, kSelf);
    memory_trim::Soon(3000);

    // The list's folder is watched, so a change made in an editor or by a sync tool shows (and its reminders are set)
    // at once: the message loop also waits on the change handle, so nothing polls.
    std::wstring dir = ListPath();
    dir.resize(dir.find_last_of(L'\\'));
    CreateDirectoryW(dir.c_str(), nullptr);
    HANDLE watch = FindFirstChangeNotificationW(dir.c_str(), FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
    if (watch == INVALID_HANDLE_VALUE) watch = nullptr;
    MSG msg;
    for (bool quit = false; !quit;) {
        DWORD r = MsgWaitForMultipleObjectsEx(watch ? 1 : 0, &watch, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (watch && r == WAIT_OBJECT_0) {
            // an editor saves in a few steps (temp file, rename): read once it has settled
            SetTimer(g_hwnd, TIMER_WATCH, 300, nullptr);
            if (!FindNextChangeNotification(watch)) { FindCloseChangeNotification(watch); watch = nullptr; }
            continue;
        }
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) { quit = true; break; }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (watch) FindCloseChangeNotification(watch);
    krispy::PostAll(krispy::Event::Exiting, kSelf);
    ReleaseMutex(mutex);
    CloseHandle(mutex);
    return 0;
}
