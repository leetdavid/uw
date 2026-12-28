// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ui/views/theme_picker/theme_picker.h"

#import <AppKit/AppKit.h>

#include <cmath>
#include <string>
#include <vector>

#include "base/run_loop.h"
#include "base/task/single_thread_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "base/values.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "testing/gtest_mac.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/l10n/l10n_util_mac.h"
#include "ui/base/test/ui_controls.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/color/color_provider_key.h"
#include "ui/display/display.h"
#include "ui/display/screen.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/commands.h"
#include "uw/browser/tab_organization/window_screenshot.h"
#include "uw/browser/ui/webui/uw_theme_picker/uw_theme_picker_ui.h"
#include "uw/components/look/theme.h"
#include "uw/components/look/theme_prefs.h"
#include "uw/components/look/tint.h"

namespace uw {
namespace {

constexpr SkColor kPeach = SkColorSetRGB(0xF9, 0xE3, 0xD2);
constexpr SkColor kButter = SkColorSetRGB(0xF7, 0xE0, 0x8A);

class ThemePickerBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  ThemeService* themes() {
    return ThemeServiceFactory::GetForProfile(browser()->GetProfile());
  }

  ThemePicker* picker() { return ThemePicker::From(browser()); }

  Theme Saved() {
    return ReadTheme(*browser()->GetProfile()->GetPrefs(),
                     themes()->GetUserColor());
  }

  SkColor FrameColor() {
    return BrowserView::GetBrowserViewForBrowser(browser())
        ->GetColorProvider()
        ->GetColor(ui::kColorFrameActive);
  }

  // Opens the picker as View > Theme… does, and waits for its page.
  content::WebContents* Open() {
    chrome::ExecuteCommand(browser(), kShowThemePicker);
    EXPECT_TRUE(base::test::RunUntil([&] { return picker()->IsShowing(); }));
    return picker()->page();
  }

  static void Wait(base::TimeDelta delay) {
    base::RunLoop wait;
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, wait.QuitClosure(), delay);
    wait.Run();
  }

  template <typename Condition>
  static bool Eventually(Condition condition,
                         base::TimeDelta within = base::Seconds(3)) {
    const base::TimeTicks deadline = base::TimeTicks::Now() + within;
    while (base::TimeTicks::Now() < deadline) {
      if (condition()) {
        return true;
      }
      Wait(base::Milliseconds(20));
    }
    return condition();
  }

  // The screen bounds of `element`, a script expression for an element of
  // the picker's page.
  static gfx::Rect RectOf(content::WebContents* page,
                          const std::string& element) {
    const content::EvalJsResult result =
        content::EvalJs(page, "(r => [r.left, r.top, r.width, r.height])((" +
                                  element + ").getBoundingClientRect())");
    const base::ListValue& rect = result.ExtractList();
    const gfx::Point origin = page->GetContainerBounds().origin();
    return gfx::Rect(origin.x() + std::lround(rect[0].GetDouble()),
                     origin.y() + std::lround(rect[1].GetDouble()),
                     std::lround(rect[2].GetDouble()),
                     std::lround(rect[3].GetDouble()));
  }

  // Drags the mouse from `from` to `to` as a person does, holding the
  // button down all the way. Chromium asks macOS which button is held, so the
  // events go through ui_controls, which answers for macOS.
  static void Drag(const gfx::Point& from, const gfx::Point& to) {
    ui_controls::EnableUIControls();
    MoveMouse(from);
    PressMouse(ui_controls::DOWN);
    constexpr int kSteps = 8;
    for (int step = 1; step <= kSteps; ++step) {
      MoveMouse(gfx::Point(from.x() + (to.x() - from.x()) * step / kSteps,
                           from.y() + (to.y() - from.y()) * step / kSteps));
    }
    PressMouse(ui_controls::UP);
    Wait(base::Milliseconds(100));
  }

  static void MoveMouse(const gfx::Point& point) {
    base::RunLoop moved;
    ASSERT_TRUE(ui_controls::SendMouseMoveNotifyWhenDone(point.x(), point.y(),
                                                         moved.QuitClosure()));
    moved.Run();
  }

  static void PressMouse(int state) {
    base::RunLoop done;
    ASSERT_TRUE(ui_controls::SendMouseEventsNotifyWhenDone(
        ui_controls::LEFT, state, done.QuitClosure()));
    done.Run();
  }
};

IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       TheViewMenuAndTheSidebarOpenThePicker) {
  NSMenuItem* item = nil;
  for (NSMenuItem* menu in NSApp.mainMenu.itemArray) {
    item = item ?: [menu.submenu itemWithTag:kShowThemePicker];
  }
  ASSERT_TRUE(item);
  EXPECT_NSEQ(item.title, l10n_util::GetNSString(IDS_UW_THEME_MENU));
  EXPECT_TRUE(BrowserView::GetBrowserViewForBrowser(browser())
                  ->vertical_tab_strip_region_view_for_testing()
                  ->context_menu_controller());

  Open();
}

// A headless bubble never draws its page, so the page is shown in a tab to
// check it against the design.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest, ThePageShowsEveryControl) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(browser(), GURL(kThemePickerUrl)));
  content::WebContents* page =
      browser()->tab_strip_model()->GetActiveWebContents();
  EXPECT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(page,
                           "document.querySelectorAll('#suggested button')"
                           ".length")
               .ExtractInt() == 11;
  }));
  EXPECT_EQ(2,
            content::EvalJs(page, "document.querySelectorAll('.dot').length"));
  EXPECT_EQ(
      "true",
      content::EvalJs(page, "document.querySelectorAll('#suggested button')[0]"
                            ".getAttribute('aria-pressed')"));
  EXPECT_EQ(0, content::EvalJs(page, "document.querySelectorAll("
                                     "'#modes, #pages, #colors-in-dark-mode')"
                                     ".length"));
  SaveWindowScreenshot(browser(), "theme-picker");

  // The picker follows the mode, not the theme: Black leaves it light, and
  // Dark turns it dark.
  const auto dark = [&] {
    return content::EvalJs(page, "matchMedia('(prefers-color-scheme: dark)')"
                                 ".matches")
        .ExtractBool();
  };
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelectorAll('#suggested button')[8].click();"));
  EXPECT_TRUE(base::test::RunUntil([&] { return Saved().brightness == 0; }));
  EXPECT_FALSE(dark());
  ASSERT_TRUE(
      content::ExecJs(page, "document.getElementById('mode-dark').click();"));
  EXPECT_TRUE(base::test::RunUntil(dark));
  SaveWindowScreenshot(browser(), "theme-picker-dark");
}

IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest, ASuggestedThemeBecomesTheTheme) {
  content::WebContents* page = Open();
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelectorAll('#suggested button')[9].click();"));
  EXPECT_TRUE(base::test::RunUntil(
      [&] { return Saved().colors == std::vector<SkColor>{kPeach, kButter}; }));
  EXPECT_EQ(FrameColor(), TintFrom(kPeach).start);
  EXPECT_EQ("true",
            content::EvalJs(page, "document.querySelectorAll('#suggested "
                                  "button')[9].getAttribute('aria-pressed')"));

  // Black is the default colors at no brightness.
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelectorAll('#suggested button')[8].click();"));
  EXPECT_TRUE(base::test::RunUntil([&] { return Saved().brightness == 0; }));
  EXPECT_EQ(Saved().colors, std::vector<SkColor>{kDefaultLightTint});
  EXPECT_EQ(FrameColor(), SK_ColorBLACK);
}

// The picker opens over the page, so a dark theme leaves it in the mode.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       ThePickerKeepsTheModeOnADarkTheme) {
  content::WebContents* page = Open();
  const auto mode = [&] {
    return picker()
        ->GetWidgetForTesting()
        ->GetColorProviderKeyForTesting()
        .color_mode;
  };
  EXPECT_EQ(mode(), ui::ColorProviderKey::ColorMode::kLight);
  ASSERT_TRUE(content::ExecJs(page, R"(
    const brightness = document.getElementById('brightness');
    brightness.value = 20;
    brightness.dispatchEvent(new Event('input'));
  )"));
  EXPECT_TRUE(base::test::RunUntil([&] { return Saved().brightness == 20; }));
  EXPECT_EQ(mode(), ui::ColorProviderKey::ColorMode::kLight);
}

// The browser says what color a dot is over after each move, which can be after
// the dot is let go.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       ADotDraggedOutStaysGoneWhenItsColorComesLate) {
  content::WebContents* page = Open();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(page, "document.querySelectorAll('.dot').length")
               .ExtractInt() == 2;
  }));
  ASSERT_TRUE(content::ExecJs(page, R"(
    const dot = document.querySelectorAll('.dot')[1];
    const below = document.getElementById('field')
        .getBoundingClientRect().bottom + 80;
    // Only a real pointer can be captured.
    dot.setPointerCapture = () => {};
    for (const type of ['pointerdown', 'pointermove', 'pointerup']) {
      dot.dispatchEvent(new PointerEvent(type, {clientY: below}));
    }
  )"));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Saved().colors.size() == 1u; }));
  Wait(base::Milliseconds(100));
  EXPECT_EQ(Saved().colors.size(), 1u);
}

IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest, TheFieldAddsUpToThreeDots) {
  content::WebContents* page = Open();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return content::EvalJs(page, "document.querySelectorAll('.dot').length")
               .ExtractInt() == 2;
  }));
  ASSERT_TRUE(content::ExecJs(
      page, "document.querySelectorAll('.dot')[1].dispatchEvent("
            "    new KeyboardEvent('keydown', {key: 'ArrowRight'}));"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    const Theme saved = Saved();
    return saved.colors.size() == 2u && saved.colors[1] != kSky;
  }));

  ASSERT_TRUE(content::ExecJs(page, "document.querySelector('#add').click();"));
  EXPECT_TRUE(
      base::test::RunUntil([&] { return Saved().colors.size() == 3u; }));
  EXPECT_EQ(true,
            content::EvalJs(page, "document.querySelector('#add').hidden"));
}

IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest, SlidersSaveAtOnce) {
  content::WebContents* page = Open();
  ASSERT_TRUE(content::ExecJs(page, R"(
    const set = (id, value) => {
      const slider = document.getElementById(id);
      slider.value = value;
      slider.dispatchEvent(new Event('input'));
    };
    set('intensity', 40);
    set('brightness', 70);
    set('grain', 60);
  )"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    const Theme saved = Saved();
    return saved.intensity == 40 && saved.brightness == 70 &&
           saved.grain == 60;
  }));
}

// Chromium can keep a closed picker's page, which never asks to be shown again.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       ThePickerOpensAgainWithTheThemeAsItIsNow) {
  Open();
  picker()->GetWidgetForTesting()->CloseNow();
  ASSERT_FALSE(picker()->IsShowing());

  Theme grainy = Saved();
  grainy.grain = 60;
  WriteTheme(*browser()->GetProfile()->GetPrefs(), grainy);
  content::WebContents* page = Open();
  EXPECT_EQ("60",
            content::EvalJs(page, "document.getElementById('grain').value"));
}

IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest, TheModeRowSetsTheMode) {
  content::WebContents* page = Open();
  EXPECT_EQ("true", content::EvalJs(page, "document.getElementById("
                                          "'mode-auto').getAttribute("
                                          "'aria-pressed')"));
  EXPECT_EQ(l10n_util::GetStringUTF8(IDS_UW_THEME_MODE_SAME_AS_SYSTEM),
            content::EvalJs(page, "document.getElementById('mode-auto').title"));

  ASSERT_TRUE(
      content::ExecJs(page, "document.getElementById('mode-dark').click();"));
  EXPECT_TRUE(base::test::RunUntil([&] {
    return themes()->GetBrowserColorScheme() ==
           ThemeService::BrowserColorScheme::kDark;
  }));
  EXPECT_EQ("true", content::EvalJs(page, "document.getElementById("
                                          "'mode-dark').getAttribute("
                                          "'aria-pressed')"));
  // The window and the picker go dark with the mode.
  EXPECT_TRUE(base::test::RunUntil([&] {
    return picker()
               ->GetWidgetForTesting()
               ->GetColorProviderKeyForTesting()
               .color_mode == ui::ColorProviderKey::ColorMode::kDark;
  }));
  EXPECT_EQ(BrowserView::GetBrowserViewForBrowser(browser())
                ->GetWidget()
                ->GetColorProviderKeyForTesting()
                .color_mode,
            ui::ColorProviderKey::ColorMode::kDark);
}

// A real window can close a bubble as soon as it shows, which a headless one
// never does. Run these with `pnpm run window-tests`.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       MANUAL_ThePickerOpensAndStaysOpenInARealWindow) {
  chrome::ExecuteCommand(browser(), kShowThemePicker);
  ASSERT_TRUE(picker()->page());
  content::WebContentsConsoleObserver console(picker()->page());
  EXPECT_TRUE(base::test::RunUntil([&] { return picker()->IsShowing(); }))
      << "console: " << console.GetMessageAt(0u);
  base::RunLoop wait;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE, wait.QuitClosure(), base::Seconds(1));
  wait.Run();
  EXPECT_TRUE(picker()->IsShowing());
  if (views::Widget* bubble = picker()->GetWidgetForTesting()) {
    const gfx::Rect bounds = bubble->GetWindowBoundsInScreen();
    EXPECT_GE(bounds.width(), 300) << bounds.ToString();
    EXPECT_GE(bounds.height(), 380) << bounds.ToString();
    SaveWidgetScreenshot(bubble, "theme-picker-window");
  }
}

IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       MANUAL_TheSettingsRowOpensThePickerInARealWindow) {
  ASSERT_TRUE(ui_test_utils::NavigateToURL(
      browser(), GURL("chrome://settings/uwOrganization")));
  content::WebContents* settings =
      browser()->tab_strip_model()->GetActiveWebContents();
  ASSERT_TRUE(content::ExecJs(settings, R"(
    (async () => {
      const find = (root) => {
        const found = root.querySelector('settings-uw-organization-page');
        if (found) return found;
        for (const element of root.querySelectorAll('*')) {
          const inner = element.shadowRoot && find(element.shadowRoot);
          if (inner) return inner;
        }
        return null;
      };
      let row = null;
      while (!row) {
        row = find(document)?.shadowRoot?.getElementById('themeLink');
        await new Promise(resolve => setTimeout(resolve, 20));
      }
      row.click();
    })()
  )"));
  EXPECT_TRUE(base::test::RunUntil([&] { return picker()->IsShowing(); }));
}

// The picker opens on the page card, just right of the sidebar and under the
// toolbar, whole on the screen.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       MANUAL_ThePickerSitsOnThePageCardBesideTheSidebar) {
  content::WebContents* page = Open();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  views::Widget* bubble = picker()->GetWidgetForTesting();
  ASSERT_TRUE(bubble);
  ASSERT_TRUE(Eventually(
      [&] { return bubble->GetClientAreaBoundsInScreen().width() >= 300; }));
  const gfx::Rect picker_bounds = page->GetContainerBounds();
  const gfx::Rect card = BrowserView::GetBrowserViewForBrowser(browser())
                             ->contents_container()
                             ->GetBoundsInScreen();
  EXPECT_NEAR(picker_bounds.x(), card.x() + 10, 16)
      << picker_bounds.ToString() << " on " << card.ToString();
  EXPECT_NEAR(picker_bounds.y(), card.y() + 56, 16)
      << picker_bounds.ToString() << " on " << card.ToString();
  const gfx::Rect screen = display::Screen::Get()
                               ->GetDisplayNearestView(bubble->GetNativeView())
                               .work_area();
  EXPECT_TRUE(screen.Contains(bubble->GetWindowBoundsInScreen()))
      << bubble->GetWindowBoundsInScreen().ToString() << " on "
      << screen.ToString();
}

// A real mouse drags a dot across the field, and the window follows. A dot
// let go well below the field is removed.
IN_PROC_BROWSER_TEST_F(ThemePickerBrowserTest,
                       MANUAL_ADotFollowsTheMouseAndLeavesWhenDraggedOut) {
  content::WebContents* page = Open();
  ASSERT_TRUE(content::WaitForLoadStop(page));
  ASSERT_EQ(Saved().colors.size(), 2u);
  ASSERT_TRUE(Eventually([&] {
    return content::EvalJs(page, "document.querySelectorAll('.dot').length")
               .ExtractInt() == 2;
  }));
  ASSERT_TRUE(Eventually([&] { return picker()->IsShowing(); }));

  const SkColor first = Saved().colors[0];
  const SkColor frame = FrameColor();
  const gfx::Rect field = RectOf(page, "document.getElementById('field')");
  const gfx::Point from =
      RectOf(page, "document.querySelectorAll('.dot')[0]").CenterPoint();
  const gfx::Point to(field.x() + field.width() / 5,
                      field.bottom() - field.height() / 5);
  ASSERT_GT((from - to).Length(), 20) << "the dot already sits there";
  Drag(from, to);
  ASSERT_TRUE(Eventually([&] {
    const Theme saved = Saved();
    return saved.colors.size() == 2u && saved.colors[0] != first;
  }));
  EXPECT_TRUE(Eventually([&] { return FrameColor() != frame; }));

  const gfx::Point dot =
      RectOf(page, "document.querySelectorAll('.dot')[1]").CenterPoint();
  Drag(dot, gfx::Point(dot.x(), field.bottom() + 80));
  EXPECT_TRUE(Eventually([&] { return Saved().colors.size() == 1u; }))
      << Saved().colors.size() << " colors";
  EXPECT_TRUE(picker()->IsShowing());
}

}  // namespace
}  // namespace uw
