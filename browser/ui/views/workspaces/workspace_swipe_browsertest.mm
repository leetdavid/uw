// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/views/workspaces/workspace_swipe.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "base/apple/owned_objc.h"
#include "base/run_loop.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_tabstrip.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/tabs/common/pinned_tab_container_view.h"
#include "chrome/browser/ui/views/tabs/common/tab_strip_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/http/http_status_code.h"
#include "net/test/embedded_test_server/controllable_http_response.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/base_window.h"
#include "ui/base/idle/idle.h"
#include "ui/base/idle/scoped_set_idle_state.h"
#include "ui/base/page_transition_types.h"
#include "ui/compositor/layer.h"
#include "ui/events/base_event_utils.h"
#include "ui/events/event.h"
#include "ui/events/event_constants.h"
#import "ui/events/test/cocoa_test_event_utils.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "ui/views/window/non_client_view.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/commands.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/ui/glass/glass.h"
#include "uw/browser/ui/views/tab_organization/window_commands.h"
#include "uw/browser/ui/views/workspaces/workspace_switcher.h"
#include "uw/browser/workspaces/workspace_list.h"
#include "uw/browser/workspaces/workspace_theme.h"
#include "uw/browser/workspaces/workspace_window.h"
#include "uw/components/look/theme.h"

namespace uw {
namespace {

// Far enough to tell the axis, and short of halfway across the sidebar.
constexpr float kShortSwipe = 60;
// Slow enough for no flick: 0.1px per millisecond.
constexpr base::TimeDelta kSlowStep = base::Milliseconds(50);
constexpr float kSlowStepWidth = 5;

class WorkspaceSwipeBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    headless::HeadlessModeBrowserTest::SetUpOnMainThread();
    // The screenshots' size, set before any swipe so it stays put.
    CaptureWindow(browser());
    work_ = WorkspaceWindow::From(browser())->workspace();
  }

  static WorkspaceList& list() { return WorkspaceList::Get(); }

  std::string AddWorkspace(const std::string& name, Profile* profile) {
    const std::string id = list().Add(name, std::string(list().UnusedIcon()),
                                      profile->GetBaseName());
    base::RunLoop().RunUntilIdle();
    return id;
  }

  static Profile& MakeProfile() {
    ProfileManager* manager = g_browser_process->profile_manager();
    return profiles::testing::CreateProfileSync(
        manager, manager->GenerateNextProfileDirectoryPath());
  }

  static WorkspaceSwipe* SwipeOf(BrowserWindowInterface* window) {
    return WorkspaceSwipe::From(window);
  }

  // The window of `member`'s group that shows.
  static BrowserWindowInterface* ShownOf(BrowserWindowInterface* member) {
    std::vector<WorkspaceWindow*> group =
        WorkspaceWindow::From(member)->Partners();
    group.push_back(WorkspaceWindow::From(member));
    for (WorkspaceWindow* window : group) {
      if (!window->hidden()) {
        return window->window();
      }
    }
    return nullptr;
  }

  // The hidden window for `workspace` that `window` switches to, once it is
  // open. Null until then.
  static BrowserWindowInterface* PartnerOf(BrowserWindowInterface* window,
                                           const std::string& workspace) {
    for (WorkspaceWindow* partner : WorkspaceWindow::From(window)->Partners()) {
      if (partner->workspace() == workspace) {
        return partner->window();
      }
    }
    return nullptr;
  }

  // Waits until `member`'s group shows `workspace`, and returns its window.
  static BrowserWindowInterface* WaitForShown(BrowserWindowInterface* member,
                                              const std::string& workspace) {
    EXPECT_TRUE(base::test::RunUntil([&] {
      BrowserWindowInterface* shown = ShownOf(member);
      WorkspaceSwipe* swipe = shown ? SwipeOf(shown) : nullptr;
      return shown && WorkspaceWindow::From(shown)->workspace() == workspace &&
             (!swipe || !swipe->has_cover());
    }));
    return ShownOf(member);
  }

  // The middle of `window`'s sidebar, in the window.
  static gfx::Point Sidebar(BrowserWindowInterface* window) {
    views::View* strip = BrowserView::GetBrowserViewForBrowser(window)
                             ->tab_strip_view()
                             ->GetTabStripView();
    gfx::Point point = strip->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToWidget(strip, &point);
    return point;
  }

  // The middle of `window`'s page, in the window.
  static gfx::Point Page(BrowserWindowInterface* window) {
    views::View* page =
        BrowserView::GetBrowserViewForBrowser(window)->multi_contents_view();
    gfx::Point point = page->GetLocalBounds().CenterPoint();
    views::View::ConvertPointToWidget(page, &point);
    return point;
  }

  ui::ScrollEvent MakeScroll(const gfx::Point& point,
                             float x,
                             float y,
                             ui::EventMomentumPhase phase) {
    now_ += kSlowStep;
    return ui::ScrollEvent(ui::EventType::kScroll, gfx::PointF(point),
                           gfx::PointF(point), now_, 0, x, y, x, y, 2, phase);
  }

  // Where the left edge of `window`'s page card is, in the window.
  static int CardLeft(BrowserWindowInterface* window) {
    views::View* page =
        BrowserView::GetBrowserViewForBrowser(window)->multi_contents_view();
    return page->ConvertRectToWidget(page->GetLocalBounds()).x();
  }

  // Where `window`'s page card, its toolbar and page, is laid out, in the
  // window.
  static gfx::Rect Card(BrowserWindowInterface* window) {
    BrowserView* view = BrowserView::GetBrowserViewForBrowser(window);
    gfx::Rect card =
        view->toolbar()->ConvertRectToWidget(view->toolbar()->GetLocalBounds());
    card.Union(view->multi_contents_view()->ConvertRectToWidget(
        view->multi_contents_view()->GetLocalBounds()));
    return card;
  }

  // The color at `x`,`y` in `pixels`, a picture of `window`.
  static SkColor At(BrowserWindowInterface* window,
                    const SkBitmap& pixels,
                    int x,
                    int y) {
    const float scale = static_cast<float>(pixels.width()) /
                        BrowserView::GetBrowserViewForBrowser(window)
                            ->GetWidget()
                            ->GetRootView()
                            ->width();
    return pixels.getColor(static_cast<int>(x * scale),
                           static_cast<int>(y * scale));
  }

  static int Difference(SkColor a, SkColor b) {
    return std::abs(static_cast<int>(SkColorGetR(a)) -
                    static_cast<int>(SkColorGetR(b))) +
           std::abs(static_cast<int>(SkColorGetG(a)) -
                    static_cast<int>(SkColorGetG(b))) +
           std::abs(static_cast<int>(SkColorGetB(a)) -
                    static_cast<int>(SkColorGetB(b)));
  }

  // Checks that `pixels`, a picture of `window`, shows only the tint in the
  // sidebar's strip that ends 11px left of the page card, below the tabs.
  static void ExpectNoEdgeLeftOfTheCard(BrowserWindowInterface* window,
                                        const SkBitmap& pixels) {
    const int card = CardLeft(window);
    const int height = BrowserView::GetBrowserViewForBrowser(window)
                           ->GetWidget()
                           ->GetRootView()
                           ->height();
    // Low in the sidebar, under its tabs and over its foot.
    for (int y : {height * 6 / 10, height * 7 / 10, height * 8 / 10}) {
      const SkColor tint = At(window, pixels, card - 30, y);
      for (int x : {card - 13, card - 12, card - 11}) {
        const SkColor color = At(window, pixels, x, y);
        EXPECT_LT(Difference(color, tint), 24)
            << "at " << x << "," << y << ": " << std::hex << color << " beside "
            << tint;
      }
    }
  }

  // Checks that in `pixels`, a picture of `window`, the tint is one sheet all
  // around the page card: each corner of the card, outside its curve, and the
  // sidebar beside the card show what the margin next to them shows.
  static void ExpectOneTintAroundTheCard(BrowserWindowInterface* window,
                                         const SkBitmap& pixels) {
    const gfx::Rect card = Card(window);
    const gfx::Point seams[][2] = {
        {{card.x() + 1, card.y() + 1}, {card.x() + 1, card.y() - 4}},
        {{card.right() - 2, card.y() + 1}, {card.right() + 4, card.y() + 1}},
        {{card.right() - 2, card.bottom() - 2},
         {card.right() + 4, card.bottom() - 2}},
        {{card.x() + 1, card.bottom() - 2}, {card.x() + 1, card.bottom() + 4}},
        {{card.x() - 4, card.y() - 4}, {card.x() + 4, card.y() - 4}},
        {{card.x() - 4, card.bottom() + 4}, {card.x() + 4, card.bottom() + 4}},
    };
    for (const auto& [part, margin] : seams) {
      const SkColor color = At(window, pixels, part.x(), part.y());
      const SkColor beside = At(window, pixels, margin.x(), margin.y());
      EXPECT_LT(Difference(color, beside), 16)
          << "at " << part.ToString() << ": " << std::hex << color << " beside "
          << beside << " at " << margin.ToString();
    }
  }

  // Sends a trackpad scroll at `point` in `window`, to whatever is there.
  void Scroll(BrowserWindowInterface* window,
              const gfx::Point& point,
              float x,
              float y,
              ui::EventMomentumPhase phase) {
    ui::ScrollEvent event = MakeScroll(point, x, y, phase);
    BrowserView::GetBrowserViewForBrowser(window)->GetWidget()->OnScrollEvent(
        &event);
  }

  // Hands a trackpad scroll to `window`'s swipe, and says whether it kept
  // the scroll from the tabs.
  bool Kept(BrowserWindowInterface* window,
            float x,
            float y,
            ui::EventMomentumPhase phase) {
    ui::ScrollEvent event = MakeScroll(Sidebar(window), x, y, phase);
    SwipeOf(window)->OnScrollEvent(&event);
    return event.handled();
  }

  // Puts two fingers down on the sidebar and moves them `x` across, in steps
  // `step` apart.
  void MoveFingers(BrowserWindowInterface* window,
                   float x,
                   base::TimeDelta step = kSlowStep) {
    const gfx::Point point = Sidebar(window);
    Scroll(window, point, 0, 0, ui::EventMomentumPhase::MAY_BEGIN);
    const int steps = std::max(1, static_cast<int>(std::abs(x) /
                                                   kSlowStepWidth));
    for (int i = 0; i < steps; ++i) {
      now_ += step - kSlowStep;
      Scroll(window, point, x / steps, 0, ui::EventMomentumPhase::NONE);
    }
  }

  void Lift(BrowserWindowInterface* window) {
    Scroll(window, Sidebar(window), 0, 0, ui::EventMomentumPhase::END);
  }

  // How wide the part of `window`'s sidebar that slides is.
  static float SidebarWidth(BrowserWindowInterface* window) {
    return BrowserView::GetBrowserViewForBrowser(window)
        ->tab_strip_view()
        ->GetTabStripView()
        ->width();
  }

  // A trackpad's NSEvent on `window`'s sidebar, `x` across.
  static NSEvent* TrackpadEvent(BrowserWindowInterface* window,
                                CGFloat x,
                                NSEventPhase phase) {
    NSWindow* ns_window =
        window->GetWindow()->GetNativeWindow().GetNativeNSWindow();
    const gfx::Point sidebar = Sidebar(window);
    return cocoa_test_event_utils::TestScrollEvent(
        NSMakePoint(sidebar.x(),
                    NSHeight(ns_window.contentView.frame) - sidebar.y()),
        ns_window, x, 0, true, phase, NSEventPhaseNone);
  }

  // Hands `window` a trackpad's NSEvent as macOS does.
  static void SendTrackpad(BrowserWindowInterface* window,
                           CGFloat x,
                           NSEventPhase phase) {
    [window->GetWindow()->GetNativeWindow().GetNativeNSWindow().contentView
        scrollWheel:TrackpadEvent(window, x, phase)];
  }

  // The NSEvent's `x` that moves the fingers `fingers` across, rightward
  // positive, whichever way the test's scrolling goes.
  static CGFloat DeltaFor(BrowserWindowInterface* window, float fingers) {
    const ui::ScrollEvent probe(base::apple::OwnedNSEvent(
        TrackpadEvent(window, 10, NSEventPhaseChanged)));
    return FingerDelta(probe) > 0 ? fingers : -fingers;
  }

  // Puts two fingers down on `window`'s sidebar and moves them `fingers`
  // across in 5px NSEvents.
  static void TrackpadMove(BrowserWindowInterface* window, float fingers) {
    SendTrackpad(window, 0, NSEventPhaseMayBegin);
    SendTrackpad(window, 0, NSEventPhaseBegan);
    const CGFloat step = DeltaFor(window, fingers < 0 ? -5 : 5);
    for (int i = 0; i < std::abs(fingers) / 5; ++i) {
      SendTrackpad(window, step, NSEventPhaseChanged);
    }
  }

  // Puts an unloaded copy of `window`'s page in its place, as a restored tab
  // that has not loaded yet.
  static content::WebContents* Unload(BrowserWindowInterface* window) {
    content::WebContents* page =
        window->GetTabStripModel()->GetActiveWebContents();
    content::WebContents::CreateParams params(page->GetBrowserContext());
    params.initially_hidden = true;
    params.desired_renderer_state =
        content::WebContents::CreateParams::kNoRendererProcess;
    std::unique_ptr<content::WebContents> copy =
        content::WebContents::Create(params);
    copy->GetController().CopyStateFrom(&page->GetController(),
                                        /*needs_reload=*/true);
    content::WebContents* unloaded = copy.get();
    window->GetTabStripModel()->DiscardWebContents(page, std::move(copy));
    return unloaded;
  }

  // Pins a new tab in `window`.
  static void PinATab(BrowserWindowInterface* window) {
    chrome::AddTabAt(window->GetBrowserForMigrationOnly(), GURL("about:blank"),
                     -1, true);
    window->GetTabStripModel()->SetTabPinned(
        window->GetTabStripModel()->active_index(), true);
  }

  // Whether macOS animates `window` as it is ordered in or out.
  static bool Animates(BrowserWindowInterface* window) {
    return window->GetWindow()
               ->GetNativeWindow()
               .GetNativeNSWindow()
               .animationBehavior != NSWindowAnimationBehaviorNone;
  }

  // Whether the screen shows `window` where it is, under another or not.
  static bool Seen(BrowserWindowInterface* window) {
    return window->GetWindow()
               ->GetNativeWindow()
               .GetNativeNSWindow()
               .alphaValue == 1;
  }

  // Where the part of `window`'s sidebar that slides is, in its sidebar.
  static gfx::Rect SlideArea(BrowserWindowInterface* window) {
    TabStripRegionView* region =
        BrowserView::GetBrowserViewForBrowser(window)->tab_strip_view();
    for (views::View* child : region->children()) {
      if (std::string_view(child->GetClassName()) == "SlideView" &&
          child->GetVisible()) {
        return child->bounds();
      }
    }
    return gfx::Rect();
  }

  // Where `window`'s tab strip starts, and where its pins end, in its sidebar.
  static int StripTop(BrowserWindowInterface* window) {
    TabStripRegionView* region =
        BrowserView::GetBrowserViewForBrowser(window)->tab_strip_view();
    gfx::Point top;
    views::View::ConvertPointToTarget(region->GetTabStripView(), region, &top);
    return top.y();
  }
  static int PinsBottom(BrowserWindowInterface* window) {
    TabStripRegionView* region =
        BrowserView::GetBrowserViewForBrowser(window)->tab_strip_view();
    views::View* pins = views::ScrollView::GetScrollViewForContents(
        views::AsViewClass<TabStripView>(region->GetTabStripView())
            ->GetPinnedTabsContainer());
    gfx::Point bottom(0, pins->height());
    views::View::ConvertPointToTarget(pins, region, &bottom);
    return bottom.y();
  }

  // Swipes `window` all the way to its next workspace, and waits for it.
  BrowserWindowInterface* SwipeToNext(BrowserWindowInterface* window,
                                      const std::string& next) {
    MoveFingers(window, -SidebarWidth(window) * 0.75f);
    Lift(window);
    return WaitForShown(window, next);
  }

  std::string work_;
  base::TimeTicks now_ = base::TimeTicks::Now();
};

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       TheSidebarFollowsTheFingersAndThePageStays) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  MoveFingers(browser(), -kShortSwipe);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  EXPECT_NEAR(swipe->offset(), -kShortSwipe, 0.5f);
  EXPECT_EQ(swipe->target(), reading);
  // Only the sidebar moves until the swipe lands.
  ui::Layer* page = BrowserView::GetBrowserViewForBrowser(browser())
                        ->multi_contents_view()
                        ->layer();
  EXPECT_TRUE(!page || page->transform().IsIdentity());
  EXPECT_EQ(ShownOf(browser()), browser());
  SaveWindowScreenshot(browser(), "swipe-started");
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// Within a profile the pins stay put, since both workspaces show them.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest, ThePinsStayWithinAProfile) {
  PinATab(browser());
  AddWorkspace("Reading", browser()->GetProfile());
  MoveFingers(browser(), -kShortSwipe);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  EXPECT_GT(PinsBottom(browser()), StripTop(browser()));
  EXPECT_EQ(SlideArea(browser()).y(), PinsBottom(browser()));
  SaveWindowScreenshot(browser(), "swipe-pins-stay");
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// Toward another profile's workspace the pins slide with the rest.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       ThePinsSlideTowardAnotherProfile) {
  PinATab(browser());
  AddWorkspace("Personal", &MakeProfile());
  MoveFingers(browser(), -kShortSwipe);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  EXPECT_EQ(SlideArea(browser()).y(), StripTop(browser()));
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// The tab strip is only as tall as its tabs, so the slide reaches down past
// them, and a workspace with more tabs slides in with all of them.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       AWorkspaceWithMoreTabsSlidesInWithAllOfThem) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  TabStripRegionView* region =
      BrowserView::GetBrowserViewForBrowser(browser())->tab_strip_view();
  const int tab =
      region
          ->GetTabAnchorView(
              browser()->GetTabStripModel()->GetActiveTab()->GetHandle())
          ->height();
  const int height = region->GetTabStripView()->height();
  RunWindowCommand(browser(), kNextWorkspace);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  for (int i = 0; i < 4; ++i) {
    chrome::AddTabAt(partner->GetBrowserForMigrationOnly(), GURL("about:blank"),
                     -1, true);
  }
  views::View* partner_strip = BrowserView::GetBrowserViewForBrowser(partner)
                                   ->tab_strip_view()
                                   ->GetTabStripView();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return partner_strip->height() >= height + 4 * tab; }));
  RunWindowCommand(partner, kPreviousWorkspace);
  WaitForShown(browser(), work_);
  const gfx::ImageSkia& coming =
      SwipeOf(PartnerOf(browser(), reading))->picture();
  ASSERT_GT(coming.height(), region->GetTabStripView()->height());

  MoveFingers(browser(), -SidebarWidth(browser()) * 0.45f);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  EXPECT_EQ(swipe->target(), reading);
  EXPECT_GE(SlideArea(browser()).bottom(),
            StripTop(browser()) + coming.height());
  SaveWindowScreenshot(browser(), "swipe-more-tabs-coming");
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest, AShortSwipeSlidesBack) {
  AddWorkspace("Reading", browser()->GetProfile());
  MoveFingers(browser(), -kShortSwipe);
  Lift(browser());
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
  EXPECT_EQ(swipe->offset(), 0);
  EXPECT_FALSE(swipe->shows_slide());
  EXPECT_EQ(ShownOf(browser()), browser());
  // Nothing opened the other workspace's window.
  EXPECT_TRUE(WorkspaceWindow::From(browser())->Partners().empty());
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       PastHalfwayTheOtherWorkspaceLands) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  BrowserWindowInterface* shown = SwipeToNext(browser(), reading);
  EXPECT_FALSE(SwipeOf(shown)->sliding());
  // The hidden window that keeps the workspace left has a picture of its
  // sidebar for the next swipe.
  BrowserWindowInterface* left = PartnerOf(shown, work_);
  ASSERT_TRUE(left);
  EXPECT_TRUE(WorkspaceWindow::From(left)->hidden());
  EXPECT_FALSE(SwipeOf(left)->sliding());
  EXPECT_FALSE(SwipeOf(left)->picture().isNull());
  ui::Layer* page =
      BrowserView::GetBrowserViewForBrowser(shown)
          ->multi_contents_view()
          ->layer();
  EXPECT_TRUE(!page || page->transform().IsIdentity());
}

// As the swipe heads to it, the other workspace's window goes in under this
// one, where its page loads and draws and its sidebar is pictured as it is.
// A swipe that slides back sends it behind again.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       TheOtherWindowDrawsUnderThisOneAsTheSwipeStarts) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL article = embedded_test_server()->GetURL("/title1.html");
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  WorkspaceWindow::From(browser())->Switch(reading);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  ASSERT_TRUE(content::NavigateToURL(
      partner->GetTabStripModel()->GetActiveWebContents(), article));
  WorkspaceWindow::From(partner)->Switch(work_);
  WaitForShown(partner, work_);
  partner = PartnerOf(browser(), reading);
  content::WebContents* page = Unload(partner);
  ASSERT_TRUE(SwipeOf(partner)->picture().isNull());

  MoveFingers(browser(), -kShortSwipe);

  // A see-through theme never shows it, and neither window animates.
  EXPECT_TRUE(partner->GetWindow()->IsVisible());
  EXPECT_FALSE(Seen(partner));
  EXPECT_FALSE(Animates(partner));
  EXPECT_FALSE(Animates(browser()));
  EXPECT_TRUE(WorkspaceWindow::IsHidden(partner));
  EXPECT_TRUE(page->IsBeingCaptured());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return page->GetPrimaryMainFrame()->GetLastCommittedURL() == article;
  }));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !SwipeOf(partner)->picture().isNull(); }));
  EXPECT_EQ(ShownOf(browser()), browser());

  Lift(browser());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !SwipeOf(browser())->sliding(); }));
  EXPECT_FALSE(partner->GetWindow()->IsVisible());
  EXPECT_TRUE(Seen(partner));
  EXPECT_TRUE(Animates(partner));
  EXPECT_TRUE(Animates(browser()));
  EXPECT_FALSE(page->IsBeingCaptured());
  EXPECT_EQ(ShownOf(browser()), browser());

  // A full swipe brings it up, seen.
  BrowserWindowInterface* shown = SwipeToNext(browser(), reading);
  EXPECT_EQ(shown->GetTabStripModel()->GetActiveWebContents(), page);
  EXPECT_TRUE(Seen(shown));
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       PRE_AWorkspaceNotShownSinceLaunchSlidesInWithItsTabs) {
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  WorkspaceWindow::From(browser())->Switch(reading);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  WorkspaceWindow::From(partner)->Switch(work_);
  WaitForShown(partner, work_);
  // Lets the session take the windows' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       AWorkspaceNotShownSinceLaunchSlidesInWithItsTabs) {
  BrowserWindowInterface* shown = nullptr;
  BrowserWindowInterface* behind = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    shown = behind = nullptr;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      (WorkspaceWindow::IsHidden(window) ? behind : shown) = window;
    }
    return shown && behind && shown->GetWindow()->IsVisible() &&
           !behind->GetWindow()->IsVisible();
  }));
  ASSERT_TRUE(SwipeOf(behind)->picture().isNull());

  MoveFingers(shown, -kShortSwipe);

  WorkspaceSwipe* swipe = SwipeOf(shown);
  EXPECT_EQ(swipe->target(), WorkspaceWindow::From(behind)->workspace());
  EXPECT_TRUE(behind->GetWindow()->IsVisible());
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !SwipeOf(behind)->picture().isNull(); }));
  SaveWindowScreenshot(shown->GetBrowserForMigrationOnly(),
                       "swipe-not-shown-since-launch");
  Lift(shown);
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
  EXPECT_FALSE(behind->GetWindow()->IsVisible());
}

// However far the fingers go, the other workspace's sidebar stops where it
// lands, so it never springs back.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       AFarSwipeStopsAtTheNextWorkspace) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  const float width = SidebarWidth(browser());
  MoveFingers(browser(), -width * 1.5f);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  EXPECT_EQ(swipe->target(), reading);
  EXPECT_NEAR(swipe->offset(), -width, 0.5f);
  // Back the other way, it follows the fingers at once.
  Scroll(browser(), Sidebar(browser()), 2 * kSlowStepWidth, 0,
         ui::EventMomentumPhase::NONE);
  EXPECT_NEAR(swipe->offset(), -width + 2 * kSlowStepWidth, 0.5f);
  Lift(browser());
  WaitForShown(browser(), reading);
}

// The page of the window left stays over a page that has not drawn yet, as a
// tab restored and not loaded since, so the switch never shows a blank page.
// It fades once the page draws.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       ThePageLeftStaysUntilTheNewPageDraws) {
  net::test_server::ControllableHttpResponse first(embedded_test_server(),
                                                   "/slow");
  net::test_server::ControllableHttpResponse again(embedded_test_server(),
                                                   "/slow");
  ASSERT_TRUE(embedded_test_server()->Start());
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  RunWindowCommand(browser(), kNextWorkspace);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  content::WebContents* shown =
      partner->GetTabStripModel()->GetActiveWebContents();
  shown->GetController().LoadURL(embedded_test_server()->GetURL("/slow"),
                                 content::Referrer(), ui::PAGE_TRANSITION_TYPED,
                                 std::string());
  first.WaitForRequest();
  // Not kept, so the page asks again when it loads next.
  const std::string no_store[] = {"Cache-Control: no-store"};
  first.Send(net::HTTP_OK, "text/html", "<body>The answer</body>", {},
             no_store);
  first.Done();
  ASSERT_TRUE(content::WaitForLoadStop(shown));
  RunWindowCommand(partner, kPreviousWorkspace);
  WaitForShown(browser(), work_);
  content::WebContents* page = Unload(PartnerOf(browser(), reading));

  RunWindowCommand(browser(), kNextWorkspace);
  again.WaitForRequest();
  ASSERT_TRUE(base::test::RunUntil([&] {
    partner = ShownOf(browser());
    return WorkspaceWindow::From(partner)->workspace() == reading &&
           SwipeOf(partner)->has_cover();
  }));
  base::RunLoop wait;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait.QuitClosure(), base::Milliseconds(300));
  wait.Run();
  EXPECT_FALSE(page->CompletedFirstVisuallyNonEmptyPaint());
  EXPECT_TRUE(SwipeOf(partner)->has_cover());

  again.Send(net::HTTP_OK, "text/html",
             "<body style='background:green'>The answer</body>");
  again.Done();
  EXPECT_TRUE(
      base::test::RunUntil([&] { return !SwipeOf(partner)->has_cover(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest, AFlickLands) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  // 40px at 1px per millisecond.
  MoveFingers(browser(), -40, base::Milliseconds(5));
  Lift(browser());
  WaitForShown(browser(), reading);
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       PastTheFirstWorkspaceTheSidebarOnlyStretches) {
  AddWorkspace("Reading", browser()->GetProfile());
  ASSERT_EQ(list().IndexOf(work_), 0);
  MoveFingers(browser(), SidebarWidth(browser()));
  WorkspaceSwipe* swipe = SwipeOf(browser());
  EXPECT_TRUE(swipe->target().empty());
  EXPECT_GT(swipe->offset(), 0);
  EXPECT_LT(swipe->offset(), 40);
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
  EXPECT_EQ(ShownOf(browser()), browser());
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       ScrollsUpAndDownAndTheMomentumOfASwipe) {
  AddWorkspace("Reading", browser()->GetProfile());
  using enum ui::EventMomentumPhase;
  EXPECT_FALSE(Kept(browser(), 0, 0, MAY_BEGIN));
  EXPECT_FALSE(Kept(browser(), 2, -30, NONE));
  EXPECT_FALSE(Kept(browser(), 20, -10, NONE));
  EXPECT_FALSE(SwipeOf(browser())->sliding());
  EXPECT_FALSE(Kept(browser(), 0, 0, END));
  EXPECT_FALSE(Kept(browser(), 0, -20, INERTIAL_UPDATE));

  EXPECT_FALSE(Kept(browser(), 0, 0, MAY_BEGIN));
  EXPECT_FALSE(Kept(browser(), -10, 0, NONE));
  EXPECT_TRUE(Kept(browser(), -10, 0, NONE));
  EXPECT_TRUE(SwipeOf(browser())->sliding());
  EXPECT_TRUE(Kept(browser(), 0, 0, END));
  EXPECT_TRUE(Kept(browser(), -20, 0, INERTIAL_UPDATE));
  EXPECT_TRUE(Kept(browser(), 0, -20, INERTIAL_UPDATE));
  EXPECT_TRUE(Kept(browser(), 0, 0, END));
  EXPECT_FALSE(Kept(browser(), 0, -20, INERTIAL_UPDATE));
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest, ASwipeOnThePageIsNotASlide) {
  AddWorkspace("Reading", browser()->GetProfile());
  const gfx::Point point = Page(browser());
  Scroll(browser(), point, 0, 0, ui::EventMomentumPhase::MAY_BEGIN);
  for (int i = 0; i < 10; ++i) {
    Scroll(browser(), point, -10, 0, ui::EventMomentumPhase::NONE);
  }
  EXPECT_FALSE(SwipeOf(browser())->sliding());
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest, AHiddenSidebarDoesNotSwipe) {
  AddWorkspace("Reading", browser()->GetProfile());
  auto* state = tabs::VerticalTabStripStateController::From(browser());
  state->RequestCollapse(true);
  ASSERT_TRUE(base::test::RunUntil([&] { return state->IsCollapsed(); }));
  MoveFingers(browser(), -kShortSwipe);
  EXPECT_FALSE(SwipeOf(browser())->sliding());
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       KeysAndClicksPlayTheSlideAndThePageFades) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  RunWindowCommand(browser(), kGoToWorkspace1 + 1);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  EXPECT_TRUE(swipe->sliding());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  BrowserWindowInterface* shown = WaitForShown(browser(), reading);

  views::Button* work = WorkspaceSwitcher::From(shown)->IconFor(work_);
  ASSERT_TRUE(work);
  views::test::ButtonTestApi(work).NotifyClick(
      ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
                     ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON, 0));
  EXPECT_TRUE(SwipeOf(shown)->sliding());
  WaitForShown(browser(), work_);
  // Both workspaces have slid away once, so each has a picture for the next.
  EXPECT_FALSE(SwipeOf(PartnerOf(browser(), reading))->picture().isNull());
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       WithReduceMotionAKeyOnlyFadesThePage) {
  gfx::Animation::SetPrefersReducedMotionForTesting(true);
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  RunWindowCommand(browser(), kNextWorkspace);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  EXPECT_TRUE(swipe->sliding());
  WaitForShown(browser(), reading);
  EXPECT_FALSE(swipe->shows_slide());
  EXPECT_TRUE(swipe->picture().isNull());
  gfx::Animation::SetPrefersReducedMotionForTesting(false);
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       TheSecondSwipeShowsThePictureOfTheWindowLeft) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  BrowserWindowInterface* shown = SwipeToNext(browser(), reading);
  ASSERT_FALSE(SwipeOf(PartnerOf(shown, work_))->picture().isNull());
  MoveFingers(shown, SidebarWidth(shown) * 0.5f);
  WorkspaceSwipe* swipe = SwipeOf(shown);
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  EXPECT_EQ(swipe->target(), work_);
  SaveWindowScreenshot(shown->GetBrowserForMigrationOnly(),
                       "swipe-halfway-back");
  Lift(shown);
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       TheSlideFromBlackTowardAnotherProfile) {
  Theme black;
  black.brightness = 0;
  SetThemeOfWindow(browser(), black);
  Profile& personal = MakeProfile();
  const std::string home = AddWorkspace("Home", &personal);
  // Home's window opens, then slides away, so the next slide has its picture
  // and its tint.
  BrowserWindowInterface* shown = SwipeToNext(browser(), home);
  RunWindowCommand(shown, kPreviousWorkspace);
  BrowserWindowInterface* work = WaitForShown(browser(), work_);
  ASSERT_FALSE(SwipeOf(shown)->picture().isNull());
  MoveFingers(work, -SidebarWidth(work) * 0.5f);
  WorkspaceSwipe* swipe = SwipeOf(work);
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  EXPECT_EQ(swipe->target(), home);
  SaveWindowScreenshot(work->GetBrowserForMigrationOnly(),
                       "swipe-halfway-other-profile-dark");
  Lift(work);
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// While the fingers hold the sidebar partway toward a workspace of another
// theme, every part of the window that draws the tint draws the same blend.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       HeldPartwayTheTintAroundTheCardIsOneBlend) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  const std::vector<SuggestedTheme> suggested = SuggestedThemes();
  Theme butter;
  butter.colors = suggested[4].colors;
  SetThemeOfWindow(browser(), butter);
  RunWindowCommand(browser(), kNextWorkspace);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  Theme wine;
  wine.colors = suggested[6].colors;
  wine.brightness = suggested[6].brightness;
  SetThemeOfWindow(partner, wine);
  RunWindowCommand(partner, kPreviousWorkspace);
  WaitForShown(browser(), work_);
  const SkBitmap before = CaptureWindow(browser());
  ExpectOneTintAroundTheCard(browser(), before);

  MoveFingers(browser(), -SidebarWidth(browser()) * 0.4f);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  const SkBitmap held = CaptureWindow(browser());
  SaveBitmap(held, "swipe-held-blend");
  const gfx::Rect card = Card(browser());
  const gfx::Point margin(card.right() + 4, card.CenterPoint().y());
  EXPECT_GT(Difference(At(browser(), held, margin.x(), margin.y()),
                       At(browser(), before, margin.x(), margin.y())),
            40);
  ExpectOneTintAroundTheCard(browser(), held);
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// Over glass, a held swipe between two workspaces of one theme lets no more of
// the desktop through than the theme does.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       HeldOverGlassTheWindowStaysAsSolidAsItsTheme) {
  if (!CanShowGlass() || ReducesTransparency()) {
    GTEST_SKIP() << "This Mac draws no glass.";
  }
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  Theme look;
  look.colors = SuggestedThemes()[4].colors;
  look.transparency = 2;
  SetThemeOfWindow(browser(), look);
  RunWindowCommand(browser(), kNextWorkspace);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  SetThemeOfWindow(partner, look);
  RunWindowCommand(partner, kPreviousWorkspace);
  WaitForShown(browser(), work_);
  browser()->GetWindow()->Activate();
  ASSERT_TRUE(base::test::RunUntil([&] { return ShowsGlass(browser()); }));
  const SkBitmap before = CaptureWindow(browser());

  MoveFingers(browser(), -SidebarWidth(browser()) * 0.4f);
  WorkspaceSwipe* swipe = SwipeOf(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  const SkBitmap held = CaptureWindow(browser());
  SaveBitmap(held, "swipe-held-glass");
  const gfx::Rect card = Card(browser());
  for (const gfx::Point& margin :
       {gfx::Point(card.right() + 4, card.CenterPoint().y()),
        gfx::Point(card.CenterPoint().x(), card.y() - 4),
        gfx::Point(card.CenterPoint().x(), card.bottom() + 4),
        gfx::Point(card.x() / 2, card.bottom() + 4)}) {
    const SkColor was = At(browser(), before, margin.x(), margin.y());
    const SkColor is = At(browser(), held, margin.x(), margin.y());
    EXPECT_NEAR(SkColorGetA(was), WindowCover(look.transparency) * 255, 2);
    EXPECT_NEAR(SkColorGetA(is), SkColorGetA(was), 2) << margin.ToString();
    EXPECT_LT(Difference(is, was), 16)
        << margin.ToString() << ": " << std::hex << is << " was " << was;
  }
  Lift(browser());
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// The phases AppKit gives a real trackpad's NSEvents.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       ATrackpadSwipeThroughAppKitLands) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  TrackpadMove(browser(), -SidebarWidth(browser()) * 0.75f);
  EXPECT_TRUE(SwipeOf(browser())->sliding());
  EXPECT_EQ(SwipeOf(browser())->target(), reading);
  SendTrackpad(browser(), 0, NSEventPhaseEnded);
  WaitForShown(browser(), reading);
}

// In the VM, through pnpm run window-tests: the slide in a real window, with
// pictures on both sides.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest, MANUAL_ASwipeInARealWindow) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  RunWindowCommand(browser(), kNextWorkspace);
  BrowserWindowInterface* shown = WaitForShown(browser(), reading);
  RunWindowCommand(shown, kPreviousWorkspace);
  WaitForShown(browser(), work_);
  ASSERT_FALSE(SwipeOf(PartnerOf(browser(), reading))->picture().isNull());

  const float width = SidebarWidth(browser());
  WorkspaceSwipe* swipe = SwipeOf(browser());
  TrackpadMove(browser(), -width * 0.25f);
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  SaveNativeWindowScreenshot(browser(), "swipe-real-a-quarter");
  for (int i = 0; i < width * 0.25f / 5; ++i) {
    SendTrackpad(browser(), DeltaFor(browser(), -5), NSEventPhaseChanged);
  }
  EXPECT_NEAR(swipe->offset(), -width * 0.5f, 5);
  SaveNativeWindowScreenshot(browser(), "swipe-real-halfway");
  for (int i = 0; i < width * 0.25f / 5; ++i) {
    SendTrackpad(browser(), DeltaFor(browser(), -5), NSEventPhaseChanged);
  }
  SaveNativeWindowScreenshot(browser(), "swipe-real-three-quarters");
  SendTrackpad(browser(), 0, NSEventPhaseEnded);
  shown = WaitForShown(browser(), reading);
  SaveNativeWindowScreenshot(shown->GetBrowserForMigrationOnly(),
                             "swipe-real-landed");

  // Back the other way: nothing of the card's edge stays over the sidebar.
  // The card has an edge on black.
  Theme black;
  black.brightness = 0;
  SetThemeOfWindow(shown, black);
  SetThemeOfWindow(PartnerOf(shown, work_), black);
  RunWindowCommand(shown, kPreviousWorkspace);
  WaitForShown(browser(), work_);
  base::RunLoop settle;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, settle.QuitClosure(), base::Milliseconds(500));
  settle.Run();
  ExpectNoEdgeLeftOfTheCard(browser(), CaptureNativeWindow(browser()));
  SaveNativeWindowScreenshot(browser(), "swipe-real-back");
}


// Whatever draws the card's edge while the page fades in draws it where the
// card is laid out, so no outline stays over the sidebar after the fade.
IN_PROC_BROWSER_TEST_F(WorkspaceSwipeBrowserTest,
                       NoEdgeIsLeftOverTheSidebarAfterThePageFades) {
  // The card has an edge on black, and the new workspace starts on black too.
  Theme black;
  black.brightness = 0;
  SetThemeOfWindow(browser(), black);
  gfx::ScopedAnimationDurationScaleMode slow(10);
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  RunWindowCommand(browser(), kNextWorkspace);
  BrowserWindowInterface* shown = WaitForShown(browser(), reading);
  // Back to the workspace before.
  RunWindowCommand(shown, kPreviousWorkspace);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ShownOf(browser()) == browser() && SwipeOf(browser())->has_cover();
  }));
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  view->GetWidget()->non_client_view()->frame_view()->SchedulePaint();
  view->tab_strip_view()->SchedulePaint();
  base::RunLoop loop;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, loop.QuitClosure(), base::Milliseconds(200));
  loop.Run();
  ASSERT_TRUE(SwipeOf(browser())->has_cover());
  WaitForShown(browser(), work_);

  ExpectNoEdgeLeftOfTheCard(browser(), CaptureWindow(browser()));
  SaveWindowScreenshot(browser(), "swipe-edge-after-fade");
}

// Gets workspaces ready ahead, as uw does outside tests.
class WorkspaceReadyBrowserTest : public WorkspaceSwipeBrowserTest {
 protected:
  void SetUp() override {
    WorkspaceSwipe::GetReadyInTestsForTesting(true);
    WorkspaceSwipeBrowserTest::SetUp();
  }

  void TearDown() override {
    WorkspaceSwipeBrowserTest::TearDown();
    WorkspaceSwipe::GetReadyInTestsForTesting(false);
  }

  // Waits until `window`'s partner for `workspace` is ready behind it: its
  // sidebar pictured, and the window behind again.
  static BrowserWindowInterface* WaitForReady(BrowserWindowInterface* window,
                                              const std::string& workspace) {
    BrowserWindowInterface* ready = nullptr;
    EXPECT_TRUE(base::test::RunUntil([&] {
      ready = PartnerOf(window, workspace);
      content::WebContents* page =
          ready ? ready->GetTabStripModel()->GetActiveWebContents() : nullptr;
      return page && !SwipeOf(ready)->picture().isNull() &&
             !ready->GetWindow()->IsVisible() && !page->IsBeingCaptured();
    }));
    return ready;
  }

  // Opens a window from `window`, as Cmd+N does, and returns it.
  static BrowserWindowInterface* OpenWindowFrom(Browser* window) {
    const std::vector<BrowserWindowInterface*> known =
        GetAllBrowserWindowInterfaces();
    chrome::NewWindow(window);
    BrowserWindowInterface* opened = nullptr;
    EXPECT_TRUE(base::test::RunUntil([&] {
      for (BrowserWindowInterface* each : GetAllBrowserWindowInterfaces()) {
        if (!std::ranges::contains(known, each) &&
            !WorkspaceWindow::IsHidden(each)) {
          opened = each;
        }
      }
      return !!opened;
    }));
    return opened;
  }

  // Puts what Memory Saver leaves in place of `window`'s page: the page's
  // history, unloaded.
  static content::WebContents* Discard(BrowserWindowInterface* window) {
    content::WebContents* unloaded = Unload(window);
    unloaded->SetWasDiscarded(true);
    return unloaded;
  }

 private:
  // Whoever uses the computer the tests run on does not hold them back.
  ui::ScopedSetIdleState paused_{ui::IDLE_STATE_IDLE};
};

constexpr char kAside[] = "data:text/html,<title>Aside</title>Aside";
constexpr char kArticle[] = "data:text/html,<title>Article</title>Article";

IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       PRE_AfterARestartTheOtherWorkspaceIsReadyBeforeASwipe) {
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  WorkspaceWindow::From(browser())->Switch(reading);
  BrowserWindowInterface* partner = WaitForShown(browser(), reading);
  ASSERT_TRUE(content::NavigateToURL(
      partner->GetTabStripModel()->GetActiveWebContents(), GURL(kAside)));
  WorkspaceWindow::From(partner)->Switch(work_);
  WaitForShown(partner, work_);
  // Lets the session take the windows' data before the browser quits.
  base::RunLoop().RunUntilIdle();
}

// After a restart, the workspace behind has its sidebar pictured with no
// swipe, then goes behind again, unseen all along. Its page doesn't load.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       AfterARestartTheOtherWorkspaceIsReadyBeforeASwipe) {
  BrowserWindowInterface* shown = nullptr;
  BrowserWindowInterface* behind = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    shown = behind = nullptr;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      (WorkspaceWindow::IsHidden(window) ? behind : shown) = window;
    }
    return shown && behind && shown->GetWindow()->IsVisible();
  }));
  const std::string reading = WorkspaceWindow::From(behind)->workspace();
  EXPECT_EQ(WaitForReady(shown, reading), behind);
  content::WebContents* aside =
      behind->GetTabStripModel()->GetActiveWebContents();
  EXPECT_EQ(aside->GetVisibleURL(), GURL(kAside));
  EXPECT_TRUE(aside->GetController().NeedsReload());
  EXPECT_TRUE(Seen(behind));
  EXPECT_TRUE(Animates(shown));
  EXPECT_EQ(ShownOf(shown), shown);

  // The swipe starts with the picture already in.
  MoveFingers(shown, -kShortSwipe);
  WorkspaceSwipe* swipe = SwipeOf(shown);
  EXPECT_EQ(swipe->target(), reading);
  ASSERT_TRUE(base::test::RunUntil([&] { return swipe->shows_slide(); }));
  SaveWindowScreenshot(shown->GetBrowserForMigrationOnly(),
                       "swipe-ready-after-restart");
  Lift(shown);
  ASSERT_TRUE(base::test::RunUntil([&] { return !swipe->sliding(); }));
}

// A window gets every other workspace ready, the one on another profile too,
// so keys and clicks are instant as well as swipes.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       EveryWorkspaceGetsReadyBehindTheWindow) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  const std::string home = AddWorkspace("Home", &MakeProfile());
  BrowserWindowInterface* next = WaitForReady(browser(), reading);
  BrowserWindowInterface* last = WaitForReady(browser(), home);
  EXPECT_TRUE(WorkspaceWindow::IsHidden(next));
  EXPECT_TRUE(WorkspaceWindow::IsHidden(last));
  EXPECT_NE(last->GetProfile(), browser()->GetProfile());
  EXPECT_EQ(ShownOf(browser()), browser());
  EXPECT_EQ(WorkspaceWindow::From(browser())->Partners().size(), 2u);

  // A key goes to the far workspace at once, with no window to open.
  RunWindowCommand(browser(), kGoToWorkspace1 + 2);
  EXPECT_EQ(WaitForShown(browser(), home), last);
}

// A window opened ahead for a workspace that has tabs adds no blank tab to
// it: it shows the tab the workspace's last used window shows.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       AWindowOpenedAheadAddsNoBlankTab) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  WorkspaceWindow::From(browser())->Switch(reading);
  BrowserWindowInterface* first = WaitForShown(browser(), reading);
  ASSERT_TRUE(content::NavigateToURL(
      first->GetTabStripModel()->GetActiveWebContents(), GURL(kArticle)));
  ASSERT_EQ(first->GetTabStripModel()->count(), 1);
  WorkspaceWindow::From(first)->Switch(work_);
  WaitForShown(first, work_);
  first = PartnerOf(browser(), reading);

  BrowserWindowInterface* opened = OpenWindowFrom(browser());
  ASSERT_TRUE(opened);
  ASSERT_EQ(WorkspaceWindow::From(opened)->workspace(), work_);
  BrowserWindowInterface* second = WaitForReady(opened, reading);
  // With one list, all windows share the hidden one.
  ASSERT_EQ(second == first, OneTabList());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return first->GetTabStripModel()->count() == 1 &&
           second->GetTabStripModel()->count() == 1;
  }));
  EXPECT_EQ(second->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            GURL(kArticle));
}

// A window opened ahead takes a workspace's many tabs in a slice at a time, so
// it is pictured once it has them all, and still shows the last used tab.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       AWindowOpenedAheadIsPicturedWithAllItsTabs) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  WorkspaceWindow::From(browser())->Switch(reading);
  BrowserWindowInterface* first = WaitForShown(browser(), reading);
  ASSERT_TRUE(content::NavigateToURL(
      first->GetTabStripModel()->GetActiveWebContents(), GURL(kArticle)));
  constexpr int kTabs = 40;
  for (int i = 1; i < kTabs; ++i) {
    chrome::AddTabAt(first->GetBrowserForMigrationOnly(), GURL(kAside), -1,
                     false);
  }
  ASSERT_EQ(first->GetTabStripModel()->count(), kTabs);
  WorkspaceWindow::From(first)->Switch(work_);
  WaitForShown(first, work_);
  first = PartnerOf(browser(), reading);

  BrowserWindowInterface* opened = OpenWindowFrom(browser());
  ASSERT_TRUE(opened);
  BrowserWindowInterface* second = WaitForReady(opened, reading);
  ASSERT_EQ(second == first, OneTabList());
  EXPECT_GE(second->GetTabStripModel()->count(), kTabs);
  EXPECT_EQ(second->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL(),
            GURL(kArticle));
}

// Getting ready keeps the browser busy long enough to feel, so nothing opens
// until the user pauses.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       NothingGetsReadyWhileTheUserIsBusy) {
  std::optional<ui::ScopedSetIdleState> busy(ui::IDLE_STATE_ACTIVE);
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  base::RunLoop loop;
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, loop.QuitClosure(), base::Seconds(2));
  loop.Run();
  EXPECT_TRUE(WorkspaceWindow::From(browser())->Partners().empty());

  busy.reset();
  EXPECT_TRUE(WaitForReady(browser(), reading));
}

// A sidebar that changes behind its window is pictured again once the
// changes stop.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       ASidebarThatChangesBehindIsPicturedAgain) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  BrowserWindowInterface* partner = WaitForReady(browser(), reading);
  const gfx::ImageSkia before = SwipeOf(partner)->picture();

  chrome::AddTabAt(partner->GetBrowserForMigrationOnly(), GURL("about:blank"),
                   -1, false);
  // Taller by the new tab.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return SwipeOf(partner)->picture().height() > before.height() &&
           !partner->GetWindow()->IsVisible();
  }));
  EXPECT_EQ(ShownOf(browser()), browser());
}

// A page Memory Saver unloaded stays unloaded while its window's changed
// sidebar is pictured again, until a slide heads to it.
IN_PROC_BROWSER_TEST_F(WorkspaceReadyBrowserTest,
                       APageMemorySaverUnloadedStaysUnloaded) {
  const std::string reading = AddWorkspace("Reading", browser()->GetProfile());
  BrowserWindowInterface* partner = WaitForReady(browser(), reading);
  const gfx::ImageSkia before = SwipeOf(partner)->picture();

  content::WebContents* page = Discard(partner);
  chrome::AddTabAt(partner->GetBrowserForMigrationOnly(), GURL("about:blank"),
                   -1, false);
  EXPECT_TRUE(base::test::RunUntil([&] {
    return SwipeOf(partner)->picture().height() > before.height() &&
           !partner->GetWindow()->IsVisible();
  }));
  EXPECT_EQ(partner->GetTabStripModel()->GetActiveWebContents(), page);
  EXPECT_TRUE(page->GetController().NeedsReload());

  MoveFingers(browser(), -kShortSwipe);
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return !page->GetController().NeedsReload(); }));
  Lift(browser());
  ASSERT_TRUE(
      base::test::RunUntil([&] { return !SwipeOf(browser())->sliding(); }));
}

}  // namespace
}  // namespace uw
