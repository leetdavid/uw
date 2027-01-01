// Copyright 2026 The uw Authors. All rights reserved.

// Windows on a workspace that share one list of tabs, per ADR 0037. What they
// do with copies of each other's tabs too is in shared_tabs_browsertest.cc.

#include "uw/browser/tab_organization/one_tab_list.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/run_loop.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/split_tab_metrics.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/views/tabs/tab/tab_close_button.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "ui/base/base_window.h"
#include "ui/base/idle/idle.h"
#include "ui/base/idle/scoped_set_idle_state.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/point_f.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/webview/webview.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/ai_connection.h"
#include "uw/browser/tab_organization/spare_window.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/ui/views/command_bar/command_bar.h"
#include "uw/browser/ui/views/pins/inactive_pin_overlay.h"
#include "uw/browser/ui/views/workspaces/workspace_swipe.h"
#include "uw/browser/workspaces/workspace_list.h"
#include "uw/browser/workspaces/workspace_window.h"

#if BUILDFLAG(IS_MAC)
#include "ui/base/test/ui_controls.h"
#elif BUILDFLAG(IS_WIN)
#include <windows.h>

#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/base/win/foreground_helper.h"
#include "ui/display/win/screen_win.h"
#endif

namespace uw {
namespace {

constexpr char kMail[] = "data:text/html,<title>Mail</title>";
constexpr char kIssues[] = "data:text/html,<title>Issues</title>";
constexpr char kIssue[] = "data:text/html,<title>Issue 412</title>";
constexpr char kNotes[] = "data:text/html,<title>Notes</title><input id=f>";
constexpr char kMusic[] = "data:text/html,<title>Music</title>";

TabStripModel* TabsOf(Browser* window) {
  return window->tab_strip_model();
}

tabs::TabInterface* Open(Browser* window, const char* url) {
  content::WebContents* page =
      chrome::AddAndReturnTabAt(window, GURL(url), -1, /*foreground=*/false);
  EXPECT_TRUE(content::WaitForLoadStop(page));
  base::RunLoop().RunUntilIdle();
  return TabsOf(window)->GetTabForWebContents(page);
}

// `window`'s tabs at `url`.
std::vector<tabs::TabInterface*> TabsAt(Browser* window, const char* url) {
  std::vector<tabs::TabInterface*> found;
  for (tabs::TabInterface* tab : *TabsOf(window)) {
    if (tab->GetContents()->GetLastCommittedURL() == GURL(url)) {
      found.push_back(tab);
    }
  }
  return found;
}

// Selects `tab` in `window`, as a click on its row does.
void Pick(Browser* window, tabs::TabInterface* tab) {
  TabsOf(window)->ActivateTabAt(
      TabsOf(window)->GetIndexOfTab(tab),
      TabStripUserGestureDetails(
          TabStripUserGestureDetails::GestureType::kMouse));
  base::RunLoop().RunUntilIdle();
}

BrowserView* ViewOf(Browser* window) {
  return BrowserView::GetBrowserViewForBrowser(window);
}

// The page `window` shows, or null.
content::WebContents* Shown(Browser* window) {
  return ViewOf(window)->contents_web_view()->web_contents();
}

bool IsHazed(Browser* window) {
  return InactivePinOverlay::From(window)->GetShownView();
}

void CollectRows(views::View* view, std::vector<TabView*>& rows) {
  // A closed tab's row has no tab while it slides out.
  if (auto* row = views::AsViewClass<TabView>(view); row && !row->IsClosing()) {
    rows.push_back(row);
  }
  for (views::View* child : view->children()) {
    CollectRows(child, rows);
  }
}

// What `window`'s sidebar shows: each row's title, with a star on the one it
// draws as selected.
std::vector<std::string> Rows(Browser* window) {
  ViewOf(window)->GetWidget()->LayoutRootViewIfNecessary();
  std::vector<TabView*> rows;
  CollectRows(ViewOf(window), rows);
  std::ranges::sort(rows, {}, [&](const TabView* row) {
    return TabsOf(window)->GetIndexOfTab(row->GetTabInterface());
  });
  std::vector<std::string> titles;
  for (const TabView* row : rows) {
    if (row->GetVisible()) {
      titles.push_back(base::UTF16ToUTF8(row->GetTabInterface()->GetTitle()) +
                       (row->IsActive() ? "*" : ""));
    }
  }
  return titles;
}

// Checks that both windows' sidebars show the same tabs in the same order,
// each with its own selected one.
void ExpectSameSidebars(Browser* first, Browser* second) {
  const auto without_star = [](std::vector<std::string> rows) {
    for (std::string& row : rows) {
      std::erase(row, '*');
    }
    return rows;
  };
  EXPECT_EQ(without_star(Rows(first)), without_star(Rows(second)));
  for (Browser* window : {first, second}) {
    const std::string selected =
        base::UTF16ToUTF8(TabsOf(window)->GetActiveTab()->GetTitle()) + "*";
    const std::vector<std::string> rows = Rows(window);
    EXPECT_EQ(std::ranges::count(rows, selected), 1);
    EXPECT_EQ(std::ranges::count_if(
                  rows, [](const auto& row) { return row.ends_with('*'); }),
              1);
  }
}

// Each window's tabs, for a failure message.
std::string Describe(const std::vector<Browser*>& windows) {
  std::string text;
  for (Browser* window : windows) {
    TabOrganizationController* organizer =
        TabOrganizationController::From(window);
    text += "window:\n";
    for (tabs::TabInterface* tab : *TabsOf(window)) {
      const std::optional<PageId> id = organizer->IdFor(tab);
      const std::optional<tab_groups::TabGroupId> group = tab->GetGroup();
      text += base::StringPrintf(
          "  %s %s%s%s%s%s\n", base::UTF16ToUTF8(tab->GetTitle()).c_str(),
          id ? id->value().substr(0, 8).c_str() : "-",
          group ? (" in \"" +
                   base::UTF16ToUTF8(TabsOf(window)
                                         ->group_model()
                                         ->GetTabGroup(*group)
                                         ->visual_data()
                                         ->title()) +
                   "\" " + organizer->KeyOf(*group).substr(0, 8))
                      .c_str()
                : "",
          tab->IsPinned() ? " pinned" : "",
          TabsOf(window)->HoldsPage(tab) ? "" : " elsewhere",
          tab == TabsOf(window)->GetActiveTab() ? " selected" : "");
    }
  }
  return text;
}

class OneTabListBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  // Another window on the workspace of `first`, once it shows its tabs.
  Browser* OpenAnother(Browser* first) {
    Browser* window = CreateBrowser(first->GetProfile());
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return TabsOf(window)->SharesListWith(TabsOf(first)); }));
    base::RunLoop().RunUntilIdle();
    return window;
  }

 private:
  base::test::ScopedFeatureList one_list_{kUwOneTabList};
};

// Picking a tab in one window leaves the other's selected tab alone, and its
// one page goes to the window that picked it last.
IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest,
                       EachWindowKeepsItsOwnSelectedTab) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  Pick(first, mail);
  Browser* second = OpenAnother(first);
  EXPECT_EQ(TabsOf(first)->GetActiveTab(), mail);
  EXPECT_NE(TabsOf(second)->GetActiveTab(), mail);

  Pick(second, issues);
  ExpectSameSidebars(first, second);
  EXPECT_EQ(TabsOf(first)->GetActiveTab(), mail);
  EXPECT_EQ(Shown(first), mail->GetContents());
  EXPECT_EQ(Shown(second), issues->GetContents());
  EXPECT_EQ(issues->GetBrowserWindowInterface(), second);

  // The tab the first window shows.
  Pick(second, mail);
  ExpectSameSidebars(first, second);
  EXPECT_EQ(TabsOf(first)->GetActiveTab(), mail);
  EXPECT_EQ(Shown(first), nullptr);
  EXPECT_TRUE(IsHazed(first));
  EXPECT_EQ(Shown(second), mail->GetContents());
  EXPECT_FALSE(IsHazed(second));
  EXPECT_EQ(mail->GetBrowserWindowInterface(), second);

  // A click on the row the first window still has selected brings it back.
  Pick(first, mail);
  EXPECT_EQ(Shown(first), mail->GetContents());
  EXPECT_FALSE(IsHazed(first));
  EXPECT_EQ(Shown(second), nullptr);
  EXPECT_TRUE(IsHazed(second));

  Pick(second, issues);
  EXPECT_EQ(Shown(first), mail->GetContents());
  EXPECT_EQ(Shown(second), issues->GetContents());
  EXPECT_FALSE(IsHazed(second));
}

IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest,
                       ATabClosedInOneWindowClosesInBoth) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  Open(first, kIssue);
  Pick(first, mail);
  Browser* second = OpenAnother(first);
  Pick(second, TabsAt(second, kIssue).front());

  // One neither window shows.
  TabsOf(second)->CloseWebContentsAt(TabsOf(second)->GetIndexOfTab(issues),
                                     TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_TRUE(TabsAt(first, kIssues).empty());
  ExpectSameSidebars(first, second);
  EXPECT_EQ(Shown(first), mail->GetContents());

  // The one the first window shows, which goes on to another.
  TabsOf(second)->CloseWebContentsAt(TabsOf(second)->GetIndexOfTab(mail),
                                     TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_TRUE(TabsAt(first, kMail).empty());
  base::RunLoop().RunUntilIdle();
  ExpectSameSidebars(first, second);
  ASSERT_TRUE(TabsOf(first)->GetActiveTab());

  Open(second, kNotes);
  EXPECT_EQ(TabsAt(first, kNotes).size(), 1u);
  ExpectSameSidebars(first, second);
}

IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest, TasksAndMovesShowInBothWindows) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  Open(first, kIssue);
  tabs::TabInterface* notes = Open(first, kNotes);
  Browser* second = OpenAnother(first);
  Pick(second, notes);
  TabOrganizationController* there = TabOrganizationController::From(second);

  ASSERT_TRUE(there->MoveToNewTask({*there->IdFor(mail), *there->IdFor(issues)},
                                   u"Trip"));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(mail->GetGroup());
  EXPECT_EQ(mail->GetGroup(), issues->GetGroup());
  ExpectSameSidebars(first, second);

  // It is one group, which folds in both.
  const tab_groups::TabGroupId task = *mail->GetGroup();
  EXPECT_EQ(TabsOf(first)->group_model()->ListTabGroups(),
            TabsOf(second)->group_model()->ListTabGroups());
  const tab_groups::TabGroupVisualData* look =
      TabsOf(first)->group_model()->GetTabGroup(task)->visual_data();
  TabsOf(first)->ChangeTabGroupVisuals(
      task, tab_groups::TabGroupVisualData(look->title(), look->color(),
                                           /*is_collapsed=*/true));
  // The rows go once the task has folded.
  for (Browser* window : {first, second}) {
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return std::ranges::count(Rows(window), "Mail") == 0; }));
  }
  ExpectSameSidebars(first, second);

  TabsOf(second)->MoveGroupTo(task, 0);
  base::RunLoop().RunUntilIdle();
  ExpectSameSidebars(first, second);
}

// A split view shows in every window on the workspace, and its panes' pages go
// together to the window that picks it.
IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest, ASplitShowsInBothWindows) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  tabs::TabInterface* notes = Open(first, kNotes);
  Browser* second = OpenAnother(first);
  Pick(second, notes);

  Pick(first, mail);
  TabsOf(first)->AddToNewSplit(
      {TabsOf(first)->GetIndexOfTab(issues)}, split_tabs::SplitTabVisualData(),
      split_tabs::SplitTabCreatedSource::kTabContextMenu);
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(mail->IsSplit());
  EXPECT_EQ(mail->GetSplit(), issues->GetSplit());
  ExpectSameSidebars(first, second);
  EXPECT_EQ(Shown(second), notes->GetContents());

  Pick(second, issues);
  EXPECT_EQ(mail->GetBrowserWindowInterface(), second);
  EXPECT_EQ(issues->GetBrowserWindowInterface(), second);
  EXPECT_TRUE(ViewOf(second)->IsInSplitView());
  EXPECT_TRUE(IsHazed(first));
  ExpectSameSidebars(first, second);

  Pick(first, mail);
  EXPECT_EQ(mail->GetBrowserWindowInterface(), first);
  EXPECT_EQ(issues->GetBrowserWindowInterface(), first);
  EXPECT_TRUE(ViewOf(first)->IsInSplitView());
  EXPECT_FALSE(IsHazed(first));

  TabsOf(second)->RemoveSplit(*mail->GetSplit());
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(mail->IsSplit());
  EXPECT_FALSE(ViewOf(first)->IsInSplitView());
  ExpectSameSidebars(first, second);
}

// The window that opened first closes, and the pages it had go on in the one
// that is left, which still opens, closes, and moves tabs.
IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest, TheOtherWindowGoesOnAfterAClose) {
  Browser* first = browser();
  tabs::TabInterface* notes = Open(first, kNotes);
  tabs::TabInterface* mail = Open(first, kMail);
  Pick(first, notes);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), "window.kept = 'yes'"));
  Browser* second = OpenAnother(first);
  Browser* third = OpenAnother(first);
  Pick(second, mail);

  CloseBrowserSynchronously(first);
  EXPECT_EQ(TabsAt(second, kNotes), std::vector{notes});
  EXPECT_EQ(content::EvalJs(notes->GetContents(), "window.kept"), "yes");
  Pick(third, notes);
  EXPECT_EQ(Shown(third), notes->GetContents());
  Open(third, kIssues);
  ExpectSameSidebars(second, third);

  CloseBrowserSynchronously(third);
  Pick(second, notes);
  EXPECT_EQ(Shown(second), notes->GetContents());
  EXPECT_EQ(content::EvalJs(notes->GetContents(), "window.kept"), "yes");
}

// The spare windows there are, or the others.
std::vector<Browser*> Windows(bool spare) {
  std::vector<Browser*> windows;
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    const WorkspaceWindow* self = WorkspaceWindow::From(window);
    if (self && self->spare() == spare) {
      windows.push_back(window->GetBrowserForMigrationOnly());
    }
  }
  return windows;
}

// Another window takes over the page of one that closes. The closing window's
// features stop watching it, as it may still be loading.
IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest, AClosingWindowLetsGoOfItsPage) {
  // Watches the selected page as Chromium's features do.
  class Feature : public TabStripModelObserver {
   public:
    explicit Feature(TabStripModel* tabs)
        : page_(tabs->GetActiveWebContents()) {
      tabs->AddObserver(this);
    }

    content::WebContents* page() { return page_; }

    void OnTabStripModelChanged(
        TabStripModel* tabs,
        const TabStripModelChange& change,
        const TabStripSelectionChange& selection) override {
      if (selection.active_tab_changed()) {
        page_ = selection.new_contents;
      }
    }

   private:
    raw_ptr<content::WebContents> page_;
  };

  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  Browser* second = OpenAnother(first);
  Pick(second, mail);
  Feature feature(TabsOf(second));
  ASSERT_EQ(feature.page(), mail->GetContents());

  TabsOf(second)->CloseAllTabs();
  EXPECT_FALSE(feature.page());
  EXPECT_TRUE(TabsOf(first)->HoldsPage(mail));
}

// A window that takes a tab's page as it replaces it, from one that no longer
// shows it, tells Chromium's features about each page once.
IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest,
                       AWindowReplacesAPageAnotherOneHas) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  Pick(first, mail);
  Browser* second = OpenAnother(first);
  Pick(second, mail);
  ASSERT_FALSE(TabsOf(first)->HoldsPage(mail));
  second->GetWindow()->Hide();

  std::unique_ptr<content::WebContents> page = content::WebContents::Create(
      content::WebContents::CreateParams(first->GetProfile()));
  content::WebContents* const replaced_by = page.get();
  TabsOf(first)->DiscardWebContents(mail->GetContents(), std::move(page));
  EXPECT_EQ(mail->GetContents(), replaced_by);
  EXPECT_TRUE(TabsOf(first)->HoldsPage(mail));
  second->GetWindow()->Show();
}

IN_PROC_BROWSER_TEST_F(OneTabListBrowserTest,
                       TheFindBarLetsGoOfAPageAnotherWindowHad) {
  Browser* first = browser();
  Browser* second = OpenAnother(first);
  CreateIncognitoBrowser();
  while (TabsOf(first)->count() > 1) {
    TabsOf(first)->CloseWebContentsAt(0, TabCloseTypes::CLOSE_NONE);
    base::RunLoop().RunUntilIdle();
  }
  tabs::TabInterface* last = TabsOf(first)->GetActiveTab();
  Pick(second, last);
  ASSERT_FALSE(TabsOf(first)->HoldsPage(last));
  ASSERT_TRUE(first->GetFeatures().GetFindBarController());

  const base::WeakPtr<BrowserWindowInterface> closed = first->GetWeakPtr();
  TabsOf(second)->CloseWebContentsAt(0, TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_TRUE(base::test::RunUntil([&] { return !closed; }));
}

// A window kept ready, hidden, for the next Cmd+N.
class SpareWindowBrowserTest : public OneTabListBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    OneTabListBrowserTest::SetUpOnMainThread();
    MakeSpareWindowsInTestsForTesting(true);
  }
  void TearDownOnMainThread() override {
    MakeSpareWindowsInTestsForTesting(false);
    OneTabListBrowserTest::TearDownOnMainThread();
  }

  // The spare window, once it is ready with the tabs of `window`.
  Browser* SpareFor(Browser* window) {
    EXPECT_TRUE(base::test::RunUntil([&] {
      const std::vector<Browser*> spares = Windows(/*spare=*/true);
      return spares.size() == 1 &&
             TabsOf(spares[0])->SharesListWith(TabsOf(window)) &&
             !TabOrganizationController::From(spares[0])->unused_blank();
    }));
    const std::vector<Browser*> spares = Windows(/*spare=*/true);
    return spares.empty() ? nullptr : spares[0];
  }

 private:
  ui::ScopedSetIdleState paused_{ui::IDLE_STATE_IDLE};
};

IN_PROC_BROWSER_TEST_F(SpareWindowBrowserTest, CmdNShowsIt) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  Open(first, kIssues);
  Pick(first, mail);
  Browser* spare = SpareFor(first);
  ASSERT_TRUE(spare);
  EXPECT_FALSE(spare->GetWindow()->IsVisible());

  // It has the first window's tabs, none of its own, and no page.
  tabs::TabInterface* notes = Open(first, kNotes);
  EXPECT_EQ(TabsAt(spare, kNotes), std::vector{notes});
  TabsOf(first)->CloseWebContentsAt(TabsOf(first)->GetIndexOfTab(mail),
                                    TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_EQ(TabsOf(first)->count(), 3);
  for (tabs::TabInterface* tab : *TabsOf(first)) {
    EXPECT_FALSE(TabsOf(spare)->HoldsPage(tab));
  }

  // Cmd+N shows it with a new tab, which only it shows until it is used.
  const std::vector<std::string> before = Rows(first);
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  EXPECT_FALSE(WorkspaceWindow::From(spare)->spare());
  EXPECT_TRUE(spare->GetWindow()->IsVisible());
  EXPECT_NE(spare->GetWindow()->GetBounds(), first->GetWindow()->GetBounds());
  EXPECT_EQ(spare->GetWindow()->GetBounds().size(),
            first->GetWindow()->GetBounds().size());
  tabs::TabInterface* blank = TabsOf(spare)->GetActiveTab();
  EXPECT_EQ(blank->GetContents()->GetVisibleURL(),
            GURL(chrome::kChromeUINewTabURL));
  EXPECT_EQ(Shown(spare), blank->GetContents());
  EXPECT_EQ(Rows(first), before);
  EXPECT_EQ(Rows(spare).size(), before.size() + 1);
  EXPECT_EQ(TabsOf(spare)->GetIndexOfTab(blank), TabsOf(spare)->count() - 1);
  EXPECT_FALSE(blank->GetGroup());
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return CommandBar::From(spare)->IsShowing(); }));

  ASSERT_TRUE(ui_test_utils::NavigateToURL(spare, GURL(kMusic)));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(TabsAt(first, kMusic), std::vector{blank});
  ExpectSameSidebars(first, spare);

  // Another gets ready. An unused new tab goes once the window shows another.
  Browser* next = SpareFor(first);
  ASSERT_TRUE(next);
  EXPECT_NE(next, spare);
  chrome::ExecuteCommand(spare, IDC_NEW_WINDOW);
  EXPECT_TRUE(next->GetWindow()->IsVisible());
  EXPECT_EQ(TabsOf(first)->count(), 5);
  Pick(next, notes);
  EXPECT_EQ(TabsOf(first)->count(), 4);
  ExpectSameSidebars(first, next);
}

// It goes last on the list, however late another window joins, since the
// session saves the tabs with the first.
IN_PROC_BROWSER_TEST_F(SpareWindowBrowserTest, ItNeverLeadsTheList) {
  Browser* first = browser();
  Open(first, kMail);
  Browser* spare = SpareFor(first);
  ASSERT_TRUE(spare);
  Browser* second = OpenAnother(first);
  CloseBrowserSynchronously(first);
  EXPECT_TRUE(TabsOf(second)->LeadsList());
  EXPECT_FALSE(TabsOf(spare)->LeadsList());
  EXPECT_EQ(TabsAt(second, kMail).size(), 1u);
}

// The last window the user closes keeps the workspace's tabs, with its idle
// pages unloaded, as without a spare, and the spare closes.
IN_PROC_BROWSER_TEST_F(SpareWindowBrowserTest, ItClosesWithTheLastWindow) {
  CreateIncognitoBrowser(browser()->GetProfile());
  Browser* first = browser();
  first->GetWindow()->Activate();
  Open(first, kMail);
  ASSERT_TRUE(SpareFor(first));
  first->GetWindow()->Close();
  ASSERT_TRUE(
      base::test::RunUntil([] { return Windows(/*spare=*/true).empty(); }));
  EXPECT_TRUE(WorkspaceWindow::From(first)->keeper());
  ASSERT_EQ(TabsAt(first, kMail).size(), 1u);
  EXPECT_TRUE(
      TabsAt(first, kMail)[0]->GetContents()->GetController().NeedsReload());
}

IN_PROC_BROWSER_TEST_F(SpareWindowBrowserTest, ItFollowsTheWorkspaceInFront) {
  Browser* first = browser();
  Open(first, kMail);
  ASSERT_TRUE(SpareFor(first));
  const std::string reading = WorkspaceList::Get().Add(
      "Reading", std::string(WorkspaceList::Get().UnusedIcon()),
      first->GetProfile()->GetBaseName());
  Browser* there = nullptr;
  ASSERT_TRUE(WorkspaceWindow::From(first)->Switch(
      reading, base::BindLambdaForTesting([&](BrowserWindowInterface* shown) {
        there = shown->GetBrowserForMigrationOnly();
      })));
  ASSERT_TRUE(base::test::RunUntil([&] { return !!there; }));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(there, GURL(kNotes)));
  Browser* spare = SpareFor(there);
  ASSERT_TRUE(spare);
  EXPECT_EQ(WorkspaceWindow::From(spare)->workspace(), reading);
  chrome::ExecuteCommand(there, IDC_NEW_WINDOW);
  EXPECT_TRUE(spare->GetWindow()->IsVisible());
  EXPECT_EQ(TabsAt(spare, kNotes).size(), 1u);
  EXPECT_TRUE(TabsAt(spare, kMail).empty());
}

// A window that was a spare is saved once it shows, and one still kept ready
// is not.
IN_PROC_BROWSER_TEST_F(SpareWindowBrowserTest, PRE_ItIsNotSaved) {
  Browser* first = browser();
  SessionStartupPref::SetStartupPref(
      first->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(first, GURL(kMail)));
  Open(first, kIssues);
  Browser* second = SpareFor(first);
  ASSERT_TRUE(second);
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(second, GURL(kNotes)));
  EXPECT_NE(SpareFor(first), second);
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_F(SpareWindowBrowserTest, ItIsNotSaved) {
  std::vector<Browser*> windows;
  ASSERT_TRUE(base::test::RunUntil([&] {
    windows = Windows(/*spare=*/false);
    return std::ranges::count_if(windows, [](Browser* window) {
             return !TabsAt(window, kNotes).empty();
           }) == 2;
  }));
  base::RunLoop().RunUntilIdle();
  SCOPED_TRACE(Describe(windows));
  EXPECT_EQ(windows.size(), 2u);
  for (Browser* window : windows) {
    EXPECT_TRUE(window->GetWindow()->IsVisible());
    EXPECT_EQ(TabsAt(window, kMail).size(), 1u);
    EXPECT_EQ(TabsAt(window, kIssues).size(), 1u);
  }
}

// A window switches between the workspaces of its profile by showing another
// list, which a hidden window keeps meanwhile.
class WorkspaceListBrowserTest : public SpareWindowBrowserTest {
 protected:
  static std::string AddWorkspace(const std::string& name, Profile* profile) {
    return WorkspaceList::Get().Add(
        name, std::string(WorkspaceList::Get().UnusedIcon()),
        profile->GetBaseName());
  }

  // Switches `window` to `workspace`, and returns the window that shows it.
  static Browser* Switch(Browser* window, const std::string& workspace) {
    BrowserWindowInterface* there = nullptr;
    EXPECT_TRUE(WorkspaceWindow::From(window)->Switch(
        workspace, base::BindLambdaForTesting(
                       [&](BrowserWindowInterface* shown) { there = shown; })));
    EXPECT_TRUE(base::test::RunUntil([&] { return !!there; }));
    base::RunLoop().RunUntilIdle();
    EXPECT_EQ(WorkspaceWindow::From(there)->workspace(), workspace);
    EXPECT_TRUE(there->GetWindow()->IsVisible());
    return there->GetBrowserForMigrationOnly();
  }

  static std::vector<Browser*> HiddenOn(const std::string& workspace) {
    std::vector<Browser*> windows;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      const WorkspaceWindow* self = WorkspaceWindow::From(window);
      if (self && self->hidden() && self->workspace() == workspace) {
        windows.push_back(window->GetBrowserForMigrationOnly());
      }
    }
    return windows;
  }

  // Leaves `window` on a second workspace at kNotes, with kMail and kIssues
  // on the first.
  void FillTwoWorkspaces(Browser* window) {
    ASSERT_TRUE(ui_test_utils::NavigateToURL(window, GURL(kMail)));
    Open(window, kIssues);
    ASSERT_TRUE(SpareFor(window));
    Switch(window, AddWorkspace("Reading", window->GetProfile()));
    ASSERT_TRUE(ui_test_utils::NavigateToURL(window, GURL(kNotes)));
    ASSERT_TRUE(SpareFor(window));
  }

  // The one window that shows, once the session brought it back as
  // FillTwoWorkspaces left it, with a hidden one for the first workspace.
  static Browser* Restored() {
    const auto& workspaces = WorkspaceList::Get().workspaces();
    Browser* window = nullptr;
    EXPECT_TRUE(base::test::RunUntil([&] {
      std::vector<Browser*> shown = Windows(/*spare=*/false);
      std::erase_if(
          shown, [](Browser* each) { return !each->GetWindow()->IsVisible(); });
      window = shown.size() == 1 ? shown[0] : nullptr;
      return window && !TabsAt(window, kNotes).empty() &&
             HiddenOn(workspaces[0].id).size() == 1;
    }));
    if (window) {
      EXPECT_EQ(WorkspaceWindow::From(window)->workspace(), workspaces[1].id);
    }
    return window;
  }
};

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, TheWindowStays) {
  Browser* window = browser();
  const std::string home = WorkspaceWindow::From(window)->workspace();
  tabs::TabInterface* mail = Open(window, kMail);
  Open(window, kIssues);
  Pick(window, mail);
  content::WebContents* page = mail->GetContents();
  ASSERT_TRUE(content::ExecJs(page, "document.title = 'Mail (2)'"));
  Browser* kept = SpareFor(window);
  ASSERT_TRUE(kept);

  // The spare keeps the tabs of the workspace the window leaves.
  const std::string reading = AddWorkspace("Reading", window->GetProfile());
  EXPECT_EQ(Switch(window, reading), window);
  EXPECT_EQ(TabsOf(window)->count(), 1);
  EXPECT_TRUE(WorkspaceWindow::From(kept)->keeper());
  EXPECT_FALSE(kept->GetWindow()->IsVisible());
  EXPECT_TRUE(TabsOf(kept)->LeadsList());
  EXPECT_EQ(TabsOf(kept)->GetActiveTab(), mail);
  EXPECT_TRUE(TabsOf(kept)->HoldsPage(mail));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(window, GURL(kNotes)));
  EXPECT_EQ(Rows(window), std::vector<std::string>{"Notes*"});

  // Back there, it shows the tab it showed, with its page as it was.
  EXPECT_EQ(Switch(window, home), window);
  EXPECT_EQ(TabsOf(window)->GetActiveTab(), mail);
  EXPECT_EQ(mail->GetContents(), page);
  EXPECT_EQ(Shown(window), page);
  EXPECT_FALSE(IsHazed(window));
  EXPECT_EQ(page->GetTitle(), u"Mail (2)");
  EXPECT_EQ(TabsAt(window, kIssues).size(), 1u);

  // Each workspace has one hidden window, however often the window switches.
  Switch(window, reading);
  Switch(window, home);
  EXPECT_EQ(SpareFor(window), kept);
  EXPECT_EQ(HiddenOn(home).size(), 1u);
  EXPECT_EQ(HiddenOn(reading).size(), 1u);
}

// Back on a workspace, the sidebar is scrolled as it was, with its tasks still
// folded.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, TheSidebarStaysAsItWas) {
  Browser* window = browser();
  const std::string home = WorkspaceWindow::From(window)->workspace();
  tabs::TabInterface* mail = Open(window, kMail);
  tabs::TabInterface* issues = Open(window, kIssues);
  for (int i = 0; i < 40; ++i) {
    chrome::AddTabAt(window, GURL(), -1, /*foreground=*/false);
  }
  Pick(window, mail);
  auto* controller = TabOrganizationController::From(window);
  ASSERT_TRUE(controller->MoveToNewTask(
      {*controller->IdFor(mail), *controller->IdFor(issues)}, u"Trip"));
  const tab_groups::TabGroupId task = *mail->GetGroup();
  const auto look = [&] {
    return TabsOf(window)->group_model()->GetTabGroup(task)->visual_data();
  };
  TabsOf(window)->ChangeTabGroupVisuals(
      task, tab_groups::TabGroupVisualData(look()->title(), look()->color(),
                                           /*is_collapsed=*/true));
  ASSERT_TRUE(SpareFor(window));
  // The scroll position of `shown`'s tabs once they are laid out.
  const auto scroll = [](Browser* shown) {
    BrowserView* view = BrowserView::GetBrowserViewForBrowser(shown);
    view->GetWidget()->LayoutRootViewIfNecessary();
    return views::AsViewClass<TabStripView>(
               view->tab_strip_view()->GetTabStripView())
        ->unpinned_tabs_scroll_view();
  };
  scroll(window)->ScrollToOffset(gfx::PointF(0, 200));

  const auto slide = [&](const std::string& workspace) {
    WorkspaceWindow::From(window)->Slide(workspace);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return WorkspaceWindow::From(window)->workspace() == workspace &&
             !WorkspaceSwipe::From(window)->sliding();
    }));
    base::RunLoop().RunUntilIdle();
  };
  slide(AddWorkspace("Reading", window->GetProfile()));
  EXPECT_EQ(scroll(window)->CurrentOffset().y(), 0);
  EXPECT_EQ(scroll(HiddenOn(home)[0])->CurrentOffset().y(), 200);
  slide(home);
  EXPECT_EQ(TabsOf(window)->GetActiveTab(), mail);
  EXPECT_EQ(scroll(window)->CurrentOffset().y(), 200);
  EXPECT_TRUE(look()->is_collapsed());
}

// Before a spare is ready, or without room for one, a hidden window opens as
// the window switches.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, ItSwitchesWithoutASpare) {
  MakeSpareWindowsInTestsForTesting(false);
  Browser* window = browser();
  const std::string home = WorkspaceWindow::From(window)->workspace();
  tabs::TabInterface* mail = Open(window, kMail);
  Pick(window, mail);
  const std::string reading = AddWorkspace("Reading", window->GetProfile());
  EXPECT_EQ(Switch(window, reading), window);
  ASSERT_EQ(HiddenOn(home).size(), 1u);
  EXPECT_EQ(TabsOf(HiddenOn(home)[0])->GetActiveTab(), mail);
  EXPECT_TRUE(base::test::RunUntil([&] { return HiddenOn(reading).empty(); }));
  EXPECT_EQ(Switch(window, home), window);
  EXPECT_EQ(TabsOf(window)->GetActiveTab(), mail);
  EXPECT_TRUE(base::test::RunUntil([&] { return HiddenOn(home).empty(); }));
  EXPECT_EQ(HiddenOn(reading).size(), 1u);
}

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, AnotherWindowStaysBehind) {
  Browser* first = browser();
  const std::string home = WorkspaceWindow::From(first)->workspace();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  Pick(first, mail);
  Browser* second = OpenAnother(first);
  Pick(second, issues);
  ASSERT_TRUE(SpareFor(first));
  const std::vector<std::string> rows = Rows(second);

  const std::string reading = AddWorkspace("Reading", first->GetProfile());
  EXPECT_EQ(Switch(first, reading), first);
  EXPECT_EQ(Rows(second), rows);
  EXPECT_EQ(Shown(second), issues->GetContents());
  EXPECT_TRUE(TabsOf(second)->LeadsList());

  EXPECT_EQ(Switch(first, home), first);
  EXPECT_EQ(TabsOf(first)->GetActiveTab(), mail);
  EXPECT_EQ(Shown(first), mail->GetContents());
  EXPECT_EQ(Shown(second), issues->GetContents());
  ExpectSameSidebars(first, second);
}

// The window that stays has a tab selected whose page the leaving one shows,
// and gets that page after another.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest,
                       AnotherWindowGetsEveryPageBack) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  Browser* second = OpenAnother(first);
  Pick(second, issues);
  Pick(first, mail);
  Pick(first, issues);
  ASSERT_TRUE(TabsOf(first)->HoldsPage(mail));
  ASSERT_TRUE(TabsOf(first)->HoldsPage(issues));
  // The other window's title follows only once it has the page.
  ASSERT_TRUE(
      content::ExecJs(issues->GetContents(), "document.title = 'Issues (3)'"));

  Switch(first, AddWorkspace("Reading", first->GetProfile()));
  EXPECT_TRUE(TabsOf(second)->HoldsPage(mail));
  EXPECT_TRUE(TabsOf(second)->HoldsPage(issues));
  EXPECT_EQ(Shown(second), issues->GetContents());
  EXPECT_FALSE(IsHazed(second));
}

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, AnUnusedNewTabCloses) {
  Browser* first = browser();
  Open(first, kMail);
  Browser* window = SpareFor(first);
  ASSERT_TRUE(window);
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  ASSERT_TRUE(window->GetWindow()->IsVisible());
  EXPECT_EQ(TabsOf(window)->count(), 3);
  const std::string reading = AddWorkspace("Reading", first->GetProfile());
  EXPECT_EQ(Switch(window, reading), window);
  EXPECT_EQ(TabsOf(first)->count(), 2);
}

// What brings a page of a hidden workspace to the front, as a click on its
// notification does, switches the window to it.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, AHiddenPageComesToTheFront) {
  Browser* window = browser();
  const std::string home = WorkspaceWindow::From(window)->workspace();
  tabs::TabInterface* mail = Open(window, kMail);
  ASSERT_TRUE(SpareFor(window));
  Switch(window, AddWorkspace("Reading", window->GetProfile()));
  content::WebContents* page = mail->GetContents();
  page->GetDelegate()->ActivateContents(page);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return WorkspaceWindow::From(window)->workspace() == home; }));
  EXPECT_EQ(TabsOf(window)->GetActiveTab(), mail);
  EXPECT_EQ(Shown(window), page);
  EXPECT_EQ(Windows(/*spare=*/false).size(), 2u);
}

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, ADeletedWorkspacesTabsClose) {
  Browser* window = browser();
  const std::string home = WorkspaceWindow::From(window)->workspace();
  Open(window, kMail);
  ASSERT_TRUE(SpareFor(window));
  const std::string reading = AddWorkspace("Reading", window->GetProfile());
  Switch(window, reading);
  Open(window, kNotes);
  WorkspaceWindow::Delete(reading, /*with_profile=*/false);
  EXPECT_TRUE(base::test::RunUntil([&] { return HiddenOn(reading).empty(); }));
  EXPECT_EQ(WorkspaceWindow::From(window)->workspace(), home);
  EXPECT_TRUE(window->GetWindow()->IsVisible());
  EXPECT_EQ(TabsAt(window, kMail).size(), 1u);
  EXPECT_TRUE(TabsAt(window, kNotes).empty());
}

// A workspace on another profile shows in a window of that profile, in the same
// place.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, AnotherProfileSwapsTheWindow) {
  Browser* window = browser();
  const std::string home = WorkspaceWindow::From(window)->workspace();
  tabs::TabInterface* mail = Open(window, kMail);
  Pick(window, mail);
  ASSERT_TRUE(SpareFor(window));
  ProfileManager* profiles = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profiles, profiles->GenerateNextProfileDirectoryPath());
  const std::string work = AddWorkspace("Work", &other);
  Browser* there = Switch(window, work);
  EXPECT_EQ(there->GetProfile(), &other);
  EXPECT_FALSE(window->GetWindow()->IsVisible());
  EXPECT_EQ(there->GetWindow()->GetBounds(), window->GetWindow()->GetBounds());
  EXPECT_TRUE(base::test::RunUntil([&] { return HiddenOn(home).size() == 1; }));

  Browser* back = Switch(there, home);
  EXPECT_EQ(TabsOf(back)->GetActiveTab(), mail);
  EXPECT_EQ(Shown(back), mail->GetContents());
  EXPECT_FALSE(there->GetWindow()->IsVisible());
}

// A window left for another profile's workspace keeps the tab it shows, also
// when the workspace's spare is older.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest,
                       AnotherProfileLeavesTheSelectedTab) {
  Browser* first = browser();
  const std::string home = WorkspaceWindow::From(first)->workspace();
  const std::string reading = AddWorkspace("Reading", first->GetProfile());
  Switch(first, reading);
  tabs::TabInterface* notes = Open(first, kNotes);
  Pick(first, Open(first, kIssues));
  Switch(first, home);
  Browser* window = nullptr;
  for (int i = 0; i < 2; ++i) {
    window = SpareFor(first);
    ASSERT_TRUE(window);
    chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
    ASSERT_TRUE(window->GetWindow()->IsVisible());
  }
  ASSERT_EQ(Switch(window, reading), window);
  Pick(window, notes);

  ProfileManager* profiles = g_browser_process->profile_manager();
  Profile& other = profiles::testing::CreateProfileSync(
      profiles, profiles->GenerateNextProfileDirectoryPath());
  Browser* there = Switch(window, AddWorkspace("Work", &other));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return HiddenOn(reading).size() == 1; }));
  Browser* back = Switch(there, reading);
  EXPECT_EQ(TabsOf(back)->GetActiveTab(), notes);
}

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, PRE_ItIsSaved) {
  Browser* window = browser();
  SessionStartupPref::SetStartupPref(
      window->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  FillTwoWorkspaces(window);
}

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, ItIsSaved) {
  Browser* window = Restored();
  ASSERT_TRUE(window);
  // The page the test launches with opens in the window that shows.
  EXPECT_EQ(TabsOf(window)->count(), 2);
  EXPECT_EQ(Switch(window, WorkspaceList::Get().workspaces()[0].id), window);
  EXPECT_EQ(TabsOf(window)->count(), 2);
  EXPECT_EQ(TabsAt(window, kMail).size(), 1u);
  EXPECT_EQ(TabsAt(window, kIssues).size(), 1u);
  EXPECT_EQ(TabsOf(window)->GetActiveTab(), TabsAt(window, kMail)[0]);
}

// Restoring after a crash, from a new window on the first workspace, keeps
// each workspace's tabs its own. The new window goes.
IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, PRE_ACrashMixesNoTabs) {
  // The next launch restores nothing until it is asked to.
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::DEFAULT));
  FillTwoWorkspaces(browser());
}

IN_PROC_BROWSER_TEST_F(WorkspaceListBrowserTest, ACrashMixesNoTabs) {
  Browser* opened = browser();
  ASSERT_TRUE(
      ui_test_utils::NavigateToURL(opened, GURL(chrome::kChromeUINewTabURL)));
  ASSERT_TRUE(SpareFor(opened));
  SessionRestore::RestoreSessionAfterCrash(opened);

  Browser* window = Restored();
  ASSERT_TRUE(window);
  EXPECT_EQ(Rows(window), std::vector<std::string>{"Notes*"});
  EXPECT_EQ(Switch(window, WorkspaceList::Get().workspaces()[0].id), window);
  EXPECT_EQ(TabsOf(window)->count(), 2);
  EXPECT_EQ(TabsAt(window, kMail).size(), 1u);
  EXPECT_EQ(TabsAt(window, kIssues).size(), 1u);
}

#if BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)
// Clicks, closes, and drags rows with the system's own pointer. A headless
// window takes no drags, so this needs a real one. Run it on the Mac with
// `pnpm run window-tests`.
class OneTabListMouseBrowserTest : public OneTabListBrowserTest {
 protected:
  static void Wait(base::TimeDelta delay) {
    base::RunLoop wait;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.QuitClosure(), delay);
    wait.Run();
  }

  // The row of `tab` in `window`'s sidebar.
  static TabView* RowOf(Browser* window, const tabs::TabInterface* tab) {
    std::vector<TabView*> rows;
    CollectRows(ViewOf(window), rows);
    const auto row = std::ranges::find(rows, tab, &TabView::GetTabInterface);
    return row == rows.end() ? nullptr : *row;
  }

  static gfx::Point MiddleOf(const views::View* view) {
    return view->GetBoundsInScreen().CenterPoint();
  }

  static void Place(Browser* window, const gfx::Rect& bounds) {
    ViewOf(window)->GetWidget()->SetBounds(bounds);
    Front(window);
  }

  // On a small screen the windows overlap, each with its sidebar in reach
  // while it is in front.
  static void Front(Browser* window) {
    views::Widget* widget = ViewOf(window)->GetWidget();
#if BUILDFLAG(IS_WIN)
    EXPECT_TRUE(SUCCEEDED(ui::ForegroundHelper::SetForeground(
        widget->GetNativeWindow()->GetHost()->GetAcceleratedWidget())));
#else
    widget->Activate();
#endif
    Wait(base::Milliseconds(300));
  }

#if BUILDFLAG(IS_WIN)
  static gfx::Point InPixels(const gfx::Point& point) {
    return display::win::GetScreenWin()->DIPToScreenPoint(point);
  }

  // Presses at `from`, moves to `to`, and lets go. It runs on a thread of its
  // own, since a drag can run a loop on the main one.
  static void Press(const gfx::Point& from, const gfx::Point& to) {
    base::RunLoop done;
    base::ThreadPool::PostTaskAndReply(
        FROM_HERE, {base::MayBlock()},
        base::BindOnce(
            [](gfx::Point from, gfx::Point to) {
              const auto button = [](DWORD flags) {
                INPUT input = {.type = INPUT_MOUSE};
                input.mi.dwFlags = flags;
                ::SendInput(1, &input, sizeof(INPUT));
              };
              ::SetCursorPos(from.x() - 3, from.y());
              ::Sleep(100);
              ::SetCursorPos(from.x(), from.y());
              ::Sleep(150);
              button(MOUSEEVENTF_LEFTDOWN);
              ::Sleep(80);
              constexpr int kSteps = 24;
              for (int step = 1; from != to && step <= kSteps; ++step) {
                ::SetCursorPos(from.x() + (to.x() - from.x()) * step / kSteps,
                               from.y() + (to.y() - from.y()) * step / kSteps);
                ::Sleep(25);
              }
              ::Sleep(from == to ? 0 : 250);
              button(MOUSEEVENTF_LEFTUP);
              ::Sleep(150);
            },
            InPixels(from), InPixels(to)),
        done.QuitClosure());
    done.Run();
    Wait(base::Milliseconds(400));
  }
#else
  // Presses at `from`, moves to `to`, and lets go. A drag can run a loop of
  // its own, so each step starts once the one before is done.
  static void Press(const gfx::Point& from, const gfx::Point& to) {
    ui_controls::EnableUIControls();
    base::RunLoop moved;
    ui_controls::SendMouseMoveNotifyWhenDone(from.x(), from.y(),
                                             moved.QuitClosure());
    moved.Run();
    base::RunLoop pressed;
    ui_controls::SendMouseEventsNotifyWhenDone(
        ui_controls::LEFT, ui_controls::DOWN, pressed.QuitClosure());
    pressed.Run();
    base::RunLoop dropped;
    Step(from, to, from == to ? kSteps : 0, dropped.QuitClosure());
    dropped.Run();
    Wait(base::Milliseconds(800));
  }
  static constexpr int kSteps = 16;
  static void Step(const gfx::Point& from,
                   const gfx::Point& to,
                   int step,
                   base::OnceClosure dropped) {
    if (step == kSteps) {
      ui_controls::SendMouseEventsNotifyWhenDone(
          ui_controls::LEFT, ui_controls::UP, std::move(dropped));
      return;
    }
    ++step;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE,
        base::BindOnce(
            [](gfx::Point from, gfx::Point to, int step,
               base::OnceClosure dropped) {
              ui_controls::SendMouseMoveNotifyWhenDone(
                  from.x() + (to.x() - from.x()) * step / kSteps,
                  from.y() + (to.y() - from.y()) * step / kSteps,
                  base::BindOnce(&Step, from, to, step, std::move(dropped)));
            },
            from, to, step, std::move(dropped)),
        base::Milliseconds(30));
  }
#endif
  static void Click(const views::View* view) {
    Press(MiddleOf(view), MiddleOf(view));
  }

  static views::View* CloseButtonOf(TabView* row) {
    for (views::View* child : row->children()) {
      if (views::IsViewClass<TabCloseButton>(child)) {
        return child;
      }
    }
    return nullptr;
  }

 private:
  // Rows sit still under a real pointer.
  gfx::ScopedAnimationDurationScaleMode instant_{
      gfx::ScopedAnimationDurationScaleMode::ZERO_DURATION};
};

IN_PROC_BROWSER_TEST_F(OneTabListMouseBrowserTest,
                       MANUAL_ClicksClosesAndDragsInTwoWindows) {
  Browser* first = browser();
  // A new window's command bar would lie over the rows.
  first->GetProfile()->GetPrefs()->SetBoolean(kCommandBarEnabledPref, false);
  std::vector<tabs::TabInterface*> tabs;
  for (int i = 0; i < 7; ++i) {
    tabs.push_back(Open(
        first, base::StringPrintf("data:text/html,<title>Page %d</title>", i)
                   .c_str()));
  }
  const auto by_row = [&](tabs::TabInterface* tab) {
    return TabsOf(first)->GetIndexOfTab(tab);
  };
  std::ranges::sort(tabs, {}, by_row);
  Pick(first, tabs[0]);
  Browser* second = OpenAnother(first);
  Pick(second, tabs[1]);
  // As narrow as they go, and side by side where the screen has the room.
  Place(first, gfx::Rect(0, 40, 480, 560));
  const gfx::Rect placed = ViewOf(first)->GetBoundsInScreen();
  const gfx::Rect screen =
      display::Screen::Get()->GetPrimaryDisplay().work_area();
  Place(second,
        gfx::Rect(std::min(placed.right(), screen.right() - placed.width()), 40,
                  480, 560));
  TabOrganizationController* organizer = TabOrganizationController::From(first);
  ASSERT_TRUE(organizer->MoveToNewTask(
      {*organizer->IdFor(tabs[5]), *organizer->IdFor(tabs[6])}, u"Trip"));
  Wait(base::Milliseconds(300));
  std::ranges::sort(tabs, {}, by_row);
  ExpectSameSidebars(first, second);
  // The task is above the Scratchpad.
  ASSERT_TRUE(tabs[0]->GetGroup() && tabs[1]->GetGroup());
  const tab_groups::TabGroupId task = *tabs[0]->GetGroup();

  Click(RowOf(second, tabs[4]));
  EXPECT_EQ(TabsOf(second)->GetActiveTab(), tabs[4]);
  EXPECT_NE(TabsOf(first)->GetActiveTab(), tabs[4]);
  // The page the first window shows, there and back.
  tabs::TabInterface* const shown = TabsOf(first)->GetActiveTab();
  Click(RowOf(second, shown));
  EXPECT_EQ(Shown(second), shown->GetContents());
  EXPECT_TRUE(IsHazed(first));
  SaveWindowScreenshot(first, "one-tab-list-page-elsewhere");
  Front(first);
  Click(RowOf(first, shown));
  EXPECT_EQ(Shown(first), shown->GetContents());
  EXPECT_TRUE(IsHazed(second));
  Front(second);
  Click(RowOf(second, tabs[4]));
  EXPECT_EQ(TabsOf(second)->GetActiveTab(), tabs[4]);
  ExpectSameSidebars(first, second);

  // The close button of a row.
  tabs::TabInterface* const closed = tabs[5];
  Press(MiddleOf(RowOf(second, closed)) + gfx::Vector2d(-10, 0),
        MiddleOf(RowOf(second, closed)) + gfx::Vector2d(-10, 0));
  const int count = TabsOf(first)->count();
  Click(CloseButtonOf(RowOf(second, closed)));
  EXPECT_EQ(TabsOf(first)->count(), count - 1);
  ExpectSameSidebars(first, second);

  // A drag up the sidebar, and one into the task.
  Press(MiddleOf(RowOf(second, tabs[4])),
        MiddleOf(RowOf(second, tabs[2])) - gfx::Vector2d(0, 8));
  EXPECT_LT(by_row(tabs[4]), by_row(tabs[2]));
  ExpectSameSidebars(first, second);
  Press(MiddleOf(RowOf(second, tabs[3])), MiddleOf(RowOf(second, tabs[1])));
  EXPECT_EQ(tabs[3]->GetGroup(), task);
  ExpectSameSidebars(first, second);
  SaveWindowScreenshot(first, "one-tab-list-first");
  SaveWindowScreenshot(second, "one-tab-list-second");

  // From the second window's sidebar into the first's.
  Press(MiddleOf(RowOf(second, tabs[2])), MiddleOf(RowOf(first, tabs[4])));
  Wait(base::Milliseconds(300));
  ExpectSameSidebars(first, second);
  EXPECT_EQ(TabsOf(first)->count(), count - 1);

  // Out to the desktop, into a window that shows the same tabs.
  Front(second);
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  Press(MiddleOf(RowOf(second, tabs[4])), gfx::Point(640, 700));
  Browser* out = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      if (!std::ranges::contains(known, window)) {
        out = window->GetBrowserForMigrationOnly();
      }
    }
    return out && TabsOf(out)->SharesListWith(TabsOf(first));
  }));
  Wait(base::Milliseconds(300));
  EXPECT_EQ(TabsOf(first)->count(), count - 1);
  EXPECT_EQ(Shown(out), tabs[4]->GetContents());
  ExpectSameSidebars(first, second);
  ExpectSameSidebars(first, out);
  SaveWindowScreenshot(out, "one-tab-list-dragged-out");
}
#endif  // BUILDFLAG(IS_WIN) || BUILDFLAG(IS_MAC)

// The switch turned on or off between two launches. The parameter is what it
// is after the restart.
class OneTabListSwitchedBrowserTest : public headless::HeadlessModeBrowserTest,
                                      public testing::WithParamInterface<bool> {
 protected:
  OneTabListSwitchedBrowserTest() {
    set_open_about_blank_on_browser_launch(false);
    one_list_.InitWithFeatureState(
        kUwOneTabList, GetTestPreCount() > 0 ? !GetParam() : GetParam());
  }

 private:
  base::test::ScopedFeatureList one_list_;
};

INSTANTIATE_TEST_SUITE_P(,
                         OneTabListSwitchedBrowserTest,
                         testing::Bool(),
                         [](const testing::TestParamInfo<bool>& on) {
                           return on.param ? "On" : "Off";
                         });

IN_PROC_BROWSER_TEST_P(OneTabListSwitchedBrowserTest, PRE_NoTabIsLost) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  SessionStartupPref::SetStartupPref(
      profile, SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(first, GURL(kMail)));
  Open(first, kIssues);
  Open(first, kNotes);
  tabs::TabInterface* music = Open(first, kMusic);
  TabsOf(first)->SetTabPinned(TabsOf(first)->GetIndexOfTab(music), true);
  TabOrganizationController* organizer = TabOrganizationController::From(first);
  ASSERT_TRUE(organizer->MoveToNewTask(
      {*organizer->IdFor(TabsAt(first, kMail).front()),
       *organizer->IdFor(TabsAt(first, kIssues).front())},
      u"Trip"));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !TabsAt(second, kNotes).empty(); }));
  Pick(first, TabsAt(first, kMail).front());
  Pick(second, TabsAt(second, kIssues).front());
  // Opened in the window that does not lead the list, next to the selected
  // tab, so in the task.
  Open(second, kIssue);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !TabsAt(first, kIssue).empty(); }));
  // Lets the session take the windows' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_P(OneTabListSwitchedBrowserTest, NoTabIsLost) {
  std::vector<Browser*> windows;
  ASSERT_TRUE(base::test::RunUntil([&] {
    windows.clear();
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      windows.push_back(window->GetBrowserForMigrationOnly());
    }
    return windows.size() == 2u &&
           std::ranges::all_of(windows, [](Browser* window) {
             return std::ranges::all_of(
                 std::vector<const char*>{kMail, kIssues, kIssue, kNotes,
                                          kMusic},
                 [&](const char* url) {
                   return TabsAt(window, url).size() == 1u;
                 });
           });
  }));
  base::RunLoop().RunUntilIdle();
  SCOPED_TRACE(Describe(windows));
  std::vector<std::string> selected;
  for (Browser* window : windows) {
    // One of each, none doubled, with the task and the pin as they were.
    EXPECT_EQ(TabsOf(window)->count(), 5);
    EXPECT_EQ(TabsOf(window)->IndexOfFirstNonPinnedTab(), 1);
    EXPECT_EQ(TabsAt(window, kMusic),
              std::vector{TabsOf(window)->GetTabAtIndex(0)});
    const std::vector<tab_groups::TabGroupId> tasks =
        TabsOf(window)->group_model()->ListTabGroups();
    ASSERT_EQ(tasks.size(), 1u);
    const TabGroup* task =
        TabsOf(window)->group_model()->GetTabGroup(tasks.front());
    EXPECT_EQ(task->visual_data()->title(), u"Trip");
    EXPECT_EQ(task->tab_count(), 3);
    selected.push_back(
        TabsOf(window)->GetActiveWebContents()->GetLastCommittedURL().spec());
  }
  EXPECT_EQ(TabsOf(windows[0])->SharesListWith(TabsOf(windows[1])), GetParam());
  std::ranges::sort(selected);
  std::vector<std::string> expected = {GURL(kIssues).spec(),
                                       GURL(kMail).spec()};
  std::ranges::sort(expected);
  EXPECT_EQ(selected, expected);
}

}  // namespace
}  // namespace uw
