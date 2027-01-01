// Copyright 2026 The uw Authors. All rights reserved.

#include <algorithm>
#include <string>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/logging.h"
#include "base/run_loop.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/stringprintf.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/bind.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/tabs/public/tab_interface.h"
#include "components/viz/common/frame_timing_details.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "ui/base/base_window.h"
#include "ui/base/idle/idle.h"
#include "ui/base/idle/scoped_set_idle_state.h"
#include "ui/compositor/compositor.h"
#include "ui/views/widget/any_widget_observer.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/main_thread_work.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/browser/tab_organization/spare_window.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/ui/views/workspaces/workspace_swipe.h"
#include "uw/browser/workspaces/workspace_list.h"
#include "uw/browser/workspaces/workspace_window.h"

namespace uw {
namespace {

// The limits in docs/plans/speed-and-native-feel.md, for 95% of actions.
constexpr base::TimeDelta kTabLimit = base::Milliseconds(50);
constexpr base::TimeDelta kWindowLimit = base::Milliseconds(100);

// Switches and closes tabs and opens windows with 50 tabs in the workspace,
// and measures the main thread. Its drags are TabMovesBenchmarkBrowserTest's.
// Needs real windows: `pnpm run window-tests` on the Mac, and --headful-mode
// on Windows.
class SpeedBenchmarkBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
#if BUILDFLAG(IS_WIN)
  // Browser tests on Windows draw nothing unless asked to.
  SpeedBenchmarkBrowserTest() { EnablePixelOutput(); }
#endif

  void SetUpOnMainThread() override {
    headless::HeadlessModeBrowserTest::SetUpOnMainThread();
    // A process for each page is more than a VM holds, and changes nothing
    // measured here.
    content::RenderProcessHost::SetMaxRendererProcessCount(3);
    SetUpTabs();
  }

  TabStripModel* tabs() { return browser()->tab_strip_model(); }

  static void Wait(base::TimeDelta delay) {
    base::RunLoop wait;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.QuitClosure(), delay);
    wait.Run();
  }

  // Runs `action` as a click or a key does, in a task of its own, then waits
  // for `after`, while what it set off runs.
  static void Act(base::OnceClosure action, base::TimeDelta after) {
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, std::move(action));
    Wait(after);
  }

  // Sets `taken` to the time from `start` until the next frame of `window` is
  // on screen.
  static void TimeNextFrame(BrowserWindowInterface* window,
                            base::TimeTicks start,
                            base::TimeDelta* taken) {
    BrowserView::GetBrowserViewForBrowser(window)
        ->GetWidget()
        ->GetCompositor()
        ->RequestSuccessfulPresentationTimeForNextFrame(base::BindOnce(
            [](base::TimeTicks start, base::TimeDelta* taken,
               const viz::FrameTimingDetails& frame) {
              *taken = frame.presentation_feedback.timestamp - start;
            },
            start, taken));
  }

  // Adds `count` pages to `window`, whose colors alternate, so the toolbar
  // takes another color with each switch.
  static void AddPages(BrowserWindowInterface* window, int count) {
    TabStripModel* tabs = window->GetTabStripModel();
    const int total = tabs->count() + count;
    for (int i = 0; i < count; ++i) {
      chrome::AddTabAt(
          window->GetBrowserForMigrationOnly(),
          GURL(base::StringPrintf(
              "data:text/html,<title>Page %d</title><body bgcolor=%s>", i,
              i % 2 ? "navy" : "gold")),
          -1, /*foreground=*/false);
    }
    ASSERT_EQ(tabs->count(), total);
    ASSERT_TRUE(base::test::RunUntil([&] {
      for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->GetWebContentsAt(i)->IsLoading()) {
          return false;
        }
      }
      return true;
    }));
  }

  void SelectTab(int index) {
    tabs()->ActivateTabAt(index,
                          TabStripUserGestureDetails(
                              TabStripUserGestureDetails::GestureType::kMouse));
  }

  // Two workspaces: the one that shows with 50 tabs, 20 of them in two tasks,
  // and one with 25. Another window has copies of the first one's tabs.
  void SetUpTabs() {
    Profile* profile = browser()->GetProfile();
    const std::string reading = WorkspaceList::Get().Add(
        "Reading", std::string(WorkspaceList::Get().UnusedIcon()),
        profile->GetBaseName());
    AddPages(browser(), 49);
    TabOrganizationController* controller =
        TabOrganizationController::From(browser());
    for (int task = 0; task < 2; ++task) {
      std::vector<PageId> pages;
      for (int i = 0; i < 10; ++i) {
        pages.push_back(
            *controller->IdFor(tabs()->GetTabAtIndex(tabs()->count() - 1 - i)));
      }
      ASSERT_TRUE(controller->MoveToNewTask(
          pages, u"Task " + base::NumberToString16(task)));
      Wait(base::Milliseconds(100));
    }
    BrowserWindowInterface* partner = nullptr;
    WorkspaceWindow::From(browser())->WithPartner(
        reading, base::BindLambdaForTesting(
                     [&](BrowserWindowInterface* found) { partner = found; }));
    ASSERT_TRUE(base::test::RunUntil([&] { return !!partner; }));
    AddPages(partner, 24);
    Browser* second = CreateBrowser(profile);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return second->tab_strip_model()->count() >= tabs()->count(); }));
    browser()->GetWindow()->Activate();
    Wait(base::Seconds(1));
  }
};

IN_PROC_BROWSER_TEST_F(SpeedBenchmarkBrowserTest,
                       MANUAL_SwitchingAndClosingATabKeepToTheLimit) {
  constexpr base::TimeDelta kGap = base::Milliseconds(250);
  constexpr int kTabs = 12;
  constexpr int kFirst = 20;
  // Each tab shows once first, as a tab is slower the first time.
  for (int i = 0; i < kTabs; ++i) {
    Act(base::BindLambdaForTesting([&] { SelectTab(kFirst + i); }), kGap);
  }

  MainThreadWork work;
  std::vector<base::TimeDelta> switches;
  for (int i = 0; i < 2 * kTabs; ++i) {
    work.Lap();
    Act(base::BindLambdaForTesting([&] { SelectTab(kFirst + i % kTabs); }),
        kGap);
    switches.push_back(work.longest());
    EXPECT_EQ(tabs()->active_index(), kFirst + i % kTabs);
  }
  std::vector<base::TimeDelta> closes;
  for (int i = 0; i < kTabs; ++i) {
    const int count = tabs()->count();
    work.Lap();
    Act(base::BindLambdaForTesting(
            [&] { chrome::ExecuteCommand(browser(), IDC_CLOSE_TAB); }),
        kGap);
    closes.push_back(work.longest());
    EXPECT_EQ(tabs()->count(), count - 1);
  }

  LOG(WARNING) << Summary("switch", switches, kTabLimit);
  LOG(WARNING) << Summary("close", closes, kTabLimit);
  EXPECT_LE(P95(switches), kTabLimit);
  EXPECT_LE(P95(closes), kTabLimit);
}

// How long the window Cmd+N opens takes to show, and what the main thread does
// in the 3 seconds after, while the user goes on working. With one list of
// tabs, a spare window is ready, and Cmd+N keeps to the limit.
IN_PROC_BROWSER_TEST_F(SpeedBenchmarkBrowserTest,
                       MANUAL_WhatOpeningAWindowTakes) {
  ui::ScopedSetIdleState busy(ui::IDLE_STATE_ACTIVE);
  WorkspaceSwipe::GetReadyInTestsForTesting(true);
  MakeSpareWindowsInTestsForTesting(true);
  std::vector<base::TimeDelta> shown;
  std::vector<base::TimeDelta> command_bar;
  std::vector<base::TimeDelta> total;
  std::vector<base::TimeDelta> longest;
  MainThreadWork work;
  for (int i = 0; i < 4; ++i) {
    if (OneTabList()) {
      ui::ScopedSetIdleState paused(ui::IDLE_STATE_IDLE);
      ASSERT_TRUE(base::test::RunUntil([this] {
        const std::string workspace =
            WorkspaceWindow::From(browser())->workspace();
        return std::ranges::any_of(
            GetAllBrowserWindowInterfaces(), [&](BrowserWindowInterface* each) {
              const WorkspaceWindow* self = WorkspaceWindow::From(each);
              return self && self->spare() && self->workspace() == workspace;
            });
      }));
      Wait(base::Seconds(2));
    }
    base::TimeDelta presented;
    // The command bar is a bubble of its own. Another window may show too, as
    // the card of a tab under the mouse does.
    base::TimeTicks start;
    base::TimeDelta bar_shown;
    views::AnyWidgetObserver widgets{views::test::AnyWidgetTestPasskey()};
    widgets.set_shown_callback(
        base::BindLambdaForTesting([&](views::Widget* widget) {
          if (widget->GetName() == "WebUIBubbleDialogView") {
            bar_shown = base::TimeTicks::Now() - start;
          }
        }));
    work.Lap();
    Act(base::BindLambdaForTesting([&] {
          start = base::TimeTicks::Now();
          chrome::ExecuteCommand(browser(), IDC_NEW_WINDOW);
          TimeNextFrame(GetLastActiveBrowserWindowInterfaceWithAnyProfile(),
                        start, &presented);
        }),
        base::Seconds(3));
    shown.push_back(presented);
    command_bar.push_back(bar_shown);
    longest.push_back(work.longest());
    total.push_back(work.Lap());
  }
  WorkspaceSwipe::GetReadyInTestsForTesting(false);
  MakeSpareWindowsInTestsForTesting(false);
  LOG(WARNING) << Summary("new window, shown", shown, kWindowLimit);
  LOG(WARNING) << Summary("new window, command bar", command_bar, kWindowLimit);
  LOG(WARNING) << Summary("new window, in all", total, kWindowLimit);
  LOG(WARNING) << Summary("new window, longest", longest, kWindowLimit);
  if (OneTabList()) {
    EXPECT_LE(P95(shown), kWindowLimit);
  }
}

// How long a switch to the profile's other workspace takes to show, and what
// the main thread does in the second after. With one list of tabs, the window
// only takes the workspace's list, and keeps to the limit.
IN_PROC_BROWSER_TEST_F(SpeedBenchmarkBrowserTest,
                       MANUAL_WhatSwitchingWorkspaceTakes) {
  ui::ScopedSetIdleState paused(ui::IDLE_STATE_IDLE);
  MakeSpareWindowsInTestsForTesting(true);
  Wait(base::Seconds(3));
  BrowserWindowInterface* window = browser();
  std::vector<base::TimeDelta> shown;
  std::vector<base::TimeDelta> total;
  std::vector<base::TimeDelta> longest;
  MainThreadWork work;
  for (int i = 0; i < 12; ++i) {
    base::TimeDelta presented;
    work.Lap();
    Act(base::BindLambdaForTesting([&] {
          const base::TimeTicks start = base::TimeTicks::Now();
          WorkspaceWindow::From(window)->Switch(
              WorkspaceList::Get().workspaces()[(i + 1) % 2].id,
              base::BindLambdaForTesting(
                  [&, start](BrowserWindowInterface* there) {
                    window = there;
                    TimeNextFrame(there, start, &presented);
                  }));
        }),
        base::Seconds(1));
    // Each workspace shows once first, as its page loads then.
    if (i < 2) {
      continue;
    }
    shown.push_back(presented);
    longest.push_back(work.longest());
    total.push_back(work.Lap());
  }
  MakeSpareWindowsInTestsForTesting(false);
  LOG(WARNING) << Summary("workspace switch, shown", shown, kWindowLimit);
  LOG(WARNING) << Summary("workspace switch, in all", total, kWindowLimit);
  LOG(WARNING) << Summary("workspace switch, longest", longest, kWindowLimit);
  if (OneTabList()) {
    EXPECT_LE(P95(shown), kWindowLimit);
  }
}

}  // namespace
}  // namespace uw
