// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/tab_organization/one_tab_list.h"

namespace uw {

BASE_FEATURE(kUwSharedTabs, base::FEATURE_ENABLED_BY_DEFAULT);
BASE_FEATURE(kUwOneTabList, base::FEATURE_DISABLED_BY_DEFAULT);

bool OneTabList() {
  return base::FeatureList::IsEnabled(kUwSharedTabs) &&
         base::FeatureList::IsEnabled(kUwOneTabList);
}

}  // namespace uw
