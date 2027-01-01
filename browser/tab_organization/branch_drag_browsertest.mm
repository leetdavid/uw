// Copyright 2026 The uw Authors
// Use of this source code is governed by a BSD-style license.

#import <AppKit/AppKit.h>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/test/browser_test.h"
#include "ui/base/test/ui_controls.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/test/cocoa_test_event_utils.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/commands.h"
#include "uw/browser/tab_organization/shared_tree.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/workspaces/workspace_window.h"

namespace uw {
namespace {

// Drags tabs in the sidebar with a real mouse. A headless window takes no
// drags, so these need a real one. Run them with `pnpm run window-tests`.
class BranchDragBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  void TearDownOnMainThread() override {
    parent_ = nullptr;
    first_ = nullptr;
    second_ = nullptr;
    other_ = nullptr;
    headless::HeadlessModeBrowserTest::TearDownOnMainThread();
  }

  TabOrganizationController* controller() {
    return TabOrganizationController::From(browser());
  }

  TabStripModel* tabs() { return browser()->tab_strip_model(); }

  // Opens a background tab the way Cmd-clicking a link in `source` does.
  tabs::TabInterface* OpenLinkFrom(tabs::TabInterface* source) {
    NavigateParams params(browser(), GURL("about:blank"),
                          ui::PAGE_TRANSITION_LINK);
    params.disposition = WindowOpenDisposition::NEW_BACKGROUND_TAB;
    params.source_contents = source->GetContents();
    Navigate(&params);
    base::RunLoop().RunUntilIdle();
    return tabs()->GetTabForWebContents(params.navigated_or_inserted_contents);
  }

  // A parent with two children, then another tab, in the Scratchpad.
  void StageBranch() {
    parent_ = tabs()->GetTabAtIndex(0);
    first_ = OpenLinkFrom(parent_);
    second_ = OpenLinkFrom(parent_);
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    other_ = tabs()->GetActiveTab();
    tabs()->ActivateTabAt(0);
    Wait(base::Milliseconds(500));
    ASSERT_EQ(Order(), (std::vector<tabs::TabInterface*>{parent_, first_,
                                                         second_, other_}));
    ASSERT_EQ(controller()->DepthFor(first_), 1);
  }

  // A task holding a parent and its child, so the branch is the whole task,
  // and a Scratchpad tab, selected.
  void StageTask() {
    parent_ = tabs()->GetTabAtIndex(0);
    first_ = OpenLinkFrom(parent_);
    chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
    other_ = tabs()->GetActiveTab();
    task_ = tabs()->AddToNewGroup(
        {tabs()->GetIndexOfTab(parent_), tabs()->GetIndexOfTab(first_)});
    Wait(base::Milliseconds(500));
    ASSERT_EQ(controller()->DepthFor(first_), 1);
    ASSERT_EQ(other_->GetGroup(), std::nullopt);
    ASSERT_EQ(tabs()->GetActiveTab(), other_);
  }

  // Presses on `tab`'s row with `modifiers` held, moves the pointer `dy`
  // down, a little past where a drag starts, and lets go.
  void PressAndNudge(const tabs::TabInterface* tab, int dy, int modifiers) {
    ui_controls::EnableUIControls();
    const gfx::Point from = RowOf(tab)->GetBoundsInScreen().CenterPoint();
    MoveMouse(from);
    PressMouse(ui_controls::DOWN, modifiers);
    for (int step = 1; step <= 4; ++step) {
      MoveMouse(gfx::Point(from.x(), from.y() + dy * step / 4));
      Wait(base::Milliseconds(20));
    }
    PressMouse(ui_controls::UP, modifiers);
    Wait(base::Milliseconds(500));
  }

  std::vector<tabs::TabInterface*> Order() {
    std::vector<tabs::TabInterface*> order;
    for (int i = 0; i < tabs()->count(); ++i) {
      order.push_back(tabs()->GetTabAtIndex(i));
    }
    return order;
  }

  views::View* RowOf(const tabs::TabInterface* tab) {
    return Find(BrowserView::GetBrowserViewForBrowser(browser()), tab);
  }

  static views::View* Find(views::View* view, const tabs::TabInterface* tab) {
    if (auto* row = views::AsViewClass<TabView>(view);
        row && row->GetTabInterface() == tab) {
      return row;
    }
    for (views::View* child : view->children()) {
      if (views::View* row = Find(child, tab)) {
        return row;
      }
    }
    return nullptr;
  }

  // Drags `tab`'s row to just below `onto`'s, holding Option when `alone`.
  void DragBelow(const tabs::TabInterface* tab,
                 const tabs::TabInterface* onto,
                 bool alone) {
    const gfx::Rect target = RowOf(onto)->GetBoundsInScreen();
    Drag(tab, gfx::Point(target.CenterPoint().x(), target.bottom() - 3), alone);
  }

  // Drags `tab`'s row `dx` sideways, where it is.
  void DragSideways(const tabs::TabInterface* tab,
                    int dx,
                    const char* shot = nullptr) {
    const gfx::Point from = RowOf(tab)->GetBoundsInScreen().CenterPoint();
    Drag(tab, gfx::Point(from.x() + dx, from.y()), /*alone=*/false, shot);
  }

  // Drags `tab`'s row to `to`, holding Option when `alone`. Saves a picture
  // of the window named `shot` just before the drop, and presses Escape
  // before letting go when `cancel`.
  void Drag(const tabs::TabInterface* tab,
            const gfx::Point& to,
            bool alone,
            const char* shot = nullptr,
            bool cancel = false) {
    ui_controls::EnableUIControls();
    const gfx::Point from = RowOf(tab)->GetBoundsInScreen().CenterPoint();
    const int modifiers =
        alone ? ui_controls::kAlt : ui_controls::kNoAccelerator;
    MoveMouse(from);
    PressMouse(ui_controls::DOWN, modifiers);
    constexpr int kSteps = 12;
    for (int step = 1; step <= kSteps; ++step) {
      MoveMouse(gfx::Point(from.x() + (to.x() - from.x()) * step / kSteps,
                           from.y() + (to.y() - from.y()) * step / kSteps));
      Wait(base::Milliseconds(20));
    }
    if (shot) {
      Wait(base::Milliseconds(300));
      SaveWindowScreenshot(browser(), shot);
    }
    if (cancel) {
      base::RunLoop pressed;
      ASSERT_TRUE(ui_controls::SendKeyPressNotifyWhenDone(
          browser()->GetWindow()->GetNativeWindow(), ui::VKEY_ESCAPE,
          /*control=*/false, /*shift=*/false, /*alt=*/false,
          /*command=*/false, pressed.QuitClosure()));
      pressed.Run();
      Wait(base::Milliseconds(300));
    }
    PressMouse(ui_controls::UP, modifiers);
    Wait(base::Milliseconds(500));
  }

  static void MoveMouse(const gfx::Point& point) {
    base::RunLoop moved;
    ASSERT_TRUE(ui_controls::SendMouseMoveNotifyWhenDone(point.x(), point.y(),
                                                         moved.QuitClosure()));
    moved.Run();
  }

  static void PressMouse(int state, int modifiers) {
    base::RunLoop done;
    ASSERT_TRUE(ui_controls::SendMouseEventsNotifyWhenDone(
        ui_controls::LEFT, state, done.QuitClosure(), modifiers));
    done.Run();
  }

  static void Wait(base::TimeDelta delay) {
    base::RunLoop wait;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.QuitClosure(), delay);
    wait.Run();
  }

  raw_ptr<tabs::TabInterface> parent_ = nullptr;
  raw_ptr<tabs::TabInterface> first_ = nullptr;
  raw_ptr<tabs::TabInterface> second_ = nullptr;
  raw_ptr<tabs::TabInterface> other_ = nullptr;
  std::optional<tab_groups::TabGroupId> task_;
};

// A row filed into a task while its mouse button is held, as when the
// organizer's answer arrives then, ends its drag at the release. The row left
// the window as it moved, so the release never reached it, and the window
// stayed in a drag for good (T406, found by T404's random runs).
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       ARowFiledUnderAHeldButtonEndsItsDrag) {
  tabs::TabInterface* tab = tabs()->GetTabAtIndex(0);
  Wait(base::Milliseconds(500));
  views::View* row = RowOf(tab);
  ASSERT_TRUE(row);
  base::WeakPtr<views::Widget> widget = row->GetWidget()->GetWeakPtr();
  const gfx::Point on_screen = row->GetBoundsInScreen().CenterPoint();
  gfx::Point at = row->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToWidget(row, &at);
  ui::MouseEvent press(ui::EventType::kMousePressed, at, on_screen,
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON);
  widget->OnMouseEvent(&press);
  ASSERT_TRUE(controller()->dragging());

  // The organizer's answer arrives with the button still down.
  ASSERT_TRUE(controller()->MoveToNewTask(
      {controller()->IdFor(tab).value()}, u"Filed",
      TabOrganizationController::Origin::kOrganizer));
  base::RunLoop().RunUntilIdle();

  ui::MouseEvent release(ui::EventType::kMouseReleased, at, on_screen,
                         ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                         ui::EF_LEFT_MOUSE_BUTTON);
  widget->OnMouseEvent(&release);
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(controller()->dragging());
  EXPECT_TRUE(tab->GetGroup().has_value());
}

// A row whose tab is pinned while its mouse button is held ends its drag once
// the button is up. Chromium makes a pinned tab a new row, so the held row
// and its tab node are gone before anything could look at them, and the
// window stayed in a drag with its tabs locked and refused to close (found
// while looking into T414).
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       ARowPinnedUnderAHeldButtonEndsItsDrag) {
  chrome::AddAndReturnTabAt(browser(), GURL("about:blank"), -1,
                            /*foreground=*/false);
  tabs::TabInterface* tab = tabs()->GetTabAtIndex(0);
  Wait(base::Milliseconds(500));
  views::View* row = RowOf(tab);
  ASSERT_TRUE(row);
  base::WeakPtr<views::Widget> widget = row->GetWidget()->GetWeakPtr();
  const gfx::Point on_screen = row->GetBoundsInScreen().CenterPoint();
  gfx::Point at = row->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToWidget(row, &at);
  ui::MouseEvent press(ui::EventType::kMousePressed, at, on_screen,
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON);
  widget->OnMouseEvent(&press);
  ASSERT_TRUE(controller()->dragging());

  tabs()->SetTabPinned(tabs()->GetIndexOfTab(tab), true);

  ui::MouseEvent release(ui::EventType::kMouseReleased, at, on_screen,
                         ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                         ui::EF_LEFT_MOUSE_BUTTON);
  widget->OnMouseEvent(&release);
  Wait(base::Milliseconds(300));
  EXPECT_FALSE(controller()->dragging());
  EXPECT_TRUE(
      BrowserView::GetBrowserViewForBrowser(browser())->IsTabStripEditable());
  EXPECT_TRUE(tab->IsPinned());
}

// A row whose tab is split while its mouse button is held, from the menu bar,
// ends its drag once the button is up. The split moves the row, so the
// release never reaches it. For a tab that is a whole task, the new pane's tab
// also ends Chromium's drag of the task in a way that did not tell uw, so the
// window stayed in a drag (T414, found by T404's random runs with splits).
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       ARowSplitUnderAHeldButtonEndsItsDrag) {
  for (const bool in_task : {false, true}) {
    tabs::TabInterface* tab = tabs()->GetTabForWebContents(
        chrome::AddAndReturnTabAt(browser(), GURL("about:blank"), -1,
                                  /*foreground=*/true));
    chrome::AddAndReturnTabAt(browser(), GURL("about:blank"), -1,
                              /*foreground=*/false);
    if (in_task) {
      tabs()->AddToNewGroup({tabs()->GetIndexOfTab(tab)});
    }
    Wait(base::Milliseconds(500));
    views::View* row = RowOf(tab);
    ASSERT_TRUE(row);
    base::WeakPtr<views::Widget> widget = row->GetWidget()->GetWeakPtr();
    const gfx::Point on_screen = row->GetBoundsInScreen().CenterPoint();
    gfx::Point at = row->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToWidget(row, &at);
    ui::MouseEvent press(ui::EventType::kMousePressed, at, on_screen,
                         ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                         ui::EF_LEFT_MOUSE_BUTTON);
    widget->OnMouseEvent(&press);
    ASSERT_TRUE(controller()->dragging());

    chrome::ExecuteCommand(browser(), kSplitRight);
    ui::MouseEvent release(ui::EventType::kMouseReleased, at, on_screen,
                           ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                           ui::EF_LEFT_MOUSE_BUTTON);
    if (widget) {
      widget->OnMouseEvent(&release);
    }
    Wait(base::Milliseconds(300));
    EXPECT_FALSE(controller()->dragging()) << "in task " << in_task;
    EXPECT_TRUE(
        BrowserView::GetBrowserViewForBrowser(browser())->IsTabStripEditable())
        << "in task " << in_task;
    EXPECT_TRUE(tab->IsSplit()) << "in task " << in_task;
    if (controller()->dragging()) {
      return;
    }
  }
}

// Sends `row` a press or a release of the left mouse button.
void HoldRow(views::View* row, ui::EventType type) {
  const gfx::Point on_screen = row->GetBoundsInScreen().CenterPoint();
  gfx::Point at = row->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToWidget(row, &at);
  ui::MouseEvent event(type, at, on_screen, ui::EventTimeForNow(),
                       ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON);
  row->GetWidget()->OnMouseEvent(&event);
}

// Whether `window` has a tab for every page of its tree, but for the blank tab
// another window opened with, which only that one lists until it is used.
bool HasEveryPage(Browser* window) {
  TabOrganizationController* organizer =
      TabOrganizationController::From(window);
  return std::ranges::all_of(organizer->tree().pages(), [&](const Page& page) {
    return organizer->TabFor(page.id) ||
           SharedTree::For(WorkspaceWindow::From(window)->workspace())
               ->IsUnusedBlank(page.id, organizer);
  });
}

// A page that closes itself while a row is held stays closed, though another
// window's tabs change before the drop. That window, which had not yet
// followed the close, put the page back in the tree from its own tab, and the
// window that closed it then had no tab for it (T404's real-mouse runs).
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       APageThatClosesWhileARowIsHeldStaysClosed) {
  StageBranch();
  first_ = nullptr;
  second_ = nullptr;
  Browser* second = CreateBrowser(browser()->GetProfile());
  TabStripModel* there = second->tab_strip_model();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return HasEveryPage(second) &&
           there->count() - there->IndexOfFirstNonPinnedTab() >= 4;
  }));
  views::View* row = RowOf(parent_);
  ASSERT_TRUE(row);
  HoldRow(row, ui::EventType::kMousePressed);
  ASSERT_TRUE(controller()->dragging());

  tabs::TabInterface* closing = other_;
  other_ = nullptr;
  const PageId gone = controller()->IdFor(closing).value();
  tabs()->CloseWebContentsAt(tabs()->GetIndexOfTab(closing),
                             TabCloseTypes::CLOSE_NONE);
  there->MoveWebContentsAt(there->count() - 1,
                           there->IndexOfFirstNonPinnedTab(),
                           /*select_after_move=*/false);
  HoldRow(row, ui::EventType::kMouseReleased);

  EXPECT_TRUE(base::test::RunUntil([&] {
    return !controller()->dragging() && !controller()->tree().Find(gone) &&
           HasEveryPage(browser()) && HasEveryPage(second);
  }));
  EXPECT_FALSE(controller()->tree().Find(gone));
}

// A row in a window that hides while its mouse button is held ends its drag
// once the button is up. uw hides a window when another window on its
// workspace shows, and a hidden window forgets the press, so the release never
// reached the row and the window stayed in a drag (T414, seen in T404's
// random runs).
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       ARowInAWindowHiddenUnderAHeldButtonEndsItsDrag) {
  tabs::TabInterface* tab = tabs()->GetTabAtIndex(0);
  Wait(base::Milliseconds(500));
  views::View* row = RowOf(tab);
  ASSERT_TRUE(row);
  base::WeakPtr<views::Widget> widget = row->GetWidget()->GetWeakPtr();
  const gfx::Point on_screen = row->GetBoundsInScreen().CenterPoint();
  gfx::Point at = row->GetLocalBounds().CenterPoint();
  views::View::ConvertPointToWidget(row, &at);
  ui::MouseEvent press(ui::EventType::kMousePressed, at, on_screen,
                       ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                       ui::EF_LEFT_MOUSE_BUTTON);
  widget->OnMouseEvent(&press);
  ASSERT_TRUE(controller()->dragging());

  widget->Hide();
  widget->Show();

  ui::MouseEvent release(ui::EventType::kMouseReleased, at, on_screen,
                         ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON,
                         ui::EF_LEFT_MOUSE_BUTTON);
  widget->OnMouseEvent(&release);
  Wait(base::Milliseconds(300));
  EXPECT_FALSE(controller()->dragging());
  EXPECT_TRUE(
      BrowserView::GetBrowserViewForBrowser(browser())->IsTabStripEditable());
}

// A dragged parent takes its children with it, still nested under it, and
// only the parent stays selected.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ADraggedParentCarriesItsBranch) {
  StageBranch();
  DragBelow(parent_, other_, /*alone=*/false);
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{other_, parent_, first_,
                                                       second_}));
  EXPECT_EQ(controller()->DepthFor(parent_), 0);
  EXPECT_EQ(controller()->DepthFor(first_), 1);
  EXPECT_EQ(controller()->DepthFor(second_), 1);
  EXPECT_EQ(tabs()->selection_model().GetListSelectionModel().size(), 1u);
  EXPECT_EQ(tabs()->GetActiveTab(), parent_);
}

// With Option held, the parent moves alone and its children move up a level.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_AnOptionDragMovesTheParentAlone) {
  StageBranch();
  DragBelow(parent_, other_, /*alone=*/true);
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{first_, second_, other_,
                                                       parent_}));
  EXPECT_EQ(controller()->DepthFor(first_), 0);
  EXPECT_EQ(controller()->DepthFor(second_), 0);
}

// A collapsed branch moves whole, hidden children included, and stays
// collapsed.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ACollapsedBranchMovesWhole) {
  StageBranch();
  const std::optional<PageId> id = controller()->IdFor(parent_);
  ASSERT_TRUE(id);
  ASSERT_TRUE(controller()->CollapsesBranches({*id}));
  controller()->ToggleBranches({*id});
  Wait(base::Milliseconds(500));
  ASSERT_TRUE(controller()->IsCollapsed(*id));

  DragBelow(parent_, other_, /*alone=*/false);
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{other_, parent_, first_,
                                                       second_}));
  EXPECT_EQ(controller()->DepthFor(first_), 1);
  EXPECT_TRUE(controller()->IsCollapsed(*id));
}

// Moving the pointer left takes a tab out of its branch where it is, and
// moving it right nests a tab under the one above.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_MovingADragSidewaysChangesTheDepth) {
  StageBranch();
  DragSideways(second_, -24, "sideways-drag-left");
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{parent_, first_, second_,
                                                       other_}));
  EXPECT_EQ(controller()->DepthFor(first_), 1);
  EXPECT_EQ(controller()->DepthFor(second_), 0);

  DragSideways(other_, 24, "sideways-drag-right");
  EXPECT_EQ(controller()->DepthFor(other_), 1);
  EXPECT_TRUE(controller()->IsHeld(*controller()->IdFor(other_)));
}

// A child dragged straight down past another tab lands at that tab's level,
// not under it.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_AStraightDragDoesNotNestUnderATabItPasses) {
  StageBranch();
  DragBelow(first_, other_, /*alone=*/false);
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{parent_, second_, other_,
                                                       first_}));
  EXPECT_EQ(controller()->DepthFor(first_), 0);
}

// A dragged tab slides to its new depth instead of jumping there.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ADraggedTabSlidesToItsNewDepth) {
  StageBranch();
  ui_controls::EnableUIControls();
  const views::View* row = RowOf(second_);
  const gfx::Point from = row->GetBoundsInScreen().CenterPoint();
  const int start = row->bounds().x();
  MoveMouse(from);
  PressMouse(ui_controls::DOWN, ui_controls::kNoAccelerator);
  MoveMouse(gfx::Point(from.x(), from.y() + 10));
  Wait(base::Milliseconds(100));
  MoveMouse(gfx::Point(from.x() - 24, from.y() + 10));
  std::vector<int> xs;
  for (int frame = 0; frame < 20; ++frame) {
    Wait(base::Milliseconds(16));
    xs.push_back(row->bounds().x());
  }
  PressMouse(ui_controls::UP, ui_controls::kNoAccelerator);
  Wait(base::Milliseconds(500));
  EXPECT_EQ(xs.back(), start - kIndentPerLevel);
  EXPECT_TRUE(std::ranges::any_of(
      xs, [&](int x) { return x < start && x > start - kIndentPerLevel; }));
  EXPECT_EQ(controller()->DepthFor(second_), 0);
}

// Escape during a sideways drag puts the tab back where it was, depth
// included.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_EscapePutsADraggedTabBack) {
  StageBranch();
  const gfx::Point from = RowOf(second_)->GetBoundsInScreen().CenterPoint();
  Drag(second_, gfx::Point(from.x() - 24, from.y()), /*alone=*/false,
       "sideways-drag-before-escape", /*cancel=*/true);
  Wait(base::Milliseconds(300));
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{parent_, first_, second_,
                                                       other_}));
  EXPECT_EQ(controller()->DepthFor(second_), 1);
}

// A drag that pulls a tab out of its branch past the window's left edge
// keeps the tab in this window.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_DraggingPastTheLeftEdgeKeepsTheTab) {
  StageBranch();
  views::Widget* widget =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();
  gfx::Rect bounds = widget->GetWindowBoundsInScreen();
  bounds.set_x(160);
  widget->SetBounds(bounds);
  Wait(base::Milliseconds(500));
  const int edge = widget->GetWindowBoundsInScreen().x();
  const gfx::Point from = RowOf(second_)->GetBoundsInScreen().CenterPoint();
  Drag(second_, gfx::Point(edge - 40, from.y()), /*alone=*/false,
       "sideways-drag-past-the-edge");
  EXPECT_EQ(Order(), (std::vector<tabs::TabInterface*>{parent_, first_, second_,
                                                       other_}));
  EXPECT_EQ(controller()->DepthFor(second_), 0);
}

// A parent whose branch is its whole task drags within the task. Moving the
// branch moves every tab of the task, which Chromium takes as moving the task
// itself, so the task must not also be where the tabs go.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ABranchThatFillsItsTaskDragsWithinIt) {
  StageTask();
  PressAndNudge(parent_, 8, ui_controls::kNoAccelerator);
  EXPECT_EQ(parent_->GetGroup(), task_);
  EXPECT_EQ(first_->GetGroup(), task_);
  EXPECT_EQ(controller()->DepthFor(first_), 1);
}

// A Cmd-click that turns into a small drag, on a branch that fills its task,
// keeps the task.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ACmdClickDragOnABranchThatFillsItsTask) {
  StageTask();
  PressAndNudge(parent_, 8, ui_controls::kCommand);
  EXPECT_EQ(parent_->GetGroup(), task_);
  EXPECT_EQ(first_->GetGroup(), task_);
  EXPECT_EQ(controller()->DepthFor(first_), 1);
  EXPECT_EQ(tabs()->count(), 3);
}

// The same with a task of one tab, which the Cmd-click selects whole.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ACmdClickDragIntoATaskOfOneTab) {
  parent_ = tabs()->GetTabAtIndex(0);
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  other_ = tabs()->GetActiveTab();
  task_ = tabs()->AddToNewGroup({tabs()->GetIndexOfTab(parent_)});
  Wait(base::Milliseconds(500));
  ASSERT_EQ(tabs()->GetActiveTab(), other_);
  PressAndNudge(parent_, 8, ui_controls::kCommand);
  EXPECT_EQ(parent_->GetGroup(), task_);
  EXPECT_EQ(tabs()->count(), 2);
}

// A parent whose branch fills its task drags the task, as Chromium drags a
// task whose tabs are all selected. Dragged as loose tabs, a quick drag out of
// the task left them in it while the Scratchpad took the drag, and the drag's
// start animation crashed uw (Sentry UW-6). Rich animations are on, as on the
// user's desktop, since the crash needs them. Tasks stay above the
// Scratchpad, so the task lands back where it was.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       MANUAL_ABranchThatFillsItsTaskDragsItsTask) {
  const auto animated = gfx::AnimationTestApi::SetRichAnimationRenderMode(
      gfx::Animation::RichAnimationRenderMode::FORCE_ENABLED);
  StageTask();
  DragBelow(parent_, other_, /*alone=*/false);
  EXPECT_EQ(Order(),
            (std::vector<tabs::TabInterface*>{parent_, first_, other_}));
  EXPECT_EQ(parent_->GetGroup(), task_);
  EXPECT_EQ(first_->GetGroup(), task_);
  EXPECT_EQ(controller()->DepthFor(first_), 1);
}

// Any key ends a tab drag, Cmd included. Pressed before the pointer has moved
// far enough to start the drag, it ends one that has no rows of its own yet,
// and a pressed tab that joined a task meanwhile must not crash uw (Sentry
// UW-3). The press goes straight to the row, so this runs headless.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       CmdBeforeADragStartsIsSafeAfterTheTabJoinedATask) {
  chrome::NewTab(browser(), NewTabTypes::kNewTabCommand);
  other_ = tabs()->GetActiveTab();
  Wait(base::Milliseconds(500));
  views::View* row = RowOf(other_);
  ASSERT_TRUE(row);
  const gfx::Point at = row->GetLocalBounds().CenterPoint();
  const gfx::Point on_screen = row->GetBoundsInScreen().CenterPoint();
  row->OnMousePressed(ui::MouseEvent(
      ui::EventType::kMousePressed, at, on_screen, ui::EventTimeForNow(),
      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON));

  task_ = tabs()->AddToNewGroup({tabs()->GetIndexOfTab(other_)});
  NSWindow* window =
      browser()->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  [NSApp sendEvent:cocoa_test_event_utils::SynthesizeKeyEvent(
                       window, /*keyDown=*/true, ui::VKEY_COMMAND,
                       NSEventModifierFlagCommand)];
  row->OnMouseReleased(ui::MouseEvent(
      ui::EventType::kMouseReleased, at, on_screen, ui::EventTimeForNow(),
      ui::EF_LEFT_MOUSE_BUTTON, ui::EF_LEFT_MOUSE_BUTTON));
  Wait(base::Milliseconds(300));
  EXPECT_EQ(other_->GetGroup(), task_);
  EXPECT_EQ(tabs()->GetActiveTab(), other_);
}

// Runs a loop and ends it from a task that then posts `then`, as a key
// pressed during a drag out of the window ends the drag's own loop.
void RunALoopEndedByATask(base::OnceClosure then) {
  base::RunLoop loop;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::RunLoop* loop, base::OnceClosure then) {
            loop->Quit();
            base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE, std::move(then));
          },
          &loop, std::move(then)));
  loop.Run();
}

// A drag out of the window runs its loop from a mouse event. When a task ends
// it, the loop below must run what was posted meanwhile without waiting for
// another event: in the VM, where none comes, a drag stopped there for good
// (T421). Since no task runs then, a failure is a timeout.
IN_PROC_BROWSER_TEST_F(BranchDragBrowserTest,
                       ALoopEndedByATaskLeavesNoTaskWaiting) {
  constexpr short kStartsALoop = 21;
  base::RunLoop below;
  base::RunLoop* below_loop = &below;
  id monitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskApplicationDefined
                                   handler:^NSEvent*(NSEvent* event) {
                                     if (event.subtype != kStartsALoop) {
                                       return event;
                                     }
                                     RunALoopEndedByATask(
                                         below_loop->QuitClosure());
                                     return nil;
                                   }];
  [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                      location:NSZeroPoint
                                 modifierFlags:0
                                     timestamp:0
                                  windowNumber:0
                                       context:nil
                                       subtype:kStartsALoop
                                         data1:0
                                         data2:0]
           atStart:NO];
  below.Run();
  [NSEvent removeMonitor:monitor];
}

}  // namespace
}  // namespace uw
