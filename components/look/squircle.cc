// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/components/look/squircle.h"

#include <algorithm>

#include "third_party/skia/include/core/SkPathBuilder.h"

namespace uw {
namespace {

// How far a corner's curve is pulled toward the corner of the square. 0.55
// draws a circle, and 1 comes closest to the square.
constexpr float kPull = 0.72f;

// The most a corner takes of a side, so a box around two rows keeps its shape.
constexpr float kMostCorner = 13.0f;

}  // namespace

SkPath Squircle(const SkRect& bounds, float scale) {
  const float corner =
      std::min({bounds.width() / 2, bounds.height() / 2, kMostCorner * scale});
  const float pull = corner * (1 - kPull);
  const auto [l, t, r, b] = bounds;
  SkPathBuilder path;
  path.moveTo(l, t + corner);
  path.cubicTo(l, t + pull, l + pull, t, l + corner, t);
  path.lineTo(r - corner, t);
  path.cubicTo(r - pull, t, r, t + pull, r, t + corner);
  path.lineTo(r, b - corner);
  path.cubicTo(r, b - pull, r - pull, b, r - corner, b);
  path.lineTo(l + corner, b);
  path.cubicTo(l + pull, b, l, b - pull, l, b - corner);
  path.close();
  return path.detach();
}

}  // namespace uw
