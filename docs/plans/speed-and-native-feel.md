# Speed and native feel

Status: being scoped with the owner since 2026-12-23. Nothing here is built, and nothing is approved to build beyond the measuring and the spike below.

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
| Measure the slow moments | 7/10 | An idle sample shows nothing, so they have to be recorded while they happen. |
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

So copies are not what fills memory. By the spike's 6 ms a copy, a second window on a workspace of 33 tabs takes about 0.2 s of main-thread work to fill. That is an estimate, not a measurement.
