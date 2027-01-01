// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/tab_organization/spare_window.h"

#include <algorithm>
#include <set>
#include <string>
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
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/vertical_tab_strip_state_controller.h"
#include "chrome/browser/ui/window_sizer/window_sizer.h"
#include "chrome/common/pref_names.h"
#include "components/prefs/pref_service.h"
#include "ui/base/base_window.h"
#include "ui/base/idle/idle.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/gfx/geometry/rect.h"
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

// The hidden window for the workspace a new window of `profile` would show.
BrowserWindowInterface* SpareOf(Profile* profile) {
  const std::string workspace = WorkspaceWindow::ForNewWindow(profile);
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    const WorkspaceWindow* self = WorkspaceWindow::From(window);
    if (self && self->hidden() && self->workspace() == workspace &&
        !window->IsDeleteScheduled()) {
      return window;
    }
  }
  return nullptr;
}

// Whether `spare` has its sidebar as a new window would now: as the user last
// left it.
bool IsUpToDate(BrowserWindowInterface* spare) {
  const PrefService* prefs = spare->GetProfile()->GetPrefs();
  const auto* sidebar = tabs::VerticalTabStripStateController::From(spare);
  return sidebar->IsCollapsed() ==
             prefs->GetBoolean(prefs::kVerticalTabsCollapsedState) &&
         sidebar->GetUncollapsedWidth() ==
             prefs->GetInteger(prefs::kVerticalTabsUncollapsedWidth);
}

// Gives each hidden window its part, and closes the ones too many. One that has
// yet to join its workspace has tabs of its own still, and waits.
void Settle() {
  std::set<std::string> shown;
  std::vector<WorkspaceWindow*> hidden;
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    WorkspaceWindow* self = WorkspaceWindow::From(window);
    if (!self || window->IsDeleteScheduled()) {
      continue;
    }
    // A window on its way to the front has its part soon.
    if (self->switching()) {
      return;
    }
    if (!self->hidden()) {
      shown.insert(self->workspace());
    } else if (const auto* tabs = TabOrganizationController::From(window);
               tabs && !tabs->filling()) {
      hidden.push_back(self);
    }
  }
  // Of two, the one that has the workspace's pages stays.
  std::ranges::stable_partition(
      hidden, [](const WorkspaceWindow* self) { return !self->spare(); });
  std::set<std::string> kept;
  for (WorkspaceWindow* self : hidden) {
    const bool spare = shown.contains(self->workspace());
    if (!kept.insert(self->workspace()).second || (spare && !KeepsSpares())) {
      self->window()->GetWindow()->Close();
    } else if (spare != self->spare() || spare == self->keeper()) {
      self->SetSpare(spare);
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
  Settle();
  if (!KeepsSpares()) {
    return;
  }
  BrowserWindowInterface* front =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  const TabOrganizationController* tabs =
      TabOrganizationController::From(front);
  if (!tabs || !WorkspaceWindow::From(front) ||
      WorkspaceWindow::IsHidden(front)) {
    return;
  }
  Profile* profile = front->GetProfile();
  BrowserWindowInterface* const old = SpareOf(profile);
  if (old && IsUpToDate(old)) {
    return;
  }
  if (tabs->filling() || SessionRestore::IsRestoring(profile) ||
      ui::CalculateIdleState(kPauseSeconds) == ui::IDLE_STATE_ACTIVE) {
    CheckAfter(kPauseCheck);
    return;
  }
  if (old) {
    old->GetWindow()->Close();
  }
  WorkspaceWindow* const self = WorkspaceWindow::From(front);
  self->OpenHidden(self->workspace(), /*ahead=*/true, profile);
}

}  // namespace

BrowserWindowInterface* TakeSpareWindow(Profile* profile) {
  BrowserWindowInterface* spare = OneTabList() ? SpareOf(profile) : nullptr;
  if (!spare || !IsUpToDate(spare) || SessionRestore::IsRestoring(profile) ||
      !TabOrganizationController::From(spare)->OpenBlank()) {
    return nullptr;
  }
  gfx::Rect bounds;
  auto state = ui::mojom::WindowShowState::kDefault;
  WindowSizer::GetBrowserWindowBoundsAndShowState(
      gfx::Rect(), /*browser=*/nullptr, &bounds, &state);
  spare->GetWindow()->SetBounds(bounds);
  if (state == ui::mojom::WindowShowState::kMaximized) {
    spare->GetWindow()->Maximize();
  }
  WorkspaceWindow::From(spare)->Open();
  return spare;
}

void UpdateSpareWindows() {
  if (OneTabList()) {
    // Once the windows are done changing.
    CheckAfter(base::TimeDelta());
  }
}

void MakeSpareWindowsInTestsForTesting(bool make) {
  g_make_in_tests = make;
  UpdateSpareWindows();
}

}  // namespace uw
