// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/look/sidebar_tab_fill.h"

#include <algorithm>
#include <cmath>
#include <iterator>

#include "base/numerics/safe_conversions.h"
#include "cc/paint/paint_flags.h"
#include "cc/paint/paint_shader.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "third_party/skia/include/core/SkColor.h"
#include "third_party/skia/include/core/SkPath.h"
#include "ui/base/class_property.h"
#include "ui/base/models/image_model.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/image/image.h"
#include "ui/views/view.h"
#include "uw/components/look/icon_color.h"
#include "uw/components/look/theme.h"
#include "uw/components/look/tint.h"

// Lets a view keep a color.
DEFINE_UI_CLASS_PROPERTY_TYPE(SkColor)

namespace uw {
namespace {

// How strong a color is, on a light theme and on a dark one. The color is white
// where nothing else is said.
struct Strengths {
  float light;
  float dark;
};

// Glass is nearly clear, a little whiter at the top than at the bottom, and
// brighter under the pointer.
constexpr Strengths kTopFill = {0.26f, 0.08f};
constexpr Strengths kBottomFill = {0.16f, 0.05f};
constexpr Strengths kHoveredTopFill = {0.50f, 0.16f};
constexpr Strengths kHoveredBottomFill = {0.38f, 0.11f};
constexpr Strengths kActiveFill = {0.86f, 0.14f};
// The active tab stays this white at the clearest, so it still stands out.
constexpr Strengths kLeastActiveFill = {0.46f, 0.11f};

// The color of the selected tile's icon, spreading from the icon to this many
// of the tile's heights away. Other tiles show a part of it, a larger one under
// the pointer.
constexpr Strengths kIconNear = {0.28f, 0.34f};
constexpr Strengths kIconFar = {0.09f, 0.10f};
constexpr float kIconReach = 0.72f;
constexpr double kRestingIcon = 0.33;
constexpr double kHoveredIcon = 0.45;

// A soft band just inside the edge, where glass bends light: strokes this wide
// over each other, half of each inside the shape, clear of the text.
constexpr float kBandWidths[] = {7.0f, 4.5f, 2.5f};
constexpr Strengths kBand = {0.065f, 0.023f};

// The hairline around the edge. It catches the light at the top left and the
// bottom right, and between them nearly goes, in a pale shade of the theme.
constexpr float kHairline = 0.75f;
constexpr SkScalar kHairlineStops[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr Strengths kNearLight = {1.0f, 0.62f};
constexpr Strengths kNearFading = {0.62f, 0.30f};
constexpr Strengths kBetweenLights = {0.25f, 0.12f};
constexpr Strengths kFarFading = {0.42f, 0.16f};
constexpr Strengths kFarLight = {0.85f, 0.40f};
constexpr float kPaleLightness = 0.85f;
constexpr float kPaleChroma = 0.09f;

SkColor WhiteAt(double strength) {
  return SkColorSetA(SK_ColorWHITE,
                     base::ClampRound<SkAlpha>(strength * SK_AlphaOPAQUE));
}

float Pick(Strengths strengths, bool dark) {
  return dark ? strengths.dark : strengths.light;
}

SkColor4f White(Strengths strengths, bool dark) {
  return SkColor4f::FromColor(WhiteAt(Pick(strengths, dark)));
}

// The white of a glass tile, from `from` toward `to` by `amount`, keeping
// `tint` of it.
SkColor4f Between(Strengths from,
                  Strengths to,
                  double amount,
                  bool dark,
                  float tint) {
  return SkColor4f::FromColor(
      WhiteAt(tint * std::lerp(Pick(from, dark), Pick(to, dark), amount)));
}

// The color of a tab's icon, or clear for one with none.
DEFINE_UI_CLASS_PROPERTY_KEY(SkColor, kIconColorKey, SK_ColorTRANSPARENT)

bool IsOnDark(const views::View* view) {
  return color_utils::IsDark(
      view->GetColorProvider()->GetColor(ui::kColorFrameActive));
}

SkColor4f At(SkColor color, float strength) {
  SkColor4f shade = SkColor4f::FromColor(color);
  shade.fA = strength;
  return shade;
}

// A pale shade of `theme` at `strength`. White on a theme with no hue.
SkColor4f PaleShade(SkColor theme, float strength) {
  return At(IsNeutral(theme)
                ? SK_ColorWHITE
                : ColorOf({kPaleLightness, kPaleChroma, OklchOf(theme).h}),
            strength);
}

cc::PaintFlags Stroke(float width) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setStyle(cc::PaintFlags::kStroke_Style);
  flags.setStrokeWidth(width);
  return flags;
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

void SetTabIcon(views::View* tab, const ui::ImageModel& icon) {
  const SkColor color =
      icon.IsImage()
          ? IconColor(icon.GetImage().AsBitmap()).value_or(SK_ColorTRANSPARENT)
          : SK_ColorTRANSPARENT;
  if (color != tab->GetProperty(kIconColorKey)) {
    tab->SetProperty(kIconColorKey, color);
    tab->SchedulePaint();
  }
}

void PaintGlassTabFill(gfx::Canvas* canvas,
                       const views::View* tab,
                       const SkPath& shape,
                       const gfx::Rect& bounds,
                       float scale,
                       bool pinned,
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
    const SkPoint down[] = {SkPoint::Make(0, bounds.y()),
                            SkPoint::Make(0, bounds.bottom())};
    const SkColor4f colors[] = {
        Between(kTopFill, kHoveredTopFill, hover, dark, tint),
        Between(kBottomFill, kHoveredBottomFill, hover, dark, tint)};
    fill.setShader(cc::PaintShader::MakeLinearGradient(down, colors, nullptr, 2,
                                                       SkTileMode::kClamp));
  }
  canvas->DrawRect(bounds, fill);

  const SkColor icon = tab->GetProperty(kIconColorKey);
  if (pinned && icon != SK_ColorTRANSPARENT) {
    const gfx::Point middle = bounds.CenterPoint();
    const float part =
        active ? 1.0f : std::lerp(kRestingIcon, kHoveredIcon, hover);
    const SkColor4f colors[] = {At(icon, part * Pick(kIconNear, dark)),
                                At(icon, part * Pick(kIconFar, dark))};
    cc::PaintFlags glow;
    glow.setShader(cc::PaintShader::MakeRadialGradient(
        SkPoint::Make(middle.x(), middle.y()), kIconReach * bounds.height(),
        colors, nullptr, 2, SkTileMode::kClamp));
    canvas->DrawRect(bounds, glow);
  }

  for (float width : kBandWidths) {
    cc::PaintFlags band = Stroke(width * scale);
    band.setColor(White(kBand, dark));
    canvas->DrawPath(shape, band);
  }
  PaintGlassEdge(canvas, tab, shape, bounds, scale);
}

void PaintGlassEdge(gfx::Canvas* canvas,
                    const views::View* view,
                    const SkPath& shape,
                    const gfx::Rect& bounds,
                    float scale) {
  const bool dark = IsOnDark(view);
  const SkColor theme =
      view->GetColorProvider()->GetColor(ui::kColorFrameActive);
  const SkColor4f colors[] = {White(kNearLight, dark), White(kNearFading, dark),
                              PaleShade(theme, Pick(kBetweenLights, dark)),
                              White(kFarFading, dark), White(kFarLight, dark)};
  static_assert(std::size(colors) == std::size(kHairlineStops));
  // At 45 degrees, so the light crosses a row as it does a tile.
  const float reach = (bounds.width() + bounds.height()) / 2.0f;
  const SkPoint across[] = {
      SkPoint::Make(bounds.x(), bounds.y()),
      SkPoint::Make(bounds.x() + reach, bounds.y() + reach)};
  // Half of the stroke is outside the shape, and is clipped off.
  cc::PaintFlags hairline = Stroke(2 * kHairline * scale);
  hairline.setShader(cc::PaintShader::MakeLinearGradient(
      across, colors, kHairlineStops, std::size(colors), SkTileMode::kClamp));
  canvas->DrawPath(shape, hairline);
}

}  // namespace uw
