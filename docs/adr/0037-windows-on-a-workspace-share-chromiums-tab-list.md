# Windows on a workspace share Chromium's tab list

Since [ADR 0024](0024-a-workspaces-tabs-show-in-every-window.md) every window on a workspace holds a copy of each tab. Opening a window copies all of them, hidden windows for the other workspaces hold copies too, and much of uw's code only keeps copies in step. On 2026-12-31, after [a trial on both systems](../plans/speed-and-native-feel.md#the-shared-list-trial), we decided that the windows on a workspace share one Chromium tab list.

- Each window keeps its own `TabStripModel`, with its own selected tab. The models of a workspace share the tabs and tasks inside.
- A page belongs to the window that showed it last, so Chromium still finds one window for each tab.
- A window switches between its profile's workspaces by changing lists.
- A workspace has one hidden window at most, which all windows share. While no window shows the workspace, it keeps the list. While one does, it is a spare with its sidebar drawn: Cmd+N shows it, and a window that switches away leaves its list to it.

What the user sees stays as ADR 0024 says. This replaces its copies, and the partner windows of [ADR 0009](0009-switching-workspace-swaps-the-window.md) for workspaces on the same profile. Tasks stay native tab groups, as in [ADR 0002](0002-tasks-are-native-tab-groups.md). It takes effect with the switch `UwOneTabList`; until that is on by default, ADR 0024 and 0009 describe what runs.

Considered options:

- Keep the copies and make them cheaper. The quick fixes for 0.1.17 did this, and a new window still takes over 100 ms.
- A list of uw's own for the sidebar, with each window's Chromium list holding only the pages it has shown. uw would have to draw the tree, the tasks, and drags itself again, which ADR 0002 moved away from.
- One Chromium list with one selected tab. Every window would then show the same tab.

Consequences: uw changes about 1,300 lines of Chromium in about 60 files, about half of them in `TabStripModel`, the center of its tab code. The trial had needed 500. Each Chromium update can conflict with them. Chromium assumes that a list belongs to one window, so code that counts or saves every window's tabs has to skip the tabs another window holds. The checks build finds many of the places that do not.
