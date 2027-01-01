// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/tab_organization/spare_window.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/no_destructor.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/ui/browser_init_state.h"  // nogncheck
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/window_sizer/window_sizer.h"
#include "chrome/common/pref_names.h"
#include "chrome/common/webui_url_constants.h"
#include "components/prefs/pref_service.h"
#include "ui/base/base_window.h"
#include "ui/base/idle/idle.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/geometry/rect.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/workspaces/workspace_window.h"

namespace uw {
namespace {

// How long the user has to have done nothing, and how often uw looks.
constexpr int kPauseSeconds = 1;
constexpr base::TimeDelta kPauseCheck = base::Milliseconds(500);

bool g_make_in_tests = false;

bool KeepsSpares() {
  return OneTabList() &&
         (g_make_in_tests ||
          !base::CommandLine::ForCurrentProcess()->HasSwitch("test-type"));
}

BrowserWindowInterface* SpareOf(const Profile* profile) {
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    const WorkspaceWindow* self = WorkspaceWindow::From(window);
    if (self && self->spare() && window->GetProfile() == profile &&
        !window->IsDeleteScheduled()) {
      return window;
    }
  }
  return nullptr;
}

// Whether `spare` looks as a new window would now. A new one shows the
// workspace in front, with the sidebar as the user last left it.
bool IsUpToDate(BrowserWindowInterface* spare) {
  Profile* profile = spare->GetProfile();
  const PrefService* prefs = profile->GetPrefs();
  const auto* sidebar = tabs::VerticalTabStripStateController::From(spare);
  return WorkspaceWindow::From(spare)->workspace() ==
             WorkspaceWindow::ForNewWindow(profile) &&
         sidebar->IsCollapsed() ==
             prefs->GetBoolean(prefs::kVerticalTabsCollapsedState) &&
         sidebar->GetUncollapsedWidth() ==
             prefs->GetInteger(prefs::kVerticalTabsUncollapsedWidth);
}

void MakeSpare(Profile* profile) {
  if (BrowserWindowInterface* old = SpareOf(profile)) {
    old->GetWindow()->Close();
  }
  BrowserWindowCreateParams params(*profile, /*from_user_gesture=*/false);
  params.omit_from_session_restore = true;
  // It takes the front window's state once it shows.
  params.initial_show_state = ui::mojom::WindowShowState::kNormal;
  BrowserWindowInterface* spare = CreateBrowserWindow(std::move(params));
  spare->GetTabStripModel()->set_stands_by(true);
  WorkspaceWindow::From(spare)->StandBy();
  // A window joins its workspace with a tab, and this one closes then.
  NavigateParams new_tab(spare, GURL(chrome::kChromeUINewTabURL),
                         ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  new_tab.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
  Navigate(&new_tab);
}

void CloseUnneeded() {
  const std::vector<BrowserWindowInterface*> windows =
      GetAllBrowserWindowInterfaces();
  for (BrowserWindowInterface* window : windows) {
    const WorkspaceWindow* self = WorkspaceWindow::From(window);
    if (self && self->spare() && !window->IsDeleteScheduled() &&
        std::ranges::none_of(windows, [&](BrowserWindowInterface* each) {
          const WorkspaceWindow* other = WorkspaceWindow::From(each);
          return other && !other->spare() && !other->keeper() &&
                 !each->IsDeleteScheduled() &&
                 each->GetProfile() == window->GetProfile();
        })) {
      window->GetWindow()->Close();
    }
  }
}

void Check();

void CheckAfter(base::TimeDelta delay) {
  static base::NoDestructor<base::OneShotTimer> timer;
  timer->Start(FROM_HERE, delay, base::BindOnce(&Check));
}

void Check() {
  if (browser_shutdown::IsTryingToQuit()) {
    return;
  }
  CloseUnneeded();
  BrowserWindowInterface* front =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  const TabOrganizationController* tabs =
      TabOrganizationController::From(front);
  if (!tabs || !WorkspaceWindow::From(front) ||
      WorkspaceWindow::IsHidden(front)) {
    return;
  }
  Profile* profile = front->GetProfile();
  if (BrowserWindowInterface* spare = SpareOf(profile);
      spare && IsUpToDate(spare)) {
    return;
  }
  if (tabs->filling() || SessionRestore::IsRestoring(profile) ||
      ui::CalculateIdleState(kPauseSeconds) == ui::IDLE_STATE_ACTIVE) {
    CheckAfter(kPauseCheck);
    return;
  }
  MakeSpare(profile);
}

}  // namespace

BrowserWindowInterface* TakeSpareWindow(Profile* profile) {
  BrowserWindowInterface* spare = SpareOf(profile);
  if (!spare || !IsUpToDate(spare) || SessionRestore::IsRestoring(profile) ||
      !TabOrganizationController::From(spare)->OpenBlank()) {
    return nullptr;
  }
  spare->GetTabStripModel()->set_stands_by(false);
  gfx::Rect bounds;
  auto state = ui::mojom::WindowShowState::kDefault;
  WindowSizer::GetBrowserWindowBoundsAndShowState(
      gfx::Rect(), /*browser=*/nullptr, &bounds, &state);
  spare->GetWindow()->SetBounds(bounds);
  if (state == ui::mojom::WindowShowState::kMaximized) {
    spare->GetWindow()->Maximize();
  }
  spare->GetWindow()->Show();
  BrowserInitState::From(spare)->set_omit_from_session_restore(false);
  if (SessionService* session = SessionServiceFactory::GetForProfile(profile)) {
    session->ResetFromCurrentBrowsers();
  }
  return spare;
}

void UpdateSpareWindows() {
  if (KeepsSpares()) {
    // Once the windows are done changing.
    CheckAfter(base::TimeDelta());
  }
}

void MakeSpareWindowsInTestsForTesting(bool make) {
  g_make_in_tests = make;
  UpdateSpareWindows();
}

}  // namespace uw
