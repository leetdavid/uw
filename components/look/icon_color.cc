// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/components/look/icon_color.h"

#include <algorithm>

#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/color_analysis.h"
#include "ui/gfx/color_utils.h"
#include "uw/components/look/theme.h"
#include "uw/components/look/tint.h"

namespace uw {
namespace {

// An icon's colors count from here to here, in any hue, so a red mark wins over
// the larger white shape around it.
constexpr color_utils::HSL kLeastColor = {-1, 0.25, 0.10};
constexpr color_utils::HSL kMostColor = {-1, 1, 0.90};

constexpr float kLeastLightness = 0.5f;

}  // namespace

std::optional<SkColor> IconColor(const SkBitmap& icon) {
  const SkColor color = color_utils::CalculateKMeanColorOfBitmap(
      icon, icon.height(), kLeastColor, kMostColor, /*find_closest=*/true);
  if (IsNeutral(color)) {
    return std::nullopt;
  }
  Oklch oklch = OklchOf(color);
  if (oklch.l >= kLeastLightness) {
    return color;
  }
  oklch.l = kLeastLightness;
  return ColorOf(oklch);
}

}  // namespace uw
