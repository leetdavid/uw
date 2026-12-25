# Speed and native feel

Status: being scoped with the owner since 2026-12-23. The quick fixes are written and timed on Windows, per T428 on the [board](roadmap.md#board); the Mac is next. The spike has [its results](#the-spikes-results). The redesign is not approved.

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
| One tab list per workspace | 4/10 | Drawing another window's list works and was small. What is left: a list that outlives its windows, a selected tab for each window, and moving a page to the window that shows it. |
| A spare window kept ready | 7/10 | Small once windows hold no copies, and not worth it before. |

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

## Timed on Windows on 2026-12-25

The owner's Windows PC (Ryzen 7950X3D, RTX 4090), 50 tabs with 20 of them in two tasks, a second window on the same workspace, and an unoptimized build. Medians, with the 95th percentile in brackets where there is a limit to keep to.

| Action | Before | With the quick fixes | Limit |
| --- | --- | --- | --- |
| Switch to a loaded tab | 50 ms | 15 ms (17) | 50 ms |
| Close a tab | 48 ms | 17 ms (22) | 50 ms |
| Open a window, main thread in all | 850 ms | 590 ms | |
| Open a window, first frame | not measured | 380 ms | 100 ms |

So tabs keep to their limits and a new window does not. About 165 ms of the 590 is making 50 copies, and about 200 ms is the other window sliding the new window's blank tab into its own sidebar.

## The spike's results

Timed the same way, on the branch `spike-one-tab-list`, which is not for `main`. A new window held only its own new tab page, and its sidebar drew the first window's list of 50 tabs, with every row, task, and indent.

| Opening a window | First frame | Main thread in all |
| --- | --- | --- |
| With copies and the quick fixes | 380 ms | 590 ms |
| Drawing the shared list | 213 ms | 206 ms |
| An empty window, for comparison | 140 ms | 138 ms |
| A spare window made ahead, sidebar built as it shows | 103 ms | 116 ms |
| A spare window whose sidebar already draws the shared list | 57 to 73 ms, 84 at worst | 20 ms |

- Dropping copies cuts the main thread's work to about a third. What is left is mostly the window itself, which no change to tabs can remove.
- Only a spare window keeps to 100 ms, in an ordinary build and an optimized one. It would be one empty window for each open profile, not one for each workspace. Its memory is not measured.
- Building the sidebar again over another 50 tabs takes about 50 ms, so one window can switch workspaces within the limit by changing its list. The page it then shows adds about the 15 ms of a tab switch.
- Chromium asks a window's sidebar about that window's selected tab, which a shared list may not have. One place crashed on it, the window's title. A list also has one selected tab, where each window needs its own.
- The rows were drawn, not used: clicking, dragging, and closing in a shared list were not tried.

## The optimized build

Timed on 2026-12-26 on the same PC, with Chromium's own profile for Windows (`chrome_pgo_phase = 2`) and the spike's code. Building it took 3 h 50 min on the workstation at 16 jobs.

| Action | Ordinary build | Optimized |
| --- | --- | --- |
| Switch to a loaded tab | 15 ms | 15 ms |
| Close a tab | 17 to 19 ms | 18 ms |
| Open a window with copies, main thread in all | 590 to 650 ms | 555 to 605 ms |
| Open a window with the shared list, first frame | 207 to 240 ms | 202 to 208 ms |
| Show a spare window with the shared list, first frame | 57 to 73 ms | 58 to 59 ms |

So it makes opening a window 2 to 11% faster and leaves tabs as they were. Sharing the list does far more. Link-time optimization and the speed of pages were not tried.
