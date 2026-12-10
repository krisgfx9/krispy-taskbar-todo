// To-do's list file and order (apps/todo/src/todo_model.h).
#include <cassert>
#include <cstdio>

#include "../apps/todo/src/todo_model.h"

using namespace todo;

int main() {
    // Reading: checkboxes in any common spelling, plain bullets and plain lines; blank lines skipped.
    std::wstring file = L"\xFEFF- [ ] Buy milk\r\n- [x] Call the dentist\n* [X] Pay rent\n\n   \n- Plain bullet\nJust a line\n+ [ ]   spaced   \n- [ ]\n";
    std::vector<Item> items = Parse(file);
    assert(items.size() == 6);
    assert(items[0].text == L"Buy milk" && !items[0].done);
    assert(items[1].text == L"Call the dentist" && items[1].done);
    assert(items[2].text == L"Pay rent" && items[2].done);
    assert(items[3].text == L"Plain bullet" && !items[3].done);
    assert(items[4].text == L"Just a line" && !items[4].done);
    assert(items[5].text == L"spaced" && !items[5].done);  // "- [ ]" alone (empty) is skipped
    assert(OpenCount(items) == 4 && DoneCount(items) == 2);

    // Not a checkbox: "[link]" text stays as written.
    Item it;
    assert(ParseLine(L"- [docs] read", it) && it.text == L"[docs] read" && !it.done);
    assert(ParseLine(L"-not a bullet", it) && it.text == L"-not a bullet");

    // Writing and reading back gives the same list.
    std::wstring out = Serialize(items);
    assert(out.find(L"- [ ] Buy milk\r\n- [x] Call the dentist\r\n") == 0);
    std::vector<Item> again = Parse(out);
    assert(again.size() == items.size());
    for (size_t i = 0; i < items.size(); ++i) assert(again[i].text == items[i].text && again[i].done == items[i].done);

    // Typed text: one line, trimmed, capped.
    assert(Clean(L"  two\r\nlines\t ") == L"two  lines");
    assert(Clean(std::wstring(800, L'a')).size() == kMaxText);
    assert(Clean(L"   ").empty());

    // Open items first, then done ones, each in file order.
    std::vector<int> order = DisplayOrder(items);
    assert((order == std::vector<int>{ 0, 3, 4, 5, 1, 2 }));

    MoveToTop(items, 4);
    assert(items[0].text == L"Just a line" && items[1].text == L"Buy milk");
    MoveToTop(items, 0);  // no-op
    MoveToTop(items, 99);
    assert(items[0].text == L"Just a line");

    ClearDone(items);
    assert(items.size() == 4 && DoneCount(items) == 0);

    // Menu labels: "&" doubled, long text cut with an ellipsis.
    assert(MenuLabel(L"Salt & pepper") == L"Salt && pepper");
    std::wstring longText(100, L'x');
    std::wstring label = MenuLabel(longText, 20);
    assert(label.size() == 20 && label.back() == L'\x2026');

    assert(Parse(L"").empty() && Serialize({}).empty());


    // ---- reminders ----
    const std::int64_t now = 202612091530;  // Wednesday 9 December 2026, 15:30
    assert(Weekday(now) == 3);
    assert(AddMinutes(202612312350, 20) == 202701010010 && AddMinutes(202803010000, -1) == 202802292359);
    assert(ToMinutes(202612091600) - ToMinutes(now) == 30);

    std::int64_t t = 0;
    assert(ParseWhen(L"17:00", now, t) && t == 202612091700);
    assert(ParseWhen(L"9", now, t) && t == 202612100900);          // 9:00 has passed: tomorrow
    assert(ParseWhen(L"5pm", now, t) && t == 202612091700);
    assert(ParseWhen(L"5:30 PM", now, t) && t == 202612091730);
    assert(ParseWhen(L"12am", now, t) && t == 202612100000);
    assert(ParseWhen(L"30m", now, t) && t == 202612091600);
    assert(ParseWhen(L"2h", now, t) && t == 202612091730);
    assert(ParseWhen(L"1 day", now, t) && t == 202612101530);
    assert(ParseWhen(L"tomorrow", now, t) && t == 202612100900);
    assert(ParseWhen(L"Tomorrow 18:15", now, t) && t == 202612101815);
    assert(ParseWhen(L"today 20:00", now, t) && t == 202612092000);
    assert(ParseWhen(L"fri", now, t) && t == 202612110900);
    assert(ParseWhen(L"wednesday 8am", now, t) && t == 202612160800);  // today is Wednesday: next week
    assert(ParseWhen(L"2026-12-24", now, t) && t == 202612240900);
    assert(ParseWhen(L"2026-12-24 18:30", now, t) && t == 202612241830);
    assert(!ParseWhen(L"25:00", now, t) && !ParseWhen(L"2026-02-30", now, t) && !ParseWhen(L"later", now, t));
    assert(!ParseWhen(L"13pm", now, t) && !ParseWhen(L"5x", now, t) && !ParseWhen(L"", now, t));

    std::wstring text;
    std::int64_t due;
    ParseTyped(L"Call mom @18:00", now, text, due);
    assert(text == L"Call mom" && due == 202612091800);
    ParseTyped(L"Mail bob@example.com", now, text, due);       // no space before @: an address
    assert(text == L"Mail bob@example.com" && due == 0);
    ParseTyped(L"Ask @ the desk", now, text, due);             // not a time
    assert(text == L"Ask @ the desk" && due == 0);
    ParseTyped(L"@5pm", now, text, due);                       // only a time: kept as text
    assert(text == L"@5pm" && due == 0);

    // Stored as "(@yyyy-mm-dd hh:mm)" after the text, read back.
    std::vector<Item> timedList = Parse(L"- [ ] Old one\n- [ ] Dentist (@2026-12-10 08:30)\n- [ ] Call mom (@2026-12-09 18:00)\n"
                                        L"- [x] Done (@2026-12-01 09:00)\n- [ ] Newer\n- [ ] Day only (@2026-12-12)\n- [ ] Bad (@soon)\n");
    assert(timedList.size() == 7);
    assert(timedList[1].text == L"Dentist" && timedList[1].due == 202612100830);
    assert(timedList[5].due == 202612120900);
    assert(timedList[6].text == L"Bad (@soon)" && timedList[6].due == 0);
    assert(Serialize(timedList).find(L"- [ ] Call mom (@2026-12-09 18:00)\r\n") != std::wstring::npos);
    std::vector<Item> back = Parse(Serialize(timedList));
    for (size_t i = 0; i < back.size(); ++i) assert(back[i].text == timedList[i].text && back[i].due == timedList[i].due);

    // Soonest reminder first, then the oldest without one; done last.
    assert((DisplayOrder(timedList) == std::vector<int>{ 2, 1, 5, 0, 4, 6, 3 }));
    assert(Next(timedList) == 2);
    assert(NextDueAfter(timedList, now) == 202612091800);
    assert(NextDueAfter(timedList, 202612091800) == 202612100830);
    assert(OverdueCount(timedList, 202612100900) == 2);
    // Without reminders the oldest open item is next; nothing open: -1.
    std::vector<Item> plain = Parse(L"- [x] a\n- [ ] b\n- [ ] c\n");
    assert(Next(plain) == 1);
    assert(Next(Parse(L"- [x] a\n")) == -1 && Next({}) == -1);

    // Dates as people write them (now: Wednesday 9 December 2026, 15:30).
    assert(ParsePhrase(L"at 2pm on the 30th of december", now, t) && t == 202612301400);
    assert(ParsePhrase(L"dec 30 2pm", now, t) && t == 202612301400);
    assert(ParsePhrase(L"30 Dec 14:00", now, t) && t == 202612301400);
    assert(ParsePhrase(L"December 30th, 2 pm", now, t) && t == 202612301400);
    assert(ParsePhrase(L"30.12. 14:00", now, t) && t == 202612301400);
    assert(ParsePhrase(L"30.12.2027", now, t) && t == 202712300900);
    assert(ParsePhrase(L"on the 3rd of january", now, t) && t == 202701030900);    // passed this year: next year
    assert(ParsePhrase(L"jan 3 2028 9:30", now, t) && t == 202801030930);
    assert(ParsePhrase(L"the 30th", now, t) && t == 202612300900);
    assert(ParsePhrase(L"the 5th at 8am", now, t) && t == 202701050800);          // passed this month: next month
    assert(ParsePhrase(L"next friday at noon", now, t) && t == 202612111200);
    assert(ParsePhrase(L"tomorrow evening", now, t) && t == 202612101800);
    assert(ParsePhrase(L"tonight", now, t) && t == 202612092000);
    assert(ParsePhrase(L"at 3", now, t) && t == 202612101500);                    // 15:00 passed: tomorrow
    assert(ParsePhrase(L"at 5", now, t) && t == 202612091700);                    // a bare 1..7 is the afternoon
    assert(ParsePhrase(L"in 2 hours", now, t) && t == 202612091730);
    assert(ParsePhrase(L"in an hour", now, t) && t == 202612091630);
    assert(ParsePhrase(L"in 1 week", now, t) && t == 202612161530);
    assert(!ParsePhrase(L"may", now, t) && !ParsePhrase(L"the station", now, t) && !ParsePhrase(L"31 feb", now, t));
    assert(!ParsePhrase(L"in the morning", now, t) && !ParsePhrase(L"at", now, t));
    assert(ParseWhen(L"30 dec 2pm", now, t) && t == 202612301400);               // also after "@"

    // ... and at the end of typed text, without "@".
    ParseTyped(L"Buy coffee at 2pm on the 30th of december", now, text, due);
    assert(text == L"Buy coffee" && due == 202612301400);
    ParseTyped(L"Call mom tomorrow at 6pm", now, text, due);
    assert(text == L"Call mom" && due == 202612101800);
    ParseTyped(L"Dentist, fri 8:30", now, text, due);
    assert(text == L"Dentist" && due == 202612110830);
    ParseTyped(L"Pick up kids at 3", now, text, due);
    assert(text == L"Pick up kids" && due == 202612101500);
    ParseTyped(L"Meet at the station", now, text, due);        // not a date: kept
    assert(text == L"Meet at the station" && due == 0);
    ParseTyped(L"Call tom", now, text, due);                   // a name, not "tomorrow"
    assert(text == L"Call tom" && due == 0);
    ParseTyped(L"Ask if we may", now, text, due);
    assert(text == L"Ask if we may" && due == 0);
    ParseTyped(L"Read chapter 2", now, text, due);
    assert(text == L"Read chapter 2" && due == 0);
    ParseTyped(L"Meeting at 10 in the office", now, text, due);
    assert(text == L"Meeting at 10 in the office" && due == 0);
    ParseTyped(L"tomorrow", now, text, due);                   // only a date: kept as text
    assert(text == L"tomorrow" && due == 0);
    NaturalDates() = false;
    ParseTyped(L"Call mom tomorrow", now, text, due);
    assert(text == L"Call mom tomorrow" && due == 0);
    NaturalDates() = true;
    assert(WithWhen(L"Buy coffee at 2pm", L"1h", now) == L"Buy coffee @1h");

    // The reminder picker: sets, replaces and removes the "@..." at the end.
    assert(WithWhen(L"Call mom", L"1h", now) == L"Call mom @1h");
    assert(WithWhen(L"Call mom @18:00", L"tomorrow", now) == L"Call mom @tomorrow");
    assert(WithWhen(L"Call mom @18:00", L"", now) == L"Call mom");
    assert(WithWhen(L"Mail bob@example.com", L"1h", now) == L"Mail bob@example.com @1h");
    assert(WithWhen(L"", L"1h", now) == L" @1h");
    assert(WithWhen(L" @1h", L"mon", now) == L" @mon");

    // Repeats: typed anywhere after the first word, stored in the reminder's brackets, moved on when ticked off.
    {
        int r = 0;
        ParseTyped(L"Water the plants every day at 9", now, text, due, r);
        assert(text == L"Water the plants" && r == kDaily && due == 202612100900);  // 9:00 has passed today
        ParseTyped(L"Standup every monday 9:30", now, text, due, r);
        assert(text == L"Standup" && r == kWeekly && due == 202612140930);
        ParseTyped(L"Pay rent monthly", now, text, due, r);
        assert(text == L"Pay rent" && r == kMonthly && due == 202612100900);  // the morning hour, tomorrow
        ParseTyped(L"Timesheet every weekday at 17:00", now, text, due, r);
        assert(text == L"Timesheet" && r == kWeekdays && due == 202612091700);
        ParseTyped(L"Gym weekly fri 7pm", now, text, due, r);
        assert(text == L"Gym" && r == kWeekly && due == 202612111900);
        ParseTyped(L"Read daily news", now, text, due, r);
        assert(text == L"Read daily news" && r == kOnce && due == 0);
        ParseTyped(L"Check every box", now, text, due, r);
        assert(text == L"Check every box" && r == kOnce);
        ParseTyped(L"every day", now, text, due, r);
        assert(r == kOnce);
        ParseTyped(L"Vitamins @8:00 every day", now, text, due, r);
        assert(text == L"Vitamins" && r == kDaily && due == 202612100800);

        assert(NextRepeat(202612111700, kWeekdays) == 202612141700);  // Friday -> Monday
        assert(NextRepeat(202601311000, kMonthly) == 202602281000);
        assert(NextRepeat(202612311000, kDaily) == 202701011000);
        assert(NextRepeat(202612311000, kMonthly) == 202701311000);

        Item it{ L"Water", false, 202612090900, kDaily };
        assert(Complete(it, now) && !it.done && it.due == 202612100900);
        Item once{ L"Once", false, 202612090900 };
        assert(!Complete(once, now) && once.done);

        std::vector<Item> items = Parse(L"- [ ] Water (@2026-12-10 09:00 every day)\n- [ ] Rent (@2027-01-01 09:00 every month)\n- [ ] Plain (@2026-12-10 09:00)\n");
        assert(items.size() == 3 && items[0].repeat == kDaily && items[0].text == L"Water" && items[1].repeat == kMonthly && items[2].repeat == kOnce);
        assert(Serialize(items) == L"- [ ] Water (@2026-12-10 09:00 every day)\r\n- [ ] Rent (@2027-01-01 09:00 every month)\r\n- [ ] Plain (@2026-12-10 09:00)\r\n");
        assert(WithWhen(L"Water every day @9:00", L"tomorrow", now) == L"Water every day @tomorrow");

        std::vector<Item> m = { { L"a" }, { L"b" }, { L"c" } };
        MoveItem(m, 0, 3);
        assert(m[0].text == L"b" && m[2].text == L"a");
        MoveItem(m, 2, 0);
        assert(m[0].text == L"a" && m[1].text == L"b");
        MoveItem(m, 1, 1);
        assert(m[1].text == L"b");
    }

    {  // small words before a date go with it; "next week" and "weekend"
        const std::int64_t thu = 202612101000, sat = 202612121000, sun = 202612131000;  // Thu, Sat, Sun at 10:00
        std::wstring text;
        std::int64_t due = 0;
        int repeat = kOnce;
        ParseTyped(L"Pay rent the 1st every month", thu, text, due, repeat);
        assert(text == L"Pay rent" && due == 202701010900 && repeat == kMonthly);
        ParseTyped(L"Meet on the 30th", thu, text, due);
        assert(text == L"Meet" && due == 202612300900);
        ParseTyped(L"Read the news", thu, text, due);
        assert(text == L"Read the news" && due == 0);
        ParseTyped(L"Call mom next week", thu, text, due);
        assert(text == L"Call mom" && due == 202612140900);  // the coming Monday
        ParseTyped(L"Plan the next week", thu, text, due);
        assert(text == L"Plan the next week" && due == 0);   // the thing itself
        ParseTyped(L"Clean up this weekend", thu, text, due);
        assert(text == L"Clean up" && due == 202612120900);  // Saturday
        ParseTyped(L"Clean up this weekend", sat, text, due);
        assert(due == 202612130900);  // Saturday 9:00 has passed: Sunday
        ParseTyped(L"Hike on the weekend at 8", sun, text, due);
        assert(text == L"Hike" && due == 202612190800);  // Sunday 8:00 has passed: next Saturday
        ParseTyped(L"weekend plans", thu, text, due);
        assert(text == L"weekend plans" && due == 0);
    }

    std::puts("todo_model_test: all passed");
    return 0;
}
