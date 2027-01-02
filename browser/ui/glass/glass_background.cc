// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/glass/glass_background.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "cc/paint/paint_flags.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/rect_conversions.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/gfx/geometry/skia_conversions.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/background.h"
#include "ui/views/view.h"
#include "uw/browser/ui/glass/glass.h"
#include "uw/browser/ui/look/menu_card.h"
#include "uw/browser/ui/look/sidebar_tab_fill.h"
#include "uw/components/look/squircle.h"

namespace uw {
namespace {

class GlassBackground : public views::Background {
 public:
  // A card has corners of `card_radius`. A pill has none, and is a squircle.
  GlassBackground(GlassOf glass,
                  ui::ColorId color,
                  std::optional<float> card_radius)
      : glass_(std::move(glass)), color_(color), card_radius_(card_radius) {}

  // views::Background:
  void Paint(gfx::Canvas* canvas, views::View* view) const override {
    const SkRect bounds = gfx::RectToSkRect(view->GetLocalBounds());
    const SkPath outline =
        card_radius_ ? SkPath::RRect(bounds, *card_radius_, *card_radius_)
                     : Squircle(bounds);
    const SkColor color = view->GetColorProvider()->GetColor(color_);
    const int glass = glass_.Run();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    if (glass == 0) {
      flags.setColor(color);
      canvas->DrawPath(outline, flags);
      return;
    }
    if (!card_radius_) {
      PaintGlassPill(canvas, view, gfx::RectF(view->GetLocalBounds()), glass,
                     /*hover=*/0);
      return;
    }
    gfx::ScopedCanvas scoped_canvas(canvas);
    canvas->ClipPath(outline, true);
    flags.setColor(SkColorSetA(color, kMenuCardOverGlass));
    canvas->DrawPath(outline, flags);
    PaintGlassEdge(canvas, view, outline, view->GetLocalBounds(), 1.0f);
  }

 private:
  const GlassOf glass_;
  const ui::ColorId color_;
  const std::optional<float> card_radius_;
};

}  // namespace

GlassOf GlassOfWindow(BrowserWindowInterface* window) {
  return base::BindRepeating(&ElementGlassOfWindow, base::Unretained(window));
}

std::unique_ptr<views::Background> CreateGlassPillBackground(
    GlassOf glass,
    ui::ColorId color) {
  return std::make_unique<GlassBackground>(std::move(glass), color,
                                           std::nullopt);
}

std::unique_ptr<views::Background> CreateGlassCardBackground(GlassOf glass,
                                                             ui::ColorId color,
                                                             float radius) {
  return std::make_unique<GlassBackground>(std::move(glass), color, radius);
}

void PaintGlassPill(gfx::Canvas* canvas,
                    const views::View* view,
                    const gfx::RectF& bounds,
                    int glass,
                    double hover) {
  const SkPath outline = Squircle(gfx::RectFToSkRect(bounds));
  gfx::ScopedCanvas scoped_canvas(canvas);
  canvas->ClipPath(outline, true);
  PaintGlassTabFill(canvas, view, outline, gfx::ToEnclosingRect(bounds), 1.0f,
                    /*pinned=*/false, /*active=*/false, hover, glass);
}

}  // namespace uw
