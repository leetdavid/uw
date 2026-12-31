// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_COMPONENTS_LOOK_ICON_COLOR_H_
#define UW_COMPONENTS_LOOK_ICON_COLOR_H_

#include <optional>

#include "third_party/skia/include/core/SkColor.h"

class SkBitmap;

namespace uw {

// The main color of a site's icon, for the glass around it. A dark one is made
// lighter, so the glass doesn't turn murky. Empty for an icon with no color to
// speak of: black, white, or gray.
std::optional<SkColor> IconColor(const SkBitmap& icon);

}  // namespace uw

#endif  // UW_COMPONENTS_LOOK_ICON_COLOR_H_
