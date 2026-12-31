// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_COMPONENTS_LOOK_SQUIRCLE_H_
#define UW_COMPONENTS_LOOK_SQUIRCLE_H_

#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/core/SkRect.h"

namespace uw {

// The shape of everything the sidebar's rows, pin tiles, and buttons fill: a
// droplet of water settled on a square, between a rounded square and a circle,
// and fuller at the bottom than at the top. `bounds` is in pixels at `scale`.
// A shape taller than two corners gets straight sides between them.
SkPath Squircle(const SkRect& bounds, float scale = 1.0f);

}  // namespace uw

#endif  // UW_COMPONENTS_LOOK_SQUIRCLE_H_
