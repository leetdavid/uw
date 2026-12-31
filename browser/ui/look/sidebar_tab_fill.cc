// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/look/sidebar_tab_fill.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "base/containers/span.h"
#include "base/numerics/safe_conversions.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/scoped_canvas.h"
#include "ui/views/view.h"
#include "uw/components/look/theme.h"
#include "uw/components/look/tint.h"

namespace uw {
namespace {

// White at these strengths, on a light theme and on a dark one.
struct Whites {
  float light;
  float dark;
};

// Glass is lit from the top left, as a droplet is: clear where the light comes
// in, with more white where it gathers, at the bottom right. All of it is
// brighter under the pointer.
constexpr Whites kNearFill = {0.12f, 0.04f};
constexpr Whites kFarFill = {0.62f, 0.17f};
constexpr Whites kHoveredNearFill = {0.36f, 0.11f};
constexpr Whites kHoveredFarFill = {0.80f, 0.25f};
constexpr Whites kActiveFill = {0.86f, 0.14f};
// The active tab stays this white at the clearest, so it still stands out.
constexpr Whites kLeastActiveFill = {0.40f, 0.10f};

// White gathers toward the rim in strokes this wide, half of each inside the
// shape, so it stays clear of the text.
constexpr float kGatherWidths[] = {9.0f, 4.0f};
constexpr Whites kGather = {0.11f, 0.03f};

// The shade inside the bottom edge, from this far down.
constexpr float kShadeWidth = 5.0f;
constexpr float kShadeFrom = 0.6f;
constexpr float kShadeOnLight = 0.12f;
constexpr float kShadeOnDark = 0.25f;

// The rim is white at the two lit corners. Between them it takes the theme's
// neighbors on the color wheel, faintly, as a bubble does.
constexpr Whites kRimNear = {0.95f, 0.55f};
constexpr Whites kRimNearFading = {0.67f, 0.39f};
constexpr Whites kRimFar = {0.80f, 0.32f};
constexpr Whites kFirstRimColor = {0.44f, 0.24f};
constexpr Whites kSecondRimColor = {0.56f, 0.33f};
constexpr SkScalar kRimStops[] = {0.0f, 0.22f, 0.42f, 0.68f, 1.0f};
constexpr float kRimLightness = 0.85f;
constexpr float kRimChroma = 0.09f;
constexpr float kRimHueTurn = 40.0f;

// The gleam near the top left corner, in shares of the shape's shorter side.
// Rows, which are more than three times as wide as tall, have none.
constexpr Whites kGleam = {0.85f, 0.45f};
constexpr float kGleamX = 0.29f;
constexpr float kGleamY = 0.19f;
constexpr float kGleamRadius = 0.16f;
constexpr float kGleamDegrees = -32.0f;
constexpr int kWidestWithGleam = 3;

SkColor WhiteAt(double strength) {
  return SkColorSetA(SK_ColorWHITE,
                     base::ClampRound<SkAlpha>(strength * SK_AlphaOPAQUE));
}

float Pick(Whites whites, bool dark) {
  return dark ? whites.dark : whites.light;
}

SkColor4f White(Whites whites, bool dark) {
  return SkColor4f::FromColor(WhiteAt(Pick(whites, dark)));
}

// The white of a glass tile, from `from` toward `to` by `amount`, keeping
// `tint` of it.
SkColor4f Between(Whites from,
                  Whites to,
                  double amount,
                  bool dark,
                  float tint) {
  return SkColor4f::FromColor(
      WhiteAt(tint * std::lerp(Pick(from, dark), Pick(to, dark), amount)));
}

bool IsOnDark(const views::View* view) {
  return color_utils::IsDark(
      view->GetColorProvider()->GetColor(ui::kColorFrameActive));
}

// A pale color `turn` degrees around the color wheel from the theme's, at
// `strength`. White on a theme with no hue.
SkColor4f RimColor(SkColor theme, float turn, float strength) {
  SkColor4f color =
      IsNeutral(theme)
          ? SkColors::kWhite
          : SkColor4f::FromColor(
                ColorOf({kRimLightness, kRimChroma, OklchOf(theme).h + turn}));
  color.fA = strength;
  return color;
}

// Colors whatever `flags` draws from the top left of `bounds` to its bottom
// right, so light crosses a row as it does a tile.
void LightAcross(cc::PaintFlags& flags,
                 const gfx::Rect& bounds,
                 base::span<const SkColor4f> colors,
                 const SkScalar* stops = nullptr) {
  const float reach = (bounds.width() + bounds.height()) / 2.0f;
  const SkPoint ends[] = {
      SkPoint::Make(bounds.x(), bounds.y()),
      SkPoint::Make(bounds.x() + reach, bounds.y() + reach)};
  flags.setShader(cc::PaintShader::MakeLinearGradient(
      ends, colors.data(), stops, colors.size(), SkTileMode::kClamp));
}

cc::PaintFlags Stroke(float width) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(width);
  return flags;
}

void PaintGleam(gfx::Canvas* canvas, const gfx::Rect& bounds, bool dark) {
  const float side = std::min(bounds.width(), bounds.height());
  const float radius = side * kGleamRadius;
  const SkColor4f colors[] = {White(kGleam, dark),
                              SkColor4f::FromColor(WhiteAt(0))};
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setShader(cc::PaintShader::MakeRadialGradient(
      SkPoint::Make(0, 0), radius, colors, nullptr, 2, SkTileMode::kClamp));
  gfx::ScopedCanvas scoped_canvas(canvas);
  canvas->sk_canvas()->translate(bounds.x() + side * kGleamX,
                                 bounds.y() + side * kGleamY);
  canvas->sk_canvas()->rotate(kGleamDegrees);
  canvas->sk_canvas()->scale(1, 0.5f);
  canvas->DrawCircle(gfx::PointF(), radius, flags);
}

}  // namespace

std::optional<SkColor> SidebarTabFill(
    const views::View* tab,
    bool pinned,
    TabStyle::TabSelectionState selection_state,
    double hover) {
  const ui::ColorProvider* colors = tab->GetColorProvider();
  SkColor fill = SK_ColorTRANSPARENT;
  switch (selection_state) {
    case TabStyle::TabSelectionState::kActive:
      return std::nullopt;
    case TabStyle::TabSelectionState::kSelected:
      fill = colors->GetColor(ui::kColorSysStateHeaderSelect);
      break;
    case TabStyle::TabSelectionState::kInactive:
      if (pinned) {
        fill = colors->GetColor(kColorNewTabButtonCRBackgroundFrameActive);
      }
      break;
  }
  const SkColor hovered =
      colors->GetColor(kColorTabBackgroundInactiveHoverFrameActive);
  return color_utils::GetResultingPaintColor(
      SkColorSetA(hovered,
                  base::ClampRound<SkAlpha>(SkColorGetA(hovered) * hover)),
      fill);
}

void PaintGlassTabFill(gfx::Canvas* canvas,
                       const views::View* tab,
                       const SkPath& shape,
                       const gfx::Rect& bounds,
                       float scale,
                       bool active,
                       double hover,
                       int glass) {
  const float tint = GlassTint(glass);
  const bool dark = IsOnDark(tab);
  cc::PaintFlags fill;
  fill.setAntiAlias(true);
  if (active) {
    fill.setColor(WhiteAt(std::max(tint * Pick(kActiveFill, dark),
                                   Pick(kLeastActiveFill, dark))));
  } else {
    const SkColor4f colors[] = {
        Between(kNearFill, kHoveredNearFill, hover, dark, tint),
        Between(kFarFill, kHoveredFarFill, hover, dark, tint)};
    LightAcross(fill, bounds, colors);
  }
  canvas->DrawRect(bounds, fill);

  for (float width : kGatherWidths) {
    cc::PaintFlags gather = Stroke(width * scale);
    gather.setColor(White(kGather, dark));
    canvas->DrawPath(shape, gather);
  }

  const SkColor shade = dark ? SK_ColorBLACK : kDarkTextOnTint;
  const SkPoint down[] = {
      SkPoint::Make(0, bounds.y() + bounds.height() * kShadeFrom),
      SkPoint::Make(0, bounds.bottom())};
  SkColor4f shades[] = {SkColor4f::FromColor(shade),
                        SkColor4f::FromColor(shade)};
  shades[0].fA = 0;
  shades[1].fA = dark ? kShadeOnDark : kShadeOnLight;
  cc::PaintFlags bottom = Stroke(kShadeWidth * scale);
  bottom.setShader(cc::PaintShader::MakeLinearGradient(down, shades, nullptr, 2,
                                                       SkTileMode::kClamp));
  canvas->DrawPath(shape, bottom);

  PaintGlassEdge(canvas, tab, shape, bounds, scale);
  if (!active && bounds.width() <= kWidestWithGleam * bounds.height()) {
    PaintGleam(canvas, bounds, dark);
  }
}

void PaintGlassEdge(gfx::Canvas* canvas,
                    const views::View* view,
                    const SkPath& shape,
                    const gfx::Rect& bounds,
                    float scale) {
  const bool dark = IsOnDark(view);
  const SkColor theme =
      view->GetColorProvider()->GetColor(ui::kColorFrameActive);
  const SkColor4f colors[] = {
      White(kRimNear, dark), White(kRimNearFading, dark),
      RimColor(theme, kRimHueTurn, Pick(kFirstRimColor, dark)),
      RimColor(theme, -kRimHueTurn, Pick(kSecondRimColor, dark)),
      White(kRimFar, dark)};
  static_assert(std::size(colors) == std::size(kRimStops));
  // Half of the stroke is outside the shape, so 1px of it shows.
  cc::PaintFlags rim = Stroke(2 * scale);
  LightAcross(rim, bounds, colors, kRimStops);
  canvas->DrawPath(shape, rim);
}

}  // namespace uw
