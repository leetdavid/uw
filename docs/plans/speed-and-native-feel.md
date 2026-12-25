# Speed and native feel

Status: being scoped with the owner since 2026-12-23. The test and the quick fixes are written but not yet tested, per T428 on the [board](roadmap.md#board). The spike is approved and not started; the redesign is not approved.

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
| Measure the slow moments | 7/10 | Recorded once on the owner's Mac. A test that repeats it has to come next, so a fix can be proved. |
| Optimized build | 6/10 | Previews are built with `is_official_build = false`, so without profile-guided or link-time optimization. The gain is not measured, and link-time optimization may need more than the Mac mini's 16 GB. |
| One tab list per workspace | 3/10 | Chromium's code expects each tab to belong to one window, and uw would draw the sidebar, tasks, and drags itself. |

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
