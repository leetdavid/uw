// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/look/squircle_background.h"

#include "cc/paint/paint_flags.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/views/background.h"
#include "ui/views/view.h"
#include "uw/components/look/squircle.h"

namespace uw {
namespace {

class SquircleBackground : public views::Background {
 public:
  explicit SquircleBackground(SkColor color) : color_(color) {}

  // views::Background:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(color_);
    DrawSquircle(canvas, gfx::RectF(view->GetLocalBounds()), flags);
  }

 private:
  const SkColor color_;
};

}  // namespace

void DrawSquircle(gfx::Canvas* canvas,
                  const gfx::RectF& bounds,
                  const cc::PaintFlags& flags) {
  canvas->DrawPath(Squircle(gfx::RectFToSkRect(bounds)), flags);
}

std::unique_ptr<views::Background> CreateSquircleBackground(SkColor color) {
  return std::make_unique<SquircleBackground>(color);
}

}  // namespace uw
