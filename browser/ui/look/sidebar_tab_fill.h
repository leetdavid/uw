// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_UI_LOOK_SIDEBAR_TAB_FILL_H_
#define UW_BROWSER_UI_LOOK_SIDEBAR_TAB_FILL_H_

#include <optional>

#include "chrome/browser/ui/tabs/tab_style.h"
#include "third_party/skia/include/core/SkColor.h"

class SkPath;

namespace ui {
class ImageModel;
}

namespace gfx {
class Canvas;
class Rect;
}  // namespace gfx

namespace views {
class View;
}

namespace uw {

// The fill of a tab in the sidebar, which is see-through so the theme shows
// through it. A tab row has none at rest, a pinned tab is a tile in the
// theme's fill, and a selected tab takes Chromium's selection color. The hover
// color comes in over each of them as `hover` goes from 0 to 1. Empty for the
// active tab, which keeps Chromium's color.
std::optional<SkColor> SidebarTabFill(
    const views::View* tab,
    bool pinned,
    TabStyle::TabSelectionState selection_state,
    double hover);

// Says what icon `tab` has, for the color of its glass. The color is worked out
// here, once for each new icon, and not as the tab paints.
void SetTabIcon(views::View* tab, const ui::ImageModel& icon);

// Fills a pinned tab's tile, or the active tab, as clear glass: a trace of
// white, a soft band inside the edge, and a hairline that catches the light.
// The active tab is an even white under the same edge. A tile takes on its
// icon's color, strongest behind the icon, and most on the active tile. The
// more `glass`, from 1 to 100, the less white and the clearer the glass.
// `shape` is the tab's outline, which the canvas is clipped to, and `bounds`
// its box, both in pixels at `scale`. It is all strokes and gradients, painted
// once and kept until the tab changes, so glass at rest costs nothing.
void PaintGlassTabFill(gfx::Canvas* canvas,
                       const views::View* tab,
                       const SkPath& shape,
                       const gfx::Rect& bounds,
                       float scale,
                       bool pinned,
                       bool active,
                       double hover,
                       int glass);

// Draws glass's hairline along `shape`, inside `bounds`, both in pixels at
// `scale`: bright at the top left and the bottom right, and nearly gone between
// them.
void PaintGlassEdge(gfx::Canvas* canvas,
                    const views::View* view,
                    const SkPath& shape,
                    const gfx::Rect& bounds,
                    float scale);

}  // namespace uw

#endif  // UW_BROWSER_UI_LOOK_SIDEBAR_TAB_FILL_H_
