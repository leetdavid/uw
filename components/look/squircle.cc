// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/components/look/squircle.h"

#include <algorithm>

#include "third_party/skia/include/core/SkPathBuilder.h"

namespace uw {
namespace {

// How far a corner's curve is pulled toward the corner of the square. 0.55
// draws a circle, and 1 comes closest to the square.
constexpr float kTopPull = 0.72f;
constexpr float kBottomPull = 0.88f;

// The most a corner takes of a side, so a box around two rows keeps its shape.
constexpr float kMostCorner = 22.0f;

}  // namespace

SkPath Squircle(const SkRect& bounds, float scale) {
  const float corner = std::min(
      {bounds.width() / 2, bounds.height() / 2, kMostCorner * scale});
  const float top = corner * (1 - kTopPull);
  const float bottom = corner * (1 - kBottomPull);
  const auto [l, t, r, b] = bounds;
  SkPathBuilder path;
  path.moveTo(l, t + corner);
  path.cubicTo(l, t + top, l + top, t, l + corner, t);
  path.lineTo(r - corner, t);
  path.cubicTo(r - top, t, r, t + top, r, t + corner);
  path.lineTo(r, b - corner);
  path.cubicTo(r, b - bottom, r - bottom, b, r - corner, b);
  path.lineTo(l + corner, b);
  path.cubicTo(l + bottom, b, l, b - bottom, l, b - corner);
  path.close();
  return path.detach();
}

}  // namespace uw
