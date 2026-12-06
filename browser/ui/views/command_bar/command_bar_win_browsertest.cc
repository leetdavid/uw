// Copyright 2026 The uw Authors. All rights reserved.

#include <windows.h>

#include <string>
#include <string_view>
#include <vector>

#include "base/run_loop.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/headless/test/headless_mode_browsertest.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_window.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/base/win/foreground_helper.h"
#include "uw/browser/ui/views/command_bar/command_bar.h"

namespace uw {
namespace {

// The command bar under Windows' own keys. The Mac's tests are
// CommandBarBrowserTest. See docs/plans/command-bar.md.
class CommandBarWinBrowserTest : public headless::HeadlessModeBrowserTest {
 protected:
  // Browser tests on Windows draw nothing unless asked to, and the command bar
  // takes keys once its first frame is drawn.
  CommandBarWinBrowserTest() { EnablePixelOutput(); }

  CommandBar* bar() { return CommandBar::From(browser()); }

  std::string Field() {
    return content::EvalJs(bar()->page(),
                           "document.querySelector('#field').value")
        .ExtractString();
  }
  // How many times the page heard `key` let go.
  int LetGo(std::string_view key) {
    return content::EvalJs(bar()->page(),
                           content::JsReplace("window.letGo[$1] ?? 0", key))
        .ExtractInt();
  }

  void Wait(base::TimeDelta delay) {
    base::RunLoop run;
    base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
        FROM_HERE, run.QuitClosure(), delay);
    run.Run();
  }

  static INPUT Key(WORD key, bool down) {
    INPUT input = {.type = INPUT_KEYBOARD};
    input.ki.wVk = key;
    input.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) |
                       (key == VK_RMENU ? KEYEVENTF_EXTENDEDKEY : 0);
    return input;
  }
  // A key pressed and let go, as the keyboard sends it.
  void Press(WORD key) {
    std::vector<INPUT> inputs = {Key(key, true), Key(key, false)};
    ASSERT_EQ(::SendInput(inputs.size(), inputs.data(), sizeof(INPUT)),
              inputs.size());
  }

  // The title of the window in front, to say where keys went instead.
  static std::string InFront() {
    wchar_t title[256] = {};
    ::GetWindowTextW(::GetForegroundWindow(), title, std::size(title));
    return base::WideToUTF8(title);
  }
};

// Run in the Windows VM with --run-manual --headful-mode, per check 21. An Alt
// pressed alone, as some keyboards change language, leaves the command bar
// open, and typing goes on in its field.
IN_PROC_BROWSER_TEST_F(CommandBarWinBrowserTest,
                       MANUAL_AltAloneLeavesTheCommandBarOpen) {
  const HWND window = browser()
                          ->GetWindow()
                          ->GetNativeWindow()
                          ->GetHost()
                          ->GetAcceleratedWidget();
  ASSERT_TRUE(SUCCEEDED(ui::ForegroundHelper::SetForeground(window)));
  ASSERT_TRUE(base::test::RunUntil([&] {
    return ::GetForegroundWindow() == window &&
           browser()->GetWindow()->IsActive();
  }));
  ASSERT_TRUE(CommandBar::Open(browser()));
  ASSERT_TRUE(base::test::RunUntil([&] { return bar()->IsShowing(); }));
  ASSERT_TRUE(content::ExecJs(bar()->page(), R"(
      window.letGo = {};
      document.addEventListener('keyup', event => {
        window.letGo[event.key] = (window.letGo[event.key] ?? 0) + 1;
      });
  )"));
  // Right after it shows, the browser holds keys for the page or drops them,
  // and the page never hears the release of a key the browser held. Ctrl
  // alone does nothing: once the page hears it let go, it hears every key.
  bool hears_keys = false;
  for (int tries = 0; tries < 50 && !hears_keys; ++tries) {
    Press(VK_CONTROL);
    Wait(base::Milliseconds(200));
    hears_keys = LetGo("Control") > 0;
  }
  ASSERT_TRUE(hears_keys) << "The window in front: " << InFront();

  std::string typed;
  int pressed = 0;
  for (WORD alt : {VK_RMENU, VK_LMENU}) {
    SCOPED_TRACE(alt == VK_RMENU ? "Right Alt" : "Left Alt");
    Press(alt);
    ++pressed;
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !bar()->IsShowing() || LetGo("Alt") == pressed; }));
    // The letter arrives after Windows has done all it does with the Alt.
    Press('A');
    typed += "a";
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return !bar()->IsShowing() || Field() == typed; }));
    ASSERT_TRUE(bar()->IsShowing());
    EXPECT_EQ(Field(), typed);
  }
}

}  // namespace
}  // namespace uw
