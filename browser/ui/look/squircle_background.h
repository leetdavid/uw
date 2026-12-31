// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_UI_LOOK_SQUIRCLE_BACKGROUND_H_
#define UW_BROWSER_UI_LOOK_SQUIRCLE_BACKGROUND_H_

#include <memory>

#include "third_party/skia/include/core/SkColor.h"

namespace cc {
class PaintFlags;
}  // namespace cc

namespace gfx {
class Canvas;
class RectF;
}  // namespace gfx

namespace views {
class Background;
}  // namespace views

namespace uw {

// Draws `bounds` as a squircle, the sidebar's shape.
void DrawSquircle(gfx::Canvas* canvas,
                  const gfx::RectF& bounds,
                  const cc::PaintFlags& flags);

// Fills a view with `color` as a squircle.
std::unique_ptr<views::Background> CreateSquircleBackground(SkColor color);

}  // namespace uw

#endif  // UW_BROWSER_UI_LOOK_SQUIRCLE_BACKGROUND_H_
