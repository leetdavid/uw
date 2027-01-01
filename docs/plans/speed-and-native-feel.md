# Speed and native feel

Status: being scoped with the owner since 2026-12-23. The quick fixes are written and timed on [Windows](#timed-on-windows) and the [Mac](#timed-on-the-mac), per T428 on the [board](roadmap.md#board). The spike has [its results](#the-spikes-results). The owner agreed to the redesign on 2026-12-29, per [the fifth round](#agreed-on-2026-12-29-fifth-round) and T431. [The trial](#the-shared-list-trial) of clicks, drags, and closes in a shared list passed on Windows and the Mac by 2026-12-30. The owner agreed to [the steps](#the-steps) on 2026-12-31.

uw should never feel slow, and its controls should respond and animate like a Mac app's. A new window should show its workspace's tabs without making a copy of each.

## Agreed on 2026-12-24

- Order: measure first, then try an optimized build, then change how windows share tabs.
- The slow moments to fix are opening a window, switching tabs, switching workspaces, and dragging. Page loading and scrolling are not the target.
- Shared tabs get a short spike: one real tab list per workspace that every window's sidebar draws from, with a window holding only the pages it has shown. It would change [ADR 0024](../adr/0024-a-workspaces-tabs-show-in-every-window.md) and part of [ADR 0002](../adr/0002-tasks-are-native-tab-groups.md), which stand until the spike is judged.
- uw stays on Chromium's own UI toolkit first. Building uw's own is possible later if that is not enough.
- Every stage is tested on Windows too.

## Implementability

| Work | Score | Main consideration |
| --- | --- | --- |
| Measure the slow moments | done | `SpeedBenchmarkBrowserTest.MANUAL_*` repeats them on both systems. Drags are measured on the Mac only. |
| Optimized build | 6/10 | [Timed](#the-optimized-build): it hardly changes the slow moments, so it is not part of this work. |
| One tab list per workspace | 5/10 | [The trial](#the-shared-list-trial) showed that windows can share the real list, each with its own selected tab. What is left: closing a window, workspaces no window shows, pins, restarts, and everything in Chromium that counts each window's tabs. |
| A spare window kept ready | 7/10 | Small once windows hold no copies, and not worth it before. It has to draw the sidebar ahead of time, or it saves little. The owner agreed to it on 2026-12-26. |
| One window for all of a profile's workspaces | 5/10 | Changing the list is quick. What is left: the page each workspace last showed, the swipe between two sidebars, and the theme. |

## Measured on 2026-12-24

The owner's MacBook Pro (M1 Max, 64 GB) running 0.1.15 for four and a half days. The Mac was also busy with other work.

| What | Result |
| --- | --- |
| Browser process | Idle in a 12-second sample; 1.0 GB footprint, 1.4 GB at its peak |
| All of uw | 63 processes and about 20 GB, 16 GB of it in 57 page processes |
| Copies of regular tabs | None at that moment. The main profile's two windows were on different workspaces, with 33 tabs each |
| Stand-ins for pinned tabs | 31, about 11 MB at the [spike's](../research/shared-tabs-spike.md#cost) 345 KB each |
| GPU process | A steady 47 to 50% of one core with another app in front, 5.0 GB at its peak. One page that animates and plays audio was the busiest |
| Disk writes | macOS flagged uw twice, once for 8.6 GB in 22 hours. The heaviest stack is LevelDB, which Chromium uses for site and extension storage |

So copies are not what fills memory. Opening a window is another matter, as the recording below shows.

### Recorded in use

The same day the owner used uw for 11 minutes while Instruments recorded its browser process. The main thread was busy without a break for more than 50 ms 24 times, more than 100 ms 6 times, and 238 ms at worst. These times leave out the page and graphics processes, so what the owner sees takes longer.

| Action | Main thread | Seen |
| --- | --- | --- |
| Cmd+N | On screen after about 0.3 s, then busy nearly without a break until about 2 s | Once |
| Switching a tab | 26 ms at the median, 238 ms at worst, which was a hidden window filling during Cmd+N | 22 |
| Closing a tab | Six closes took 53 to 64 ms, one 82 ms | 7 over 50 ms |
| A step of a tab drag | 4 ms in the middle, 9 ms at worst | 23, too few to judge |

What Cmd+N does in those 2 seconds:

- It opens the window asked for, and then a hidden window for each of the other three workspaces. That is T367, which keeps [every workspace ready behind each window](workspaces.md) so a swipe is instant. It starts 300 ms after a window shows.
- Each of those windows gets stand-ins for the pins and a copy of every tab of its workspace. A window that joins hidden copies them all at once, not a slice at a time, to select the tab last shown (`SelectLastShownTab`). That was the 238 ms block.
- Windows uw does not get workspaces ready, so it does not have this cost.

Other costs that repeat across actions:

- The theme's light or dark and its tint are worked out again on every use, about 0.5 s of main-thread work in the recording (`ApplyThemeOfWindow`, T382).
- Each sidebar layout works out every row's branch again, about 1 s in the recording (`LayOutBranchControls`, T381).
- Closing a tab brings the copies in the other windows up to date in the same block.

## Agreed on 2026-12-24, second round

- A new window shows its whole sidebar at once, with nothing filling in. This is the spike's main test.
- A tab selected in two windows stays one live page, with "Open here" in the other window.
- Limits for now, with 50 tabs, for 95% of actions: a new window or a workspace switch in 100 ms, a loaded tab in 50 ms, and a drag step in 8.3 ms. They should all feel instant, so the limits may tighten.
- Building uw's own interface means uw's controls only, one part at a time and the sidebar first. Chromium's page engine stays.
- Windows is tested in the VM on the workstation and timed on the owner's Windows PC, since the VM has no GPU.

## Agreed on 2026-12-25, third round

Order of work:

1. A test that opens a window, switches and closes tabs, and drags, and measures the main thread each time, so a fix can be proved.
2. Quick fixes, meant for 0.1.17, 7/10:
   - Other workspaces get ready only once the user pauses, in small steps. This changes when T367's rule applies, not the rule. A swipe right after opening a window may be less smooth.
   - The theme's light or dark and its tint are kept instead of worked out on every use.
   - A sidebar layout does not work out every row's branch again.
   - Closing a tab keeps to 50 ms, the limit for a loaded tab.
3. The spike, 3/10: one tab list per workspace, and one window that switches between the workspaces of its profile by changing its sidebar's list, with no hidden windows. Another profile's workspace still needs its own window, since a Chromium window belongs to one profile for life. It would change [ADR 0009](../adr/0009-switching-workspace-swaps-the-window.md) as well as ADR 0024 and part of ADR 0002.
4. The owner sees the spike's results before the redesign starts.

## Agreed on 2026-12-26, fourth round

- The redesign comes after 0.1.17, but first a way to open a window in 100 ms or less has to be shown to work.
- uw may keep one hidden, empty spare window for each open profile.
- A new window's blank tab stays out of the workspace's other windows until it is used, in 0.1.17.

## Agreed on 2026-12-29, fifth round

- After 0.1.17, each workspace gets one tab list that all its windows share, each open profile keeps one spare window, and one window switches between its profile's workspaces.
- Before that is built, clicking, dragging, and closing tabs in a shared list are tried on the spike's branch.
- A second Cmd+N within about a second of the first may take about 133 ms, so one spare is enough.
- Each window remembers the tab it last showed in each workspace. With none to remember, it shows the workspace's most recently used tab.
- It is built in steps behind a switch that is off by default. It becomes the default after a week without problems, and the old code is then deleted.

## Timed on Windows

The owner's Windows PC (Ryzen 7950X3D, RTX 4090), 50 tabs with 20 of them in two tasks, a second window on the same workspace, and an unoptimized build. Medians from 2026-12-25 and 2026-12-26, with the 95th percentile in brackets where there is a limit to keep to.

| Action | Before | With the quick fixes | Limit |
| --- | --- | --- | --- |
| Switch to a loaded tab | 50 ms | 12 ms (13) | 50 ms |
| Close a tab | 48 ms | 16 ms (18) | 50 ms |
| Open a window, first frame | not measured | 244 ms (263) | 100 ms |

So tabs keep to their limits and a new window does not. Its last two fixes, on 2026-12-26, took it from 332 to 244 ms: the blank tab that stays out of the other windows, and Google's AI Mode popup, whose hidden page every window loaded though uw has AI Mode off.

The first frame is timed with the graphics card and without waiting for the screen, so it is uw's own part. The screen adds up to one refresh: 17 ms at 60 Hz, 8 ms at 120 Hz. The first timings, 380 ms with the quick fixes and 213 ms with the shared list, were too slow: Chromium's Windows browser tests draw without the graphics card unless given `--use-gpu-in-tests`, and that PC's screen was set to 30 Hz.

## Timed on the Mac

The Mac mini (M4, 16 GB) on 2026-12-28, with 50 tabs, an unoptimized build, and no screen. These are the main thread's times, so opening a window has no first frame to compare with [Windows](#timed-on-windows). Medians, with the 95th percentile in brackets.

| Action | With the quick fixes | Limit |
| --- | --- | --- |
| Switch to a loaded tab | 31 ms (35) | 50 ms |
| Close a tab | 21 ms (40) | 50 ms |
| Open a window, longest block | 153 ms (166) | 100 ms |
| Open a window, all work in the 3 seconds after | 227 ms (272) | |

As on Windows, tabs keep to their limits and a new window does not: one block alone is over the limit.

Drags do not keep to their 8.3 ms. In the VM on the same day, `TabMovesBenchmarkBrowserTest` took 4 to 8 ms for a middling step and 13 to 33 ms at the 95th percentile, and one held key move in 20 took 160 to 320 ms. The quick fixes were not aimed at drags and leave them about as they were on `main`. T400 on the [board](roadmap.md#board) covers them.

Every new tab, copies included, asked macOS whether Touch ID works. Chromium asks for Google Wallet's private passes, which uw does not have, so uw now turns that feature off. Opening a window then took about half as long, 0.63 s instead of 1.2 s, both timed on 2026-12-27 while macOS held the mini to a fifth of its speed. Chromium leaves the feature off in about 45 countries, Korea, Japan, and the UK among them, so uw was not slowed by it there.

## The spike's results

Timed the same way on 2026-12-26, on the branch `spike-one-tab-list`, which is not for `main`. A new window held only its own new tab page, and its sidebar drew the first window's list of 50 tabs, with every row, task, and indent.

| What the user does | First frame |
| --- | --- |
| Open a window with copies and the quick fixes | 244 ms (263) |
| Open a window that draws the shared list | 133 ms (162) |
| Show a spare window made ahead, its sidebar built as it shows | 67 ms (81) |
| Show a spare window whose sidebar already draws the shared list | 27 ms (30) |
| Switch a window to another workspace of 50 tabs in place, list and page | 65 ms (81) |
| Open an empty window, for comparison | 85 ms |

- A spare window with the shared list opens in a quarter of the limit. Only a second Cmd+N within about a second of the first, before the next spare is ready, would take the 133 ms.
- One window can switch workspaces within the limit by changing its list, so the hidden window for each workspace can go.
- Making a spare holds up the main thread for 56 ms, then 10 ms for its tab, so it has to wait until the user pauses, as the hidden workspace windows do now.
- The first spare takes about 90 MB, one page process among it, and each further one 24 to 44 MB. It would be one for each open profile.
- Chromium asks a window's sidebar about that window's selected tab, which a shared list may not have. One place crashed on it, the window's title. A list also has one selected tab, where each window needs its own.
- The rows were drawn, not used: clicking, dragging, and closing in a shared list were not tried.

## The shared-list trial

Built on 2026-12-29 on the branch `spike-one-tab-list`, which is not for `main`. Unlike the spike, the windows on a workspace share Chromium's own list, so every row is the real tab and nothing is copied.

How it works:

- Each window keeps a `TabStripModel` with its own selected tab. The models of one workspace share the tabs and tasks inside.
- A page belongs to the window that showed it last. Picking its tab in another window moves the page there, and the window it left keeps the row selected. In the trial that window shows an empty page. The real one shows "Open here", as today.
- The trial changes about 500 lines of Chromium, nearly all of them in `TabStripModel`.

What passed in the Windows VM on 2026-12-29 and in the Mac's on 2026-12-30, with a real pointer in two real windows on one list. Windows ran the checks build, the Mac the ordinary one.

- Clicks: each window keeps its own selected tab, and a page goes back and forth between them.
- Closes: a tab closed in one window leaves both, also when the other window shows it.
- Drags: up the sidebar, into a task, into the other window's sidebar, and out to the desktop. The window that opened there then joined the list again.
- New tasks, moved tasks, and a window that changes to another workspace's list and back.
- uw's own Windows tests: 670 ran and the same 53 failed as before the trial. They keep one list for each window, so they show that ordinary use still works, not that sharing does.

Timed with 50 tabs and the ordinary build, in the Windows VM and on the Mac mini. The VM has no graphics card and the mini no screen, so these are the main thread's longest blocks, not first frames. Times on the owner's PC are still to come, since it was off. Medians, with the 95th percentile in brackets.

| Action | Windows VM, copies | Windows VM, shared | Mac, copies | Mac, shared | Limit |
| --- | --- | --- | --- | --- | --- |
| Switch to a loaded tab | 24 ms (28) | 25 ms (30) | 31 ms (34) | 29 ms (31) | 50 ms |
| Take a page from the other window | | 19 ms (28) | | 24 ms (36) | 50 ms |
| Close a tab | 25 ms (37) | 36 ms (39) | 22 ms (42) | 31 ms (41) | 50 ms |
| Switch workspace in place | | 94 ms (107) | | 46 ms (59) | 100 ms |
| Open a window | 199 ms (225) | 150 ms (169) | 155 ms (159) | 137 ms (146) | 100 ms |
| Open a window, all work | 518 ms (550) | 315 ms (327) | 226 ms (245) | 160 ms (167) | |
| Show a spare that joins the list as it shows | | 120 ms (126) | | 104 ms (116) | 100 ms |
| Show a spare that joined ahead | | 22 ms (24) | | 46 ms (52) | 100 ms |

- A new window keeps to its limit only when a spare has already drawn the workspace's sidebar.
- A workspace switch keeps to its limit on the Mac. The VM is slower than the owner's PC, where the spike's switch took 65 ms (81), so the PC's times decide whether it needs work on Windows.
- Closing a tab takes about 10 ms longer with a shared list, and keeps to its limit.
- Two places asked a tab's window for something the row's own window should answer, and both crashed until fixed: the row's name for screen readers, and the sidebar's watch on the page shown. About 75 of Chromium's classes watch a window's tabs, and more than a dozen of them watch every window's, so more of these will turn up. The checks build found both.

### The steps

Agreed on 2026-12-31. [ADR 0037](../adr/0037-windows-on-a-workspace-share-chromiums-tab-list.md) has the decision behind them. Each lands on `main` behind the switch `UwOneTabList`, off by default, and turning the switch on or off loses no tab.

1. Windows on a workspace share its list. This covers closing a window, pins, restarts, "Open here", and telling extensions and Chromium's tab counts about each tab once. A hidden window keeps the list of a workspace no window shows, as the last window on a workspace does today. A split view then shows in every window on its workspace, as agreed for T335. Done when uw's shared-tab tests pass with the switch on.
2. A spare window for the workspace in front, with its sidebar drawn, made again once the user pauses. Done when Cmd+N keeps to 100 ms.
3. One window switches between its profile's workspaces by showing the hidden window's list. The swipe still follows the fingers, and each sidebar comes back scrolled as it was. A workspace on another profile still swaps the window. Done when a switch keeps to 100 ms.
4. On by default after a week without problems. The code that keeps copies in step is then deleted.

With the switch on, some things change for the user. Help describes them once it is on by default.

- A split view shows in every window on its workspace.
- "Move Tab to Another Window" lists no window on the same workspace, since those have the tab already.
- An unused new tab closes when its window goes to another workspace, unless it is the workspace's only tab.
- Cmd+Shift+T brings back tabs, and no window, since closing a window closes no tab.
- A click on a notification from a page in a workspace no window shows switches the window used last to that workspace.

### The steps, timed

Timed on 2026-12-31 with the ordinary build on the owner's PC, set up as [above](#timed-on-windows), with the switch off and on. Three runs of 4 windows and 10 workspace switches: the middle run's median, with the slowest of all in brackets.

| Action | Off | On | Limit |
| --- | --- | --- | --- |
| Open a window, first frame | 249 ms (272) | 83 ms (95) | 100 ms |
| Open a window, command bar | 170 ms (180) | 112 ms (130) | |
| Switch workspace, first frame | 235 ms (237) | 82 ms (93) | 100 ms |
| Switch to a loaded tab | 13 ms (16) | 13 ms (16) | 50 ms |
| Close a tab | 16 ms (20) | 15 ms (18) | 50 ms |

- The command bar is a window of its own. It opened before the new window's first frame and held that up by about 15 ms, so 2 of 12 windows were over the limit. It now opens right after.
- Most of what is left of opening a window is its first drawing. The spare window has its sidebar laid out, but nothing drawn and no graphics surface until it shows. The trial's 27 ms was for one that had been on screen before. Keeping it drawn is the next thing to try if the limit gets tighter.

The Mac mini ran the same on 2027-01-01, while macOS held it to about a fifth of its speed because of its heat. The limits are for a Mac at full speed, so these times only show what the list saves there:

| Action | Off | On |
| --- | --- | --- |
| Open a window, first frame | 537 ms (617) | 179 ms (229) |
| Open a window, command bar | 387 ms (475) | 234 ms (297) |
| Switch workspace, first frame | 249 ms (263) | 159 ms (198) |
| Switch to a loaded tab | 53 ms (62) | 48 ms (59) |
| Close a tab | 79 ms (121) | 67 ms (111) |

## The optimized build

Timed on 2026-12-26 on the same PC, with Chromium's own profile for Windows (`chrome_pgo_phase = 2`) and the spike's code. Building it took 3 h 50 min on the workstation at 16 jobs.

| Action | Ordinary build | Optimized |
| --- | --- | --- |
| Switch to a loaded tab | 15 ms | 15 ms |
| Close a tab | 17 to 19 ms | 18 ms |
| Open a window with copies, main thread in all | 590 to 650 ms | 555 to 605 ms |

It makes opening a window 2 to 11% faster and leaves tabs as they were. Its first frames were timed without the graphics card, so they are not compared here. Sharing the list does far more. Link-time optimization and the speed of pages were not tried.
