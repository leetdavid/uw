// Copyright 2026 The uw Authors. All rights reserved.

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/environment.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/threading/thread_restrictions.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_service_test_helper.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/existing_base_sub_menu_model.h"
#include "chrome/browser/ui/tabs/split_tab_menu_model.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/contents_container_view.h"
#include "chrome/browser/ui/views/frame/contents_web_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_resize_area.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view_mini_toolbar.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_id.h"
#include "components/sessions/core/session_types.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_delegate.h"
#include "url/gurl.h"
#include "uw/browser/agent/chat_tab.h"
#include "uw/browser/tab_organization/ai_connection.h"
#include "uw/browser/tab_organization/commands.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/browser/tab_organization/shared_tree.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/terminal/terminal_tab.h"
#include "uw/browser/ui/views/command_bar/command_bar.h"
#include "uw/browser/ui/views/split_view/split_commands.h"
#include "uw/components/split_view/split_layout.h"

namespace uw {
namespace {

// Gives `pane` focus when the tab strip reports that a tab's page was
// replaced, as a pane can take focus during that report.
class FocusOnReplace : public TabStripModelObserver {
 public:
  FocusOnReplace(TabStripModel* tabs, views::View* pane) : pane_(pane) {
    tabs->AddObserver(this);
  }

  void OnTabStripModelChanged(TabStripModel*,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange&) override {
    if (change.type() == TabStripModelChange::kReplaced) {
      pane_->RequestFocus();
    }
  }

 private:
  raw_ptr<views::View> pane_;
};

class SplitViewBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    HeadlessModeBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(embedded_test_server()->Start());
    // A new pane shows the new tab page, as Cmd+T's tab does with the command
    // bar off.
    browser()->GetProfile()->GetPrefs()->SetBoolean(kCommandBarEnabledPref,
                                                    false);
    // Room for three panes of at least 200px across.
    browser()->GetWindow()->SetBounds(gfx::Rect(0, 0, 1400, 900));
  }

  TabStripModel* tabs() { return browser()->tab_strip_model(); }

  GURL Page(int number) {
    return embedded_test_server()->GetURL(
        "/title" + base::NumberToString(number) + ".html");
  }

  GURL Other() { return embedded_test_server()->GetURL("/simple.html"); }

  // Opens Other() in a tab of its own, in the background, after the split.
  tabs::TabInterface* OpenOther() {
    EXPECT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), Other(), WindowOpenDisposition::NEW_BACKGROUND_TAB,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
    for (int i = 0; i < tabs()->count(); ++i) {
      if (tabs()->GetWebContentsAt(i)->GetVisibleURL() == Other()) {
        return tabs()->GetTabAtIndex(i);
      }
    }
    return nullptr;
  }

  // Shows `page` in `tab` and waits for it.
  void Show(tabs::TabInterface* tab, int page) {
    ASSERT_TRUE(content::NavigateToURL(tab->GetContents(), Page(page)));
  }

  void Run(int command) { chrome::ExecuteCommand(browser(), command); }

  std::vector<tabs::TabInterface*> SplitOf(tabs::TabInterface* tab) {
    return tab->GetSplit() ? tabs()->GetSplitData(*tab->GetSplit())->ListTabs()
                           : std::vector<tabs::TabInterface*>();
  }

  std::string LayoutOf(tabs::TabInterface* tab) {
    return tab->GetSplit() ? tabs()
                                 ->GetSplitData(*tab->GetSplit())
                                 ->visual_data()
                                 ->panes()
                                 .ToString()
                           : std::string();
  }

  // Where the page area shows `tab`, once it is laid out.
  gfx::Rect PaneOf(tabs::TabInterface* tab) {
    BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
    view->GetWidget()->LayoutRootViewIfNecessary();
    ContentsContainerView* pane =
        view->multi_contents_view()->GetContentsContainerViewFor(
            tab->GetContents());
    return pane && pane->GetVisible() ? pane->GetBoundsInScreen() : gfx::Rect();
  }

  // What the last session saved: each window's tabs, marked "s" when in a
  // split, and each split's panes.
  std::string Saved() {
    std::vector<std::unique_ptr<sessions::SessionWindow>> windows;
    SessionID active = SessionID::InvalidValue();
    std::string platform_session_id;
    std::set<SessionID> discarded;
    base::ScopedAllowBlockingForTesting allow_blocking;
    SessionServiceTestHelper(browser()->GetProfile())
        .ReadWindows(&windows, &active, &platform_session_id, &discarded);
    std::string text;
    for (const auto& window : windows) {
      text += "window: selected " +
              base::NumberToString(window->selected_tab_index);
      for (const auto& tab : window->tabs) {
        text += tab->split_id ? " s" : " -";
      }
      for (const auto& split : window->split_tabs) {
        text += " " + split->split_visual_data_.panes().ToString();
      }
      text += "\n";
    }
    return text;
  }

  // Every window's tabs, marked "s" when in a split, the selected one "*".
  static std::string Shown() {
    std::string text;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      TabStripModel* model = window->GetTabStripModel();
      text += "window:";
      for (int i = 0; i < model->count(); ++i) {
        tabs::TabInterface* tab = model->GetTabAtIndex(i);
        text +=
            base::StrCat({" ", tab->GetContents()->GetVisibleURL().path()}) +
            (tab->IsSplit() ? "s" : "") +
            (i == model->active_index() ? "*" : "");
      }
      text += "\n";
    }
    return text;
  }

  // The page area's dividers in use.
  std::vector<MultiContentsResizeArea*> Dividers() {
    std::vector<MultiContentsResizeArea*> found;
    for (views::View* view : BrowserView::GetBrowserViewForBrowser(browser())
                                 ->multi_contents_view()
                                 ->children()) {
      if (auto* divider = views::AsViewClass<MultiContentsResizeArea>(view);
          divider && divider->GetVisible()) {
        found.push_back(divider);
      }
    }
    return found;
  }

  static bool ShowsTheNewTabPage(tabs::TabInterface* tab) {
    const std::string_view host = tab->GetContents()->GetVisibleURL().host();
    return host == chrome::kChromeUINewTabHost ||
           host == chrome::kChromeUINewTabPageHost;
  }

  // A page on the left, beside a page on top of another: Cmd+D, then
  // Cmd+Shift+D, each new pane showing a page of its own.
  std::vector<tabs::TabInterface*> ThreePanes() {
    tabs::TabInterface* left = tabs()->GetActiveTab();
    Show(left, 1);
    Run(kSplitRight);
    tabs::TabInterface* top = tabs()->GetActiveTab();
    Show(top, 2);
    Run(kSplitDown);
    tabs::TabInterface* bottom = tabs()->GetActiveTab();
    Show(bottom, 3);
    return {left, top, bottom};
  }
};

// Cmd+D cuts the selected pane in two side by side, and the new tab on the
// right shows what Cmd+T gives. Cmd+Shift+D then cuts that pane in two, one
// above the other.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, CmdDThenCmdShiftDCutThePane) {
  ui::Accelerator key;
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->GetAccelerator(kSplitRight, &key));
  ui::Accelerator down;
  ASSERT_TRUE(view->GetAccelerator(kSplitDown, &down));
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_D, ui::EF_COMMAND_DOWN));
  EXPECT_EQ(down, ui::Accelerator(ui::VKEY_D,
                                  ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN));
#else
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_D, ui::EF_CONTROL_DOWN));
#endif

  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  Run(kSplitRight);
  tabs::TabInterface* top = tabs()->GetActiveTab();
  ASSERT_NE(top, left);
  EXPECT_TRUE(ShowsTheNewTabPage(top));
  EXPECT_EQ(SplitOf(left), (std::vector{left, top}));
  EXPECT_EQ(LayoutOf(left), "r(0.5,0,1)");

  Run(kSplitDown);
  tabs::TabInterface* bottom = tabs()->GetActiveTab();
  EXPECT_TRUE(ShowsTheNewTabPage(bottom));
  EXPECT_EQ(SplitOf(left), (std::vector{left, top, bottom}));
  EXPECT_EQ(LayoutOf(left), "r(0.5,0,d(0.5,1,2))");
  EXPECT_TRUE(base::test::RunUntil([&] {
    const gfx::Rect l = PaneOf(left);
    const gfx::Rect t = PaneOf(top);
    const gfx::Rect b = PaneOf(bottom);
    return !l.IsEmpty() && !t.IsEmpty() && !b.IsEmpty() && t.x() > l.right() &&
           b.x() == t.x() && b.y() > t.bottom() && t.y() == l.y() &&
           b.bottom() == l.bottom();
  }));
}

// With the command bar on, it opens over the new pane.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, TheCommandBarOpensOverTheNewPane) {
  browser()->GetProfile()->GetPrefs()->SetBoolean(kCommandBarEnabledPref, true);
  Show(tabs()->GetActiveTab(), 1);
  Run(kSplitRight);
  CommandBar* bar = CommandBar::From(browser());
  ASSERT_TRUE(bar->IsShowing());
  const gfx::Rect pane = PaneOf(tabs()->GetActiveTab());
  // The panel may be moved to fit the screen, so its anchor is what tells.
  const gfx::Rect anchor = views::Widget::GetTopLevelWidgetForNativeView(
                               bar->page()->GetNativeView())
                               ->widget_delegate()
                               ->AsBubbleDialogDelegate()
                               ->GetAnchorRect();
  EXPECT_NEAR(anchor.CenterPoint().x(), pane.CenterPoint().x(), 2);
  EXPECT_GT(anchor.y(), pane.y());
}

// Each cut has a divider, and dragging one resizes only the panes it
// divides.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, EachDividerResizesItsOwnPanes) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !PaneOf(panes[2]).IsEmpty() && Dividers().size() == 2u; }));
  const int left_width = PaneOf(panes[0]).width();
  ASSERT_EQ(PaneOf(panes[1]).height(), PaneOf(panes[2]).height());
  // The divider between the right column's panes lies across it.
  MultiContentsResizeArea* across = nullptr;
  for (MultiContentsResizeArea* divider : Dividers()) {
    if (divider->width() > divider->height()) {
      across = divider;
    }
  }
  ASSERT_TRUE(across);

  // A drag reports how far it has gone, then lets go.
  across->OnResize(30, /*done_resizing=*/false);
  across->OnResize(60, /*done_resizing=*/true);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return PaneOf(panes[1]).height() >= PaneOf(panes[2]).height() + 100;
  }));
  EXPECT_EQ(PaneOf(panes[0]).width(), left_width);
  EXPECT_NE(LayoutOf(panes[0]), "r(0.5,0,d(0.5,1,2))");
  SaveWindowScreenshot(browser(), "split-view-three-panes");
}

// From a terminal, the new pane is a terminal in the same folder. From a chat
// it is what Cmd+T gives.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, ATerminalSplitsIntoTheSameFolder) {
  // The terminal's shell reads none of the user's startup files, which can
  // change its folder.
  base::Environment::Create()->SetVar("ZDOTDIR", "/var/empty");
  base::ScopedAllowBlockingForTesting allow_blocking;
  base::ScopedTempDir folder;
  ASSERT_TRUE(folder.CreateUniqueTempDir());
  OpenTerminalTabIn(browser(), folder.GetPath());
  tabs::TabInterface* terminal = tabs()->GetActiveTab();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !TerminalFolder(terminal->GetContents()).empty(); }));
  const base::FilePath shell_folder = TerminalFolder(terminal->GetContents());
  EXPECT_EQ(shell_folder.BaseName(), folder.GetPath().BaseName());

  Run(kSplitRight);
  tabs::TabInterface* pane = tabs()->GetActiveTab();
  ASSERT_NE(pane, terminal);
  EXPECT_EQ(SplitOf(terminal), (std::vector{terminal, pane}));
  EXPECT_TRUE(IsTerminalUrl(pane->GetContents()->GetVisibleURL()));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return TerminalFolder(pane->GetContents()) == shell_folder; }));

  OpenChatTab(browser());
  tabs::TabInterface* chat = tabs()->GetActiveTab();
  ASSERT_TRUE(content::WaitForLoadStop(chat->GetContents()));
  Run(kSplitRight);
  EXPECT_NE(tabs()->GetActiveTab(), chat);
  EXPECT_TRUE(ShowsTheNewTabPage(tabs()->GetActiveTab()));
  EXPECT_TRUE(chat->IsSplit());
}

// A split that would leave a pane narrower or shorter than 200px does
// nothing.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, NoPaneGetsSmallerThan200px) {
  browser()->GetWindow()->SetBounds(gfx::Rect(0, 0, 1000, 440));
  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  ASSERT_TRUE(CanRunSplitCommand(left, kSplitRight));
  Run(kSplitRight);
  tabs::TabInterface* right = tabs()->GetActiveTab();
  ASSERT_TRUE(base::test::RunUntil([&] { return !PaneOf(right).IsEmpty(); }));
  const gfx::Rect pane = PaneOf(right);
  ASSERT_GE(pane.width(), kMinPaneSize);
  ASSERT_LT(pane.width() / 2, kMinPaneSize);
  ASSERT_LT(pane.height() / 2, kMinPaneSize);

  const int count = tabs()->count();
  EXPECT_FALSE(CanRunSplitCommand(right, kSplitRight));
  EXPECT_FALSE(CanRunSplitCommand(right, kSplitDown));
  Run(kSplitRight);
  Run(kSplitDown);
  EXPECT_EQ(tabs()->count(), count);
  EXPECT_EQ(LayoutOf(left), "r(0.5,0,1)");
}

// Maximize Pane and its key make the selected pane fill the page area and
// hide the others, and the menus then read Restore Panes. Ctrl+Tab to another
// pane brings the layout back, with that pane selected.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, AMaximizedPaneFillsThePageArea) {
  ui::Accelerator key;
  ASSERT_TRUE(BrowserView::GetBrowserViewForBrowser(browser())->GetAccelerator(
      kMaximizePane, &key));
#if BUILDFLAG(IS_MAC)
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_RETURN,
                                 ui::EF_COMMAND_DOWN | ui::EF_SHIFT_DOWN));
#else
  EXPECT_EQ(key, ui::Accelerator(ui::VKEY_RETURN,
                                 ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN));
#endif
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !PaneOf(panes[2]).IsEmpty() && Dividers().size() == 2u; }));
  const gfx::Rect area = gfx::UnionRects(
      PaneOf(panes[0]), gfx::UnionRects(PaneOf(panes[1]), PaneOf(panes[2])));
  EXPECT_EQ(MaximizePaneTitle(panes[2]), IDS_UW_MAXIMIZE_PANE_MAC);

  Run(kMaximizePane);
  EXPECT_TRUE(IsMaximized(panes[2]));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return PaneOf(panes[2]) == area && PaneOf(panes[0]).IsEmpty() &&
           PaneOf(panes[1]).IsEmpty() && Dividers().empty();
  }));
  EXPECT_EQ(MaximizePaneTitle(panes[2]), IDS_UW_RESTORE_PANES_MAC);
  ui::SimpleMenuModel menu(nullptr);
  menu.AddItem(TabStripModel::CommandAddToSplit, std::u16string());
  AddSplitCommands(&menu, panes[2]);
  EXPECT_EQ(menu.GetLabelAt(*menu.GetIndexOfCommandId(kMaximizePane)),
            u"Restore Panes");
  SaveWindowScreenshot(browser(), "split-view-maximized");

  Run(IDC_SELECT_PREVIOUS_TAB);
  EXPECT_EQ(tabs()->GetActiveTab(), panes[1]);
  EXPECT_FALSE(IsMaximized(panes[2]));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !PaneOf(panes[0]).IsEmpty() && !PaneOf(panes[2]).IsEmpty() &&
           PaneOf(panes[1]).width() < area.width() && Dividers().size() == 2u;
  }));
}

// Leaving the split and coming back shows the pane still maximized. Split
// Right then brings the layout back before it cuts the pane.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, AMaximizedPaneStaysWhileAway) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  tabs::TabInterface* other = OpenOther();
  ASSERT_TRUE(other);
  Run(kMaximizePane);
  ASSERT_TRUE(IsMaximized(panes[2]));

  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(other));
  ASSERT_TRUE(base::test::RunUntil([&] { return !PaneOf(other).IsEmpty(); }));
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(panes[2]));
  EXPECT_TRUE(IsMaximized(panes[2]));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !PaneOf(panes[2]).IsEmpty() && PaneOf(panes[0]).IsEmpty();
  }));

  Run(kSplitRight);
  EXPECT_FALSE(IsMaximized(panes[2]));
  EXPECT_EQ(SplitOf(panes[0]).size(), 4u);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return !PaneOf(panes[0]).IsEmpty() && !PaneOf(panes[1]).IsEmpty() &&
           Dividers().size() == 3u;
  }));
}

// The button on a pane's tag selects the pane and maximizes it. On the
// maximized pane the tag has a button to restore the panes instead.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, TheTagMaximizesItsPane) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  MultiContentsView* page_area =
      BrowserView::GetBrowserViewForBrowser(browser())->multi_contents_view();
  MultiContentsViewMiniToolbar* tag =
      page_area->GetContentsContainerViewFor(panes[0]->GetContents())
          ->mini_toolbar();
  ASSERT_TRUE(tag->maximize_button_for_testing()->GetVisible());
  ASSERT_FALSE(tag->restore_button_for_testing()->GetVisible());
  const ui::MouseEvent click(ui::EventType::kMousePressed, gfx::Point(),
                             gfx::Point(), base::TimeTicks::Now(), 0, 0);

  views::test::ButtonTestApi(tag->maximize_button_for_testing())
      .NotifyClick(click);
  EXPECT_EQ(tabs()->GetActiveTab(), panes[0]);
  EXPECT_TRUE(IsMaximized(panes[0]));
  EXPECT_FALSE(tag->maximize_button_for_testing()->GetVisible());
  EXPECT_TRUE(tag->restore_button_for_testing()->GetVisible());
  EXPECT_TRUE(base::test::RunUntil([&] { return PaneOf(panes[1]).IsEmpty(); }));

  views::test::ButtonTestApi(tag->restore_button_for_testing())
      .NotifyClick(click);
  EXPECT_FALSE(IsMaximized(panes[0]));
  EXPECT_TRUE(tag->maximize_button_for_testing()->GetVisible());
  EXPECT_TRUE(
      base::test::RunUntil([&] { return !PaneOf(panes[1]).IsEmpty(); }));
}

// Ctrl+Tab steps through the panes in reading order, then leaves the split.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, CtrlTabStepsThroughThePanes) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  tabs::TabInterface* after = OpenOther();
  ASSERT_TRUE(after);
  ASSERT_EQ(tabs()->GetIndexOfTab(after), 3);
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(panes[0]));

  for (tabs::TabInterface* next : {panes[1], panes[2], after}) {
    Run(IDC_SELECT_NEXT_TAB);
    EXPECT_EQ(tabs()->GetActiveTab(), next);
  }
  Run(IDC_SELECT_PREVIOUS_TAB);
  EXPECT_EQ(tabs()->GetActiveTab(), panes[2]);
}

// Cmd+W closes the selected pane, and its neighbor takes its space. Move Out
// of Split View keeps the tab open just below the split. Separate Panes ends
// the split and leaves its tabs in reading order.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, ClosingAndEndingASplit) {
  std::vector<tabs::TabInterface*> panes = ThreePanes();
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(panes[1]));
  Run(IDC_CLOSE_TAB);
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs()->count() == 2; }));
  EXPECT_EQ(SplitOf(panes[0]), (std::vector{panes[0], panes[2]}));
  EXPECT_EQ(LayoutOf(panes[0]), "r(0.5,0,1)");
  EXPECT_EQ(tabs()->GetActiveTab(), panes[2]);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return PaneOf(panes[2]).height() == PaneOf(panes[0]).height(); }));

  Run(kSplitDown);
  tabs::TabInterface* added = tabs()->GetActiveTab();
  Show(added, 2);
  ASSERT_EQ(SplitOf(panes[0]), (std::vector{panes[0], panes[2], added}));
  RunSplitCommand(panes[2], kMoveOutOfSplit);
  EXPECT_FALSE(panes[2]->IsSplit());
  EXPECT_EQ(SplitOf(panes[0]), (std::vector{panes[0], added}));
  EXPECT_EQ(tabs()->GetIndexOfTab(panes[2]), tabs()->GetIndexOfTab(added) + 1);

  RunSplitCommand(panes[2], kSplitDown);
  tabs::TabInterface* last = tabs()->GetActiveTab();
  Show(last, 3);
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(panes[0]));
  RunSplitCommand(panes[0], kSplitDown);
  ASSERT_EQ(SplitOf(panes[0]).size(), 3u);
  const std::vector<tabs::TabInterface*> order = SplitOf(panes[0]);
  Run(kSeparatePanes);
  for (size_t i = 0; i < order.size(); ++i) {
    EXPECT_FALSE(order[i]->IsSplit());
    EXPECT_EQ(tabs()->GetTabAtIndex(static_cast<int>(i)), order[i]);
  }
  EXPECT_FALSE(CanRunSplitCommand(panes[0], kSeparatePanes));
}

// The split button's menu on the toolbar has no Reverse, Show stacked, or
// Close left or right view for a split of more than two: only Separate
// Views, and Chromium's Send Feedback.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, ALargerSplitsMenuOnlySeparates) {
  ThreePanes();
  SplitTabMenuModel menu(tabs(), SplitTabMenuModel::MenuSource::kToolbarButton,
                         std::nullopt);
  using Command = SplitTabMenuModel::CommandId;
  std::vector<Command> commands;
  for (size_t i = 0; i < menu.GetItemCount(); ++i) {
    if (menu.GetTypeAt(i) == ui::MenuModel::TYPE_COMMAND) {
      commands.push_back(static_cast<Command>(
          menu.GetCommandIdAt(i) -
          ExistingBaseSubMenuModel::kMinSplitTabMenuModelCommandId));
    }
  }
  ASSERT_FALSE(commands.empty());
  EXPECT_EQ(commands.front(), Command::kExitSplit);
  for (Command command : commands) {
    EXPECT_TRUE(command == Command::kExitSplit ||
                command == Command::kSendFeedback)
        << static_cast<int>(command);
  }
}

// Reopen Closed Split View brings back the whole layout, and the pane that
// had focus.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, ReopeningAClosedSplitView) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  const split_tabs::SplitTabId split = *panes[0]->GetSplit();
  tabs()->UpdateSplitCutRatio(split, 0, 0.3);
  tabs()->UpdateSplitCutRatio(split, 1, 0.7);
  ASSERT_EQ(LayoutOf(panes[0]), "r(0.3,0,d(0.7,1,2))");
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(panes[1]));
  ASSERT_TRUE(OpenOther());

  // Close Tab on a tab in the split, which is selected, closes the split.
  tabs()->ExecuteContextMenuCommand(tabs()->GetIndexOfTab(panes[1]),
                                    TabStripModel::CommandCloseTab);
  ASSERT_TRUE(base::test::RunUntil([&] { return tabs()->count() == 1; }));

  chrome::RestoreTab(browser());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs()->count() == 4 && tabs()->GetActiveTab()->IsSplit();
  }));
  tabs::TabInterface* focused = tabs()->GetActiveTab();
  EXPECT_EQ(LayoutOf(focused), "r(0.3,0,d(0.7,1,2))");
  EXPECT_EQ(focused->GetContents()->GetVisibleURL(), Page(2));
  const std::vector<tabs::TabInterface*> restored = SplitOf(focused);
  ASSERT_EQ(restored.size(), 3u);
  EXPECT_EQ(restored[0]->GetContents()->GetVisibleURL(), Page(1));
  EXPECT_EQ(restored[2]->GetContents()->GetVisibleURL(), Page(3));
}

IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       PRE_TheLayoutComesBackAfterARestart) {
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  const split_tabs::SplitTabId split = *panes[0]->GetSplit();
  tabs()->UpdateSplitCutRatio(split, 0, 0.3);
  tabs()->UpdateSplitCutRatio(split, 1, 0.7);
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(panes[1]));
  ASSERT_EQ(LayoutOf(panes[0]), "r(0.3,0,d(0.7,1,2))");
  // Lets the session take the tabs' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

// Duplicate on a pane of a split of three duplicates every pane into a split
// of its own with the same layout. Chromium's Duplicate knew only pairs, and
// a split of three crashed uw (T417).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       DuplicateCopiesEveryPaneOfASplitOfThree) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  const std::string layout = LayoutOf(panes[0]);
  const int count = tabs()->count();
  tabs()->ExecuteContextMenuCommand(tabs()->GetIndexOfTab(panes[1]),
                                    TabStripModel::CommandDuplicate);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return tabs()->count() == count + 3; }));
  tabs::TabInterface* copy = tabs()->GetActiveTab();
  ASSERT_TRUE(copy->IsSplit());
  EXPECT_NE(copy->GetSplit(), panes[0]->GetSplit());
  EXPECT_EQ(SplitOf(copy).size(), 3u);
  EXPECT_EQ(LayoutOf(copy), layout);
  EXPECT_EQ(SplitOf(panes[0]), panes);
}

// A split that is all of its task moves to another window whole. Detaching it
// left its task empty while Chromium checked the tab strip, and crashed uw
// (T417).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       ASplitThatIsAWholeTaskMovesToAnotherWindow) {
  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  Run(kSplitRight);
  tabs::TabInterface* right = tabs()->GetActiveTab();
  Show(right, 2);
  OpenOther();
  TabOrganizationController* organizer =
      TabOrganizationController::From(browser());
  ASSERT_TRUE(organizer->MoveToNewTask(
      {organizer->IdFor(left).value(), organizer->IdFor(right).value()},
      u"Plan"));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(left->IsSplit());
  ASSERT_TRUE(left->GetGroup());
  ASSERT_EQ(tabs()
                ->group_model()
                ->GetTabGroup(*left->GetGroup())
                ->ListTabs()
                .length(),
            2u);
  Browser* second = CreateBrowser(browser()->GetProfile());
  base::RunLoop().RunUntilIdle();

  // As the tab menu does for the pane it was opened on; Chromium takes the
  // other pane along.
  chrome::MoveTabsToExistingWindow(browser(), second,
                                   {tabs()->GetIndexOfTab(left)});
  ASSERT_TRUE(base::test::RunUntil([&] {
    return second->tab_strip_model()->GetIndexOfTab(left) !=
           TabStripModel::kNoTab;
  }));
  EXPECT_TRUE(left->IsSplit());
  EXPECT_EQ(left->GetSplit(), right->GetSplit());
}

// A pane moved to a new task alone leaves the split, and the split keeps the
// panes that stay. It crashed uw (T405).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       APaneMovedToANewTaskLeavesTheSplit) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  TabOrganizationController* organizer =
      TabOrganizationController::From(browser());
  const std::optional<tab_groups::TabGroupId> plan = organizer->MoveToNewTask(
      {organizer->IdFor(panes[0]).value()}, u"Plan");
  ASSERT_TRUE(plan);
  EXPECT_FALSE(panes[0]->IsSplit());
  EXPECT_EQ(panes[0]->GetGroup(), plan);
  EXPECT_EQ(SplitOf(panes[1]),
            (std::vector<tabs::TabInterface*>{panes[1], panes[2]}));
  EXPECT_FALSE(panes[1]->GetGroup().has_value());

  // With two panes, the one that stays is an ordinary tab again.
  const std::optional<tab_groups::TabGroupId> trip = organizer->MoveToNewTask(
      {organizer->IdFor(panes[1]).value()}, u"Trip");
  ASSERT_TRUE(trip);
  EXPECT_EQ(panes[1]->GetGroup(), trip);
  EXPECT_FALSE(panes[1]->IsSplit());
  EXPECT_FALSE(panes[2]->IsSplit());
  EXPECT_FALSE(panes[2]->GetGroup().has_value());
}

// A page is in one split on its workspace. Splitting it in a second window
// ends the split the first window had with it, whose panes become ordinary
// tabs, and both windows list the tabs in the tree's order. Two splits of one
// page put a sidebar out of the tree's order (T407).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       SplittingAPageInAnotherWindowEndsItsSplitHere) {
  if (OneTabList()) {
    GTEST_SKIP() << "With one list, a split shows in every window.";
  }
  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  Run(kSplitRight);
  tabs::TabInterface* right = tabs()->GetActiveTab();
  Show(right, 2);
  Browser* second = CreateBrowser(browser()->GetProfile());
  TabOrganizationController* here = TabOrganizationController::From(browser());
  TabOrganizationController* there = TabOrganizationController::From(second);
  const PageId page = here->IdFor(left).value();
  ASSERT_TRUE(base::test::RunUntil([&] { return there->TabFor(page); }));
  tabs::TabInterface* copy = there->TabFor(page);
  ASSERT_FALSE(copy->IsSplit());

  second->tab_strip_model()->ActivateTabAt(
      second->tab_strip_model()->GetIndexOfTab(copy));
  chrome::ExecuteCommand(second, kSplitRight);
  ASSERT_TRUE(copy->IsSplit());
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !left->IsSplit() && !right->IsSplit(); }));
  EXPECT_TRUE(copy->IsSplit());

  const auto strip = [](TabOrganizationController* window) {
    TabStripModel* model = window->window()->GetTabStripModel();
    std::string ids;
    for (int i = model->IndexOfFirstNonPinnedTab(); i < model->count(); ++i) {
      if (const std::optional<PageId> id =
              window->IdFor(model->GetTabAtIndex(i))) {
        ids += id->value().substr(0, 8) + " ";
      }
    }
    return ids;
  };
  const auto tree = [&] {
    std::string ids;
    for (const uw::Page& tree_page : here->tree().pages()) {
      ids += tree_page.id.value().substr(0, 8) + " ";
    }
    return ids;
  };
  EXPECT_TRUE(base::test::RunUntil([&] {
    return strip(here) == tree() && strip(there) == tree();
  })) << "tree: "
      << tree() << "\nfirst window: " << strip(here)
      << "\nsecond window: " << strip(there);
}

// A pane that takes focus while the tab strip reports a change selects
// nothing. A pane that another window's live page came back to took focus
// with it during that report, and the split selected its tab then, which
// Chromium forbids and which stopped uw (T417).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       APaneFocusedDuringAChangeSelectsNothing) {
  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  Run(kSplitRight);
  tabs::TabInterface* right = tabs()->GetActiveTab();
  Show(right, 2);
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(left));
  content::WebContents* live = right->GetContents();
  std::unique_ptr<content::WebContents> taken =
      tabs()->DiscardWebContents(live, uw::SharedTree::MakeCopy(live));
  ContentsWebView* pane = BrowserView::GetBrowserViewForBrowser(browser())
                              ->multi_contents_view()
                              ->GetInactiveContentsView();
  ASSERT_EQ(pane->web_contents(), right->GetContents());

  FocusOnReplace focus(tabs(), pane);
  std::unique_ptr<content::WebContents> copy =
      tabs()->DiscardWebContents(right->GetContents(), std::move(taken));
  EXPECT_EQ(right->GetContents(), live);
  EXPECT_EQ(tabs()->GetActiveTab(), left);
}

// A split moved into a window with its selected pane takes over from the tab
// selected there, which is told it no longer is before the pane is told it
// is. Chromium did not tell it, so that tab's cookie controls kept watching
// its window, and crashed uw once the window had closed (T417).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       ASplitMovedInTellsTheSelectedTabFirst) {
  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  Run(kSplitRight);
  tabs::TabInterface* right = tabs()->GetActiveTab();
  Show(right, 2);
  OpenOther();
  Browser* second = CreateBrowser(browser()->GetProfile());
  tabs::TabInterface* selected = second->tab_strip_model()->GetActiveTab();
  ASSERT_TRUE(selected);
  bool told = false;
  bool told_first = false;
  const base::CallbackListSubscription deactivated =
      selected->RegisterWillDeactivate(base::BindLambdaForTesting(
          [&](tabs::TabInterface*) { told = true; }));
  const base::CallbackListSubscription activated =
      right->RegisterDidActivate(base::BindLambdaForTesting(
          [&](tabs::TabInterface*) { told_first = told; }));

  chrome::MoveTabsToExistingWindow(
      browser(), second,
      {tabs()->GetIndexOfTab(left), tabs()->GetIndexOfTab(right)});
  EXPECT_EQ(second->tab_strip_model()->GetActiveTab(), right);
  EXPECT_TRUE(told);
  EXPECT_TRUE(told_first);
}

// A pane that is not selected shows the page its tab has now. uw moves a
// page to the window that selects it and puts a copy in its tab here, and
// the pane kept showing the page that left, in two windows at once, which
// stopped uw on a check in the checks build (T417).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       APaneShowsTheCopyThatReplacesItsPage) {
  tabs::TabInterface* left = tabs()->GetActiveTab();
  Show(left, 1);
  Run(kSplitRight);
  tabs::TabInterface* right = tabs()->GetActiveTab();
  Show(right, 2);
  tabs()->ActivateTabAt(tabs()->GetIndexOfTab(left));
  ASSERT_FALSE(PaneOf(right).IsEmpty());

  content::WebContents* live = right->GetContents();
  std::unique_ptr<content::WebContents> taken =
      tabs()->DiscardWebContents(live, uw::SharedTree::MakeCopy(live));
  ASSERT_EQ(taken.get(), live);

  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  EXPECT_FALSE(view->multi_contents_view()->GetContentsContainerViewFor(live));
  EXPECT_FALSE(PaneOf(right).IsEmpty());
}

// A tab moved to a new task while a split is open goes above the Scratchpad,
// with the tasks, and the split moves as one. With any split open, the tab
// strip stopped following the tree's order (T407).
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest,
                       TheTabsKeepTheTreesOrderWithASplitOpen) {
  const std::vector<tabs::TabInterface*> panes = ThreePanes();
  tabs::TabInterface* other = OpenOther();
  ASSERT_LT(tabs()->GetIndexOfTab(panes[2]), tabs()->GetIndexOfTab(other));
  TabOrganizationController* organizer =
      TabOrganizationController::From(browser());
  ASSERT_TRUE(
      organizer->MoveToNewTask({organizer->IdFor(other).value()}, u"Plan"));
  base::RunLoop().RunUntilIdle();

  EXPECT_LT(tabs()->GetIndexOfTab(other), tabs()->GetIndexOfTab(panes[0]));
  EXPECT_EQ(SplitOf(panes[0]), panes);
  std::vector<std::string> tree;
  for (const uw::Page& page : organizer->tree().pages()) {
    tree.push_back(page.id.value());
  }
  std::vector<std::string> strip;
  for (int i = tabs()->IndexOfFirstNonPinnedTab(); i < tabs()->count(); ++i) {
    if (const std::optional<PageId> id =
            organizer->IdFor(tabs()->GetTabAtIndex(i))) {
      strip.push_back(id->value());
    }
  }
  EXPECT_EQ(strip, tree);
}

// After a restart the split comes back with its panes and their directions
// and sizes. The session keeps the pane that had focus as the window's
// selected tab, which a launch selects again; a test opens a blank tab in
// front of it.
IN_PROC_BROWSER_TEST_F(SplitViewBrowserTest, TheLayoutComesBackAfterARestart) {
  const std::string saved = Saved();
  EXPECT_EQ(saved, "window: selected 1 s s s r(0.3,0,d(0.7,1,2))\n");
  ASSERT_TRUE(base::test::RunUntil([&] {
    return tabs()->count() > 0 && tabs()->GetTabAtIndex(0)->IsSplit();
  })) << Shown();
  const std::vector<tabs::TabInterface*> panes =
      SplitOf(tabs()->GetTabAtIndex(0));
  ASSERT_EQ(panes.size(), 3u);
  EXPECT_EQ(LayoutOf(panes[0]), "r(0.3,0,d(0.7,1,2))");
  for (int pane = 0; pane < 3; ++pane) {
    // The test server's port changes with the restart.
    EXPECT_EQ(panes[pane]->GetContents()->GetVisibleURL().path(),
              Page(pane + 1).path());
  }
}

}  // namespace
}  // namespace uw
