// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_ONE_TAB_LIST_H_
#define UW_BROWSER_TAB_ORGANIZATION_ONE_TAB_LIST_H_

#include "base/feature_list.h"

namespace uw {

// Shows a workspace's tabs in every window on it. Turned off, each window
// keeps tabs of its own, as in Chromium.
BASE_DECLARE_FEATURE(kUwSharedTabs);
// With kUwSharedTabs, gives the windows on a workspace one list of tabs, per
// ADR 0037. Turned off, each window holds copies of the others' pages.
BASE_DECLARE_FEATURE(kUwOneTabList);

// Whether both are on.
bool OneTabList();

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_ONE_TAB_LIST_H_
