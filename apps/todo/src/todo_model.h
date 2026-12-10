#pragma once
// To-do's list, without Windows calls (tests/todo_model_test.cpp). The list is kept as a Markdown checklist, so the
// file reads well and can be edited anywhere; a reminder is written after the text as Obsidian's Reminder plugin does:
//     - [ ] Buy milk (@2026-12-09 17:00)
//     - [x] Call the dentist
// Reading is forgiving: "* [ ]", "- [X]", a plain "- item" or any other non-empty line become items too.
//
// Times are local wall-clock times packed as yyyymmddhhmm (202612091700): they compare as numbers, need no time zone,
// and the app converts "now" once (Now() in main.cpp).
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace todo {

constexpr size_t kMaxText = 500;  // characters in one item
// The hour of a reminder for a day without a time ("@tomorrow", "(@2026-12-10)"); the app sets it (default 9).
inline int& MorningHour() {
    static int h = 9;
    return h;
}

// How a reminder comes back once the item is done.
enum Repeat : int { kOnce = 0, kDaily, kWeekdays, kWeekly, kMonthly, kRepeats };

struct Item {
    std::wstring text;
    bool done = false;
    std::int64_t due = 0;  // the reminder, yyyymmddhhmm; 0: none
    int repeat = kOnce;    // with a reminder only: ticking it off moves the reminder on instead
};

// ---- times ------------------------------------------------------------------------------------------------------

struct When { int y = 0, mo = 0, d = 0, h = 0, mi = 0; };

inline std::int64_t Pack(const When& w) {
    return (((std::int64_t)w.y * 100 + w.mo) * 100 + w.d) * 10000 + w.h * 100 + w.mi;
}
inline When Unpack(std::int64_t s) {
    When w;
    w.mi = (int)(s % 100), s /= 100;
    w.h = (int)(s % 100), s /= 100;
    w.d = (int)(s % 100), s /= 100;
    w.mo = (int)(s % 100), s /= 100;
    w.y = (int)s;
    return w;
}

// Days since 1970-01-01 for a proleptic Gregorian date, and back (Howard Hinnant's algorithms).
inline std::int64_t DaysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (std::int64_t)doe - 719468;
}
inline void CivilFromDays(std::int64_t z, int& y, int& m, int& d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp < 10 ? mp + 3 : mp - 9);
    y = (int)(yoe + era * 400 + (m <= 2));
}

inline bool ValidDate(int y, int m, int d) {
    if (y < 1970 || y > 9999 || m < 1 || m > 12 || d < 1) return false;
    int y2, m2, d2;
    CivilFromDays(DaysFromCivil(y, m, d), y2, m2, d2);
    return y2 == y && m2 == m && d2 == d;
}

// Minutes since 1970 and back: for "in 30 minutes" and "how long until".
inline std::int64_t ToMinutes(std::int64_t s) {
    When w = Unpack(s);
    return DaysFromCivil(w.y, w.mo, w.d) * 1440 + w.h * 60 + w.mi;
}
inline std::int64_t FromMinutes(std::int64_t m) {
    std::int64_t days = m >= 0 ? m / 1440 : (m - 1439) / 1440;
    int mins = (int)(m - days * 1440);
    When w;
    CivilFromDays(days, w.y, w.mo, w.d);
    w.h = mins / 60;
    w.mi = mins % 60;
    return Pack(w);
}
inline std::int64_t AddMinutes(std::int64_t s, std::int64_t minutes) { return FromMinutes(ToMinutes(s) + minutes); }
inline std::int64_t DayOf(std::int64_t s) { return s / 10000; }  // yyyymmdd
inline std::int64_t AtTime(std::int64_t day, int h, int mi) { return day * 10000 + h * 100 + mi; }
inline std::int64_t AddDays(std::int64_t day, int n) { return DayOf(AddMinutes(AtTime(day, 0, 0), (std::int64_t)n * 1440)); }
inline int Weekday(std::int64_t s) {  // 0 Sunday .. 6 Saturday
    When w = Unpack(s);
    std::int64_t z = DaysFromCivil(w.y, w.mo, w.d);
    return (int)((z % 7 + 11) % 7);  // 1970-01-01 was a Thursday
}

// ---- text -------------------------------------------------------------------------------------------------------

inline bool Space(wchar_t c) { return c == L' ' || c == L'\t' || c == 0x00A0 || c == 0x3000; }
inline bool Digit(wchar_t c) { return c >= L'0' && c <= L'9'; }

inline std::wstring Trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && Space(s[a])) ++a;
    while (b > a && Space(s[b - 1])) --b;
    return s.substr(a, b - a);
}

inline std::wstring Lower(std::wstring s) {
    for (wchar_t& c : s)
        if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
    return s;
}

// What the user typed or pasted, as one item: line breaks and tabs become spaces, ends trimmed, length capped.
inline std::wstring Clean(const std::wstring& typed) {
    std::wstring s;
    s.reserve(typed.size());
    for (wchar_t c : typed) s += (c == L'\r' || c == L'\n' || c == L'\t') ? L' ' : c;
    s = Trim(s);
    if (s.size() > kMaxText) {
        s.resize(kMaxText);
        if (s.size() && s.back() >= 0xD800 && s.back() <= 0xDBFF) s.pop_back();  // no half surrogate pair
    }
    return s;
}

// Reads digits at s[i...] into v (at most maxDigits); false when there are none.
inline bool Number(const std::wstring& s, size_t& i, int& v, size_t maxDigits = 4) {
    size_t start = i;
    v = 0;
    while (i < s.size() && Digit(s[i]) && i - start < maxDigits) v = v * 10 + (s[i++] - L'0');
    return i > start;
}

// "17:00", "17", "5pm", "5:30 pm", "9.15" -> hour and minute; the whole string must be a time.
inline bool ParseClock(const std::wstring& raw, int& h, int& mi) {
    std::wstring s = Lower(Trim(raw));
    size_t i = 0;
    if (!Number(s, i, h, 2)) return false;
    mi = 0;
    if (i < s.size() && (s[i] == L':' || s[i] == L'.')) {
        ++i;
        size_t before = i;
        if (!Number(s, i, mi, 2) || i - before != 2) return false;
    }
    while (i < s.size() && Space(s[i])) ++i;
    std::wstring rest = s.substr(i);
    if (rest == L"am" || rest == L"a") {
        if (h < 1 || h > 12) return false;
        if (h == 12) h = 0;
    } else if (rest == L"pm" || rest == L"p") {
        if (h < 1 || h > 12) return false;
        if (h != 12) h += 12;
    } else if (!rest.empty()) {
        return false;
    }
    return h >= 0 && h <= 23 && mi >= 0 && mi <= 59;
}

// "2026-12-09", "2026-12-09 17:00" -> a time; the whole string must match.
inline bool ParseIso(const std::wstring& raw, std::int64_t& out) {
    std::wstring s = Trim(raw);
    size_t i = 0;
    int y, m, d;
    if (!Number(s, i, y, 4) || i != 4 || i >= s.size() || s[i++] != L'-') return false;
    size_t mStart = i;
    if (!Number(s, i, m, 2) || i - mStart != 2 || i >= s.size() || s[i++] != L'-') return false;
    size_t dStart = i;
    if (!Number(s, i, d, 2) || i - dStart != 2 || !ValidDate(y, m, d)) return false;
    int h = MorningHour(), mi = 0;
    if (i < s.size() && !ParseClock(s.substr(i), h, mi)) return false;
    out = Pack({ y, m, d, h, mi });
    return true;
}

// ---- dates as people write them ---------------------------------------------------------------------------------
// "at 2pm on the 30th of december", "dec 30 2pm", "30 dec 14:00", "30.12. 14:00", "next friday at noon", "tomorrow
// evening", "in 2 hours", "the 30th": words in any order, read relative to `now`. Small words (at, on, the, of, by,
// this, next) are skipped; any other word makes it not a date. A day without a year that has passed means next year;
// "the 30th" alone, this month or next. A date without a time gets MorningHour(); a time without a date is today,
// or tomorrow once passed. A bare hour (no am/pm, no minutes) from 1 to 7 is afternoon: "at 3" is 15:00.

inline std::vector<std::wstring> Words(const std::wstring& s) {
    std::vector<std::wstring> w;
    std::wstring cur;
    for (wchar_t c : s) {
        if (Space(c) || c == L',') {
            if (!cur.empty()) w.push_back(cur), cur.clear();
        } else {
            cur += c;
        }
    }
    if (!cur.empty()) w.push_back(cur);
    return w;
}

// "jan", "january", "sept" -> 1..12; 0 when not a month.
inline int MonthWord(const std::wstring& w) {
    static const wchar_t* names[12] = { L"january", L"february", L"march", L"april", L"may", L"june",
                                        L"july", L"august", L"september", L"october", L"november", L"december" };
    if (w.size() < 3) return 0;
    std::wstring s = w.back() == L'.' ? w.substr(0, w.size() - 1) : w;
    for (int k = 0; k < 12; ++k) {
        std::wstring n = names[k];
        if (s.size() >= 3 && s.size() <= n.size() && n.compare(0, s.size(), s) == 0) return k + 1;
    }
    return 0;
}

// "fri", "friday", "tues", "thurs" -> 0 Sunday .. 6 Saturday; -1 when not a day.
inline int WeekdayWord(const std::wstring& w) {
    static const wchar_t* names[7] = { L"sunday", L"monday", L"tuesday", L"wednesday", L"thursday", L"friday", L"saturday" };
    std::wstring s = w.back() == L'.' ? w.substr(0, w.size() - 1) : w;
    if (s.size() < 3) return -1;
    for (int k = 0; k < 7; ++k) {
        std::wstring n = names[k];
        if (s.size() <= n.size() && n.compare(0, s.size(), s) == 0) return k;
    }
    return -1;
}

// "30", "30th", "1st", "2nd", "3rd" -> 1..31; 0 when not a day of the month. `ordinal` says it had a suffix.
inline int DayNumber(const std::wstring& w, bool& ordinal) {
    size_t i = 0;
    int v;
    ordinal = false;
    if (!Number(w, i, v, 2) || v < 1 || v > 31) return 0;
    std::wstring rest = w.substr(i);
    if (rest.empty()) return v;
    if (rest == L"st" || rest == L"nd" || rest == L"rd" || rest == L"th") { ordinal = true; return v; }
    return 0;
}

// "30.12.", "30.12.2026", "30.12" (when it cannot be a time) -> day and month (and year).
inline bool DottedDate(const std::wstring& w, int& d, int& m, int& y) {
    size_t i = 0;
    y = 0;
    if (!Number(w, i, d, 2) || i >= w.size() || w[i] != L'.') return false;
    ++i;
    size_t ms = i;
    if (!Number(w, i, m, 2)) return false;
    bool trailingDot = false;
    if (i < w.size() && w[i] == L'.') {
        ++i;
        trailingDot = true;
        if (i < w.size()) {
            size_t ys = i;
            if (!Number(w, i, y, 4) || i - ys != 4) return false;
        }
    }
    if (i != w.size() || d < 1 || d > 31 || m < 1 || m > 12) return false;
    bool couldBeTime = !trailingDot && i - ms == 2 && d <= 23 && m <= 59;  // "9.15" is a time
    return !couldBeTime;
}

inline bool ParsePhrase(const std::wstring& raw, std::int64_t now, std::int64_t& out) {
    std::vector<std::wstring> w = Words(Lower(Trim(raw)));
    // "2 pm" -> "2pm"
    for (size_t k = 0; k + 1 < w.size(); ++k)
        if (Digit(w[k].back()) && (w[k + 1] == L"am" || w[k + 1] == L"pm" || w[k + 1] == L"a.m." || w[k + 1] == L"p.m.")) {
            w[k] += w[k + 1].substr(0, 1) + L"m";
            w.erase(w.begin() + (long)k + 1);
        }
    if (w.empty()) return false;
    const std::int64_t today = DayOf(now);
    const When tw = Unpack(now);
    int h = -1, mi = 0;           // the time
    int defaultHour = -1;          // "evening", "tonight": a time when none is given
    std::int64_t day = -1;         // an exact day (today, tomorrow, a weekday, an ISO date)
    int month = 0, dom = 0, year = 0;  // a calendar date, put together at the end
    std::int64_t rel = -1;         // "in 2 hours": minutes from now
    bool afterAt = false, any = false, weekend = false;
    for (size_t k = 0; k < w.size(); ++k) {
        const std::wstring& t = w[k];
        bool wasAt = afterAt;
        afterAt = false;
        if (t == L"week" && k > 0 && w[k - 1] == L"next") {  // "next week": the coming Monday
            if (day >= 0) return false;
            any = true;
            day = AddDays(today, (1 - Weekday(now) + 7) % 7 ? (1 - Weekday(now) + 7) % 7 : 7);
            continue;
        }
        if (t == L"weekend") {  // "this weekend", "on the weekend": the coming Saturday (Sunday once it has passed)
            if (day >= 0) return false;
            any = weekend = true;
            int wd = Weekday(now);
            day = wd == 0 ? today : AddDays(today, (6 - wd + 7) % 7);
            continue;
        }
        if (t == L"at" || t == L"@") { afterAt = true; continue; }
        if (t == L"on" || t == L"the" || t == L"of" || t == L"by" || t == L"this" || t == L"next" || t == L"due") continue;
        any = true;
        if (t == L"in" || t == L"after") {  // in N units / in an hour
            if (k + 1 >= w.size()) return false;
            size_t i = 0;
            int n = 0;
            std::wstring unit;
            if (w[k + 1] == L"a" || w[k + 1] == L"an") {
                n = 1;
                if (k + 2 >= w.size()) return false;
                unit = w[k + 2];
                k += 2;
            } else if (Number(w[k + 1], i, n, 4)) {
                unit = w[k + 1].substr(i);
                ++k;
                if (unit.empty()) {
                    if (k + 1 >= w.size()) return false;
                    unit = w[++k];
                }
            } else {
                return false;
            }
            std::int64_t per = 0;
            if (unit == L"m" || unit == L"min" || unit == L"mins" || unit == L"minute" || unit == L"minutes") per = 1;
            else if (unit == L"h" || unit == L"hr" || unit == L"hrs" || unit == L"hour" || unit == L"hours") per = 60;
            else if (unit == L"d" || unit == L"day" || unit == L"days") per = 1440;
            else if (unit == L"w" || unit == L"week" || unit == L"weeks") per = 10080;
            if (!per || n <= 0 || rel >= 0) return false;
            rel = (std::int64_t)n * per;
            continue;
        }
        if (t == L"today") { day = today; continue; }
        if (t == L"tonight") { day = today; defaultHour = 20; continue; }
        if (t == L"tomorrow" || t == L"tmr" || t == L"tmrw") { day = AddDays(today, 1); continue; }
        if (t == L"noon" || t == L"midday") { h = 12, mi = 0; continue; }
        if (t == L"morning") { defaultHour = MorningHour(); continue; }
        if (t == L"afternoon") { defaultHour = 15; continue; }
        if (t == L"evening") { defaultHour = 18; continue; }
        if (int wd = WeekdayWord(t); wd >= 0 && !Digit(t[0])) {
            int ahead = (wd - Weekday(now) + 7) % 7;
            day = AddDays(today, ahead == 0 ? 7 : ahead);
            continue;
        }
        if (int m = MonthWord(t)) { if (month) return false; month = m; continue; }
        std::int64_t iso;
        if (ParseIso(t, iso)) { day = DayOf(iso); continue; }
        int dd, mm, yy;
        if (DottedDate(t, dd, mm, yy)) { dom = dd, month = mm, year = yy; continue; }
        bool ordinal = false;
        int dn = DayNumber(t, ordinal);
        bool nextIsMonth = k + 1 < w.size() && (MonthWord(w[k + 1]) || (w[k + 1] == L"of" && k + 2 < w.size() && MonthWord(w[k + 2])));
        bool prevIsMonth = k > 0 && MonthWord(w[k - 1]);
        if (dn && !wasAt && (ordinal || nextIsMonth || prevIsMonth)) { if (dom) return false; dom = dn; continue; }
        size_t i = 0;
        int n;
        if (Number(t, i, n, 4) && i == 4 && i == t.size() && n >= 1970 && (month || dom)) { year = n; continue; }
        int ch, cm;
        if (ParseClock(t, ch, cm)) {
            bool bare = t.find_first_not_of(L"0123456789") == std::wstring::npos;
            if (bare && ch >= 1 && ch <= 7) ch += 12;  // "at 3": the afternoon
            h = ch, mi = cm;
            continue;
        }
        return false;
    }
    if (!any) return false;
    if (rel >= 0) {
        if (h >= 0 || day >= 0 || month || dom) return false;
        out = AddMinutes(now, rel);
        return true;
    }
    if (month && !dom) return false;  // "may" alone is a word, not a date
    int hh = h >= 0 ? h : defaultHour >= 0 ? defaultHour : MorningHour(), mm2 = h >= 0 ? mi : 0;
    if (dom) {
        if (day >= 0) return false;
        if (month) {
            int y = year ? year : tw.y;
            if (!ValidDate(y, month, dom)) return false;
            std::int64_t t = Pack({ y, month, dom, hh, mm2 });
            if (!year && t < now) {
                if (!ValidDate(y + 1, month, dom)) return false;
                t = Pack({ y + 1, month, dom, hh, mm2 });
            }
            out = t;
            return true;
        }
        // "the 30th": this month, else the next month that has that day
        int y = tw.y, m = tw.mo;
        for (int tries = 0; tries < 13; ++tries) {
            if (ValidDate(y, m, dom)) {
                std::int64_t t = Pack({ y, m, dom, hh, mm2 });
                if (t >= now) { out = t; return true; }
            }
            if (++m > 12) m = 1, ++y;
        }
        return false;
    }
    if (day >= 0) {
        out = AtTime(day, hh, mm2);
        if (weekend && out <= now) {  // the weekend's time today has passed: Sunday, or next Saturday on a Sunday
            day = AddDays(day, Weekday(AtTime(day, 0, 0)) == 6 ? 1 : 6);
            out = AtTime(day, hh, mm2);
        }
        return true;
    }
    if (h >= 0 || defaultHour >= 0) {  // a time only: today, or tomorrow once passed
        std::int64_t t = AtTime(today, hh, mm2);
        out = t > now ? t : AtTime(AddDays(today, 1), hh, mm2);
        return true;
    }
    return false;
}

// Words that can start a reminder at the end of typed text without "@" ("Buy coffee at 2pm on the 30th of december").
inline bool StartsWhen(const std::wstring& w) {
    static const wchar_t* words[] = { L"at", L"on", L"in", L"by", L"today", L"tonight", L"tomorrow", L"tmrw", L"next", L"this", L"noon", L"weekend" };
    for (const wchar_t* s : words)
        if (w == s) return true;
    bool ordinal;
    std::int64_t iso;
    int d, m, y;
    return WeekdayWord(w) >= 0 || MonthWord(w) || (DayNumber(w, ordinal) && ordinal) || ParseIso(w, iso) || DottedDate(w, d, m, y);
}

// Plain-language reminders at the end of typed text ("... at 2pm on the 30th of december"); the app may turn it off.
inline bool& NaturalDates() {
    static bool on = true;
    return on;
}

// The earliest word from which the rest of `text` reads as a date: the text before it and the time.
inline bool TakeNaturalWhen(const std::wstring& text, std::int64_t now, std::wstring& rest, std::int64_t& due) {
    std::wstring lower = Lower(text);
    // word starts
    std::vector<size_t> starts;
    for (size_t i = 0; i < lower.size(); ++i)
        if (!Space(lower[i]) && lower[i] != L',' && (i == 0 || Space(lower[i - 1]) || lower[i - 1] == L',')) starts.push_back(i);
    for (size_t k = 1; k < starts.size(); ++k) {
        size_t a = starts[k], e = a;
        while (e < lower.size() && !Space(lower[e]) && lower[e] != L',') ++e;
        if (!StartsWhen(lower.substr(a, e - a))) continue;
        std::int64_t t;
        if (!ParsePhrase(lower.substr(a), now, t)) continue;
        // "plan the next week", "the next friday's meeting": the thing itself, not when.
        if (lower.compare(a, 5, L"next ") == 0 && k > 1 && lower.compare(starts[k - 1], 4, L"the ") == 0) continue;
        // Small words just before the date belong to it ("pay rent the 1st", "meet on the 30th"), not to the text.
        while (k > 1) {
            size_t pa = starts[k - 1], pe = pa;
            while (pe < lower.size() && !Space(lower[pe]) && lower[pe] != L',') ++pe;
            const std::wstring pw = lower.substr(pa, pe - pa);
            if (pw != L"the" && pw != L"on" && pw != L"at" && pw != L"by" && pw != L"this" && pw != L"next") break;
            a = pa;
            --k;
        }
        std::wstring before = Trim(text.substr(0, a));
        while (!before.empty() && (before.back() == L',' || before.back() == L'-')) before = Trim(before.substr(0, before.size() - 1));
        if (before.empty()) return false;
        rest = before;
        due = t;
        return true;
    }
    return false;
}

// ---- repeats ----------------------------------------------------------------------------------------------------

// How a repeat is written in the file and typed: "every day", "every weekday", "every week", "every month".
inline const wchar_t* RepeatWords(int r) {
    switch (r) {
        case kDaily: return L"every day";
        case kWeekdays: return L"every weekday";
        case kWeekly: return L"every week";
        case kMonthly: return L"every month";
        default: return L"";
    }
}

// The next time after `due` (yyyymmddhhmm) by `r`: a day, the next Monday to Friday, a week, or the same day of the
// next month (the month's last day when it is shorter).
inline std::int64_t NextRepeat(std::int64_t due, int r) {
    When w = Unpack(due);
    std::int64_t day = DayOf(due);
    switch (r) {
        case kDaily: day = AddDays(day, 1); break;
        case kWeekdays:
            do day = AddDays(day, 1);
            while (Weekday(AtTime(day, 0, 0)) == 0 || Weekday(AtTime(day, 0, 0)) == 6);
            break;
        case kWeekly: day = AddDays(day, 7); break;
        case kMonthly: {
            int y = w.y, m = w.mo + 1, d = w.d;
            if (m > 12) m = 1, ++y;
            while (d > 28 && !ValidDate(y, m, d)) --d;
            day = (std::int64_t)y * 10000 + m * 100 + d;
            break;
        }
        default: return due;
    }
    return AtTime(day, w.h, w.mi);
}

// Finds a repeat in typed text after its first word ("water the plants every day at 9", "standup every monday 9:30",
// "pay rent monthly") and removes it. `weekday`: the day "every monday" names (-1 none). A lone "daily" / "weekly"
// / "monthly" counts only at the end or before a time ("read daily news" stays as typed).
inline bool TakeRepeat(const std::wstring& text, std::wstring& before, std::wstring& after, int& repeat, int& weekday) {
    std::wstring lower = Lower(text);
    struct W { size_t a, e; std::wstring s; };
    std::vector<W> words;
    for (size_t i = 0; i < lower.size();) {
        while (i < lower.size() && (Space(lower[i]) || lower[i] == L',')) ++i;
        size_t a = i;
        while (i < lower.size() && !Space(lower[i]) && lower[i] != L',') ++i;
        if (i > a) words.push_back({ a, i, lower.substr(a, i - a) });
    }
    for (size_t k = 1; k < words.size(); ++k) {
        int r = kOnce, wd = -1;
        size_t last = k;
        const std::wstring& w = words[k].s;
        if ((w == L"every" || w == L"each") && k + 1 < words.size()) {
            const std::wstring& n = words[k + 1].s;
            last = k + 1;
            if (n == L"day") r = kDaily;
            else if (n == L"weekday" || n == L"weekdays" || n == L"workday" || n == L"workdays") r = kWeekdays;
            else if (n == L"week") r = kWeekly;
            else if (n == L"month") r = kMonthly;
            else if ((wd = WeekdayWord(n)) >= 0) r = kWeekly;
        } else if (w == L"daily" || w == L"weekly" || w == L"monthly") {
            bool atEnd = k + 1 == words.size() || StartsWhen(words[k + 1].s);
            if (atEnd) r = w == L"daily" ? kDaily : w == L"weekly" ? kWeekly : kMonthly;
        }
        if (r == kOnce) continue;
        before = Trim(text.substr(0, words[k].a)), after = Trim(text.substr(words[last].e));
        while (!before.empty() && (before.back() == L',' || before.back() == L'-')) before = Trim(before.substr(0, before.size() - 1));
        if (before.empty()) return false;
        repeat = r;
        weekday = wd;
        return true;
    }
    return false;
}

// The first reminder of a repeating item: the time read from the text (else the morning hour) on its day (else
// today), moved to the named weekday or off the weekend, and on until it is after `now`.
inline std::int64_t FirstRepeat(std::int64_t due, int r, int weekday, std::int64_t now) {
    When w = due ? Unpack(due) : When{};
    int h = due ? w.h : MorningHour(), mi = due ? w.mi : 0;
    std::int64_t day = due ? DayOf(due) : DayOf(now);
    if (!due && AtTime(day, h, mi) <= now) day = AddDays(day, 1);  // no time typed: the next morning, not next period
    if (weekday >= 0)
        while (Weekday(AtTime(day, 0, 0)) != weekday) day = AddDays(day, 1);
    if (r == kWeekdays)
        while (Weekday(AtTime(day, 0, 0)) == 0 || Weekday(AtTime(day, 0, 0)) == 6) day = AddDays(day, 1);
    std::int64_t t = AtTime(day, h, mi);
    for (int guard = 0; t <= now && guard < 4000; ++guard) t = NextRepeat(t, r);
    return t;
}

// Ticks an item off, or back on. A repeating one with a reminder stays open with its next reminder after `now`;
// true when that happened.
inline bool Complete(Item& it, std::int64_t now) {
    if (!it.done && it.repeat != kOnce && it.due) {
        std::int64_t t = it.due;
        do t = NextRepeat(t, it.repeat);
        while (t <= now);
        it.due = t;
        return true;
    }
    it.done = !it.done;
    return false;
}

// What follows "@" in typed text, read relative to `now` (and, when none of these fit, ParsePhrase):
//   17:00, 5pm, 9          today at that time, or tomorrow when it has passed
//   30m, 2h, 1d, 90 min    from now
//   tomorrow [time], tom   tomorrow (9:00 without a time); also "today 18:00"
//   mon .. sun [time]      the next such day (not today)
//   2026-12-24 [time]      that day
inline bool ParseWhenShort(const std::wstring& raw, std::int64_t now, std::int64_t& out);
inline bool ParseWhen(const std::wstring& raw, std::int64_t now, std::int64_t& out) {
    return ParseWhenShort(raw, now, out) || ParsePhrase(raw, now, out);
}
inline bool ParseWhenShort(const std::wstring& raw, std::int64_t now, std::int64_t& out) {
    std::wstring s = Lower(Trim(raw));
    if (s.empty()) return false;
    const std::int64_t today = DayOf(now);
    int h = 0, mi = 0;
    if (ParseClock(s, h, mi)) {
        std::int64_t t = AtTime(today, h, mi);
        out = t > now ? t : AtTime(AddDays(today, 1), h, mi);
        return true;
    }
    if (ParseIso(s, out)) return true;
    {  // relative: a number, then a unit
        size_t i = 0;
        int n;
        if (Number(s, i, n, 4)) {
            while (i < s.size() && Space(s[i])) ++i;
            std::wstring unit = s.substr(i);
            std::int64_t mins = -1;
            if (unit == L"m" || unit == L"min" || unit == L"mins" || unit == L"minute" || unit == L"minutes") mins = n;
            else if (unit == L"h" || unit == L"hr" || unit == L"hrs" || unit == L"hour" || unit == L"hours") mins = (std::int64_t)n * 60;
            else if (unit == L"d" || unit == L"day" || unit == L"days") mins = (std::int64_t)n * 1440;
            if (mins > 0) {
                out = AddMinutes(now, mins);
                return true;
            }
            return false;
        }
    }
    // a day word, then an optional time
    size_t sp = s.find(L' ');
    std::wstring word = s.substr(0, sp), rest = sp == std::wstring::npos ? L"" : s.substr(sp + 1);
    std::int64_t day = -1;
    if (word == L"today") day = today;
    else if (word == L"tomorrow" || word == L"tom" || word == L"tmr" || word == L"tmrw") day = AddDays(today, 1);
    else {
        static const wchar_t* names[7] = { L"sun", L"mon", L"tue", L"wed", L"thu", L"fri", L"sat" };
        for (int k = 0; k < 7; ++k)
            if (word.size() >= 3 && word.compare(0, 3, names[k]) == 0) {
                int ahead = (k - Weekday(now) + 7) % 7;
                day = AddDays(today, ahead == 0 ? 7 : ahead);
            }
    }
    if (day < 0) return false;
    h = MorningHour(), mi = 0;
    if (!rest.empty() && !ParseClock(rest, h, mi)) return false;
    out = AtTime(day, h, mi);
    return true;
}

// Typed text with an optional reminder at the end ("Call mom @18:00", "Pay rent @fri", "Buy coffee at 2pm on the
// 30th of december"): the text without it and the time. Without a readable "@..." or date the text stays as typed
// (an email address keeps its @: it needs a space before).
// A repeat ("every day", "every monday", "weekly") anywhere after the first word comes out too, into `repeat`, and
// gives the item a reminder (the morning hour when no time is typed).
inline void ParseTypedOnce(const std::wstring& typed, std::int64_t now, std::wstring& text, std::int64_t& due) {
    text = Clean(typed);
    due = 0;
    size_t at = text.rfind(L'@');
    std::int64_t t;
    if (at == std::wstring::npos || (at > 0 && !Space(text[at - 1])) || !ParseWhen(text.substr(at + 1), now, t)) {
        std::wstring rest;
        if (NaturalDates() && TakeNaturalWhen(text, now, rest, t)) text = rest, due = t;
        return;
    }
    std::wstring rest = Trim(text.substr(0, at));
    if (rest.empty()) return;  // only a time: keep it as text
    text = rest;
    due = t;
}
inline void ParseTyped(const std::wstring& typed, std::int64_t now, std::wstring& text, std::int64_t& due, int& repeat) {
    repeat = kOnce;
    std::wstring before, after;
    int weekday = -1;
    if (!TakeRepeat(Clean(typed), before, after, repeat, weekday)) {
        ParseTypedOnce(typed, now, text, due);
        return;
    }
    std::int64_t t;
    if (!after.empty() && ParseWhen(after, now, t)) text = before, due = t;  // "every monday 9:30"
    else ParseTypedOnce(after.empty() ? before : before + L" " + after, now, text, due);
    due = FirstRepeat(due, repeat, weekday, now);
}
inline void ParseTyped(const std::wstring& typed, std::int64_t now, std::wstring& text, std::int64_t& due) {
    int repeat;
    ParseTyped(typed, now, text, due, repeat);
}

// Typed text with its reminder set to `when` (what follows "@", e.g. "1h", "tomorrow"), replacing one it already had;
// an empty `when` removes it. With no text yet the result starts with " @when", so typing goes in front of it.
inline std::wstring WithWhen(const std::wstring& typed, const std::wstring& when, std::int64_t now) {
    std::wstring text, base;
    std::int64_t due = 0, t = 0;
    int repeat = kOnce;
    ParseTyped(typed, now, text, due, repeat);
    base = due ? text : Clean(typed);
    if (!base.empty() && base[0] == L'@' && ParseWhen(base.substr(1), now, t)) base.clear();  // only a reminder
    if (repeat != kOnce && !base.empty()) base += std::wstring(L" ") + RepeatWords(repeat);  // the repeat stays
    if (when.empty()) return base;
    return base.empty() ? L" @" + when : base + L" @" + when;
}

// "(@2026-12-09 17:00)" or "(@2026-12-09 17:00 every day)" at the end of a stored line: removed from `text`,
// returned in `due` (and `repeat`).
inline void TakeStoredDue(std::wstring& text, std::int64_t& due, int& repeat) {
    due = 0;
    repeat = kOnce;
    if (text.size() < 4 || text.back() != L')') return;
    size_t open = text.rfind(L"(@");
    if (open == std::wstring::npos) return;
    std::wstring inner = text.substr(open + 2, text.size() - open - 3);
    int r = kOnce;
    for (int k = kDaily; k < kRepeats; ++k) {
        std::wstring w = RepeatWords(k);
        if (inner.size() > w.size() && Lower(inner.substr(inner.size() - w.size())) == w) { r = k; inner = Trim(inner.substr(0, inner.size() - w.size())); break; }
    }
    std::int64_t t;
    if (!ParseIso(inner, t)) return;
    due = t;
    repeat = r;
    text = Trim(text.substr(0, open));
}
inline void TakeStoredDue(std::wstring& text, std::int64_t& due) {
    int repeat;
    TakeStoredDue(text, due, repeat);
}

inline std::wstring StoredDue(std::int64_t due, int repeat = kOnce) {
    When w = Unpack(due);  // no swprintf: it would pull printf into the exe
    auto two = [](int v) { return std::wstring(1, (wchar_t)(L'0' + v / 10 % 10)) + (wchar_t)(L'0' + v % 10); };
    std::wstring r = repeat != kOnce ? std::wstring(L" ") + RepeatWords(repeat) : L"";
    return L"(@" + two(w.y / 100) + two(w.y) + L"-" + two(w.mo) + L"-" + two(w.d) + L" " + two(w.h) + L":" + two(w.mi) + r + L")";
}

// ---- the list ---------------------------------------------------------------------------------------------------

// One line of the file; false for a blank line.
inline bool ParseLine(const std::wstring& raw, Item& out) {
    std::wstring s = Trim(raw);
    if (s.empty()) return false;
    out = Item();
    if (s.size() >= 2 && (s[0] == L'-' || s[0] == L'*' || s[0] == L'+') && Space(s[1])) {
        s = Trim(s.substr(2));
        if (s.size() >= 3 && s[0] == L'[' && s[2] == L']' && (s.size() == 3 || Space(s[3]))) {
            wchar_t m = s[1];
            out.done = m == L'x' || m == L'X';
            s = Trim(s.substr(3));
        }
    }
    out.text = Clean(s);
    TakeStoredDue(out.text, out.due, out.repeat);
    return !out.text.empty();
}

inline std::vector<Item> Parse(const std::wstring& text) {
    std::vector<Item> items;
    size_t pos = 0;
    if (!text.empty() && text[0] == 0xFEFF) pos = 1;  // a byte order mark
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        Item it;
        if (ParseLine(line, it)) items.push_back(it);
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }
    return items;
}

inline std::wstring Serialize(const std::vector<Item>& items) {
    std::wstring out;
    for (const Item& it : items)
        out += (it.done ? L"- [x] " : L"- [ ] ") + it.text + (it.due ? L" " + StoredDue(it.due, it.repeat) : L"") + L"\r\n";
    return out;
}

inline int OpenCount(const std::vector<Item>& items) {
    int n = 0;
    for (const Item& it : items) n += it.done ? 0 : 1;
    return n;
}

inline int DoneCount(const std::vector<Item>& items) { return (int)items.size() - OpenCount(items); }

inline int OverdueCount(const std::vector<Item>& items, std::int64_t now) {
    int n = 0;
    for (const Item& it : items) n += !it.done && it.due && it.due <= now ? 1 : 0;
    return n;
}

inline void ClearDone(std::vector<Item>& items) {
    std::vector<Item> keep;
    for (const Item& it : items)
        if (!it.done) keep.push_back(it);
    items.swap(keep);
}

// The order on screen and in the tray menu: open items with a reminder, soonest first; then the other open items,
// oldest first (the file's order: new items are added at the end); then done ones. Values are indexes into `items`.
inline std::vector<int> DisplayOrder(const std::vector<Item>& items) {
    std::vector<int> timed, open, done;
    for (int i = 0; i < (int)items.size(); ++i) (items[i].done ? done : items[i].due ? timed : open).push_back(i);
    std::stable_sort(timed.begin(), timed.end(), [&](int a, int b) { return items[a].due < items[b].due; });
    timed.insert(timed.end(), open.begin(), open.end());
    timed.insert(timed.end(), done.begin(), done.end());
    return timed;
}

// The item the tray shows: the one with the soonest reminder, else the oldest open one; -1 when nothing is open.
inline int Next(const std::vector<Item>& items) {
    std::vector<int> order = DisplayOrder(items);
    return !order.empty() && !items[order[0]].done ? order[0] : -1;
}

// The soonest reminder still ahead of `now`, for the timer; 0 when there is none.
inline std::int64_t NextDueAfter(const std::vector<Item>& items, std::int64_t now) {
    std::int64_t best = 0;
    for (const Item& it : items)
        if (!it.done && it.due > now && (!best || it.due < best)) best = it.due;
    return best;
}

// Moves item `from` to just before item `before` (items.size(): to the end), as a drag in the list does.
inline void MoveItem(std::vector<Item>& items, int from, int before) {
    if (from < 0 || from >= (int)items.size() || before < 0 || before > (int)items.size() || before == from || before == from + 1) return;
    Item it = items[from];
    items.erase(items.begin() + from);
    if (before > from) --before;
    items.insert(items.begin() + before, it);
}

// Moves item i to the top of the list (it becomes the oldest).
inline void MoveToTop(std::vector<Item>& items, int i) {
    if (i <= 0 || i >= (int)items.size()) return;
    Item it = items[i];
    items.erase(items.begin() + i);
    items.insert(items.begin(), it);
}

// A menu label: at most `max` characters (an ellipsis when cut), "&" doubled so it is not read as a shortcut key.
inline std::wstring MenuLabel(const std::wstring& text, size_t max = 60) {
    std::wstring s = text;
    if (s.size() > max) {
        s.resize(max - 1);
        if (!s.empty() && s.back() >= 0xD800 && s.back() <= 0xDBFF) s.pop_back();
        s = Trim(s) + L"\x2026";
    }
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L'&') out += L'&';
        out += c;
    }
    return out;
}

}  // namespace todo
