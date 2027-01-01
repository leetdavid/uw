# Workspaces and shared pins

Status: scope agreed with the user between 2026-10-16 and 2026-10-21. The designs, T128, were signed off on 2026-10-21. T129, pins shared by a profile's windows, is built and in review. T130, workspaces themselves, was built on 2026-10-21 and is in review. T133, the live pin page, was built on 2026-10-22 and is in review. T132, the swipe, was built on 2026-10-22 and is in review. T367, every workspace ready behind each window, was agreed and built on 2026-11-07 and is in review. [Moving a task to another workspace](#moving-a-task-to-another-workspace), T390 to T392, was agreed on 2026-11-17. T390, the task card and the Tasks menu, T391, the command bar, and T392, dropping on a workspace's icon, were built the same day and are in review.

Implementability: **4/10** for the whole plan, using the [roadmap convention](roadmap.md#implementability-estimates). Each stage has its own score on the [board](roadmap.md#board). Shared pins and the window swap reuse Chromium's profiles and windows. The swipe that follows the fingers and the live pin page are the risky parts, so they come last.

## Agreed scope

### Workspaces

- A [workspace](../CONTEXT.md#language) is Arc's space: a name, an emoji icon, and a theme. Each belongs to one [profile](../CONTEXT.md#language), and a profile can have several. Workspaces separate areas such as work and personal. They do not replace tasks, which organize the tabs inside a workspace.
- Every workspace shows in the switcher at the foot of the sidebar, in every window, from launch. A workspace can be deleted but not hidden.
- Switch by clicking a workspace's icon, with Ctrl+1 to 9, with Cmd+Option+← / →, or with a two-finger swipe on the sidebar. As in Arc, only the sidebar's contents slide, following the fingers, while the theme blends; a half swipe snaps back. The page stays put. Once the swipe lands it crossfades to the other workspace's page. However far the fingers go, the sidebar stops at the next workspace. Cmd+Option+← / → stop switching tabs; Ctrl+Tab and Cmd+Shift+[ / ] still do. A swipe on the page stays back and forward.
- Agreed on 2026-11-03: every workspace slides in with its tabs, also one whose window has not been shown since launch, and the page does not move as it crossfades. This replaces the 2026-10-22 rule that such a workspace slid in as its tint alone, and the 12px nudge. A hidden sidebar has no swipe, and there keys and clicks only fade the page. With Reduce Motion, a swipe still follows the fingers, and keys and clicks only fade the page. The sidebar's swipe works whatever "Swipe between pages" is set to.
- A window shows one workspace at a time. Switching replaces the window with its partner for the other workspace, at the same place and size. Switching back shows the tabs as they were. Several windows can show the same workspace. See [ADR 0009](../adr/0009-switching-workspace-swaps-the-window.md).
- Cmd+N opens a window in the current window's workspace.
- Closing a window closes all of its workspaces. Cmd+Shift+T brings them back together.
- After a quit, each window comes back showing the workspace it showed. Its other workspaces come back behind it with their tabs, and get ready as the next rule says.
- Agreed on 2026-11-07: every workspace is ready behind each window, so a swipe, a key, or a click shows the other workspace's real sidebar at once, from the first swipe after launch. Its tabs are there, loaded or not, and nothing loads for this: the owner said later the same day that "the tabs themselves don't need to load, but the interface needs to be responsive and the tabs (even if they're unloaded) should be there." Once the window's own page has drawn, uw gets the other workspaces ready one at a time, the nearest first. Since 2026-12-25 each one also waits until the user has touched nothing for a second, so a swipe right after opening a window may be less smooth. It opens a missing window, also for a workspace on another profile, and pictures its sidebar. Every window does this, with no limit. A sidebar that changes behind its window is pictured again a second after the changes stop. A slide still loads the other workspace's selected page as it heads there, as before. Not on Windows yet, where hidden workspace windows come in a later stage.
- New Workspace, in the new button's menu and in File, opens a form with a name, an emoji icon, and a profile. The profile defaults to the current workspace's. "New profile…" asks only for a name, with no Google sign-in. The window then switches to the new workspace and the theme picker opens.
- Agreed on 2026-10-24: nothing names the workspace under the pins, since the foot's icon already says which one the window shows.
- Right-clicking a workspace's icon offers Rename, Change icon, Theme…, and Delete. Rename opens a card above the sidebar's foot with the emoji and the name in a field: Return or a click elsewhere saves, and Esc leaves the name as it was. Delete asks first, then removes the workspace and its tabs. When it is the profile's last workspace, uw also asks "Also delete the profile 'Work' and its logins and history?", with Keep as the default.
- Each existing profile becomes a workspace, with the profile's name and theme.
- Chromium's profile button and menu are removed, and its profile picker never shows. Chromium's settings pages stay.
- Each workspace has its own [theme](../CONTEXT.md#language): everything the theme picker sets. That includes Light, Dark, and Auto, and web pages in the workspace's windows follow it, so a dark workspace shows sites in their dark style. Agreed on 2026-10-24.
- The organizer works inside one workspace and never moves a tab to another. Right-click → Move to workspace ▸ moves a tab by hand, and [Move Task to Workspace](#moving-a-task-to-another-workspace) a whole task. To a workspace on the same profile, the live page moves. To one on another profile, the address opens there and the tab closes here.
- The command bar finds open tabs in every workspace of the current profile, and picking one switches to its workspace. It never lists another profile's tabs. Each workspace is a "Go to …" command, and "New workspace" is one too.
- Private windows have no workspaces and no switcher.
- [Providers](../CONTEXT.md#language) are shared by every profile. Each profile picks its own language, decision, and agent models. Chats, organizer settings, and what the command bar learns stay per profile.

### Moving a task to another workspace

Agreed on 2026-11-17, in a grilling, when the user asked to move whole tasks between workspaces. No design: the rows and lists reuse what the tab menu, the task card, and the command bar already draw.

- Move Task to Workspace moves a whole [task](../CONTEXT.md#language) to another workspace. It is in four places:
  - the task card, under Move Task to New Window. Its ▸ opens a menu beside the row, with the same list as the tab menu's Move to Workspace.
  - Tasks → Move Task to Workspace ▸ in the menu bar, for the selected tab's task. It is dimmed for a Scratchpad tab.
  - the [command bar](command-bar.md): the command puts a "Move task to workspace" chip in the field, as [Move to Task…](keyboard-and-mouse.md#move-to-task) does, and lists the other workspaces. Typing filters, Return moves the selected tab's task, and Esc moves nothing. It is hidden for a Scratchpad tab.
  - dragging the task's row onto a workspace's icon in the switcher.
- The list shows this profile's other workspaces first, then the rest under "Reopens in another profile". With no other workspace, the task card and the Tasks menu have no row, and the command bar no command.
- It has no key.
- To a workspace on the same profile, the task moves as it is: its live pages, name, color, nesting, folded branches, splits, kept tabs, and name lock. It goes after that workspace's tasks, just above its Scratchpad, as a new task does. Every window on either workspace follows.
- To a workspace on another profile, each web page reopens by its address in a new task there, with the same name, color, and nesting, and closes here. A split reopens as separate tabs. Terminals and chats belong to this profile, so they stay behind, at the end of this workspace's Scratchpad.
- The window stays on its workspace. When the task held the workspace's last tabs besides pins, a blank tab is left, as Close Task does.
- The move counts as a [move by hand](automatic-organization.md#agreed-scope): the organizer holds each of its tabs until the tab goes to another site or the user starts something new in it. Undo Move does not undo it.
- Dragging a tab, with the tabs it carries, onto a workspace's icon moves those tabs to the end of that workspace's Scratchpad, by the same rules.
- While a dragged task or tab is over an icon, the icon takes its hover fill and the workspace's name shows. Dropping moves it, and the window stays. Holding over an icon does not switch.
- The agent's tab tools and the [`uw` command](uw-command.md) still move tabs only within a workspace.

### Shared pins

- The [pinned-tab behavior](../product.md#pinned-tabs) agreed in Product. A pin belongs to a profile and shows in every window and workspace of it.
- Until T133, each window loads its own page for a pin. With T133, one live page per pin moves between windows, as [Pinned tabs](../product.md#pinned-tabs) says.

## How pins are kept

Chosen by uw for T129 on 2026-10-21.

- A profile's pins, each an id and a home URL, are the profile pref `uw.pins`. `PinStore` in `browser/pins` holds them.
- Each normal window has a `PinSync`. It marks every pinned tab with its pin's id, and the mark stays with the page if the tab moves to another window. Pinning, unpinning, or moving a pin in a window changes the store. A change to the store reaches every window on a later task.
- A window adds a missing pin as a background tab at its home URL when no other window has the pin. When the other windows hold only placeholders, as after a restart in which no window held the live page, it adds a placeholder with the pin's saved icon, so the pin loads only once a window selects it. See [How the live pin page works](#how-the-live-pin-page-works). It closes a copy of a pin that was unpinned elsewhere, keeps one copy of each pin (a restored one first), and adopts pinned tabs the store does not know, such as tabs pinned before uw kept pins. A copy counts as restored only until its window first applies the store, so a pin unpinned later never comes back as a new one.
- Each pinned tab saves its pin's id in Chromium's session file under `uw.pin`, so a restart brings it back on the page it was on, with no second copy.
- Cmd-W, a middle-click on the tile, and the tab menu never close a pin. The menu's three rows and the Edit Home URL card are in `browser/ui/views/pins`.
- Built differently from the design: Reset to Home does not show "Double-click" at its end, since Chromium's menus show only keys there. The card uses Chromium's dialog title and buttons in the shape of a uw card.

## How the live pin page works

Chosen by uw for T133 on 2026-10-22, and built the same day.

- Each pin has one live page in its profile. Every other window's tab for the pin holds a placeholder: a page with the live page's history and no renderer, as Chromium's discarded tabs have. Its tile shows the live page's title and icon, refreshed a moment after the live page changes them or navigates.
- Selecting a placeholder moves the live page into that tab and leaves a placeholder where it was. The pages swap inside the two windows' own tabs with `TabStripModel::DiscardWebContents`, the call Chromium's tab discarding uses, so no sidebar gains or loses a tile. Two quick selections move it twice and leave one live page. When no window holds the live page, as after a restart, a page with the placeholder's history takes the placeholder's place and loads. Swapping it in, instead of loading the placeholder itself, tells the tab strip, so the hazed view goes (fixed 2026-11-03).
- Over a selected placeholder, `InactivePinOverlay` in `browser/ui/views/pins` draws the design's hazed view: a picture of the page taken as it last left a window on screen, blurred and dimmed, with "Open here" in the middle. A click anywhere on it brings the live page, and so does its window coming to the front. It waits a moment after the window becomes active, so a click that brings the window forward on another tab picks that tab first, and the page stays where it is.
- A navigation that starts in a placeholder, such as Reload or Back, stops there, brings the live page over, and runs in it, so no second copy loads.
- Showing a hidden workspace window brings in the live page of its selected pin when the page sits in the window that just went behind it, or in no window. `WorkspaceWindow::ObserveReveals` says when.
- Before a closing window asks its pages whether it may close, its live pin pages move to `PinPages` in `browser/pins`. It keeps them, and their profile, alive until a window takes one, the profile is deleted, or uw quits. A page that has not loaded since the restart moves there as a copy of its history, which loads once a window shows it: Chromium's queue of restored tabs to load would otherwise find that page outside every tab and crash (fixed 2026-10-28). A new window takes them at once, and so does a window Cmd+Shift+T brings back. When uw quits, the session keeps the page in its window instead, so a page that asks before it is left still asks then.
- Each placeholder saves `uw.pin_placeholder` in the session file beside `uw.pin`. A restart, or Cmd+Shift+T, brings it back as a placeholder before it loads, and so does a copy whose live page another window already holds, such as the second copy in a session saved before T133. Cmd+Shift+T keeps both keys, so a window it brings back has its pins, not new ones.
- Unpinning a placeholder closes it, and the live page stays a regular tab where it is, or opens in its place when no window has it.
- The `HandleBeforeClose` hook and the profile's new keep-alive reason are in the `uw-live-pins` patch. Restoring placeholders is in `tab-tree`, and keeping the keys through Cmd+Shift+T in `uw-workspaces`.
- Built differently from the design: the picture is of the page, so a light page stays light under the dark haze. In dark mode the pill takes the dark card's field color, `#171717` on uw's black.

## How workspace windows work

Chosen by uw for T130 on 2026-10-21.

- The workspaces are the local state pref `uw.workspaces`: each one's id, name, emoji, and profile folder, in the switcher's order. `WorkspaceList` in `browser/workspaces` holds them. At first use, each profile becomes a workspace with its name and an unused emoji.
- Each normal window that is not private has a `WorkspaceWindow`. It knows the workspace the window shows and the group of partner windows it belongs to. A new window takes the workspace of the window in front when they share a profile, and otherwise its profile's first workspace.
- Switching moves the group's window for the other workspace to where the current one is and orders it in just under it, where it draws unseen. macOS counts that window as covered, which would stop Chromium drawing its page, so its selected page is marked as captured until it shows. The screen does not show it until it comes to the front, so a see-through theme never lets it through. Once its page and then the window have drawn, or after 200 ms, it comes to the front and the current one hides. Neither window plays macOS's open or close animation then, so the window never seems to shrink or reload; a new window from Cmd+N still animates. The first switch to a workspace opens its window with a new tab, once the profile has loaded.
- A hidden window that something else shows becomes the one its group shows: a link from another app, an extension that shows it without focus, or macOS ordering it in some other way. macOS already leaves hidden windows out of its Window menu, and Bring All to Front leaves them hidden.
- Each window saves its workspace, its group, and whether it is hidden, in Chromium's session file and in Cmd+Shift+T's record of a closed window. A restart brings the group back with the same window in front. A launch after a crash opens a window for each profile, on its first workspace. When the first window saved is on that workspace too, it comes back in the opened window, which takes its group and place, and hides when that one was hidden. Otherwise it opens anew and the opened window closes if it is blank, so no workspace gets another one's tabs. Cmd+Shift+T on any window of a closed group brings back the rest. If a group's shown window does not come back, one of its hidden windows shows. A hidden window's tabs load only once it shows, or once a slide heads to it: the one in front then, the others when picked. Until then each shows its saved icon, as Chromium's restored tabs that load later do, and a pin's placeholders take it from the pin's page. Its pages are hidden while it is, since macOS counts a page in a window that is only ordered out as visible.
- Closing the shown window closes its group, except when quitting. When the group's windows were the profile's last, the session keeps all of them for the next launch.
- The swipe, from T132, is `WorkspaceSwipe` in `browser/ui/views/workspaces`. It sees the sidebar's scrolls before the tabs do. Once the fingers have moved 15px more across than up or down, it keeps the scroll, and the momentum macOS sends after it, from the tabs. A picture of the tab strip, taken then, slides with the fingers on a layer over the sidebar, beside the other workspace's tab strip. As the slide heads to a workspace whose window is open, that window goes in just under this one, where it draws unseen and its page loads, and a picture of its tab strip is taken. Until that picture is in, the one taken when the workspace got ready, or when the window last slid away, stands in, or only the tint. A slide that goes back sends the window behind again. The layer reaches down to the sidebar's foot, not just to the end of this workspace's tabs, so a workspace with more tabs slides in with all of them. Between two workspaces of one profile the slide starts under the pins, which stay put. The tint is drawn twice while it blends, and the switcher's fill glides between the icons. The other workspace's sidebar stops where it lands, however far the fingers go. Past half the tab strip's width, or on a flick of 0.3px per millisecond from 30px on, the other workspace lands. Once the fingers pass halfway, a workspace whose window is not open yet opens it hidden, under this one. The window takes a picture of its page and switches, and the window that shows lays that picture over its own page and fades it out in 150 ms once its page has drawn, waiting up to a second for a page that is still loading. Ctrl+1 to 9, Cmd+Option+← / →, and a click on a workspace play the same slide in 175 ms.
- Getting workspaces ready, from T367, is in `WorkspaceSwipe` too. A window that shows starts 300 ms after it shows, after the workspace list changes, and after a slide that went back, and waits up to 3 seconds for its own page to draw. Before each workspace it waits for the user to pause, looking twice a second with Chromium's own idle check. For each workspace, nearest first, it asks `WorkspaceWindow::WithPartner`, which opens a missing window hidden. A window opened this way takes in its workspace's tabs a slice at a time, the tab it selects first, and is pictured a second after the last one. It then asks `PrepareSidebar`, which puts the window under this one as a slide does but leaves its contents hidden: Chromium loads a page once it shows, and the window's views still draw for the picture. It retakes the sidebar's picture and sends the window behind again with `Unprepare`. Each workspace gets 8 seconds in all, and one that fails is tried again only after the next change. A slide stops it. A hidden window watches its own tab strip; a second after its changes stop, it marks its picture old and asks the window that shows to take a new one. A resize of the window that shows marks every partner's picture old. Browser tests leave it off unless a test calls `WorkspaceSwipe::GetReadyInTestsForTesting`.
- A window that joins its workspace hidden, as one opened ahead, adds no blank tab to a workspace that has tabs: it selects the tab the workspace's most recently used other window shows, and its blank tab closes. So the first switch from a new window shows that tab, as in Arc, instead of a blank one. Built for T367 on 2026-11-07.
- Ctrl+1 to 9 and Cmd+Option+← / → are window commands beside the task commands. New Workspace is off in windows without a sidebar, such as pop-ups. While the sidebar is hidden, New Workspace opens its card at the window's bottom-left corner, and the keys still work.
- The command bar's open-tab rows already come from every window of the current profile, hidden ones included, and picking one shows its window. Its "Go to …" and "New workspace" rows come with T61, which adds command rows.
- The switcher, the workspace cards, and Move to Workspace are in `browser/ui/views/workspaces`. Chromium's sidebar puts the switcher in the middle of the Organize row. Organize's tree icon, and the smile, palette, person, and up-and-down icons, are uw's own, in `browser/ui/vector_icons`.
- Deleting a workspace switches each window that shows it to the workspace before it, then closes its windows. Cmd+Shift+T forgets them and any of the workspace's windows that closed before. A window that still comes back with a deleted workspace, as when its profile was not loaded at the time, shows on its own in its profile's first workspace. With Delete Profile Too, the profile goes once those windows have closed. One workspace always stays.
- Every profile shares the providers, through local state, as the [AI providers plan](ai-providers.md) says.
- Each workspace keeps its theme, Light, Dark, or Auto included, in `uw.workspaces`. Built for T131 on 2026-10-24. A workspace without one takes its profile's when its first window starts, and a new workspace starts on the first suggested theme no workspace uses, in the mode of the window it was made from. `BrowserWidget::GetColorProviderKey` asks `ApplyThemeOfWindow` (`browser/workspaces/workspace_theme.h`) for the window's color and mode, so the window and the pages in it, which take their mode from it, show the workspace's theme. The tint and the grain come from the same theme, and the swipe blends toward the other workspace's. The theme picker changes the theme of the window it opened in. A change made outside the picker, such as a color picked in the "Customize Chromium" panel or the mode in Chromium's settings, goes to the workspace of the profile's front window.
- Chromium's profile button, its row in the app menu, Cmd+Shift+M, the Profiles menu in the menu bar, and the profiles in the Dock menu are gone. Launching never shows the profile picker, unless a policy forces it.
- Built differently from the design: a workspace's tooltip writes its key as the menus do, "⌃2", not "Ctrl+2". The new button's menu and the profile list are Chromium's menus, so their rows have no icons, and a profile's emoji sit where a key would. The new workspace and delete cards use Chromium's dialog title and buttons in the shape of a uw card. The new profile step's button reads "Done", and Delete Profile Too sits at the card's left. Change Icon, which the design does not draw, opens a card with the emoji, the name, and the suggestions.

## How moving a task works

Built for T390 on 2026-11-17.

- `TabOrganizationController::MoveTaskToWorkspace` finds the window for the other workspace in the window's group with `WorkspaceWindow::WithPartner`, which opens it hidden when there is none.
- On the profile, each live page of the task comes into this window first, so no window closes one. Chromium's `DetachTabGroupForInsertion` and `InsertDetachedTabGroupAt` then move the group, as Chromium's Move Group to New Window does, but the window stays hidden. The receiving window adopts the pages with the tree they left, so they keep their nesting. The task keeps its key, so its kept and held tabs, folded branches, and name lock go with it.
- On another profile, each web page opens there unloaded, from its address and title, as a restored tab does.
- The list of workspaces is `WorkspaceMoveMenu` in `browser/workspaces`. The tab menu, the task card, the Tasks menu, and the command bar share it. The Tasks menu's submenu fills itself each time it opens (`browser/ui/views/workspaces/move_task_menu_mac.mm`), and `uw-move-task.patch` adds it to the menu bar.
- The command bar opens to move the task as it does for Move to Task…, and `uw_command_bar.mojom` hands its page the workspaces. With the command bar off, the list opens beside the selected tab's row, as Move to Task…'s does. Built for T391.
- A drop on a workspace's icon, built for T392: `uw-move-task.patch` has the sidebar's tab strip ask `WorkspaceDropTargetAt` (`browser/ui/views/workspaces/workspace_drop.h`) first while it drags. Over another workspace's icon, its target keeps the drag in this window, so nothing tears off into a new window, and fills the icon. A release there ends the drag as Escape does, putting the tabs back, and then moves the dragged task, or the dragged tabs, with `MoveTabsToWorkspace`. Dropped tabs go to the end of the Scratchpad together, each keeping its page and its parent among them.
- The name does not show during a drag, though the agreed scope says it does: a tooltip cannot show while the drag holds the pointer. Showing it would need something new drawn, so it waits for the user.

## Design

On the Doop canvas named in [AGENTS.md](../../AGENTS.md#designs), page "Workspaces", drawn on 2026-10-21 for T128 and signed off the same day:

- "Workspaces: the sidebar": one row at the sidebar's foot, as in Arc, with Organize as an icon at the left, the workspaces centered, and the new button at the right. New Workspace moves into the new button's menu. The workspace's name sat under the pins until 2026-10-24. The user picked this row over two rows on 2026-10-21, "for now"; both are in "Sidebar foot: two balanced layouts".
- "Workspaces: the swipe": both windows sliding with the fingers.
- "New workspace: the card": name, emoji, and profile.
- "Workspaces: every state": the foot with five or more workspaces and in dark mode, the new button's menu, the Organize icon, the workspace menu, renaming, the profile list, a new profile, both delete questions, and Move to Workspace.
- "Pins: every state": the pin menu, Edit Home URL, one set of pins in two windows, and in two workspaces of one profile.
- "Pins: the live page in another window", drawn for T133 and approved on 2026-10-22: the hazed picture with "Open here" in light and dark mode, and notes on a click, a workspace switch, unpinning, and closing a window.
- "Rename workspace: the card" and "Rename workspace: every state", drawn and approved on 2026-10-24: no name under the pins, and the rename card above the foot, with a long name and in dark mode.

The rules are in the `uw-workspaces` guide. The dots from five workspaces on, and starting a new workspace on an unused suggested theme are uw's proposals.

## Stages

Each stage is a ticket on the [board](roadmap.md#board).

1. T128: the designs on the canvas, signed off by the user.
2. T129: shared pins. The same pins and home URLs in every window of a profile, Cmd-W does nothing on a pin, double-click and Reset to home, and the two home URL items.
3. T130: workspaces. The switcher, the keys, the window swap, creating, renaming, and deleting, the profile button removed, closing and restoring, the command bar, Move to workspace, and providers shared by every profile. Switching is instant until T132.
4. T131: a theme per workspace.
5. T132: the swipe that follows the fingers.
6. T133: the live pin page that moves between windows. A prototype first, then the build.
7. T390: Move Task to Workspace in the task card and the Tasks menu, to this profile's workspaces and to others.
8. T391: Move Task to Workspace in the command bar.
9. T392: dropping a task or tabs on a workspace's icon.

## Acceptance checks

1. A pin added in one window shows in every window of its profile, in the same order. Unpinning removes it everywhere. Another profile's windows never show it.
2. Cmd-W on an active pin does nothing. Double-clicking a pin, or Reset to home, loads its home URL. Replace home URL with current saves the address without loading. Edit home URL… saves and loads the new one.
3. With three workspaces, every window shows three icons at launch. Clicking an icon, Ctrl+2, and Cmd+Option+→ each switch.
4. Switching replaces the window at the same place and size. Switching back shows the same tabs, with a half-typed form still filled in.
5. Two workspaces on one profile share a site's sign-in. Two on different profiles do not.
6. Closing a window closes its other workspaces. Cmd+Shift+T brings all of them back.
7. After a quit and launch, and after a crash that restores, each window shows its last workspace, and switching shows the others with their tabs, also those on another profile.
8. Deleting a profile's last workspace asks about the profile, and Keep leaves its logins and history.
9. The toolbar has no profile button, and launching never shows the profile picker.
10. Two workspaces on one profile show two themes. With one set to Dark and the other to Light, a page in each sees `prefers-color-scheme` as its workspace says.
11. The organizer never files a tab into another workspace. Move to workspace keeps a page's state within a profile and reopens the address across profiles.
12. The command bar lists a tab from another workspace of the same profile and switches there. It never lists another profile's tabs.
13. A half swipe on the sidebar snaps back, and a full one follows the fingers to the next workspace.
14. A live pin page moves between windows as [Product](../product.md#pinned-tabs) describes.
15. `pnpm run check` and the focused test suites pass. Browser tests stay headless.
16. Move Task to Workspace from the task card and from the Tasks menu moves a task with nested tabs and a typed name to another workspace on the profile. Every window on that workspace shows it after its other tasks, with the same name, color, nesting, and live pages, and no window on this one shows it. The window stays on its workspace, and a task that held the last tabs leaves a blank tab.
17. Moved to a workspace on another profile, the task's web pages open there as one task with the same name, color, and nesting, and close here. Its terminal and chat stay at the end of this Scratchpad.
18. The command bar's Move task to workspace chip lists the other workspaces, filters by typing, and moves the selected tab's task on Return.
19. Dropping a task's row on a workspace's icon moves the task there, and dropping a tab moves it and the tabs it carries to the end of that workspace's Scratchpad. The icon fills while the drag is over it.

## Not in this plan

- Arc's pinned tabs that belong to one space. uw has only pins shared by a profile, for now.
- Peek previews from pins. They stay a separate row in the [roadmap](roadmap.md#current-features).
- Showing a workspace's tabs in every window, as Arc does. Agreed on 2026-10-29 as its own plan, [Shared tabs](shared-tabs.md).
- Syncing workspaces between Macs.
