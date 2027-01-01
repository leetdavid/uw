// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_SPARE_WINDOW_H_
#define UW_BROWSER_TAB_ORGANIZATION_SPARE_WINDOW_H_

class BrowserWindowInterface;
class Profile;

namespace uw {

// With one list of tabs for each workspace, a workspace has one hidden window
// at most. While no window shows the workspace, that window keeps its tabs.
// While one does, it is a spare: it follows the list, has no tab of its own,
// and the session does not save it. Cmd+N then only has to show it, and a
// window that switches to another workspace leaves its list to it.

// Shows the spare window of `profile` as a new window, with a new tab, and
// returns it. Null when none is ready.
BrowserWindowInterface* TakeSpareWindow(Profile* profile);

// Called when a window comes to the front, switches, joins its workspace, or
// closes. Gives each hidden window its part, closes the ones too many, and
// makes a spare for the workspace in front once the user pauses.
void UpdateSpareWindows();

// Browser tests run without spare windows, so no window opens unasked and a
// workspace a window shows has no hidden one. A test of them turns them on.
void MakeSpareWindowsInTestsForTesting(bool make);

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_SPARE_WINDOW_H_
