// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_SPARE_WINDOW_H_
#define UW_BROWSER_TAB_ORGANIZATION_SPARE_WINDOW_H_

class BrowserWindowInterface;
class Profile;

namespace uw {

// With one list of tabs for each workspace, each open profile keeps a spare
// window: hidden, following the list a new window would show, so Cmd+N only
// has to show it. It has no tab of its own, and the session does not save it.

// Shows the spare window of `profile` as a new window, with a new tab, and
// returns it. Null when none is ready.
BrowserWindowInterface* TakeSpareWindow(Profile* profile);

// Called when a window comes to the front or closes. Closes the spare windows
// of profiles with no other window, and makes one for the profile in front
// once the user pauses.
void UpdateSpareWindows();

// Browser tests run without spare windows, so no window opens unasked. A test
// of them turns them on.
void MakeSpareWindowsInTestsForTesting(bool make);

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_SPARE_WINDOW_H_
