// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/components/look/tint.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/environment.h"
#include "base/functional/callback_helpers.h"
#include "base/numerics/safe_conversions.h"
#include "base/scoped_observation.h"
#include "base/strings/strcat.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "build/build_config.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_test_util.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/color/chrome_color_id.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_style.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/tab_strip_region_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/toolbar/toolbar_view.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/mojom/themes.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_provider_manager.h"
#include "ui/compositor/compositor.h"
#include "ui/compositor/compositor_observer.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/separator.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "uw/browser/agent/skill_folders.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/ui/look/page_card.h"
#include "uw/browser/ui/look/page_space_prefs.h"
#include "uw/browser/ui/look/sidebar_tab_fill.h"
#include "uw/browser/workspaces/workspace_theme.h"
#include "uw/components/look/theme.h"
#include "uw/components/look/theme_prefs.h"

namespace uw {
namespace {

constexpr SkColor kButter = SkColorSetRGB(0xF7, 0xE0, 0x8A);
constexpr SkColor kWine = SkColorSetRGB(0x5A, 0x1F, 0x3A);

int Channel(SkColor color, int shift) {
  return (color >> shift) & 0xFF;
}

// The largest difference between two colors in any one channel.
int Gap(SkColor first, SkColor second) {
  int gap = 0;
  for (int shift : {0, 8, 16}) {
    gap =
        std::max(gap, std::abs(Channel(first, shift) - Channel(second, shift)));
  }
  return gap;
}

// The largest step between neighboring pixels along 40 pixels of a row.
int Roughness(const SkBitmap& window, int x, int y) {
  int most = 0;
  for (int step = 0; step < 40; ++step) {
    most = std::max(most, Gap(window.getColor(x + step, y),
                              window.getColor(x + step + 1, y)));
  }
  return most;
}

// Where the tabs of `sidebar`, rows and pin tiles, are on the screen, from the
// top and then from the left.
std::vector<gfx::Rect> TabsOnScreen(const views::View* sidebar) {
  std::vector<gfx::Rect> tabs;
  const std::function<void(const views::View*)> visit =
      [&](const views::View* view) {
        if (std::string_view(view->GetClassName()) == "TabView") {
          tabs.push_back(view->GetBoundsInScreen());
        }
        for (const views::View* child : view->children()) {
          visit(child);
        }
      };
  visit(sidebar);
  std::ranges::sort(tabs, {}, [](const gfx::Rect& tab) {
    return std::pair(tab.y(), tab.x());
  });
  return tabs;
}

// A picture of a window, read by places on the screen.
class WindowPicture {
 public:
  explicit WindowPicture(Browser* browser)
      : window_(CaptureWindow(browser)),
        bounds_(BrowserView::GetBrowserViewForBrowser(browser)
                    ->GetWidget()
                    ->GetClientAreaBoundsInScreen()) {}

  SkColor At(int x, int y) const {
    const float scale = static_cast<float>(window_.width()) / bounds_.width();
    return window_.getColor(base::ClampRound((x - bounds_.x()) * scale),
                            base::ClampRound((y - bounds_.y()) * scale));
  }

 private:
  const SkBitmap window_;
  const gfx::Rect bounds_;
};

class TintBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  TintBrowserTest() {
#if !BUILDFLAG(IS_MAC)
    // Elsewhere browser tests draw nothing unless asked to, and these tests
    // read the window's pixels.
    EnablePixelOutput();
#endif
  }

  void SetUpOnMainThread() override {
    HeadlessModeBrowserTest::SetUpOnMainThread();
    // The chat page lists skills: none from the user's own folder.
    SetAgentsSkillsFolderForTesting(
        browser()->GetProfile()->GetPath().AppendASCII("agents-skills"));
  }

  ThemeService* theme() {
    return ThemeServiceFactory::GetForProfile(browser()->GetProfile());
  }

  SkColor Color(ui::ColorId id) { return Color(browser(), id); }

  // The window's own colors, without the page color on its toolbar. They
  // leave out the sidebar's colors from the theme too, which match these in
  // light mode.
  SkColor Color(Browser* window, ui::ColorId id) {
    ui::ColorProviderKey key = BrowserView::GetBrowserViewForBrowser(window)
                                   ->GetWidget()
                                   ->GetColorProviderKeyForTesting();
    key.app_controller = nullptr;
    return ui::ColorProviderManager::Get().GetColorProviderFor(key)->GetColor(
        id);
  }

  // Saves `theme` as the picker does: in the profile's prefs, with its first
  // color as shown as Chromium's user color.
  void SetTheme(Profile* profile, const Theme& theme) {
    WriteTheme(*profile->GetPrefs(), theme);
    ThemeServiceFactory::GetForProfile(profile)
        ->SetUserColorAndBrowserColorVariant(
            ColorAsShown(theme, theme.colors[0]),
            ui::mojom::BrowserColorVariant::kTonalSpot);
  }

  // The default colors at no brightness: the Black suggestion.
  static Theme Black() {
    Theme black;
    black.brightness = 0;
    return black;
  }

  void Pick(SkColor color) {
    theme()->SetUserColorAndBrowserColorVariant(
        color, ui::mojom::BrowserColorVariant::kTonalSpot);
  }
};

// The default theme is light, and black is dark. Dark mode puts the toolbar
// and the card on uw's blacks.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, TheDefaultIsLightAndBlackIsDark) {
  EXPECT_EQ(Color(ui::kColorFrameActive), kDefaultLightTint);
  EXPECT_EQ(Color(kColorTabForegroundInactiveFrameActive), kDarkTextOnTint);
  EXPECT_EQ(Color(kColorTabBackgroundActiveFrameActive), SK_ColorWHITE);

  SetTheme(browser()->GetProfile(), Black());
  EXPECT_EQ(Color(ui::kColorFrameActive), SK_ColorBLACK);
  EXPECT_EQ(Color(kColorTabForegroundInactiveFrameActive), kLightTextOnTint);
  EXPECT_NE(Color(kColorToolbar), kBlackCard);

  theme()->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  EXPECT_EQ(Color(kColorToolbar), kBlackCard);
  EXPECT_EQ(Color(kColorLocationBarBackground), kBlackCardField);
  EXPECT_EQ(Color(kColorOmniboxResultsBackground), kBlackCardField);
  EXPECT_EQ(Color(kColorToolbarContentAreaSeparator), kBlackCardLine);
  EXPECT_EQ(Color(kColorPageCardEdge), kBlackCardEdge);

  SetTheme(browser()->GetProfile(), Theme());
  theme()->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kLight);
  EXPECT_EQ(Color(kColorPageCardEdge), SK_ColorTRANSPARENT);
}

// No brightness is black whatever the colors, with Chromium's neutral colors.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, NoBrightnessIsBlackWhateverTheColors) {
  SetTheme(browser()->GetProfile(), Black());
  const SkColor neutral = Color(ui::kColorSysPrimary);
  Theme wine;
  wine.colors = {kWine};
  wine.brightness = 0;
  SetTheme(browser()->GetProfile(), wine);
  EXPECT_EQ(Color(ui::kColorFrameActive), SK_ColorBLACK);
  EXPECT_EQ(Color(ui::kColorSysPrimary), neutral);
  theme()->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  SaveWindowScreenshot(browser(), "dark-black");

  theme()->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kLight);
  wine.brightness = kFullBrightness;
  SetTheme(browser()->GetProfile(), wine);
  EXPECT_EQ(Color(ui::kColorFrameActive), kWine);
}

IN_PROC_BROWSER_TEST_F(TintBrowserTest, APickedColorBecomesTheTint) {
  Pick(kWine);
  EXPECT_EQ(Color(ui::kColorFrameActive), kWine);
  EXPECT_EQ(Color(ui::kColorFrameInactive), kWine);
  EXPECT_EQ(Color(kColorTabForegroundInactiveFrameActive), kLightTextOnTint);
  EXPECT_EQ(Color(kColorTabForegroundActiveFrameActive), kLightTextOnTint);
  SaveWindowScreenshot(browser(), "tint-wine");

  Pick(kButter);
  EXPECT_EQ(Color(ui::kColorFrameActive), kButter);
  EXPECT_EQ(Color(kColorTabForegroundInactiveFrameActive), kDarkTextOnTint);
  EXPECT_EQ(Color(kColorTabBackgroundActiveFrameActive), SK_ColorWHITE);
  SaveWindowScreenshot(browser(), "tint-butter");
}

// The sidebar and the window frame behind the page card each paint their
// part of the tint. A seam between them shows as a band of another color
// above and below the card.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, SidebarAndFrameDrawOneGradient) {
  const SkBitmap window = CaptureWindow(browser());
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  const gfx::Rect bounds = view->GetWidget()->GetClientAreaBoundsInScreen();
  const float scale = static_cast<float>(window.width()) / bounds.width();
  const int seam =
      base::ClampRound((view->vertical_tab_strip_region_view_for_testing()
                            ->GetBoundsInScreen()
                            .right() -
                        bounds.x()) *
                       scale);
  const int reach = base::ClampRound(24 * scale);
  const int inset = base::ClampRound(3 * scale);
  for (int y : {inset, window.height() - inset}) {
    EXPECT_LE(
        Gap(window.getColor(seam - reach, y), window.getColor(seam + reach, y)),
        3)
        << "at y=" << y;
  }

  EXPECT_NE(window.getColor(seam + reach, inset),
            window.getColor(seam + reach, window.height() - inset));
}

// A square corner shows the toolbar or the page where the tint should be.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, ThePageCardHasFourRoundCorners) {
  SetTheme(browser()->GetProfile(), Black());
  const SkBitmap window = CaptureWindow(browser());
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  const gfx::Rect bounds = view->GetWidget()->GetClientAreaBoundsInScreen();
  const float scale = static_cast<float>(window.width()) / bounds.width();
  gfx::Rect card = view->toolbar()->GetBoundsInScreen();
  card.Union(view->multi_contents_view()->GetBoundsInScreen());
  card.Offset(-bounds.OffsetFromOrigin());
  const auto color_at = [&](gfx::Point corner, int x, int y) {
    return window.getColor(base::ClampRound((corner.x() + x) * scale),
                           base::ClampRound((corner.y() + y) * scale));
  };

  struct Corner {
    const char* name;
    gfx::Point point;
    int into_card_x;
    int into_card_y;
  };
  const Corner corners[] = {
      {"top left", card.origin(), 1, 1},
      {"top right", card.top_right(), -1, 1},
      {"bottom left", card.bottom_left(), 1, -1},
      {"bottom right", card.bottom_right(), -1, -1},
  };
  for (const Corner& corner : corners) {
    const SkColor inside =
        color_at(corner.point, corner.into_card_x, corner.into_card_y);
    const SkColor outside = color_at(corner.point, -4 * corner.into_card_x,
                                     -4 * corner.into_card_y);
    EXPECT_LE(Gap(inside, outside), 3) << corner.name;
  }
  const gfx::Point center = card.CenterPoint();
  EXPECT_GT(Gap(color_at(center, 0, 0), color_at(card.origin(), -4, -4)), 3);
}

// On black, the card shows by its gray edge just outside it.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, TheBlackCardHasAGrayEdge) {
  SetTheme(browser()->GetProfile(), Black());
  const SkBitmap window = CaptureWindow(browser());
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  const gfx::Rect bounds = view->GetWidget()->GetClientAreaBoundsInScreen();
  const float scale = static_cast<float>(window.width()) / bounds.width();
  gfx::Rect card = view->toolbar()->GetBoundsInScreen();
  card.Union(view->multi_contents_view()->GetBoundsInScreen());
  card.Offset(-bounds.OffsetFromOrigin());
  const auto color_at = [&](float x, float y) {
    return window.getColor(base::ClampFloor(x * scale),
                           base::ClampFloor(y * scale));
  };
  const float middle_x = card.CenterPoint().x();
  const float middle_y = card.CenterPoint().y();
  EXPECT_LE(Gap(color_at(middle_x, card.y() - 0.5f), kBlackCardEdge), 3);
  EXPECT_LE(Gap(color_at(middle_x, card.bottom() + 0.5f), kBlackCardEdge), 3);
  EXPECT_LE(Gap(color_at(card.right() + 0.5f, middle_y), kBlackCardEdge), 3);
  EXPECT_LE(Gap(color_at(card.x() - 0.5f, middle_y), kBlackCardEdge), 3);
  EXPECT_LE(Gap(color_at(middle_x, card.y() - 4), SK_ColorBLACK), 3);
}

// With the margin off, the black card keeps its round corners and its gray
// edge beside the sidebar only. Where it meets the window's edges its corners
// are square, for the window's own corners to round. See
// docs/plans/arc-style-look.md#margin.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, WithoutSpaceOnlyTheSidebarSideIsRound) {
  SetTheme(browser()->GetProfile(), Black());
  g_browser_process->local_state()->SetBoolean(kPageSpacePref, false);
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return view->toolbar()->GetBoundsInScreen().y() ==
           view->GetWidget()->GetClientAreaBoundsInScreen().y();
  }));
  const SkBitmap window = CaptureWindow(browser());
  const gfx::Rect bounds = view->GetWidget()->GetClientAreaBoundsInScreen();
  const float scale = static_cast<float>(window.width()) / bounds.width();
  gfx::Rect card = view->toolbar()->GetBoundsInScreen();
  card.Union(view->multi_contents_view()->GetBoundsInScreen());
  card.Offset(-bounds.OffsetFromOrigin());
  EXPECT_EQ(card.y(), 0);
  EXPECT_EQ(card.right(), bounds.width());
  EXPECT_EQ(card.bottom(), bounds.height());
  const auto color_at = [&](float x, float y) {
    return window.getColor(base::ClampFloor(x * scale),
                           base::ClampFloor(y * scale));
  };

  EXPECT_LE(Gap(color_at(card.x() + 1, card.y() + 1), SK_ColorBLACK), 3);
  EXPECT_LE(Gap(color_at(card.x() + 1, card.bottom() - 1), SK_ColorBLACK), 3);
  EXPECT_LE(
      Gap(color_at(card.x() - 0.5f, card.CenterPoint().y()), kBlackCardEdge),
      3);
  EXPECT_LE(Gap(color_at(card.right() - 1, card.y() + 1),
                color_at(card.right() - 24, card.y() + 1)),
            3);
  EXPECT_LE(Gap(color_at(card.right() - 1, card.bottom() - 1),
                color_at(card.right() - 24, card.bottom() - 1)),
            3);
}

// uw's own pages use the same blacks in dark mode.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, TheChatPageIsBlackInDarkMode) {
  theme()->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL("chrome://chat/")));
  EXPECT_EQ(
      content::EvalJs(browser()->tab_strip_model()->GetActiveWebContents(),
                      "getComputedStyle(document.documentElement)"
                      ".getPropertyValue('--background').trim()"),
      "#0a0a0a");
  SaveWindowScreenshot(browser(), "chat-dark");
}

// uw's other pages are on the same blacks in dark mode: the providers page
// and the terminal on the page black, and the command bar's card one step up.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, UwPagesAreBlackInDarkMode) {
  // The terminal's shell reads none of the user's startup files.
  base::Environment::Create()->SetVar("ZDOTDIR", "/var/empty");
  theme()->SetBrowserColorScheme(ThemeService::BrowserColorScheme::kDark);
  const auto open = [&](const std::string& url) {
    EXPECT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(url)));
    return browser()->tab_strip_model()->GetActiveWebContents();
  };
  const auto style = [](content::WebContents* page,
                        const std::string& property) {
    return content::EvalJs(page,
                           "getComputedStyle(document.documentElement)"
                           ".getPropertyValue('" +
                               property + "').trim()")
        .ExtractString();
  };

  EXPECT_EQ(style(open("chrome://ai/"), "--background"), "#0a0a0a");
  SaveWindowScreenshot(browser(), "providers-dark");

  EXPECT_EQ(content::EvalJs(open("chrome://terminal/"),
                            "getComputedStyle(document.body).backgroundColor"),
            "rgb(10, 10, 10)");
  SaveWindowScreenshot(browser(), "terminal-dark");

  EXPECT_EQ(style(open("chrome://uw-command-bar.top-chrome/"), "--card"),
            "#171717");
  SaveWindowScreenshot(browser(), "command-bar-dark");
}

// Two colors run from the first, at the top leading corner, to the second, at
// the bottom trailing corner.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, ATwoColorThemeRunsThroughBothColors) {
  Theme butter_to_sky;
  butter_to_sky.colors = {kButter, kSky};
  SetTheme(browser()->GetProfile(), butter_to_sky);
  const SkBitmap window = CaptureWindow(browser());
  const int width = window.width();
  const int height = window.height();
  EXPECT_LE(Gap(window.getColor(width / 40, 3), kButter), 6);
  EXPECT_LE(Gap(window.getColor(width - width / 40, height - 3), kSky), 6);
  SaveWindowScreenshot(browser(), "theme-two-colors");
}

// Tab rows have no fill until the pointer is on them, and tiles and hovered
// rows are see-through, so the theme shows through all of them.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, SidebarTabsLetTheThemeShowThrough) {
  for (int i = 0; i < 4; ++i) {
    ASSERT_TRUE(
        AddTabAtIndex(i + 1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  }
  browser()->tab_strip_model()->ActivateTabAt(0);
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  const views::View* sidebar =
      view->vertical_tab_strip_region_view_for_testing();
  using State = TabStyle::TabSelectionState;
  Theme butter_to_sky;
  butter_to_sky.colors = {kButter, kSky};
  for (bool dark : {false, true}) {
    butter_to_sky.brightness = dark ? 35 : kFullBrightness;
    SetTheme(browser()->GetProfile(), butter_to_sky);
    const SkColor fill = SkColorSetA(SK_ColorWHITE, dark ? 0x14 : 0x75);
    EXPECT_EQ(SidebarTabFill(sidebar, false, State::kInactive, 0),
              SK_ColorTRANSPARENT);
    EXPECT_EQ(SidebarTabFill(sidebar, false, State::kInactive, 1), fill);
    EXPECT_EQ(SidebarTabFill(sidebar, true, State::kInactive, 0), fill);
    EXPECT_GT(SkColorGetA(*SidebarTabFill(sidebar, true, State::kInactive, 1)),
              SkColorGetA(fill));
    EXPECT_EQ(SidebarTabFill(sidebar, false, State::kActive, 1), std::nullopt);
    EXPECT_EQ(Color(kColorNewTabButtonCRBackgroundFrameActive), fill);

    const WindowPicture window(browser());
    const std::vector<gfx::Rect> rows = TabsOnScreen(sidebar);
    ASSERT_EQ(rows.size(), 5u);
    // The active tab is at the top. The four under it are at rest.
    for (size_t i = 1; i < rows.size(); ++i) {
      const int middle = rows[i].CenterPoint().y();
      EXPECT_LE(Gap(window.At(rows[i].x() + 4, middle),
                    window.At(rows[i].x() - 4, middle)),
                2)
          << "dark=" << dark << " row " << i;
    }
    SaveWindowScreenshot(browser(), dark ? "sidebar-dark" : "sidebar-light");
  }
}

// Pin tiles and the active tab are squircles, so the theme shows in the
// corners of their boxes, flat or as glass. They are lighter than the theme
// beside them, and glass has an edge that catches the light at the top left. A
// glass tile takes on its icon's color, much more so while its tab is active.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, PinTilesAndTheActiveTabAreSquircles) {
  constexpr int kPins = 4;
  constexpr int kRows = 3;
  constexpr std::string_view kPage =
      "data:text/html,<title>Tab</title><link rel=icon href=\"data:image/"
      "svg%2Bxml,<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 16 16'>"
      "<circle cx='8' cy='8' r='8' fill='tomato'/></svg>\">";
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kPage)));
  for (int i = 1; i < kPins + kRows; ++i) {
    ASSERT_TRUE(AddTabAtIndex(i, GURL(kPage), ui::PAGE_TRANSITION_TYPED));
  }
  TabStripModel* tabs = browser()->tab_strip_model();
  for (int i = 0; i < kPins; ++i) {
    tabs->SetTabPinned(i, true);
  }
  tabs->ActivateTabAt(kPins);
  const views::View* sidebar =
      BrowserView::GetBrowserViewForBrowser(browser())
          ->vertical_tab_strip_region_view_for_testing();
  // How much redder than blue a tab is above its icon than the sidebar over it.
  const auto redder = [](const WindowPicture& window, const gfx::Rect& box) {
    const auto red = [&](int y) {
      const SkColor color = window.At(box.CenterPoint().x(), box.y() + y);
      return static_cast<int>(SkColorGetR(color)) -
             static_cast<int>(SkColorGetB(color));
    };
    return red(7) - red(-2);
  };
  // A gray theme, so only an icon makes a tab redder.
  Theme theme;
  theme.colors = {SkColorSetRGB(0xD0, 0xD0, 0xD0)};
  for (bool dark : {false, true}) {
    theme.brightness = dark ? 35 : kFullBrightness;
    for (int glass : {0, 60}) {
      theme.glass = glass;
      SetThemeOfWindow(browser(), theme);
      const WindowPicture window(browser());
      const std::vector<gfx::Rect> boxes = TabsOnScreen(sidebar);
      ASSERT_EQ(boxes.size(), static_cast<size_t>(kPins + kRows));
      // The tiles, then the active tab under them.
      for (int i = 0; i <= kPins; ++i) {
        SCOPED_TRACE(testing::Message()
                     << "dark=" << dark << " glass=" << glass << " tab " << i);
        const gfx::Rect& box = boxes[i];
        for (int x : {box.x() + 1, box.right() - 2}) {
          for (int y : {box.y() + 1, box.bottom() - 2}) {
            const int beside = x < box.CenterPoint().x() ? x - 3 : x + 3;
            EXPECT_LE(Gap(window.At(x, y), window.At(beside, y)), 4)
                << x << ", " << y;
          }
        }
        // How light the box is this far under its top edge, by the left corner
        // and above the icon.
        const auto light = [&](int y) {
          return color_utils::GetRelativeLuminance(
              window.At(box.x() + 20, box.y() + y));
        };
        EXPECT_GT(light(0), light(-2));
        if (glass) {
          EXPECT_GT(light(0), light(6));
        }
        EXPECT_EQ(redder(window, box) > 5, glass && i < kPins)
            << redder(window, box);
      }
      const std::string look =
          base::StrCat({dark ? "dark" : "light", glass ? "-glass" : "-flat"});
      SaveWindowScreenshot(browser(), "squircles-" + look);

      tabs->ActivateTabAt(0);
      const WindowPicture selected(browser());
      const int active = redder(selected, boxes[0]);
      const int at_rest = redder(selected, boxes[1]);
      EXPECT_EQ(active > 2 * at_rest && active > 20, glass != 0)
          << look << ": " << active << ", " << at_rest;
      SaveWindowScreenshot(browser(), "squircles-pin-selected-" + look);
      tabs->ActivateTabAt(kPins);
    }
  }
}

// Glass costs no power at rest: with nothing happening, the window stops
// drawing.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, GlassAtRestDrawsNoFrames) {
  class LastFrame : public ui::CompositorObserver {
   public:
    // ui::CompositorObserver:
    void OnCompositingDidCommit(ui::Compositor* compositor) override {
      at_ = base::TimeTicks::Now();
    }

    base::TimeTicks at() const { return at_; }

   private:
    base::TimeTicks at_ = base::TimeTicks::Now();
  };

  ASSERT_TRUE(AddTabAtIndex(1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  browser()->tab_strip_model()->SetTabPinned(0, true);
  // Off the address bar, whose blinking cursor draws.
  browser()->tab_strip_model()->GetActiveWebContents()->Focus();
  LastFrame last_frame;
  base::ScopedObservation<ui::Compositor, ui::CompositorObserver> watching(
      &last_frame);
  watching.Observe(BrowserView::GetBrowserViewForBrowser(browser())
                       ->GetWidget()
                       ->GetCompositor());
  const base::TimeTicks before = last_frame.at();
  Theme theme;
  theme.glass = kFullGlass;
  SetThemeOfWindow(browser(), theme);
  // Looks again every 100 ms, since a still window wakes nothing.
  base::RepeatingTimer look_again;
  look_again.Start(FROM_HERE, base::Milliseconds(100), base::DoNothing());
  EXPECT_TRUE(base::test::RunUntil([&] {
    return last_frame.at() > before &&
           base::TimeTicks::Now() - last_frame.at() > base::Seconds(1);
  }));
}

// A tab list longer than the sidebar fades out at its edges, with no line
// across them.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, ALongTabListFadesWithoutALine) {
  for (int i = 0; i < 40; ++i) {
    ASSERT_TRUE(
        AddTabAtIndex(i + 1, GURL("about:blank"), ui::PAGE_TRANSITION_TYPED));
  }
  browser()->tab_strip_model()->ActivateTabAt(0);
  BrowserView* view = BrowserView::GetBrowserViewForBrowser(browser());
  auto* list = views::AsViewClass<views::ScrollView>(
      view->tab_strip_view()->GetTabStripView()->children().back());
  ASSERT_TRUE(list);
  ASSERT_TRUE(base::test::RunUntil([&] {
    view->GetWidget()->LayoutRootViewIfNecessary();
    return list->IsVerticalContentOverflowing() && list->layer() &&
           list->layer()->HasGradientMask();
  }));
  EXPECT_TRUE(std::ranges::none_of(list->children(), [](views::View* child) {
    return views::IsViewClass<views::Separator>(child);
  }));
  SaveWindowScreenshot(browser(), "sidebar-long-tab-list");
}

IN_PROC_BROWSER_TEST_F(TintBrowserTest, AColorPickedElsewhereIsAOneColorTheme) {
  Theme butter_to_sky;
  butter_to_sky.colors = {kButter, kSky};
  SetTheme(browser()->GetProfile(), butter_to_sky);
  Pick(kWine);
  EXPECT_EQ(ReadTheme(*browser()->GetProfile()->GetPrefs(), kWine).colors,
            std::vector<SkColor>{kWine});
  const SkBitmap window = CaptureWindow(browser());
  EXPECT_LE(Gap(window.getColor(window.width() - window.width() / 40,
                                window.height() - 3),
                TintFrom(kWine).end),
            6);
}

// A dark color is a dark theme in its own color, beside a card in the mode.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, ADarkThemeKeepsItsColor) {
  Theme wine;
  wine.colors = {kWine};
  SetTheme(browser()->GetProfile(), wine);
  EXPECT_EQ(Color(ui::kColorFrameActive), kWine);
  EXPECT_EQ(Color(kColorTabForegroundInactiveFrameActive), kLightTextOnTint);
  EXPECT_NE(Color(kColorToolbar), kBlackCard);
  SaveWindowScreenshot(browser(), "dark-theme-colors");
}

IN_PROC_BROWSER_TEST_F(TintBrowserTest, TwoProfilesKeepTwoThemes) {
  ProfileManager* manager = g_browser_process->profile_manager();
  Profile& second = profiles::testing::CreateProfileSync(
      manager, manager->GenerateNextProfileDirectoryPath());
  Browser* other = CreateBrowser(&second);
  Theme butter;
  butter.colors = {kButter};
  SetTheme(browser()->GetProfile(), butter);
  Theme wine;
  wine.colors = {kWine};
  SetTheme(&second, wine);
  EXPECT_EQ(Color(ui::kColorFrameActive), kButter);
  EXPECT_EQ(Color(other, ui::kColorFrameActive), kWine);
}

// Grain shows on the window around the card and never on the card.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, GrainCoversTheWindowAndNotTheCard) {
  const SkBitmap smooth = CaptureWindow(browser());
  const int middle = smooth.height() / 2;
  EXPECT_LE(Roughness(smooth, 20, middle), 2);

  Theme grainy;
  grainy.grain = kFullGrain;
  SetTheme(browser()->GetProfile(), grainy);
  const SkBitmap rough = CaptureWindow(browser());
  EXPECT_GE(Roughness(rough, 20, middle), 8);
  EXPECT_LE(Roughness(rough, rough.width() * 3 / 5, middle), 1);
  SaveWindowScreenshot(browser(), "theme-grain");
}

// A dark window has no room to get darker, so grain lightens it instead.
IN_PROC_BROWSER_TEST_F(TintBrowserTest, GrainShowsOnADarkWindow) {
  Theme black = Black();
  Theme wine;
  wine.colors = {kWine};
  for (Theme* grainy : {&black, &wine}) {
    grainy->grain = kFullGrain;
    SetTheme(browser()->GetProfile(), *grainy);
    const SkBitmap window = CaptureWindow(browser());
    const int middle = window.height() / 2;
    EXPECT_GE(Roughness(window, 20, middle), 8) << grainy->brightness;
    EXPECT_LE(Roughness(window, window.width() * 3 / 5, middle), 1)
        << grainy->brightness;
  }
  SaveWindowScreenshot(browser(), "theme-grain-dark");
}

}  // namespace
}  // namespace uw
