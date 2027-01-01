// Copyright 2026 The uw Authors. All rights reserved.

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/raw_ptr.h"
#include "base/run_loop.h"
#include "base/strings/string_util.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/test/scoped_feature_list.h"
#include "base/test/test_future.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/actor/actor_task.h"
#include "chrome/browser/actor/enterprise_policy_checker.h"
#include "chrome/browser/autocomplete/tab_matcher_desktop.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/performance_manager/policies/discard_eligibility_policy.h"
#include "chrome/browser/performance_manager/policies/page_discarding_helper.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_active_state_manager/browser_active_state_manager.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_features.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/find_bar/find_bar.h"
#include "chrome/browser/ui/find_bar/find_bar_controller.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tab_ui_helper.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_group_model.h"
#include "chrome/browser/ui/tabs/tab_menu_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_view.h"
#include "chrome/browser/ui/webui/metrics_reporter/mock_metrics_reporter.h"
#include "chrome/browser/ui/webui/tab_search/tab_search.mojom.h"
#include "chrome/browser/ui/webui/tab_search/tab_search_page_handler.h"
#include "chrome/browser/ui/webui/tab_search/tab_search_ui.h"
#include "chrome/browser/ui/webui/webui_embedding_context.h"
#include "chrome/common/actor.mojom.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/actor/core/task_source_info.h"
#include "components/actor/public/mojom/actor_types.mojom.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/favicon/core/favicon_driver.h"
#include "components/performance_manager/performance_manager_tab_helper.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tab_groups/tab_group_color.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_group.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "content/public/test/test_web_ui.h"
#include "mojo/public/cpp/bindings/pending_receiver.h"
#include "mojo/public/cpp/bindings/pending_remote.h"
#include "mojo/public/cpp/bindings/receiver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "net/test/embedded_test_server/http_request.h"
#include "net/test/embedded_test_server/http_response.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "ui/base/base_window.h"
#include "ui/base/window_open_disposition.h"
#include "ui/events/keycodes/dom/dom_code.h"
#include "ui/events/keycodes/dom/dom_key.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "url/gurl.h"
#include "uw/browser/agent/run_window.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/browser/tab_organization/shared_tree.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/ui/views/command_bar/command_bar.h"
#include "uw/browser/ui/views/pins/inactive_pin_overlay.h"
#include "uw/browser/workspaces/workspace_list.h"
#include "uw/browser/workspaces/workspace_window.h"

namespace uw {
namespace {

constexpr char kMail[] = "data:text/html,<title>Mail</title>";
constexpr char kIssues[] = "data:text/html,<title>Issues</title>";
constexpr char kIssue[] = "data:text/html,<title>Issue 412</title>";
constexpr char kNotes[] = "data:text/html,<title>Notes</title><input id=f>";
constexpr char kTypeIntoNotes[] =
    "document.getElementById('f').value = 'half-typed'";
constexpr char kNotesInput[] = "document.getElementById('f').value";

TabOrganizationController* ControllerOf(Browser* window) {
  return TabOrganizationController::From(window);
}

// Whether `tab` is a blank tab its window opened with and nobody used. Only
// that window shows it.
bool IsUnusedBlank(Browser* window, const tabs::TabInterface* tab) {
  const std::optional<PageId> id = ControllerOf(window)->IdFor(tab);
  return id && std::ranges::any_of(GetAllBrowserWindowInterfaces(),
                                   [&](BrowserWindowInterface* other) {
                                     const auto* controller =
                                         TabOrganizationController::From(other);
                                     return controller &&
                                            controller->unused_blank() == id;
                                   });
}

// Whether `window` has the live page of `tab`. One window at most does.
bool IsLiveIn(Browser* window, const tabs::TabInterface* tab) {
  return !TabOrganizationController::IsCopy(tab) &&
         window->tab_strip_model()->HoldsPage(tab);
}

bool IsUnloaded(const tabs::TabInterface* tab) {
  return SharedTree::IsUnloaded(tab->GetContents());
}

// Each regular tab of `window`, in order: its address, its task's title, or
// "-" for the Scratchpad, with "folded" when the task is, and its depth. Leaves
// out unused blank tabs.
std::vector<std::string> Layout(Browser* window) {
  TabStripModel* tabs = window->tab_strip_model();
  std::vector<std::string> rows;
  for (int i = tabs->IndexOfFirstNonPinnedTab(); i < tabs->count(); ++i) {
    tabs::TabInterface* tab = tabs->GetTabAtIndex(i);
    if (IsUnusedBlank(window, tab)) {
      continue;
    }
    std::string task = "-";
    if (const std::optional<tab_groups::TabGroupId> group = tab->GetGroup()) {
      const tab_groups::TabGroupVisualData* visuals =
          tabs->group_model()->GetTabGroup(*group)->visual_data();
      task = base::UTF16ToUTF8(visuals->title()) +
             (visuals->is_collapsed() ? " folded" : "");
    }
    rows.push_back(base::StringPrintf(
        "%s %s %d", tab->GetContents()->GetLastCommittedURL().spec().c_str(),
        task.c_str(), ControllerOf(window)->DepthFor(tab)));
  }
  return rows;
}

// `window`'s tab for the page at `url`.
tabs::TabInterface* TabAt(Browser* window, const char* url) {
  TabStripModel* tabs = window->tab_strip_model();
  for (int i = 0; i < tabs->count(); ++i) {
    if (tabs->GetWebContentsAt(i)->GetLastCommittedURL() == GURL(url)) {
      return tabs->GetTabAtIndex(i);
    }
  }
  return nullptr;
}

bool InStep(Browser* one, Browser* two) {
  return Layout(one) == Layout(two);
}

void SelectByClick(Browser* window, tabs::TabInterface* tab) {
  window->tab_strip_model()->ActivateTabAt(
      window->tab_strip_model()->GetIndexOfTab(tab),
      TabStripUserGestureDetails(
          TabStripUserGestureDetails::GestureType::kMouse));
}

// Brings `window` to the front, as a click on it would. A headless window
// stays active once shown, so it is made inactive first.
void Focus(Browser* window) {
  BrowserActiveStateManager::From(window)->DidBecomeInactive();
  window->GetWindow()->Activate();
}

views::View* FindRow(views::View* view, const tabs::TabInterface* tab) {
  if (auto* row = views::AsViewClass<TabView>(view);
      row && row->GetTabInterface() == tab) {
    return row;
  }
  for (views::View* child : view->children()) {
    if (views::View* row = FindRow(child, tab)) {
      return row;
    }
  }
  return nullptr;
}

// The row in `window`'s tab strip that shows `tab`.
views::View* RowOf(Browser* window, const tabs::TabInterface* tab) {
  return FindRow(BrowserView::GetBrowserViewForBrowser(window), tab);
}

bool IsOpen(BrowserWindowInterface* window) {
  return std::ranges::contains(GetAllBrowserWindowInterfaces(), window);
}

// The window opened since `known` were, or null.
Browser* NewWindow(const std::vector<BrowserWindowInterface*>& known) {
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    if (!std::ranges::contains(known, window)) {
      return window->GetBrowserForMigrationOnly();
    }
  }
  return nullptr;
}

// How many of the tabs `window` shows are on the new tab page.
int BlankTabs(Browser* window) {
  int blank = 0;
  for (int i = 0; i < window->tab_strip_model()->count(); ++i) {
    if (ControllerOf(window)->IsHidden(
            window->tab_strip_model()->GetTabAtIndex(i))) {
      continue;
    }
    const GURL& url =
        window->tab_strip_model()->GetWebContentsAt(i)->GetVisibleURL();
    if (url.SchemeIs("chrome") &&
        (url.host() == "newtab" || url.host() == "new-tab-page")) {
      ++blank;
    }
  }
  return blank;
}

// How many of `window`'s tabs show `url`.
int Count(Browser* window, const char* url) {
  int count = 0;
  for (int i = 0; i < window->tab_strip_model()->count(); ++i) {
    if (window->tab_strip_model()->GetWebContentsAt(i)->GetLastCommittedURL() ==
        GURL(url)) {
      ++count;
    }
  }
  return count;
}

// How many tabs of `windows` hold the live page of `url`, not a copy.
int LivePages(const std::vector<Browser*>& windows, const char* url) {
  int live = 0;
  for (Browser* window : windows) {
    for (int i = 0; i < window->tab_strip_model()->count(); ++i) {
      tabs::TabInterface* tab = window->tab_strip_model()->GetTabAtIndex(i);
      if (tab->GetContents()->GetLastCommittedURL() == GURL(url) &&
          IsLiveIn(window, tab)) {
        ++live;
      }
    }
  }
  return live;
}

// Whether `page`'s row shows the page's own icon, not the default one.
bool ShowsIcon(content::WebContents* page) {
  favicon::FaviconDriver* icons =
      favicon::ContentFaviconDriver::FromWebContents(page);
  return icons && icons->FaviconIsValid() && !icons->GetFavicon().IsEmpty();
}

// `window`'s tab for the page with an icon, whatever port it was served on.
tabs::TabInterface* IconPageIn(BrowserWindowInterface* window) {
  TabStripModel* tabs = window->GetTabStripModel();
  for (int i = 0; i < tabs->count(); ++i) {
    if (tabs->GetWebContentsAt(i)->GetLastCommittedURL().path() ==
        "/favicon/page_with_favicon.html") {
      return tabs->GetTabAtIndex(i);
    }
  }
  return nullptr;
}

// Whether `window`'s row for `tab` shows the title and icon of `tab`'s page,
// and the icon is the page's own.
bool RowShowsItsPage(Browser* window, tabs::TabInterface* tab) {
  const TabView* row = views::AsViewClass<TabView>(RowOf(window, tab));
  TabUIHelper* shown = TabUIHelper::From(tab);
  return row && ShowsIcon(tab->GetContents()) &&
         row->data().title == shown->GetTitle() &&
         row->data().favicon == shown->GetFavicon();
}

// `profile`'s windows that show.
std::vector<Browser*> ShownWindows(Profile* profile) {
  std::vector<Browser*> shown;
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    if (window->GetProfile() == profile && window->GetWindow()->IsVisible()) {
      shown.push_back(window->GetBrowserForMigrationOnly());
    }
  }
  return shown;
}

// The window of `windows` whose selected tab shows `url`, or null.
Browser* Selecting(const std::vector<Browser*>& windows, const char* url) {
  for (Browser* window : windows) {
    content::WebContents* selected =
        window->tab_strip_model()->GetActiveWebContents();
    if (selected && selected->GetLastCommittedURL() == GURL(url)) {
      return window;
    }
  }
  return nullptr;
}

// The windows' tabs, with each one's page id, whether it holds a copy, its
// task's name and key, and the selected tab, for a failure message.
std::string Layouts(const std::vector<Browser*>& windows) {
  std::string text;
  for (Browser* window : windows) {
    text += "window:\n";
    TabStripModel* tabs = window->tab_strip_model();
    for (int i = 0; i < tabs->count(); ++i) {
      tabs::TabInterface* tab = tabs->GetTabAtIndex(i);
      const std::optional<PageId> id = ControllerOf(window)->IdFor(tab);
      std::string task = "-";
      if (const std::optional<tab_groups::TabGroupId> group = tab->GetGroup()) {
        task = "\"" +
               base::UTF16ToUTF8(tabs->group_model()
                                     ->GetTabGroup(*group)
                                     ->visual_data()
                                     ->title()) +
               "\" " + ControllerOf(window)->KeyOf(*group);
      }
      text += base::StringPrintf(
          "  %s %s%s %s%s\n",
          tab->GetContents()->GetLastCommittedURL().spec().c_str(),
          id ? id->value().c_str() : "-", IsLiveIn(window, tab) ? "" : " copy",
          task.c_str(), i == tabs->active_index() ? " selected" : "");
    }
  }
  return text;
}

// Whether `window`'s tabs, pinned ones aside, are in its tree's order.
bool InTreeOrder(Browser* window) {
  TabOrganizationController* controller = ControllerOf(window);
  TabStripModel* tabs = window->tab_strip_model();
  std::vector<PageId> strip;
  for (int i = tabs->IndexOfFirstNonPinnedTab(); i < tabs->count(); ++i) {
    if (const std::optional<PageId> id =
            controller->IdFor(tabs->GetTabAtIndex(i))) {
      strip.push_back(*id);
    }
  }
  std::vector<PageId> tree;
  for (const Page& page : controller->tree().pages()) {
    tree.push_back(page.id);
  }
  return strip == tree;
}

// The items after New Task or New Window in the submenu that `command` opens
// in `menu`, or none without that submenu.
std::vector<std::u16string> ItemsOf(ui::SimpleMenuModel& menu, int command) {
  std::vector<std::u16string> items;
  const std::optional<size_t> row = menu.GetIndexOfCommandId(command);
  if (!row) {
    return items;
  }
  ui::MenuModel* submenu = menu.GetSubmenuModelAt(*row);
  for (size_t i = 1; i < submenu->GetItemCount(); ++i) {
    if (submenu->GetTypeAt(i) == ui::MenuModel::TYPE_COMMAND) {
      items.push_back(submenu->GetLabelAt(i));
    }
  }
  return items;
}

// A tab search page that only listens.
class QuietTabSearchPage : public tab_search::mojom::Page {
 public:
  mojo::PendingRemote<tab_search::mojom::Page> Remote() {
    return receiver_.BindNewPipeAndPassRemote();
  }

  // tab_search::mojom::Page:
  void HostWindowChanged() override {}
  void TabsChanged(tab_search::mojom::ProfileDataPtr) override {}
  void TabUpdated(tab_search::mojom::TabUpdateInfoPtr) override {}
  void TabsRemoved(tab_search::mojom::TabsRemovedInfoPtr) override {}
  void TabUnsplit() override {}

 private:
  mojo::Receiver<tab_search::mojom::Page> receiver_{this};
};

// Runs each test with one list of tabs for the windows on a workspace, and with
// copies of each other's tabs.
class SharedTabsBrowserTest : public headless::HeadlessModeBrowserTest,
                              public testing::WithParamInterface<bool> {
 public:
  SharedTabsBrowserTest() {
    one_list_.InitWithFeatureState(kUwOneTabList, GetParam());
  }

  void SetUpOnMainThread() override {
    headless::HeadlessModeBrowserTest::SetUpOnMainThread();
    // A page that counts in its title, as a timer does.
    embedded_test_server()->RegisterRequestHandler(base::BindRepeating(
        [](const net::test_server::HttpRequest& request)
            -> std::unique_ptr<net::test_server::HttpResponse> {
          if (request.relative_url != "/timer") {
            return nullptr;
          }
          auto response =
              std::make_unique<net::test_server::BasicHttpResponse>();
          response->set_content_type("text/html");
          response->set_content(
              "<title>0</title><script>let n = 0;"
              "setInterval(() => document.title = ++n, 1000)</script>");
          return response;
        }));
    ASSERT_TRUE(embedded_test_server()->Start());
  }

 protected:
  // Waits until `page` has loaded and gone quiet, from when Memory Saver
  // counts its title changes out of sight as work, and for one more change.
  static void WaitUntilAtWork(content::WebContents* page) {
    ASSERT_TRUE(base::test::RunUntil([&] {
      base::WeakPtr<performance_manager::PageNode> node = performance_manager::
          PerformanceManager::GetPrimaryPageNodeForWebContents(page);
      return node &&
             node->GetLoadingState() ==
                 performance_manager::PageNode::LoadingState::kLoadedIdle;
    }));
    const std::u16string title = page->GetTitle();
    ASSERT_TRUE(
        base::test::RunUntil([&] { return page->GetTitle() != title; }));
  }

  tabs::TabInterface* Open(Browser* window,
                           const char* url,
                           bool select = false) {
    content::WebContents* page =
        chrome::AddAndReturnTabAt(window, GURL(url), -1, select);
    EXPECT_TRUE(content::WaitForLoadStop(page));
    base::RunLoop().RunUntilIdle();
    return window->tab_strip_model()->GetTabForWebContents(page);
  }

 private:
  base::test::ScopedFeatureList one_list_;
};

std::string ModeName(const testing::TestParamInfo<bool>& mode) {
  return mode.param ? "OneList" : "Copies";
}

INSTANTIATE_TEST_SUITE_P(, SharedTabsBrowserTest, testing::Bool(), &ModeName);

// Starts with no blank tab of the test's own, so the session alone decides
// what each window shows after a restart.
class SharedTabsRestartBrowserTest : public SharedTabsBrowserTest {
 public:
  SharedTabsRestartBrowserTest() {
    set_open_about_blank_on_browser_launch(false);
  }
};

INSTANTIATE_TEST_SUITE_P(,
                         SharedTabsRestartBrowserTest,
                         testing::Bool(),
                         &ModeName);

// A page still loading in a tab that moves to a new window, from a window that
// then closes, loads there. Chromium's navigation kept a pointer to the window
// it started in after that window was gone (T402).
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       APageLoadingWhenItsWindowClosesLoadsInItsNewWindow) {
  Browser* first = browser();
  NavigateParams params(first, embedded_test_server()->GetURL("/slow?2"),
                        ui::PAGE_TRANSITION_LINK);
  params.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
  Navigate(&params);
  content::WebContents* page = params.navigated_or_inserted_contents;
  ASSERT_TRUE(page);
  ASSERT_TRUE(page->IsLoading());
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  chrome::MoveTabsToNewWindow(
      first, {first->tab_strip_model()->GetIndexOfWebContents(page)});
  Browser* own = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    own = NewWindow(known);
    return own && own->tab_strip_model()->GetIndexOfWebContents(page) !=
                      TabStripModel::kNoTab;
  }));
  CloseBrowserSynchronously(first);

  EXPECT_TRUE(content::WaitForLoadStop(page));
  EXPECT_EQ(page->GetLastCommittedURL().path(), "/slow");
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, WindowsOnAWorkspaceShowOneTree) {
  Browser* first = browser();
  Open(first, kMail);
  Open(first, kIssues);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Layout(second).size() == 3u && InStep(first, second); }));

  // A tab opened in either window shows in the other.
  Open(second, kIssue);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return Layout(first).size() == 4u && InStep(first, second); }));

  // A task made in one window, renamed in the other, and folded in the first.
  const std::optional<PageId> mail =
      ControllerOf(first)->IdFor(TabAt(first, kMail));
  const std::optional<PageId> issues =
      ControllerOf(first)->IdFor(TabAt(first, kIssues));
  ASSERT_TRUE(mail && issues);
  ASSERT_TRUE(ControllerOf(first)->MoveToNewTask({*mail, *issues}, u"Trip"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) && TabAt(second, kMail)->GetGroup();
  }));
  EXPECT_NE(Layout(second)[0].find(" Trip "), std::string::npos);

  TabStripModel* second_tabs = second->tab_strip_model();
  const tab_groups::TabGroupId copy = *TabAt(second, kMail)->GetGroup();
  second_tabs->ChangeTabGroupVisuals(
      copy, tab_groups::TabGroupVisualData(
                u"Lisbon", tab_groups::TabGroupColorId::kGreen));
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  EXPECT_NE(Layout(first)[0].find(" Lisbon "), std::string::npos);

  const tab_groups::TabGroupId task = *TabAt(first, kMail)->GetGroup();
  first->tab_strip_model()->ChangeTabGroupVisuals(
      task, tab_groups::TabGroupVisualData(u"Lisbon",
                                           tab_groups::TabGroupColorId::kGreen,
                                           /*is_collapsed=*/true));
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  EXPECT_NE(Layout(second)[0].find(" Lisbon folded "), std::string::npos);

  // Nesting in one window indents the other. A tab opened in the background
  // goes right under the selected tab, so Issues is above Mail.
  ASSERT_TRUE(ControllerOf(first)->Nest(*mail));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) &&
           ControllerOf(second)->DepthFor(TabAt(second, kMail)) == 1;
  }));

  // Closing a copy closes the page in every window, and its child moves up.
  second_tabs->CloseWebContentsAt(
      second_tabs->GetIndexOfTab(TabAt(second, kIssues)),
      TabCloseTypes::CLOSE_USER_GESTURE);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !TabAt(first, kIssues) && InStep(first, second); }));
  EXPECT_EQ(ControllerOf(first)->DepthFor(TabAt(first, kMail)), 0);
}

// A task moved with Move Tabs to Another Window to a window on the workspace
// that shows a copy of it, behind a tab that goes there alone, keeps the
// tree's order there. The lone tab arrives first, so the window puts its tabs
// in order before its copy of the task closes, while it has two groups for the
// task: the copy's and the one that came. The order went by the copy's, listed
// first, and once the copy closed the task's group stayed at the end, below
// the Scratchpad (T418, found by T404's random runs).
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ATaskMovedBehindALoneTabKeepsTheTreesOrder) {
  Browser* first = browser();
  Browser* second = CreateBrowser(first->GetProfile());
  constexpr char kTrip[] = "data:text/html,<title>Trip</title>";
  constexpr char kHotel[] = "data:text/html,<title>Hotel</title>";
  Open(first, kMail);
  Open(first, kIssues);
  Open(first, kHotel);
  Open(second, kTrip);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(first, kTrip) && InStep(first, second); }));
  TabOrganizationController* controller = ControllerOf(first);
  ASSERT_TRUE(
      controller->MoveToNewTask({*controller->IdFor(TabAt(first, kTrip)),
                                 *controller->IdFor(TabAt(first, kHotel))},
                                u"Travel"));
  ASSERT_TRUE(
      controller->MoveToNewTask({*controller->IdFor(TabAt(first, kMail)),
                                 *controller->IdFor(TabAt(first, kIssues))},
                                u"Work"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return TabAt(second, kMail)->GetGroup() && InStep(first, second);
  })) << Layouts({first, second});

  // The copy of Trip goes alone, out of its task, and Work goes whole.
  TabStripModel* tabs = first->tab_strip_model();
  std::vector<int> moved = {tabs->GetIndexOfTab(TabAt(first, kTrip)),
                            tabs->GetIndexOfTab(TabAt(first, kMail)),
                            tabs->GetIndexOfTab(TabAt(first, kIssues))};
  std::ranges::sort(moved);
  chrome::MoveTabsToExistingWindow(first, second, moved);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return InTreeOrder(first) && InTreeOrder(second) && InStep(first, second);
  })) << Layouts({first, second});
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, AnotherWorkspaceShowsNoneOfIt) {
  Browser* first = browser();
  Open(first, kMail);
  WorkspaceList& list = WorkspaceList::Get();
  const std::string personal =
      list.Add("Personal", std::string(list.UnusedIcon()),
               first->GetProfile()->GetBaseName());
  BrowserWindowInterface* partner = nullptr;
  WorkspaceWindow::From(first)->WithPartner(
      personal,
      base::BindOnce([](BrowserWindowInterface** partner,
                        BrowserWindowInterface* opened) { *partner = opened; },
                     &partner));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return partner && partner->GetTabStripModel()->count() == 1; }));
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(TabAt(partner->GetBrowserForMigrationOnly(), kMail));
  EXPECT_EQ(Layout(first).size(), 2u);
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, SelectingACopyBringsItsLivePage) {
  Browser* first = browser();
  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), kTypeIntoNotes));
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  tabs::TabInterface* copy = TabAt(second, kNotes);
  ASSERT_FALSE(IsLiveIn(second, copy));

  SelectByClick(second, copy);
  ASSERT_TRUE(base::test::RunUntil([&] { return IsLiveIn(second, copy); }));
  EXPECT_FALSE(IsLiveIn(first, notes));
  EXPECT_EQ("half-typed", content::EvalJs(copy->GetContents(), kNotesInput));
  // The first window still has it selected, so it shows the hazed view.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return InactivePinOverlay::From(first)->GetShownView(); }));

  ControllerOf(first)->BringLivePage(notes);
  ASSERT_TRUE(base::test::RunUntil([&] { return IsLiveIn(first, notes); }));
  EXPECT_EQ("half-typed", content::EvalJs(notes->GetContents(), kNotesInput));
  EXPECT_FALSE(InactivePinOverlay::From(first)->GetShownView());
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       FocusingTheWindowBringsItsLivePage) {
  Browser* first = browser();
  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), kTypeIntoNotes));
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  SelectByClick(second, TabAt(second, kNotes));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return InactivePinOverlay::From(first)->GetShownView(); }));

  Focus(first);

  ASSERT_TRUE(base::test::RunUntil([&] { return IsLiveIn(first, notes); }));
  EXPECT_EQ("half-typed", content::EvalJs(notes->GetContents(), kNotesInput));
  EXPECT_FALSE(InactivePinOverlay::From(first)->GetShownView());
  EXPECT_TRUE(InactivePinOverlay::From(second)->GetShownView());
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, ACopyFollowsItsLivePage) {
  Browser* first = browser();
  tabs::TabInterface* notes = Open(first, kNotes);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  ASSERT_TRUE(
      content::ExecJs(notes->GetContents(), "document.title = 'Plans'"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return TabAt(second, kNotes)->GetContents()->GetTitle() == u"Plans";
  }));
}

// A tab opened in one window shows its page's title in the other window's
// row, though the copy there was made before the page had loaded.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, ACopysRowShowsItsPagesTitle) {
  Browser* first = browser();
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));

  Open(first, kMail, /*select=*/true);
  ASSERT_TRUE(base::test::RunUntil([&] {
    const tabs::TabInterface* copy = TabAt(second, kMail);
    return copy && copy->GetContents()->GetTitle() == u"Mail";
  }));
  EXPECT_TRUE(base::test::RunUntil([&] {
    const TabView* row =
        views::AsViewClass<TabView>(RowOf(second, TabAt(second, kMail)));
    return row && row->data().title == u"Mail";
  }));
}

// A copy's row shows its page's icon too, once the page has one.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, ACopysRowShowsItsPagesIcon) {
  Browser* first = browser();
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));

  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);
  ASSERT_TRUE(content::NavigateToURL(
      notes->GetContents(),
      embedded_test_server()->GetURL("/favicon/page_with_favicon.html")));
  EXPECT_TRUE(base::test::RunUntil([&] {
    tabs::TabInterface* copy = IconPageIn(second);
    return copy && !IsLiveIn(second, copy) && RowShowsItsPage(second, copy);
  }));
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, ReloadInACopyRunsInTheLivePage) {
  Browser* first = browser();
  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  tabs::TabInterface* copy = TabAt(second, kNotes);
  // Selected without a click, while the first window shows it, so it stays a
  // copy.
  second->tab_strip_model()->ActivateTabAt(
      second->tab_strip_model()->GetIndexOfTab(copy));
  base::RunLoop().RunUntilIdle();
  ASSERT_FALSE(IsLiveIn(second, copy));

  chrome::ExecuteCommand(second, IDC_RELOAD);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsLiveIn(second, copy) && !IsLiveIn(first, notes); }));
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       AnUnloadedPageLoadsInTheWindowThatPicksIt) {
  Browser* first = browser();
  const std::string url = embedded_test_server()->GetURL("/title1.html").spec();
  tabs::TabInterface* live = Open(first, url.c_str());
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  const PageId id = ControllerOf(first)->IdFor(live).value();

  base::WeakPtr<performance_manager::PageNode> node =
      performance_manager::PerformanceManager::GetPrimaryPageNodeForWebContents(
          live->GetContents());
  ASSERT_TRUE(node);
  ASSERT_TRUE(performance_manager::policies::PageDiscardingHelper::GetFromGraph(
                  performance_manager::PerformanceManager::GetGraph())
                  ->ImmediatelyDiscardMultiplePages(
                      {node.get()},
                      performance_manager::policies::DiscardEligibilityPolicy::
                          DiscardReason::PROACTIVE));
  EXPECT_TRUE(live->GetContents()->WasDiscarded());
  EXPECT_TRUE(IsLiveIn(first, live));
  EXPECT_TRUE(ControllerOf(first)->IdFor(live) == id);
  EXPECT_TRUE(InStep(first, second));

  tabs::TabInterface* copy = TabAt(second, url.c_str());
  ASSERT_TRUE(copy && !IsLiveIn(second, copy));
  SelectByClick(second, copy);
  EXPECT_TRUE(base::test::RunUntil([&] {
    content::WebContents* page = copy->GetContents();
    return IsLiveIn(second, copy) && !IsLiveIn(first, live) &&
           !page->GetController().NeedsReload() && !page->IsLoading() &&
           page->GetPrimaryMainFrame()->IsRenderFrameLive();
  }));
  EXPECT_TRUE(ControllerOf(second)->IdFor(copy) == id);
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, PrivateWindowsKeepTheirOwnTabs) {
  Browser* first = browser();
  Open(first, kMail);
  Browser* private_window = CreateIncognitoBrowser(first->GetProfile());
  Open(private_window, kIssues);
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(TabAt(private_window, kMail));
  EXPECT_FALSE(TabAt(first, kIssues));
}

// A page whose Find was open goes on to another window, and the window it left
// closes. The page kept the first window's find bar for Find's focus, and the
// second window's find bar used it after it was gone (T409).
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       FindGoesWithAPageToAnotherWindow) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  tabs::TabInterface* mail = Open(first, kMail, /*select=*/true);
  tabs::TabInterface* issues = Open(first, kIssues);
  chrome::Find(first);
  // Leaving the tab hides its find bar and keeps Find's focus with the page.
  first->tab_strip_model()->ActivateTabAt(
      first->tab_strip_model()->GetIndexOfTab(issues));
  ASSERT_NE(first->tab_strip_model()->GetActiveTab(), mail);
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  SelectByClick(second, TabAt(second, kMail));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsLiveIn(second, TabAt(second, kMail)); }));
  CloseBrowserSynchronously(first);

  TabStripModel* tabs = second->tab_strip_model();
  tabs->ActivateTabAt(tabs->GetIndexOfTab(TabAt(second, kIssues)));
  tabs->ActivateTabAt(tabs->GetIndexOfTab(TabAt(second, kMail)));
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(
      second->GetFeatures().GetFindBarController()->find_bar()->IsFindBarVisible());
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ClosingOneOfTwoWindowsClosesNoTab) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), kTypeIntoNotes));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));

  CloseBrowserSynchronously(first);
  tabs::TabInterface* kept = TabAt(second, kNotes);
  ASSERT_TRUE(kept);
  // The second window took the live page, half-typed input and all.
  EXPECT_TRUE(IsLiveIn(second, kept));
  EXPECT_EQ("half-typed", content::EvalJs(kept->GetContents(), kNotesInput));
  // Cmd+Shift+T has no window to bring back.
  for (const auto& entry :
       TabRestoreServiceFactory::GetForProfile(profile)->entries()) {
    EXPECT_NE(entry->type, sessions::tab_restore::WINDOW);
  }
}

// Closes `window` the first time `strip` reports a new tab, while the strip is
// still reporting it, as a window's partner closing on the way does.
class CloseOnInsert : public TabStripModelObserver {
 public:
  CloseOnInsert(TabStripModel* strip, BrowserWindowInterface* window)
      : window_(window) {
    strip->AddObserver(this);
  }

  // TabStripModelObserver:
  void OnTabStripModelChanged(TabStripModel*,
                              const TabStripModelChange& change,
                              const TabStripSelectionChange&) override {
    if (change.type() == TabStripModelChange::kInserted && window_) {
      std::exchange(window_, nullptr)->GetWindow()->Close();
    }
  }

 private:
  raw_ptr<BrowserWindowInterface> window_;
};

// A window that closes while another window on its workspace reports a change
// hands its live pages over once that change is done. Handing them over during
// it crashed uw (T413).
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       AWindowClosingWhileAnotherChangesHandsOverAfter) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), kTypeIntoNotes));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));

  CloseOnInsert closer(second->tab_strip_model(), first);
  Open(second, kIssues);
  ASSERT_TRUE(base::test::RunUntil([&] { return !IsOpen(first); }));
  tabs::TabInterface* kept = TabAt(second, kNotes);
  ASSERT_TRUE(kept);
  EXPECT_TRUE(IsLiveIn(second, kept));
  EXPECT_EQ("half-typed", content::EvalJs(kept->GetContents(), kNotesInput));
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       TheLastWindowKeepsItsTabsUntilAnotherShowsThem) {
  Profile* profile = browser()->GetProfile();
  // A private window, so the app keeps a window of its own.
  CreateIncognitoBrowser(profile);
  Browser* first = browser();
  Open(first, kMail);
  content::WebContents* timer = chrome::AddAndReturnTabAt(
      first, embedded_test_server()->GetURL("/timer"), -1, false);
  WaitUntilAtWork(timer);
  const GURL timer_url = timer->GetLastCommittedURL();

  // Closing it hides it. The page doing nothing unloads, and the timer
  // keeps counting.
  first->GetWindow()->Close();
  WorkspaceWindow* kept = WorkspaceWindow::From(first);
  ASSERT_TRUE(base::test::RunUntil([&] { return kept->keeper(); }));
  EXPECT_TRUE(IsOpen(first));
  EXPECT_FALSE(first->GetWindow()->IsVisible());
  EXPECT_TRUE(IsUnloaded(TabAt(first, kMail)));
  EXPECT_FALSE(
      IsUnloaded(first->tab_strip_model()->GetTabForWebContents(timer)));

  // A new window on the workspace shows the tabs, takes the timer live, and
  // the kept window closes.
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !IsOpen(first) && TabAt(second, kMail); }));
  tabs::TabInterface* counting = nullptr;
  for (int i = 0; i < second->tab_strip_model()->count(); ++i) {
    if (second->tab_strip_model()->GetWebContentsAt(i)->GetLastCommittedURL() ==
        timer_url) {
      counting = second->tab_strip_model()->GetTabAtIndex(i);
    }
  }
  ASSERT_TRUE(counting);
  EXPECT_TRUE(IsLiveIn(second, counting));
  EXPECT_FALSE(IsUnloaded(counting));
  // The unloaded page loads again once selected.
  tabs::TabInterface* mail = TabAt(second, kMail);
  SelectByClick(second, mail);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !IsUnloaded(mail) && mail->GetContents()->GetTitle() == u"Mail";
  }));
}

// A page no window holds, as one unloaded while the last window was kept,
// loads where it is selected, and the hazed view over it goes.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       APageNoWindowHoldsLoadsWithoutTheHazedView) {
  Profile* profile = browser()->GetProfile();
  CreateIncognitoBrowser(profile);
  Browser* first = browser();
  Open(first, kMail);
  first->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return WorkspaceWindow::From(first)->keeper(); }));
  ASSERT_TRUE(IsUnloaded(TabAt(first, kMail)));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !IsOpen(first) && TabAt(second, kMail); }));
  // A tab opened here closes the window's unused blank tab now, so selecting
  // Mail is the last change to the tab strip.
  Open(second, kIssues, /*select=*/true);
  tabs::TabInterface* mail = TabAt(second, kMail);
  ASSERT_TRUE(IsUnloaded(mail));

  SelectByClick(second, mail);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !IsUnloaded(mail) && mail->GetContents()->GetTitle() == u"Mail";
  }));
  EXPECT_FALSE(InactivePinOverlay::From(second)->GetShownView());
}

// The last window keeps live the pages still at work, as Memory Saver would:
// one that plays sound, one with unsaved input, and one the agent works in.
// A page doing nothing unloads.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       TheLastWindowKeepsPagesAtWorkLive) {
  Profile* profile = browser()->GetProfile();
  CreateIncognitoBrowser(profile);
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  tabs::TabInterface* playing = Open(first, kIssues);
  tabs::TabInterface* agent = Open(first, kIssue);
  tabs::TabInterface* notes = Open(first, kNotes, /*select=*/true);

  // Typed into, as a user types.
  ASSERT_TRUE(content::ExecJs(notes->GetContents(),
                              "document.getElementById('f').focus()"));
  content::SimulateKeyPress(notes->GetContents(),
                            ui::DomKey::FromCharacter('a'), ui::DomCode::US_A,
                            ui::VKEY_A, false, false, false, false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    base::WeakPtr<performance_manager::PageNode> node =
        performance_manager::PerformanceManager::
            GetPrimaryPageNodeForWebContents(notes->GetContents());
    return node && (node->HadUserEdits() || node->HadFormInteraction());
  }));
  // Sound, as Chromium hears it. Tests play none.
  performance_manager::PerformanceManagerTabHelper::FromWebContents(
      playing->GetContents())
      ->OnAudioStateChanged(true);
  actor::ActorKeyedService* agents = actor::ActorKeyedService::Get(profile);
  const actor::TaskId task = agents->CreateTask(
      actor::TaskSourceInfo(actor::TaskSourceInfo::Client::kExperimentalActor,
                            std::nullopt),
      actor::GetNullEnterprisePolicyChecker());
  base::test::TestFuture<actor::mojom::ActionResultPtr> added;
  agents->GetTask(task)->AddTab(agent->GetHandle(),
                                /*stop_task_on_detach=*/true,
                                added.GetCallback());
  ASSERT_EQ(added.Get()->code, actor::mojom::ActionResultCode::kOk);

  first->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return WorkspaceWindow::From(first)->keeper(); }));
  ASSERT_TRUE(base::test::RunUntil([&] { return IsUnloaded(mail); }));
  EXPECT_FALSE(IsUnloaded(playing));
  EXPECT_FALSE(IsUnloaded(notes));
  EXPECT_FALSE(IsUnloaded(agent));
  agents->ResetForTesting();
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       TheLastTabClosesEveryWindowOnTheWorkspace) {
  Profile* profile = browser()->GetProfile();
  CreateIncognitoBrowser(profile);
  Browser* first = browser();
  // A pin keeps each window's tab strip from emptying.
  tabs::TabInterface* pin = Open(first, kMail);
  first->tab_strip_model()->SetTabPinned(
      first->tab_strip_model()->GetIndexOfTab(pin), true);
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) && TabAt(second, kMail) &&
           second->tab_strip_model()->IndexOfFirstNonPinnedTab() == 1;
  }));
  // The second window's blank tab goes unused.
  SelectByClick(second, TabAt(second, kMail));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !ControllerOf(second)->unused_blank(); }));

  // Closing the last tab closes the windows, so they close in one go.
  TabStripModel* tabs = first->tab_strip_model();
  const int regular = tabs->count() - tabs->IndexOfFirstNonPinnedTab();
  for (int i = 0; i < regular; ++i) {
    tabs->CloseWebContentsAt(tabs->count() - 1,
                             TabCloseTypes::CLOSE_USER_GESTURE);
  }
  EXPECT_TRUE(
      base::test::RunUntil([&] { return !IsOpen(first) && !IsOpen(second); }));
}

// Moving a tab to a window of its own, as dragging it out does, opens a
// window on its workspace that shows it, and the tab keeps its place. Moving
// it back closes that window.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ATabMovedOutKeepsItsPlaceAndItsWindowClosesAfter) {
  Browser* first = browser();
  Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  Open(first, kIssue);
  const std::vector<std::string> before = Layout(first);
  const PageId id = ControllerOf(first)->IdFor(issues).value();
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();

  chrome::MoveTabsToNewWindow(
      first, {first->tab_strip_model()->GetIndexOfTab(issues)});
  Browser* own = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    own = NewWindow(known);
    return own && ControllerOf(own)->TabFor(id) && InStep(first, own);
  }));
  EXPECT_EQ(Layout(first), before);
  EXPECT_EQ(own->tab_strip_model()->GetActiveTab(),
            ControllerOf(own)->TabFor(id));
  EXPECT_TRUE(IsLiveIn(own, TabAt(own, kIssues)));
  EXPECT_FALSE(IsLiveIn(first, TabAt(first, kIssues)));

  chrome::MoveTabsToExistingWindow(
      own, first, {own->tab_strip_model()->GetIndexOfTab(TabAt(own, kIssues))});
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !IsOpen(own) && TabAt(first, kIssues) &&
           IsLiveIn(first, TabAt(first, kIssues));
  }));
  EXPECT_EQ(std::ranges::count_if(Layout(first),
                                  [](const std::string& row) {
                                    return row.starts_with(
                                        std::string(kIssues) + " ");
                                  }),
            1);
}

// A tab moved to a window of its own, from a window left alone on its
// workspace, keeps its row there, and stays open when that window changes
// next. The window left alone missed the tab's return, had no row for it, and
// at its next change closed the tab in its new window (T408).
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ATabMovedOutOfAWindowLeftAloneStaysOpen) {
  Profile* profile = browser()->GetProfile();
  // A private window, so the app keeps a window of its own.
  CreateIncognitoBrowser(profile);
  Browser* first = browser();
  Open(first, kMail);
  first->GetWindow()->Close();
  WorkspaceWindow* kept = WorkspaceWindow::From(first);
  ASSERT_TRUE(base::test::RunUntil([&] { return kept->keeper(); }));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !IsOpen(first) && TabAt(second, kMail); }));
  base::RunLoop().RunUntilIdle();
  const PageId id = ControllerOf(second)->IdFor(TabAt(second, kMail)).value();
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();

  chrome::MoveTabsToNewWindow(
      second, {second->tab_strip_model()->GetIndexOfTab(TabAt(second, kMail))});
  Browser* own = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    own = NewWindow(known);
    return own && ControllerOf(own)->TabFor(id) &&
           ControllerOf(second)->TabFor(id) && InStep(second, own);
  })) << Layouts({second});

  Open(second, kIssues);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(own, kIssues) && InStep(second, own); }));
  EXPECT_TRUE(ControllerOf(own)->TabFor(id));
  EXPECT_TRUE(ControllerOf(second)->TabFor(id));
}

// Moving a window's only tab to another window on its workspace closes the
// window it left, with no tab in it, and the other window keeps the tab.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       AWindowWhoseOnlyTabMovesToAnotherWindowCloses) {
  if (GetParam()) {
    GTEST_SKIP() << "With one list, no tab moves between these windows.";
  }
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(second, kMail) && InStep(first, second); }));
  TabStripModel* tabs = first->tab_strip_model();
  while (tabs->count() > 1) {
    tabs->CloseWebContentsAt(tabs->GetIndexOfTab(mail) == 0 ? 1 : 0,
                             TabCloseTypes::CLOSE_USER_GESTURE);
    ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  }
  ASSERT_EQ(Layout(second).size(), 1u);

  chrome::MoveTabsToExistingWindow(first, second, {tabs->GetIndexOfTab(mail)});
  EXPECT_TRUE(tabs->empty());
  EXPECT_FALSE(second->IsDeleteScheduled());
  ASSERT_TRUE(base::test::RunUntil([&] { return !IsOpen(first); }));
  base::RunLoop().RunUntilIdle();
  ASSERT_TRUE(IsOpen(second));
  EXPECT_EQ(Count(second, kMail), 1);
  EXPECT_TRUE(IsLiveIn(second, TabAt(second, kMail)));
}

// A drag that takes a tab out of its window opens a window that waits to join
// until the drag ends. When the tab comes back in, that window closes, and
// when the drag ends it joins nothing, since Chromium is about to delete it.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       AWindowOpenedAndClosedWithinOneDragTakesNoTabs) {
  Browser* first = browser();
  Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  scoped_refptr<SharedTree> tree;
  ASSERT_TRUE(base::test::RunUntil([&] {
    const std::string& workspace = WorkspaceWindow::From(first)->workspace();
    tree = workspace.empty() ? nullptr : SharedTree::For(workspace);
    return tree && std::ranges::contains(tree->windows(), ControllerOf(first));
  }));
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();

  ControllerOf(first)->BeginTabDrag(/*alone=*/true);
  chrome::MoveTabsToNewWindow(
      first, {first->tab_strip_model()->GetIndexOfTab(issues)});
  Browser* own = NewWindow(known);
  ASSERT_TRUE(own);
  base::RunLoop().RunUntilIdle();
  ASSERT_FALSE(std::ranges::contains(tree->windows(), ControllerOf(own)));
  ASSERT_EQ(Count(own, kMail), 0);

  // The drag ends, and the tab is back before the end settles.
  ControllerOf(first)->EndTabDrag();
  chrome::MoveTabsToExistingWindow(own, first, {0});
  ASSERT_TRUE(own->IsDeleteScheduled());

  ASSERT_TRUE(base::test::RunUntil([&] { return !IsOpen(own); }));
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(Count(first, kIssues), 1);
  EXPECT_TRUE(IsLiveIn(first, TabAt(first, kIssues)));
}

// While one window drags tabs, the others leave their sidebars alone, and
// catch up at the drop (T400).
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, OtherWindowsWaitForTheDrop) {
  if (GetParam()) {
    GTEST_SKIP() << "With one list, every sidebar moves at once.";
  }
  Browser* first = browser();
  Open(first, kMail);
  Open(first, kIssues);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(second, kIssues) && InStep(first, second); }));
  int updates = 0;
  base::CallbackListSubscription counting = ControllerOf(second)->Observe(
      base::BindRepeating([](int* count) { ++*count; }, &updates));
  TabStripModel* tabs = first->tab_strip_model();
  ControllerOf(first)->BeginTabDrag(/*alone=*/true);
  tabs->MoveWebContentsAt(tabs->GetIndexOfTab(TabAt(first, kMail)),
                          tabs->count() - 1, /*select_after_move=*/false);
  base::RunLoop().RunUntilIdle();
  EXPECT_EQ(updates, 0);
  ControllerOf(first)->EndTabDrag();
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  EXPECT_GT(updates, 0);
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, AWindowUsedForAnotherTabStays) {
  Browser* first = browser();
  Open(first, kMail);
  tabs::TabInterface* issues = Open(first, kIssues);
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  chrome::MoveTabsToNewWindow(
      first, {first->tab_strip_model()->GetIndexOfTab(issues)});
  Browser* own = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    own = NewWindow(known);
    return own && TabAt(own, kMail) && InStep(first, own);
  }));

  SelectByClick(own, TabAt(own, kMail));
  chrome::MoveTabsToExistingWindow(
      own, first, {own->tab_strip_model()->GetIndexOfTab(TabAt(own, kIssues))});
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsLiveIn(first, TabAt(first, kIssues)); }));
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(IsOpen(own));
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ATabMovedToAnotherWorkspaceLeavesThisOne) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  tabs::TabInterface* mail = Open(first, kMail);
  Open(first, kIssues);
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(second, kMail) && InStep(first, second); }));
  WorkspaceList& list = WorkspaceList::Get();
  const std::string personal = list.Add(
      "Personal", std::string(list.UnusedIcon()), profile->GetBaseName());
  BrowserWindowInterface* partner = nullptr;
  WorkspaceWindow::From(first)->WithPartner(
      personal,
      base::BindOnce([](BrowserWindowInterface** partner,
                        BrowserWindowInterface* opened) { *partner = opened; },
                     &partner));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return partner && partner->GetTabStripModel()->count() == 1; }));

  chrome::MoveTabsToExistingWindow(
      first, partner, {first->tab_strip_model()->GetIndexOfTab(mail)});
  // The other workspace shows, and has the page alone.
  Browser* other = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    other = nullptr;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      Browser* const browser = window->GetBrowserForMigrationOnly();
      const bool has_it = TabAt(browser, kMail);
      if (has_it != (WorkspaceWindow::From(window)->workspace() == personal)) {
        return false;
      }
      if (has_it && !WorkspaceWindow::IsHidden(window)) {
        other = browser;
      }
    }
    return other != nullptr;
  }));
  EXPECT_TRUE(IsLiveIn(other, TabAt(other, kMail)));
}

// The window that shows `workspace` behind `window`, once there is one.
Browser* PartnerOn(Browser* window, const std::string& workspace) {
  for (WorkspaceWindow* partner : WorkspaceWindow::From(window)->Partners()) {
    if (partner->workspace() == workspace) {
      return partner->window()->GetBrowserForMigrationOnly();
    }
  }
  return nullptr;
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ATaskMovedToAnotherWorkspaceKeepsItsShapeAndPages) {
  Browser* first = browser();
  Open(first, kMail);
  tabs::TabInterface* notes = Open(first, kNotes);
  Open(first, kIssue);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), kTypeIntoNotes));
  TabOrganizationController* controller = ControllerOf(first);
  const PageId notes_id = *controller->IdFor(notes);
  const PageId issue_id = *controller->IdFor(TabAt(first, kIssue));
  ASSERT_TRUE(controller->MoveToNewTask({notes_id, issue_id}, u"Trip"));
  // A tab opened in the background goes right under the selected tab, so
  // Issue is above Notes.
  ASSERT_TRUE(controller->Nest(notes_id));
  const tab_groups::TabGroupId task = *TabAt(first, kNotes)->GetGroup();
  const bool typed = controller->HasManualName(controller->KeyOf(task));
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(second, kIssue) && InStep(first, second); }));
  // The second window takes the live page of Notes, so the move fetches it.
  SelectByClick(second, TabAt(second, kNotes));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsLiveIn(second, TabAt(second, kNotes)); }));
  WorkspaceList& list = WorkspaceList::Get();
  const std::string personal =
      list.Add("Personal", std::string(list.UnusedIcon()),
               first->GetProfile()->GetBaseName());

  TabOrganizationController::MoveTaskToWorkspace(first, task, personal);
  Browser* other = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    other = PartnerOn(first, personal);
    if (!other || TabAt(first, kNotes) || TabAt(second, kNotes)) {
      return false;
    }
    const std::vector<std::string> rows = Layout(other);
    return rows.size() == 3u &&
           rows[0] == std::string(kIssue) + " Trip 0" &&
           rows[1] == std::string(kNotes) + " Trip 1";
  })) << (other ? base::JoinString(Layout(other), ", ") : "no window");
  EXPECT_TRUE(IsLiveIn(other, TabAt(other, kNotes)));
  EXPECT_EQ(content::EvalJs(TabAt(other, kNotes)->GetContents(), kNotesInput),
            "half-typed");
  TabOrganizationController* there = ControllerOf(other);
  EXPECT_EQ(
      there->HasManualName(there->KeyOf(*TabAt(other, kNotes)->GetGroup())),
      typed);
  EXPECT_TRUE(WorkspaceWindow::From(other)->hidden());
  EXPECT_TRUE(TabAt(first, kMail));
  EXPECT_TRUE(InStep(first, second));
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       DroppedTabsGoToTheEndOfTheOtherScratchpad) {
  Browser* first = browser();
  Open(first, kMail);
  tabs::TabInterface* notes = Open(first, kNotes);
  Open(first, kIssue);
  ASSERT_TRUE(content::ExecJs(notes->GetContents(), kTypeIntoNotes));
  TabOrganizationController* controller = ControllerOf(first);
  const PageId notes_id = *controller->IdFor(notes);
  ASSERT_TRUE(controller->MoveToNewTask(
      {notes_id, *controller->IdFor(TabAt(first, kIssue))}, u"Trip"));
  ASSERT_TRUE(controller->Nest(notes_id));
  WorkspaceList& list = WorkspaceList::Get();
  const std::string personal =
      list.Add("Personal", std::string(list.UnusedIcon()),
               first->GetProfile()->GetBaseName());

  TabOrganizationController::MoveTabsToWorkspace(
      first, {notes->GetHandle(), TabAt(first, kIssue)->GetHandle()}, personal);
  Browser* other = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    other = PartnerOn(first, personal);
    return other && TabAt(other, kIssue) && !TabAt(first, kNotes) &&
           Layout(other).size() == 3u;
  }));
  EXPECT_EQ(Layout(other)[1], std::string(kIssue) + " - 0");
  EXPECT_EQ(Layout(other)[2], std::string(kNotes) + " - 1");
  EXPECT_EQ(ControllerOf(other)->IdFor(TabAt(other, kNotes)), notes_id);
  EXPECT_EQ(content::EvalJs(TabAt(other, kNotes)->GetContents(), kNotesInput),
            "half-typed");
  EXPECT_TRUE(TabAt(first, kMail));
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       MovingAWorkspacesLastTaskLeavesABlankTab) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail, /*select=*/true);
  TabStripModel* tabs = first->tab_strip_model();
  std::vector<PageId> every;
  for (int i = 0; i < tabs->count(); ++i) {
    every.push_back(*ControllerOf(first)->IdFor(tabs->GetTabAtIndex(i)));
  }
  ASSERT_TRUE(ControllerOf(first)->MoveToNewTask(every, u"Mail"));
  ASSERT_TRUE(
      base::test::RunUntil([&] { return mail->GetGroup().has_value(); }));
  WorkspaceList& list = WorkspaceList::Get();
  const std::string personal =
      list.Add("Personal", std::string(list.UnusedIcon()),
               first->GetProfile()->GetBaseName());

  TabOrganizationController::MoveTaskToWorkspace(first, *mail->GetGroup(),
                                                 personal);
  ASSERT_TRUE(base::test::RunUntil([&] {
    Browser* other = PartnerOn(first, personal);
    return other && TabAt(other, kMail) && !TabAt(first, kMail);
  }));
  base::RunLoop().RunUntilIdle();
  EXPECT_TRUE(IsOpen(first));
  EXPECT_EQ(BlankTabs(first), 1);
  EXPECT_FALSE(tabs->GetActiveTab()->GetGroup());
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       CmdNOpensTheCommandBarOverABlankTabThatGoesUnused) {
  Browser* first = browser();
  Open(first, kMail);
  std::vector<BrowserWindowInterface*> known = GetAllBrowserWindowInterfaces();
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  Browser* fresh = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    fresh = NewWindow(known);
    return fresh && TabAt(fresh, kMail) && InStep(first, fresh);
  }));
  EXPECT_EQ(BlankTabs(fresh), 1);
  EXPECT_EQ(BlankTabs(first), 0);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return CommandBar::From(fresh)->IsShowing(); }));

  // Closed unused, the window takes its blank tab along.
  CloseBrowserSynchronously(fresh);
  EXPECT_EQ(ControllerOf(first)->tree().pages().size(), Layout(first).size());

  // So does picking another tab in it.
  known = GetAllBrowserWindowInterfaces();
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  ASSERT_TRUE(base::test::RunUntil([&] {
    fresh = NewWindow(known);
    return fresh && TabAt(fresh, kMail);
  }));
  SelectByClick(fresh, TabAt(fresh, kMail));
  ASSERT_TRUE(base::test::RunUntil([&] { return BlankTabs(fresh) == 0; }));
  EXPECT_EQ(BlankTabs(first), 0);
}

// A new window's blank tab shows only there until it is used, whatever changes
// in the other windows meanwhile.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ABlankTabShowsInOtherWindowsOnceUsed) {
  Browser* first = browser();
  Open(first, kMail);
  const auto open_window = [&] {
    const std::vector<BrowserWindowInterface*> known =
        GetAllBrowserWindowInterfaces();
    chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
    Browser* opened = NewWindow(known);
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return TabAt(opened, kMail) && InStep(first, opened); }));
    return opened;
  };
  Browser* second = open_window();
  Browser* third = open_window();
  EXPECT_EQ(BlankTabs(first), 0);
  EXPECT_EQ(BlankTabs(second), 1);
  EXPECT_EQ(BlankTabs(third), 1);

  Open(first, kIssues);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return TabAt(second, kIssues) && InStep(first, second) &&
           InStep(first, third);
  }));
  EXPECT_EQ(BlankTabs(first), 0);
  EXPECT_EQ(BlankTabs(second), 1);
  EXPECT_EQ(BlankTabs(third), 1);

  // Opening a page in it uses it.
  ASSERT_TRUE(ui_test_utils::NavigateToURL(second, GURL(kNotes)));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return TabAt(first, kNotes) && TabAt(third, kNotes) &&
           InStep(first, second) && InStep(first, third);
  })) << Layouts({first, second, third});
  EXPECT_FALSE(ControllerOf(second)->unused_blank());

  // So does putting it in a task.
  ASSERT_TRUE(ControllerOf(third)->MoveToNewTask(
      {*ControllerOf(third)->unused_blank()}, u"Fresh"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return BlankTabs(first) == 1 && BlankTabs(second) == 1;
  })) << Layouts({first, second, third});
}

// Once a blank tab is all the workspace has left, every window shows it, so
// closing a tab in one window closes no other window.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ClosingTheOtherTabsLeavesABlankTabInEachWindow) {
  Browser* first = browser();
  ASSERT_TRUE(ui_test_utils::NavigateToURL(first, GURL(kMail)));
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  Browser* second = NewWindow(known);
  ASSERT_TRUE(base::test::RunUntil([&] { return TabAt(second, kMail); }));
  EXPECT_EQ(BlankTabs(first), 0);

  TabStripModel* tabs = second->tab_strip_model();
  tabs->CloseWebContentsAt(tabs->GetIndexOfTab(TabAt(second, kMail)),
                           TabCloseTypes::CLOSE_USER_GESTURE);
  EXPECT_TRUE(base::test::RunUntil([&] { return BlankTabs(first) == 1; }));
  EXPECT_FALSE(TabAt(first, kMail));
  EXPECT_TRUE(IsOpen(first));
  EXPECT_TRUE(IsOpen(second));
}

// Quitting closes the windows, so a new window's unused blank tab goes with
// them and does not come back after a restart.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       PRE_AnUnusedBlankTabGoesWhenUwQuits) {
  Browser* first = browser();
  SessionStartupPref::SetStartupPref(
      first->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(first, GURL(kMail)));
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  ASSERT_TRUE(base::test::RunUntil([&] {
    Browser* fresh = NewWindow(known);
    return fresh && TabAt(fresh, kMail) && BlankTabs(fresh) == 1 &&
           InStep(first, fresh);
  }));
  // Lets the session take the windows' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, AnUnusedBlankTabGoesWhenUwQuits) {
  Profile* profile = browser()->GetProfile();
  std::vector<Browser*> windows;
  ASSERT_TRUE(base::test::RunUntil([&] {
    windows = ShownWindows(profile);
    return windows.size() == 2u && TabAt(windows[0], kMail) &&
           InStep(windows[0], windows[1]);
  })) << Layouts(ShownWindows(profile));
  for (Browser* window : windows) {
    EXPECT_EQ(BlankTabs(window), 0) << Layouts(windows);
  }
}

// A new window on a workspace with many tabs takes in every copy at once, so
// its sidebar shows whole with nothing sliding in, and every page keeps its
// place.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, ANewWindowHasEveryTabAtOnce) {
  Browser* first = browser();
  constexpr int kPages = 40;
  for (int i = 0; i < kPages; ++i) {
    chrome::AddTabAt(
        first,
        GURL(base::StringPrintf("data:text/html,<title>Page %d</title>", i)),
        -1, false);
  }
  TabStripModel* tabs = first->tab_strip_model();
  ASSERT_TRUE(base::test::RunUntil([&] {
    for (int i = 0; i < tabs->count(); ++i) {
      if (tabs->GetWebContentsAt(i)->GetLastCommittedURL().is_empty()) {
        return false;
      }
    }
    return true;
  }));
  const std::vector<std::string> before = Layout(first);
  const auto copies = [](Browser* window) {
    int copies = 0;
    for (int i = 0; i < window->tab_strip_model()->count(); ++i) {
      copies += !IsLiveIn(window, window->tab_strip_model()->GetTabAtIndex(i));
    }
    return copies;
  };

  // The window joins as soon as it has its blank tab, and has every copy by the
  // next task.
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  chrome::ExecuteCommand(first, IDC_NEW_WINDOW);
  Browser* fresh = NewWindow(known);
  ASSERT_TRUE(fresh);
  int at_once = -1;
  std::set<int> heights;
  base::RunLoop next_task;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindLambdaForTesting([&] {
        at_once = copies(fresh);
        BrowserView::GetBrowserViewForBrowser(fresh)
            ->GetWidget()
            ->LayoutRootViewIfNecessary();
        for (int i = 0; i < fresh->tab_strip_model()->count(); ++i) {
          heights.insert(
              RowOf(fresh, fresh->tab_strip_model()->GetTabAtIndex(i))
                  ->height());
        }
        next_task.Quit();
      }));
  next_task.Run();
  EXPECT_EQ(at_once, static_cast<int>(before.size()));
  // The first layout puts each row in its place, instead of sliding it in.
  EXPECT_THAT(heights, testing::ElementsAre(
                           RowOf(first, tabs->GetTabAtIndex(0))->height()));
  EXPECT_EQ(Layout(first), before);

  ASSERT_TRUE(base::test::RunUntil([&] {
    return copies(fresh) == static_cast<int>(before.size()) &&
           InStep(first, fresh);
  })) << Layouts({first, fresh});
}

// The command bar's list of open tabs, like tab search, has each page once,
// though every window shows it.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, TabListsShowEachPageOnce) {
  Browser* first = browser();
  Open(first, kMail);
  Open(first, kIssues);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  SelectByClick(second, TabAt(second, kIssues));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return IsLiveIn(second, TabAt(second, kIssues)); }));

  std::map<std::string, int> listed;
  for (const auto& tab : TabMatcherDesktop(nullptr, first->GetProfile())
                             .GetOpenTabs(nullptr,
                                          /*exclude_active_tab=*/false)) {
    ++listed[tab.url.spec()];
  }
  EXPECT_EQ(listed[kMail], 1);
  EXPECT_EQ(listed[kIssues], 1);
  int total = 0;
  for (const auto& [url, count] : listed) {
    total += count;
  }
  EXPECT_EQ(total, static_cast<int>(Layout(first).size()));

  // Tab search asks Chromium's handler, which leaves out the same copies.
  std::unique_ptr<content::WebContents> host = content::WebContents::Create(
      content::WebContents::CreateParams(first->GetProfile()));
  content::TestWebUI web_ui;
  web_ui.set_web_contents(host.get());
  webui::SetBrowserWindowInterface(host.get(), first);
  TabSearchUI controller(&web_ui);
  QuietTabSearchPage page;
  testing::NiceMock<MockMetricsReporter> metrics;
  TabSearchPageHandler handler(
      mojo::PendingReceiver<tab_search::mojom::PageHandler>(), page.Remote(),
      &web_ui, &controller, &metrics);
  base::test::TestFuture<tab_search::mojom::ProfileDataPtr> data;
  handler.GetProfileData(data.GetCallback());
  std::map<std::string, int> searched;
  for (const auto& window : data.Get()->windows) {
    for (const auto& tab : window->tabs) {
      ++searched[tab->url.spec()];
    }
  }
  EXPECT_EQ(searched[kMail], 1);
  EXPECT_EQ(searched[kIssues], 1);
}

// Move to Task lists each task once, however many windows show it, and the
// tab moves within its own window.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, MoveToTaskListsEachTaskOnce) {
  Browser* first = browser();
  Open(first, kMail);
  Open(first, kIssues);
  Open(first, kIssue);
  TabOrganizationController* organizer = ControllerOf(first);
  ASSERT_TRUE(organizer->MoveToNewTask({*organizer->IdFor(TabAt(first, kMail))},
                                       u"Trip"));
  ASSERT_TRUE(organizer->MoveToNewTask(
      {*organizer->IdFor(TabAt(first, kIssues))}, u"Bugs"));
  Browser* second = CreateBrowser(first->GetProfile());
  Browser* third = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return InStep(first, second) && InStep(first, third); }));

  TabStripModel* tabs = second->tab_strip_model();
  TabMenuModel menu(nullptr, second->GetFeatures().tab_menu_model_delegate(),
                    tabs, tabs->GetIndexOfTab(TabAt(second, kIssue)));
  EXPECT_THAT(ItemsOf(menu, TabStripModel::CommandAddToExistingGroup),
              testing::UnorderedElementsAre(u"Trip", u"Bugs"));
  TabMenuModel in_trip(
      nullptr, third->GetFeatures().tab_menu_model_delegate(),
      third->tab_strip_model(),
      third->tab_strip_model()->GetIndexOfTab(TabAt(third, kMail)));
  EXPECT_THAT(ItemsOf(in_trip, TabStripModel::CommandAddToExistingGroup),
              testing::ElementsAre(u"Bugs"));

  ui::MenuModel* tasks = menu.GetSubmenuModelAt(
      *menu.GetIndexOfCommandId(TabStripModel::CommandAddToExistingGroup));
  for (size_t i = 0; i < tasks->GetItemCount(); ++i) {
    if (tasks->GetLabelAt(i) == u"Bugs") {
      tasks->ActivatedAt(i);
    }
  }
  ASSERT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) && InStep(first, third) &&
           TabAt(second, kIssue)->GetGroup() ==
               TabAt(second, kIssues)->GetGroup();
  }));
  for (Browser* window : {first, second, third}) {
    EXPECT_EQ(Count(window, kIssue), 1);
  }
}

// Move Tab to Another Window lists only windows on screen, not a
// workspace's hidden window or the run window.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       MoveToAnotherWindowListsOnlyShownWindows) {
  Browser* first = browser();
  tabs::TabInterface* mail = Open(first, kMail);
  WorkspaceList& list = WorkspaceList::Get();
  const std::string personal =
      list.Add("Personal", std::string(list.UnusedIcon()),
               first->GetProfile()->GetBaseName());
  BrowserWindowInterface* partner = nullptr;
  WorkspaceWindow::From(first)->WithPartner(
      personal,
      base::BindOnce([](BrowserWindowInterface** partner,
                        BrowserWindowInterface* opened) { *partner = opened; },
                     &partner));
  ASSERT_TRUE(base::test::RunUntil([&] { return partner; }));
  ASSERT_TRUE(WorkspaceWindow::IsHidden(partner));
  ASSERT_TRUE(OpenRunTab(first->GetProfile()));

  TabStripModel* tabs = first->tab_strip_model();
  {
    TabMenuModel menu(nullptr, first->GetFeatures().tab_menu_model_delegate(),
                      tabs, tabs->GetIndexOfTab(mail));
    EXPECT_FALSE(
        menu.GetIndexOfCommandId(TabStripModel::CommandMoveToExistingWindow));
    EXPECT_TRUE(
        menu.GetIndexOfCommandId(TabStripModel::CommandMoveTabsToNewWindow));
  }

  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  TabMenuModel menu(nullptr, first->GetFeatures().tab_menu_model_delegate(),
                    tabs, tabs->GetIndexOfTab(mail));
  // With one list, the second window has the tab already.
  EXPECT_EQ(ItemsOf(menu, TabStripModel::CommandMoveToExistingWindow).size(),
            GetParam() ? 0u : 1u);
}

// A task folded in one window folds in the other, where the selected tab
// keeps its row, until the user picks another tab in it.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest, AFoldedTaskKeepsTheSelectedRow) {
  Browser* first = browser();
  Open(first, kMail);
  Open(first, kIssues);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  const std::optional<PageId> mail =
      ControllerOf(first)->IdFor(TabAt(first, kMail));
  const std::optional<PageId> issues =
      ControllerOf(first)->IdFor(TabAt(first, kIssues));
  ASSERT_TRUE(mail && issues);
  ASSERT_TRUE(ControllerOf(first)->MoveToNewTask({*mail, *issues}, u"Trip"));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) && TabAt(second, kIssues)->GetGroup();
  }));
  SelectByClick(second, TabAt(second, kIssues));

  TabStripModel* first_tabs = first->tab_strip_model();
  const tab_groups::TabGroupId task = *TabAt(first, kMail)->GetGroup();
  const tab_groups::TabGroupVisualData* visuals =
      first_tabs->group_model()->GetTabGroup(task)->visual_data();
  first_tabs->ChangeTabGroupVisuals(
      task, tab_groups::TabGroupVisualData(visuals->title(), visuals->color(),
                                           /*is_collapsed=*/true));
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  EXPECT_TRUE(second->tab_strip_model()
                  ->group_model()
                  ->GetTabGroup(*TabAt(second, kMail)->GetGroup())
                  ->visual_data()
                  ->is_collapsed());
  EXPECT_EQ(second->tab_strip_model()->GetActiveTab(), TabAt(second, kIssues));
  EXPECT_TRUE(base::test::RunUntil([&] {
    const views::View* kept = RowOf(second, TabAt(second, kIssues));
    const views::View* folded = RowOf(second, TabAt(second, kMail));
    return kept && kept->GetVisible() && !kept->size().IsEmpty() && folded &&
           !folded->GetVisible();
  }));
  SaveWindowScreenshot(second,
                       "shared-tabs-folded-task-keeps-the-selected-row");

  SelectByClick(second, TabAt(second, kMail));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) && !first_tabs->IsGroupCollapsed(task);
  }));
}

// A branch folded in one window stays folded in the other, where the
// selected tab keeps its row, until the user picks another tab in it.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       AFoldedBranchKeepsTheSelectedRow) {
  Browser* first = browser();
  Open(first, kMail);
  Open(first, kIssues);
  Open(first, kIssue);
  Browser* second = CreateBrowser(first->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return InStep(first, second); }));
  // A tab opened in the background goes right under the selected tab, so
  // Issue 412 is first, and Issues and Mail nest under it.
  TabOrganizationController* controller = ControllerOf(first);
  const std::optional<PageId> issue = controller->IdFor(TabAt(first, kIssue));
  ASSERT_TRUE(issue);
  ASSERT_TRUE(controller->Nest(*controller->IdFor(TabAt(first, kIssues))));
  ASSERT_TRUE(controller->Nest(*controller->IdFor(TabAt(first, kMail))));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return InStep(first, second) &&
           ControllerOf(second)->DepthFor(TabAt(second, kMail)) == 1;
  }));
  SelectByClick(second, TabAt(second, kMail));

  controller->ToggleBranches({*issue});
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return ControllerOf(second)->IsCollapsed(*issue); }));
  EXPECT_FALSE(ControllerOf(second)->IsHidden(TabAt(second, kMail)));
  EXPECT_TRUE(ControllerOf(second)->IsHidden(TabAt(second, kIssues)));

  SelectByClick(second, TabAt(second, kIssues));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return !controller->IsCollapsed(*issue); }));
}

// After a restart, each window comes back with its selected tab and each page
// once, its live page in one window and a copy in the other.
IN_PROC_BROWSER_TEST_P(SharedTabsRestartBrowserTest,
                       PRE_EachWindowComesBackWithItsSelectedTab) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  SessionStartupPref::SetStartupPref(
      profile, SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(first, GURL(kMail)));
  Open(first, kIssues);
  Open(first, kNotes);
  TabOrganizationController* controller = ControllerOf(first);
  ASSERT_TRUE(
      controller->MoveToNewTask({*controller->IdFor(TabAt(first, kMail)),
                                 *controller->IdFor(TabAt(first, kIssues))},
                                u"Trip"));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return TabAt(second, kNotes) && InStep(first, second); }));
  SelectByClick(first, TabAt(first, kMail));
  SelectByClick(second, TabAt(second, kIssues));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IsLiveIn(first, TabAt(first, kMail)) &&
           IsLiveIn(second, TabAt(second, kIssues)) && InStep(first, second);
  }));
  // Lets the session take the windows' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_P(SharedTabsRestartBrowserTest,
                       EachWindowComesBackWithItsSelectedTab) {
  Profile* profile = browser()->GetProfile();
  Browser* on_mail = nullptr;
  Browser* on_issues = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    const std::vector<Browser*> windows = ShownWindows(profile);
    on_mail = Selecting(windows, kMail);
    on_issues = Selecting(windows, kIssues);
    return windows.size() == 2u && on_mail && on_issues &&
           on_mail != on_issues && InStep(on_mail, on_issues);
  })) << Layouts(ShownWindows(profile));
  EXPECT_EQ(WorkspaceWindow::From(on_mail)->workspace(),
            WorkspaceWindow::From(on_issues)->workspace());
  for (const char* url : {kMail, kIssues, kNotes}) {
    EXPECT_EQ(Count(on_mail, url), 1) << url;
    EXPECT_EQ(Count(on_issues, url), 1) << url;
    EXPECT_EQ(LivePages({on_mail, on_issues}, url), 1) << url;
  }
  EXPECT_TRUE(IsLiveIn(on_mail, TabAt(on_mail, kMail)));
  EXPECT_TRUE(IsLiveIn(on_issues, TabAt(on_issues, kIssues)));

  // The task is still one task: renamed in one window, it changes in both.
  for (Browser* window : {on_mail, on_issues}) {
    EXPECT_NE(Layout(window)[0].find(" Trip "), std::string::npos);
  }
  on_issues->tab_strip_model()->ChangeTabGroupVisuals(
      *TabAt(on_issues, kMail)->GetGroup(),
      tab_groups::TabGroupVisualData(u"Lisbon",
                                     tab_groups::TabGroupColorId::kGreen));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return InStep(on_mail, on_issues) &&
           Layout(on_mail)[0].find(" Lisbon ") != std::string::npos;
  })) << Layouts({on_mail, on_issues});
}

// A window closed as the last on its workspace keeps the workspace's tabs,
// hidden. After a restart it stays hidden while another window shows, and the
// next window to show the workspace takes them.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       PRE_AKeptWindowStaysHiddenAfterARestart) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  SessionStartupPref::SetStartupPref(
      profile, SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(first, GURL(kMail)));
  Open(first, kIssues);
  WorkspaceList& list = WorkspaceList::Get();
  const std::string work = WorkspaceWindow::From(first)->workspace();
  const std::string personal = list.Add(
      "Personal", std::string(list.UnusedIcon()), profile->GetBaseName());
  BrowserWindowInterface* partner = nullptr;
  WorkspaceWindow::From(first)->Switch(
      personal,
      base::BindOnce([](BrowserWindowInterface** partner,
                        BrowserWindowInterface* shown) { *partner = shown; },
                     &partner));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return partner && partner->GetWindow()->IsVisible() &&
           (partner == first || !first->GetWindow()->IsVisible());
  }));
  const std::vector<BrowserWindowInterface*> known =
      GetAllBrowserWindowInterfaces();
  chrome::ExecuteCommand(partner->GetBrowserForMigrationOnly(), IDC_NEW_WINDOW);
  ASSERT_TRUE(base::test::RunUntil([&] { return NewWindow(known); }));

  // Closing the partner closes its group, and the hidden window is the last
  // on the first workspace.
  partner->GetWindow()->Close();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !IsOpen(partner) &&
           std::ranges::any_of(
               GetAllBrowserWindowInterfaces(),
               [&](BrowserWindowInterface* window) {
                 const auto* self = WorkspaceWindow::From(window);
                 return self && self->keeper() && self->workspace() == work;
               });
  }));
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       AKeptWindowStaysHiddenAfterARestart) {
  BrowserWindowInterface* kept = nullptr;
  BrowserWindowInterface* shown = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    kept = shown = nullptr;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      const WorkspaceWindow* workspace = WorkspaceWindow::From(window);
      if (workspace && workspace->keeper()) {
        kept = window;
      } else if (workspace && window->GetWindow()->IsVisible()) {
        shown = window;
      }
    }
    return kept && shown && TabAt(kept->GetBrowserForMigrationOnly(), kMail);
  }));
  EXPECT_FALSE(kept->GetWindow()->IsVisible());
  const std::string work = WorkspaceWindow::From(kept)->workspace();
  EXPECT_NE(WorkspaceWindow::From(shown)->workspace(), work);

  BrowserWindowInterface* opened = nullptr;
  WorkspaceWindow::From(shown)->Switch(
      work,
      base::BindOnce([](BrowserWindowInterface** opened,
                        BrowserWindowInterface* window) { *opened = window; },
                     &opened));
  Browser* window = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    window = opened ? opened->GetBrowserForMigrationOnly() : nullptr;
    return window && (OneTabList() || !IsOpen(kept)) && TabAt(window, kMail) &&
           TabAt(window, kIssues);
  }));
  SelectByClick(window, TabAt(window, kIssues));
  EXPECT_TRUE(base::test::RunUntil([&] {
    tabs::TabInterface* issues = TabAt(window, kIssues);
    return !IsUnloaded(issues) &&
           issues->GetContents()->GetTitle() == u"Issues";
  }));
}

// `window`'s layout without the blank tab a test opens at launch.
std::vector<std::string> LayoutAfterLaunch(Browser* window) {
  std::vector<std::string> rows = Layout(window);
  std::erase_if(rows, [](const std::string& row) {
    return row.starts_with("about:blank ");
  });
  return rows;
}

// After a restart, a copy shows its page's icon before anything loads it.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       PRE_ACopyShowsItsPagesIconAfterARestart) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  SessionStartupPref::SetStartupPref(
      profile, SessionStartupPref(SessionStartupPref::LAST));
  const GURL url =
      embedded_test_server()->GetURL("/favicon/page_with_favicon.html");
  Open(first, url.spec().c_str());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return ShowsIcon(IconPageIn(first)->GetContents()); }));
  Browser* second = CreateBrowser(profile);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return IconPageIn(second) && ShowsIcon(IconPageIn(second)->GetContents());
  }));
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       ACopyShowsItsPagesIconAfterARestart) {
  Profile* profile = browser()->GetProfile();
  std::vector<Browser*> windows;
  ASSERT_TRUE(base::test::RunUntil([&] {
    windows = ShownWindows(profile);
    return windows.size() == 2u && IconPageIn(windows[0]) &&
           IconPageIn(windows[1]);
  }));
  for (Browser* window : windows) {
    EXPECT_TRUE(base::test::RunUntil([&] {
      return RowShowsItsPage(window, IconPageIn(window));
    })) << (IsLiveIn(window, IconPageIn(window)) ? "live" : "copy");
  }
}

// A page that every window holds as a copy, as once the last window closed,
// shows its icon after a restart, and so does a new window's copy of it.
IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       PRE_APageNoWindowHoldsShowsItsIconAfterARestart) {
  Browser* first = browser();
  Profile* profile = first->GetProfile();
  SessionStartupPref::SetStartupPref(
      profile, SessionStartupPref(SessionStartupPref::LAST));
  CreateIncognitoBrowser(profile);
  const GURL url =
      embedded_test_server()->GetURL("/favicon/page_with_favicon.html");
  Open(first, url.spec().c_str());
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return ShowsIcon(IconPageIn(first)->GetContents()); }));
  first->GetWindow()->Close();
  ASSERT_TRUE(
      base::test::RunUntil([&] { return IsUnloaded(IconPageIn(first)); }));
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_P(SharedTabsBrowserTest,
                       APageNoWindowHoldsShowsItsIconAfterARestart) {
  Profile* profile = browser()->GetProfile();
  Browser* window = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    const std::vector<Browser*> windows = ShownWindows(profile);
    window = windows.size() == 1u ? windows[0] : nullptr;
    return window && IconPageIn(window);
  }));
  ASSERT_TRUE(IsUnloaded(IconPageIn(window)));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return RowShowsItsPage(window, IconPageIn(window)); }));

  Browser* second = CreateBrowser(profile);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return IconPageIn(second) && RowShowsItsPage(second, IconPageIn(second));
  }));
}

// The first launch with shared tabs, after a session saved without them.
class SharedTabsFirstLaunchBrowserTest : public SharedTabsBrowserTest {
 public:
  SharedTabsFirstLaunchBrowserTest() {
    if (GetTestPreCount() > 0) {
      off_.InitAndDisableFeature(kUwSharedTabs);
    }
  }

 private:
  base::test::ScopedFeatureList off_;
};

INSTANTIATE_TEST_SUITE_P(,
                         SharedTabsFirstLaunchBrowserTest,
                         testing::Bool(),
                         &ModeName);

IN_PROC_BROWSER_TEST_P(SharedTabsFirstLaunchBrowserTest,
                       PRE_TheFirstLaunchMergesEachWorkspacesWindows) {
  Browser* back = browser();
  Profile* profile = back->GetProfile();
  SessionStartupPref::SetStartupPref(
      profile, SessionStartupPref(SessionStartupPref::LAST));
  ASSERT_TRUE(ui_test_utils::NavigateToURL(back, GURL(kMail)));
  Open(back, kIssues, /*select=*/true);
  ASSERT_TRUE(ControllerOf(back)->MoveToNewTask(
      {*ControllerOf(back)->IdFor(TabAt(back, kMail))}, u"Trip"));
  Browser* front = CreateBrowser(profile);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(front, GURL(kNotes)));
  Open(front, kIssue, /*select=*/true);
  ASSERT_TRUE(ControllerOf(front)->MoveToNewTask(
      {*ControllerOf(front)->IdFor(TabAt(front, kNotes))}, u"Trip"));
  EXPECT_FALSE(TabAt(back, kNotes));
  // Lets the session take the windows' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

// Each window's tasks and Scratchpad tabs join the workspace's tree, the
// window in front first. Two tasks of one name stay apart, and nothing loads
// twice.
IN_PROC_BROWSER_TEST_P(SharedTabsFirstLaunchBrowserTest,
                       TheFirstLaunchMergesEachWorkspacesWindows) {
  Profile* profile = browser()->GetProfile();
  Browser* back = nullptr;
  Browser* front = nullptr;
  // Each window holds the live pages it had.
  const auto holds = [](Browser* window, const char* url) {
    return TabAt(window, url) && IsLiveIn(window, TabAt(window, url));
  };
  ASSERT_TRUE(base::test::RunUntil([&] {
    const std::vector<Browser*> windows = ShownWindows(profile);
    back = front = nullptr;
    for (Browser* window : windows) {
      back = holds(window, kMail) ? window : back;
      front = holds(window, kNotes) ? window : front;
    }
    return windows.size() == 2u && back && front && back != front &&
           LayoutAfterLaunch(back).size() == 4u && InStep(back, front);
  })) << Layouts(ShownWindows(profile));
  // The launch opened its blank tab in front, so only the window behind still
  // shows the tab it had selected.
  EXPECT_EQ(back->tab_strip_model()->GetActiveTab(), TabAt(back, kIssues));
  const std::vector<std::string> merged = {
      std::string(kNotes) + " Trip 0", std::string(kMail) + " Trip 0",
      std::string(kIssue) + " - 0", std::string(kIssues) + " - 0"};
  EXPECT_EQ(LayoutAfterLaunch(back), merged);
  EXPECT_NE(TabAt(back, kNotes)->GetGroup(), TabAt(back, kMail)->GetGroup());
  for (const char* url : {kMail, kIssues, kNotes, kIssue}) {
    EXPECT_EQ(LivePages({back, front}, url), 1) << url;
  }
}

class SharedTabsOffBrowserTest : public headless::HeadlessModeBrowserTest {
 public:
  SharedTabsOffBrowserTest() { features_.InitAndDisableFeature(kUwSharedTabs); }

 private:
  base::test::ScopedFeatureList features_;
};

// Close Task and Clear leave a blank tab instead of closing a window's last
// tabs. Pins do not count.
IN_PROC_BROWSER_TEST_F(SharedTabsOffBrowserTest,
                       CloseTaskAndClearLeaveABlankTabBesidePins) {
  Browser* window = browser();
  TabStripModel* tabs = window->tab_strip_model();
  TabOrganizationController* controller = ControllerOf(window);
  content::WebContents* pinned =
      chrome::AddAndReturnTabAt(window, GURL(kMail), -1, false);
  ASSERT_TRUE(content::WaitForLoadStop(pinned));
  tabs->SetTabPinned(tabs->GetIndexOfWebContents(pinned), true);
  const auto regular = [&] {
    return tabs->count() - tabs->IndexOfFirstNonPinnedTab();
  };
  ASSERT_EQ(regular(), 1);

  const std::optional<PageId> only =
      controller->IdFor(tabs->GetTabAtIndex(tabs->IndexOfFirstNonPinnedTab()));
  const std::optional<tab_groups::TabGroupId> task =
      controller->MoveToNewTask({*only}, u"Trip");
  ASSERT_TRUE(task);
  controller->CloseTask(*task);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return regular() == 1 &&
           !tabs->GetTabAtIndex(tabs->IndexOfFirstNonPinnedTab())->GetGroup();
  }));

  const content::WebContents* blank =
      tabs->GetWebContentsAt(tabs->IndexOfFirstNonPinnedTab());
  controller->ClearScratchpad();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return regular() == 1 &&
           tabs->GetWebContentsAt(tabs->IndexOfFirstNonPinnedTab()) != blank;
  }));
  EXPECT_TRUE(IsOpen(window));
}

IN_PROC_BROWSER_TEST_F(SharedTabsOffBrowserTest, EachWindowKeepsItsOwnTabs) {
  Browser* first = browser();
  content::WebContents* mail =
      chrome::AddAndReturnTabAt(first, GURL(kMail), -1, false);
  ASSERT_TRUE(content::WaitForLoadStop(mail));
  Browser* second = CreateBrowser(first->GetProfile());
  base::RunLoop().RunUntilIdle();
  EXPECT_FALSE(TabAt(second, kMail));
  EXPECT_EQ(Layout(second).size(), 1u);
}

}  // namespace
}  // namespace uw
