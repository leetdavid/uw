// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_UI_VIEWS_TAB_ORGANIZATION_KEY_HINT_H_
#define UW_BROWSER_UI_VIEWS_TAB_ORGANIZATION_KEY_HINT_H_

#include <optional>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_interface.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"
#include "ui/views/view_tracker.h"

class BrowserWindowInterface;

namespace views {
class Button;
}

namespace uw {

// What a held Option would change about a click or drag on a tab row, shown
// before the click: the rows an Option-click on a tab's close button closes,
// tinted, or the rows an Option-drag of a parent leaves behind, faded. The
// row under the pointer decides, and every row of its branch shows it. See
// docs/plans/keyboard-and-mouse.md#key-hints.
//
// It covers its row and takes no events. It also keeps the close button's
// tooltip, which names Option on a parent's row, and with Option held on the
// rest of a parent's row, it is the row's tooltip.
class KeyHint : public views::View {
  METADATA_HEADER(KeyHint, views::View)

 public:
  enum class Shown { kNone, kCloses, kStays };

  // `close` is the row's close button, and `update_colors` has the row
  // recolor it.
  KeyHint(tabs::TabHandle tab,
          views::Button* close,
          base::RepeatingClosure update_colors);
  KeyHint(const KeyHint&) = delete;
  KeyHint& operator=(const KeyHint&) = delete;
  ~KeyHint() override;

  Shown shown() const { return shown_; }
  bool in_closing_task() const { return in_closing_task_; }
  // The pointer is on the row, as Chromium's tab view keeps it.
  void SetRowHovered(bool hovered);
  // The color of the close button's ×: the close color while an
  // Option-click on it would close the branch.
  SkColor CloseColor(SkColor color) const;

  // views::View:
  void AddedToWidget() override;
  void RemovedFromWidget() override;
  void OnPaint(gfx::Canvas* canvas) override;
  View* GetTooltipHandlerForPoint(const gfx::Point& point) override;

 private:
  views::Button* CloseButton();
  void OnCloseState();
  // Draws the hint the pointer and the keys call for, and the tooltip.
  void Update();
  void SetFaded(bool faded);

  const tabs::TabHandle tab_;
  // The window the row is in.
  base::WeakPtr<BrowserWindowInterface> window_;
  // The row deletes its close button before this hint.
  views::ViewTracker close_;
  const base::RepeatingClosure update_colors_;
  Shown shown_ = Shown::kNone;
  bool source_ = false;
  // The row's task would close: SetTaskCloseHint.
  bool in_closing_task_ = false;
  base::CallbackListSubscription keys_;
  base::CallbackListSubscription hints_;
  base::CallbackListSubscription tree_;
  base::CallbackListSubscription drags_;
  base::CallbackListSubscription close_state_;
  base::CallbackListSubscription card_;
};

// The close color, for the hint's tint and the ×: red on a light sidebar,
// and a lighter red on a dark one.
SkColor CloseHintColor(const views::View* view);

// The task a close would end, whose row and tab rows take the close color:
// while the pointer is on the × of its row, and while the user is asked
// whether to close it. `asking` says which; either one draws it. `on`
// false clears it if it is still `task`. The hint follows its window, not
// the task's copies in other windows.
void SetTaskCloseHint(bool asking,
                      BrowserWindowInterface* window,
                      const tab_groups::TabGroupId& task,
                      bool on);
bool IsTaskCloseHinted(BrowserWindowInterface* window,
                       const tab_groups::TabGroupId& task);
// Tells `changed` whenever a hint might have changed.
base::CallbackListSubscription ObserveCloseHints(
    base::RepeatingClosure changed);

// Hooks for Chromium's vertical tab row, in tab-tree.patch.
void SetRowHovered(views::View* row, bool hovered);
SkColor CloseButtonColor(const views::View* row, SkColor color);

}  // namespace uw

#endif  // UW_BROWSER_UI_VIEWS_TAB_ORGANIZATION_KEY_HINT_H_
