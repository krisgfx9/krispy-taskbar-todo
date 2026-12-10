# To-do

[![Support me on Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20me-FF5E5B?logo=ko-fi&logoColor=white)](https://ko-fi.com/krisgfx)
[![Donate with PayPal](https://img.shields.io/badge/PayPal-Donate-00457C?logo=paypal&logoColor=white)](https://www.paypal.com/paypalme/krisgfx)
[![GitHub Sponsors](https://img.shields.io/badge/GitHub-Sponsor-EA4AAA?logo=githubsponsors&logoColor=white)](https://github.com/sponsors/krisgfx9)
[![Join our Discord](https://img.shields.io/badge/Discord-Join%20us-5865F2?logo=discord&logoColor=white)](https://discord.gg/ZgDDUPP8ye)
[![Star on GitHub](https://img.shields.io/github/stars/krisgfx9/krispy-taskbar-todo?style=flat&logo=github&label=Star)](https://github.com/krisgfx9/krispy-taskbar-todo)
[![Share on Reddit](https://img.shields.io/badge/Reddit-Share-FF4500?logo=reddit&logoColor=white)](https://www.reddit.com/submit?url=https%3A%2F%2Fgithub.com%2Fkrisgfx9%2Fkrispy-taskbar-todo&title=To-do%3A%20a%20tiny%20to-do%20list%20with%20reminders%20in%20the%20Windows%20tray%20and%20on%20the%20taskbar)
[![Report a bug](https://img.shields.io/badge/Report-a%20bug-2EA44F?logo=github&logoColor=white)](https://github.com/krisgfx9/krispy-taskbar-todo/issues/new)
[![Help translate](https://img.shields.io/badge/Help-translate-6F42C1?logo=googletranslate&logoColor=white)](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor/pull/129)

`Todo.exe`, part of [Krispy Tools](../../docs/krispy-tools.md): a small to-do list with reminders in the tray and on the
taskbar. About 370 KB; nothing runs while the list is closed (one timer waits for the next reminder, and the
taskbar widget checks its place once a second).

<!-- Screenshot: save it as docs/todo.png and uncomment:
![To-do](../../docs/todo.png)
-->

## Download

- **[Latest release](https://github.com/krisgfx9/krispy-taskbar-todo/releases/latest)**: `Todo-<version>-portable.zip`.
  Unzip it anywhere and run `Todo.exe`; no installer, no administrator rights. The release's `SHA256SUMS.txt`
  lists the zip's SHA-256.
- Or install it with the [Krispy Tools](https://github.com/krisgfx9/krispy-tools) hub, next to the other apps.

- **Tray icon**: a checklist with the number of open items on a badge: blue, or red while a reminder is overdue.
  The tooltip names the item to do next (*Next: Call mom (6:00 PM)*, or *Overdue: ...*) and how many are left. The
  next item is the one with the soonest reminder; without reminders, the oldest open item.
  - **Click** (or select it and press Enter or Space): the list, above the tray.
    - Type in the box and press **Enter** to add. **Esc** closes. End the text with **@** and a time for a reminder:
      `@17:00`, `@5pm`, `@30m`, `@2h`, `@tomorrow`, `@tomorrow 18:00`, `@fri`, `@2026-12-24 18:30` (a day without
      a time means 9:00; a time already past today means tomorrow). `bob@example.com` stays as written. Or click
      the **bell** at the right of the box to pick one (in 30 minutes, in 1 hour, this evening, tomorrow morning,
      next Monday), or *Pick a date and time...* for a small calendar in the list: pick a day (this month on, the
      arrows or the wheel for others), set the time with (-) / (+) or the wheel in 15-minute steps, then *Set
      reminder*. The reminder's time shows next to the bell while you type, so you see how it was read
      (with the year when it is in another one: *30 Jan 2029 2:00 PM*). Long text wraps: the box grows to four
      lines, and the time moves under the text (*Remind me: ...*) once it no longer fits beside it. The quick-add
      box does the same, with the time at the end of its row of chips. Pasted line breaks become spaces.
    - **Or just write it**: a to-do that ends in a date in plain words gets it as its reminder: *Buy coffee at 2pm
      on the 30th of december*, *Call mom tomorrow at 6pm*, *Dentist, fri 8:30*, *Pay rent dec 30*, *Water plants
      30.12. 18:00*, *Lunch next friday at noon*, *Stretch in 2 hours*, *Pick up kids at 3* (a bare hour from 1 to 7
      is the afternoon), *tonight*, *tomorrow evening*, *the 30th*. A day that has passed this year means next year.
      The same words work after **@** (`@30 dec 2pm`). The time it was read as shows next to the box before you press
      Enter; text that is not a date (*Meet at the station*, *Call tom*) stays as written. *Read dates in plain
      words* in the settings turns this off (then only **@** sets a reminder).
    - **Repeats**: write *every day*, *every weekday*, *every week*, *every monday* (any day), *every month*, or
      *daily* / *weekly* / *monthly* at the end, anywhere after the first word: *Water the plants every day at 9*,
      *Standup every monday 9:30*, *Pay rent monthly*. Without a time it comes at the morning time. Ticking a
      repeating item off moves its reminder to the next time instead (it stays on the list); its time shows with
      *daily*, *weekly*... . Right-click an item for *Repeat* to set or stop one.
    - Click an item to tick it off (or back on). Done items move down, struck through.
    - Items with a reminder come first, soonest on top, its time on the right (red once due); then the others,
      oldest first; done items last. **Drag** an item without a reminder up or down to put the others in your own
      order (a line shows where it goes); items with a reminder keep their time order.
    - Hover an item for its **x**, which deletes it. Right-click an item to *Mark as done*, *Edit* (the text and its
      reminder go into the box; Enter saves, Esc cancels), *Remind me* (in 10 or 15 minutes, in 1 hour, this evening,
      tomorrow morning, next Monday, or remove the reminder), *Repeat*, *Move to the top* or *Delete*.
    - *Clear completed (n)* and *Open the list file* at the bottom.
  - **Right click**: the open items (up to 15) in the same order, the next one in bold, reminders on the right.
    Choose one to tick it off without opening anything. With reminders overdue, *Snooze overdue (n)* puts them all
    off by 10 minutes, an hour, or until tomorrow morning. Then *Open the list*, *Quick add...*, *Clear completed*,
    *Open the list file*, *Taskbar widget* (show it, and its place and look), *Settings...*, *Exit*.

- **Quick add**: press **Ctrl+Alt+T** anywhere for a box in the upper middle of the screen: type, press **Enter**,
  and it is gone. Chips under it set a reminder with one click (click the lit one again to take it off), and the time
  it was read as shows at the right. **Shift+Enter** adds and keeps the box open for the next one; **Esc** closes;
  Ctrl+Backspace deletes a word. The shortcut can be changed under *Quick-add shortcut* (Ctrl+Alt+T, Win+Alt+T,
  Win+Alt+N, or none); on the first start To-do takes the first one no other app holds, and the menu says when the
  chosen one is taken. `Todo.exe --quick` opens the box too (for a shortcut of your own).

- **Taskbar widget** (on by default): the next item on the taskbar, left of the tray icons: a circle, its text and
  under it its reminder (red once due) and how many more are open (*6:00 PM · 2 more*). **Click the circle** to
  tick it off; click anywhere else to open the list right above it; right-click for the menu.  Over the circle it fills in with a check mark, to show what a click does. It sits next to other Krispy
  strips (Pomodoro, Now Playing, BatteryHub) without covering them.
  - **Hover card**: how many are open and overdue, and the next six items with their reminders (overdue in red).
  - **Where it goes**, under *Position (or drag it)*: next to the tray icons (default), at the left end of the
    taskbar, after the taskbar apps, in the middle of the free space, or floating on the desktop. **Drag it** to any
    spot on any taskbar (it snaps to the nearest free place and stays there, *Where you dragged it*), onto another
    monitor's taskbar (it moves there), or off the taskbar onto the desktop (it floats there, on a plate; drag it
    around). With several monitors: *Main taskbar*, one display only, or *Every taskbar*. *Lock position* stops
    dragging; *Reset position* goes back.
  - *Size*: small, normal or large. *Background behind it* puts a plate behind it, for see-through taskbars.
  - *Show details on hover* (on by default): a card above it while the mouse rests on it.
- **Settings window** (*Settings...* in the menu, the hub's *Settings*, or `Todo.exe --settings`): one page,
  applied as you change it, in the Windows app theme.
  - *Reminders*: show them on a *Card* with Done and Snooze (default) or as a Windows *Notification*; *Play a
    sound*; *Read dates in plain words*; *Mornings at* 7:00, 8:00, 9:00 (default) or 10:00 (for a reminder without a
    time, like *tomorrow*).
  - *Quick-add shortcut*: none, Ctrl+Alt+T, Win+Alt+T or Win+Alt+N (a red line says when another app has it).
  - *Number on the tray icon*: open to-dos (default), overdue only, or none.
  - *Taskbar widget*: show the next to-do, its reminder, how many more there are, hide it when the list is empty,
    and how wide it may grow: *Narrow* / *Medium* / *Wide* (it is only as wide as its text needs, up to that;
    longer text ends in "...").
  - *Start with Windows*, and *Open the list*.
- **Reminders**: when one comes due, a card shows at the corner of the screen above the tray with **Done**,
  **+10 min**, **+1 hour** and **Tomorrow** (morning) buttons. It stays until it is answered, never takes the focus,
  and plays the reminder sound. Several at once queue up (*1 of 3*); the **x** dismisses one (it stays overdue on the
  list); clicking its text opens the list. While a game, a video or a presentation fills the screen it waits until
  that ends. With *As a Windows notification*, a notification names them instead (several at once share one);
  clicking it opens the list. Reminders that came due while To-do was not running are announced when it starts. One timer is set
  for the next reminder only (at most an hour ahead, and checked again after sleep or a clock change), so nothing
  polls. With Windows' *Do not disturb* on, Windows drops tray notifications (the card still shows; the red badge and
  tooltip always do).

Starting `Todo.exe` while it runs opens the list (`--quick`: the quick-add box; `--settings`: the settings window). `Todo.exe --quit` closes a running copy.

## The list file

`%APPDATA%\WirelessBattery\todo.md`, a Markdown checklist, so it reads well and can be edited anywhere:

```
- [ ] Buy milk
- [ ] Call mom (@2026-12-09 18:00)
- [x] Call the dentist
```

A reminder is written after the text as `(@yyyy-mm-dd hh:mm)`, the format of Obsidian's Reminder plugin; a repeat
follows the time inside the brackets: `(@2026-12-10 09:00 every day)` (*every weekday*, *every week*, *every
month*). Items are kept in the file in the order the list shows them.

Reading is forgiving: `* [ ]`, `[X]`, plain `- item` bullets and plain lines all become items. The file is written
to a temporary file first and moved over the list, so a crash never leaves half a list. A change made elsewhere
(an editor, a sync tool) is picked up the next time the list or the menu opens.

## Settings

`HKCU\Software\WirelessBattery` (DWORDs): `TodoBadge` (0 open, 1 overdue only, 2 none), `TodoSound`,
`TodoReminderCard` (1 card, 0 Windows notification), `TodoNaturalDates` (1 on), `TodoHotkey` (0 none, 1 Ctrl+Alt+T, 2 Win+Alt+T, 3 Win+Alt+N),
`TodoMorningHour`, `TodoWidget`, `TodoWidgetTime`, `TodoWidgetCount`, `TodoWidgetHideEmpty`, `TodoWidgetWidth`
(the most it grows to: 0 narrow, 1 medium, 2 wide); the widget's place and look: `TodoWidgetSpot` (0 next to the tray, 1 far left,
2 after the apps, 3 middle, 4 floating, 5 where it was dragged), `TodoWidgetAlong`, `TodoWidgetMonitor`,
`TodoWidgetFloatX` / `FloatY` / `FloatMonitor`, `TodoWidgetLocked`, `TodoWidgetSize`, `TodoWidgetPlate`,
`TodoWidgetCard`,
`TodoIconPromoted`. Start with Windows:
`HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, value `KrispyTodo`. Install state for the hub:
`HKCU\Software\KrispyTools\Apps\todo`, written at each start.

## Sync (`shared/krispy_sync.h`)

In: `Quit` exits, `OpenSettings` shows the menu. Out: `Started` / `Exiting`.

## Code

- `src/todo_model.h`: reading and writing the list, reminders and the typed `@` times, order, labels (tested in `tests/todo_model_test.cpp`).
- `src/main.cpp`: the hidden main window, tray icon, menu and the list window (painted rows on a canvas, a native
  edit box for typing).
- `shared/taskbar_widget.h`: the taskbar widget window (placed with `shared/taskbar.h`, like the Now Playing strip).
- `shared/tray_basics.h`, `shared/tray_draw.h`: the tray app basics and the hand-drawn icon and widget.
- `res/`: icon (`make_icon.py` draws `app.ico`), manifest, version.

Build: `build.bat todo` (or `make Todo.exe`).

## Build from source

MinGW-w64 (`g++`, `windres`, `ar` on `PATH`; MSYS2's `mingw-w64-x86_64-gcc` works) and Windows PowerShell, from the
repository root:

```powershell
build.bat todo
```

or `make Todo.exe` from an MSYS2 shell. `build.bat todo 1.2.3 stable` stamps a version. The shared code
(`shared/`) and the translations (`lang/`) come with the repository.

## Issues and contributions

Found a bug in To-do or have an idea? [Open an issue](https://github.com/krisgfx9/krispy-taskbar-todo/issues) here.
[Pull requests](https://github.com/krisgfx9/krispy-taskbar-todo/pulls) are welcome here too.

How a pull request gets in: every Krispy app is developed in [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor), and this
repository is updated from it automatically. A pull request here is reviewed here, then applied to the main
repository with you as the author. The PR closes with a link to that commit, and your change shows up here at the
next sync.

Changes to `shared/` (code several apps use) or to more than one app: please open them on the
[main repository](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) instead, so their effect on every app can be seen. BatteryHub's issues live there too.

## Support

To-do is free and open source. If it's useful to you, you can support it on [Ko-fi](https://ko-fi.com/krisgfx),
[PayPal](https://www.paypal.com/paypalme/krisgfx) or [GitHub Sponsors](https://github.com/sponsors/krisgfx9). It helps
me keep my apps free alongside my studies. Not able to donate? A ⭐ star, sharing it, or reporting a bug helps just as
much. Questions and ideas are welcome on [Discord](https://discord.gg/ZgDDUPP8ye).

## Part of Krispy Tools

To-do is one of the [Krispy Tools](https://github.com/krisgfx9/krispy-tools): small Windows taskbar apps that work
alone and together.

| | App | Repository |
|---|---|---|
| | Krispy Tools (hub) | [krispy-tools](https://github.com/krisgfx9/krispy-tools) |
| | BatteryHub | [Wireless-Device-Battery-Monitor](https://github.com/krisgfx9/Wireless-Device-Battery-Monitor) |
| | Now Playing | [krispy-now-playing-on-taskbar](https://github.com/krisgfx9/krispy-now-playing-on-taskbar) |
| | Volume Mixer | [krispy-taskbar-volume-mixer](https://github.com/krisgfx9/krispy-taskbar-volume-mixer) |
| | Pomodoro | [krispy-taskbar-pomodoro](https://github.com/krisgfx9/krispy-taskbar-pomodoro) |
| **▶** | **To-do** | **[krispy-taskbar-todo](https://github.com/krisgfx9/krispy-taskbar-todo)** |

All of them: [topic `krispy-tools`](https://github.com/topics/krispy-tools) · GPL-3.0
