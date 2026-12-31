// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_UI_LOOK_SIDEBAR_TAB_FILL_H_
#define UW_BROWSER_UI_LOOK_SIDEBAR_TAB_FILL_H_

#include <optional>

#include "chrome/browser/ui/tabs/tab_style.h"
#include "third_party/skia/include/core/SkColor.h"

class SkPath;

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

// Fills a pinned tab's tile, or the active tab, as glass, like a droplet of
// water: clear toward the top left, where a gleam and the rim catch the light,
// whiter toward the bottom right and the rim, and shaded inside the bottom
// edge. The active tab is an even white under the same rim. The more `glass`,
// from 1 to 100, the less white and the clearer the glass. `shape` is the tab's
// outline, which the canvas is clipped to, and `bounds` its box, both in pixels
// at `scale`. It is all gradients, painted once and kept until the tab changes,
// so glass at rest costs nothing.
void PaintGlassTabFill(gfx::Canvas* canvas,
                       const views::View* tab,
                       const SkPath& shape,
                       const gfx::Rect& bounds,
                       float scale,
                       bool active,
                       double hover,
                       int glass);

// Draws glass's rim along `shape`, inside `bounds`, both in pixels at `scale`:
// white at the top left and the bottom right, and between them faintly in the
// colors beside the theme's.
void PaintGlassEdge(gfx::Canvas* canvas,
                    const views::View* view,
                    const SkPath& shape,
                    const gfx::Rect& bounds,
                    float scale);

}  // namespace uw

#endif  // UW_BROWSER_UI_LOOK_SIDEBAR_TAB_FILL_H_
