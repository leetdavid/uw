// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/workspaces/workspace_window.h"

#include <algorithm>
#include <set>
#include <utility>

#include "base/barrier_closure.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/browser_process.h"  // nogncheck
#include "chrome/browser/lifetime/browser_shutdown.h"
#include "chrome/browser/profiles/delete_profile_helper.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "chrome/browser/profiles/profile_metrics.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/sessions/session_service.h"
#include "chrome/browser/sessions/session_service_factory.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/browser_init_state.h"  // nogncheck
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/common/webui_url_constants.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/sessions/core/tab_restore_service.h"
#include "components/sessions/core/tab_restore_types.h"
#include "components/tabs/public/tab_interface.h"
#include "components/viz/common/frame_timing_details.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/base_window.h"
#include "ui/base/mojom/window_show_state.mojom.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "ui/compositor/compositor.h"
#include "ui/gfx/geometry/size.h"
#include "url/gurl.h"
#include "uw/browser/little_window/little_window_mark.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/browser/tab_organization/page_copy.h"
#include "uw/browser/workspaces/workspace_list.h"
#include "uw/browser/workspaces/workspace_theme.h"

namespace uw {
namespace {

// How long a window revealed under its partner waits to draw before it comes
// to the front anyway.
constexpr base::TimeDelta kRevealWait = base::Milliseconds(200);

base::RepeatingCallbackList<void(BrowserWindowInterface*)>& Reveals() {
  static base::NoDestructor<
      base::RepeatingCallbackList<void(BrowserWindowInterface*)>>
      reveals;
  return *reveals;
}

std::string Find(const std::map<std::string, std::string>& data,
                 const char* key) {
  const auto it = data.find(key);
  return it == data.end() ? std::string() : it->second;
}

// The workspace a saved window of `profile` was on, or null once it is gone.
const WorkspaceList::Workspace* SavedWorkspace(
    Profile* profile,
    const std::map<std::string, std::string>& extra_data) {
  const WorkspaceList::Workspace* workspace = WorkspaceList::Get().Find(
      Find(extra_data, WorkspaceWindow::kWorkspaceKey));
  return workspace && workspace->profile == profile->GetBaseName() ? workspace
                                                                   : nullptr;
}

void DeleteProfile(const base::FilePath& profile) {
  ProfileManager* manager = g_browser_process->profile_manager();
  manager->GetDeleteProfileHelper().MaybeScheduleProfileForDeletion(
      manager->user_data_dir().Append(profile), base::DoNothing(),
      ProfileMetrics::DELETE_PROFILE_USER_MANAGER);
}

// Drops every closed window of `workspace` from Cmd+Shift+T.
void ForgetClosedWindows(Profile* profile, std::string_view workspace) {
  sessions::TabRestoreService* service =
      TabRestoreServiceFactory::GetForProfileIfExisting(profile);
  if (!service) {
    return;
  }
  std::vector<SessionID> entries;
  for (const auto& entry : service->entries()) {
    if (entry->type == sessions::tab_restore::Type::WINDOW &&
        Find(entry->extra_data, WorkspaceWindow::kWorkspaceKey) == workspace) {
      entries.push_back(entry->id);
    }
  }
  for (SessionID id : entries) {
    service->RemoveEntryById(id);
  }
}

bool IsRestoring(Profile* profile) {
  if (SessionRestore::IsRestoring(profile)) {
    return true;
  }
  const sessions::TabRestoreService* service =
      TabRestoreServiceFactory::GetForProfileIfExisting(profile);
  return service && service->IsRestoring();
}

}  // namespace

DEFINE_USER_DATA(WorkspaceWindow);

WorkspaceWindow::WorkspaceWindow(BrowserWindowInterface* window)
    : window_(window),
      workspace_(ForNewWindow(window->GetProfile())),
      group_(base::Uuid::GenerateRandomV4().AsLowercaseString()),
      user_data_(window->GetUnownedUserDataHost(), *this) {}

// static
std::string WorkspaceWindow::ForNewWindow(Profile* profile) {
  // The workspace of the window in front when they share a profile, as after
  // Cmd+N, and otherwise the profile's first one. A little window in front
  // gives its own workspace.
  BrowserWindowInterface* front =
      GetLastActiveBrowserWindowInterfaceWithAnyProfile();
  if (front && front->GetProfile() == profile) {
    if (const WorkspaceWindow* in_front = From(front)) {
      return in_front->workspace_;
    }
    if (std::string little = LittleWindowWorkspace(front); !little.empty()) {
      return little;
    }
  }
  return WorkspaceList::Get().FirstFor(profile).id;
}

void WorkspaceWindow::Start() {
  close_subscription_ = window_->RegisterBrowserDidClose(
      base::BindRepeating(&WorkspaceWindow::OnClosed, base::Unretained(this)));
  if (views::Widget* widget = views::Widget::GetWidgetForNativeWindow(
          window_->GetWindow()->GetNativeWindow())) {
    widget_observation_.Observe(widget);
  }
  SaveSession();
  theme_observation_.Observe(
      ThemeServiceFactory::GetForProfile(window_->GetProfile()));
  StartWindowTheme(window_);
}

void WorkspaceWindow::OnThemeChanged() {
  FollowChromiumTheme(window_);
}

void WorkspaceWindow::TakeTheme() {
  StartWindowTheme(window_);
  if (views::Widget* widget = GetWidget()) {
    widget->ThemeChanged();
  }
}

base::CallbackListSubscription WorkspaceWindow::ObserveChanges(
    base::RepeatingClosure changed) {
  return changes_.Add(std::move(changed));
}

WorkspaceWindow::~WorkspaceWindow() = default;

// static
WorkspaceWindow* WorkspaceWindow::From(BrowserWindowInterface* window) {
  return window ? Get(window->GetUnownedUserDataHost()) : nullptr;
}

// static
bool WorkspaceWindow::IsHidden(BrowserWindowInterface* window) {
  const WorkspaceWindow* self = From(window);
  return self && self->hidden_;
}

// static
void WorkspaceWindow::ShowSavedIcon(content::WebContents* page) {
  if (favicon::ContentFaviconDriver* icons =
          favicon::ContentFaviconDriver::FromWebContents(page)) {
    icons->FetchFavicon(icons->GetActiveURL(), /*is_same_document=*/false);
  }
}

std::vector<WorkspaceWindow*> WorkspaceWindow::Partners() const {
  std::vector<WorkspaceWindow*> partners;
  bool has_shown = !hidden_;
  ForEachCurrentBrowserWindowInterfaceOrderedByActivation(
      [&](BrowserWindowInterface* window) {
        WorkspaceWindow* other = From(window);
        if (other && other != this && !window->IsDeleteScheduled() &&
            (OneTabList() ? other->hidden_ || !std::exchange(has_shown, true)
                          : other->group_ == group_)) {
          partners.push_back(other);
        }
        return true;
      });
  return partners;
}

WorkspaceWindow* WorkspaceWindow::ShownPartner() const {
  for (WorkspaceWindow* partner : Partners()) {
    if (!partner->hidden_) {
      return partner;
    }
  }
  return nullptr;
}

bool WorkspaceWindow::Switch(std::string_view id, WindowCallback shown) {
  if (hidden_ || switching() || !WorkspaceList::Get().Find(id)) {
    return false;
  }
  WithPartner(id, base::BindOnce(
                      [](base::WeakPtr<WorkspaceWindow> self,
                         WindowCallback shown, BrowserWindowInterface* window) {
                        WorkspaceWindow* partner = From(window);
                        if (!self) {
                          return;
                        }
                        if (partner != self.get() &&
                            self->ChangesListFor(partner->workspace_)) {
                          self->TakeList(partner->weak_factory_.GetWeakPtr(),
                                         std::move(shown), /*again=*/true);
                          return;
                        }
                        partner->Reveal(
                            partner == self.get() ? nullptr : self.get(),
                            shown ? base::BindOnce(std::move(shown), window)
                                  : base::OnceClosure());
                      },
                      weak_factory_.GetWeakPtr(), std::move(shown)));
  return true;
}

bool WorkspaceWindow::ChangesListFor(std::string_view id) const {
  const WorkspaceList::Workspace* workspace = WorkspaceList::Get().Find(id);
  return OneTabList() && workspace &&
         workspace->profile == window_->GetProfile()->GetBaseName();
}

void WorkspaceWindow::SetChangeList(
    base::RepeatingCallback<bool(BrowserWindowInterface*)> change) {
  change_list_ = std::move(change);
}

void WorkspaceWindow::TakeList(base::WeakPtr<WorkspaceWindow> partner,
                               WindowCallback shown,
                               bool again) {
  revealing_ = false;
  if (!partner || !change_list_) {
    return;
  }
  if (!change_list_.Run(partner->window_)) {
    if (!again) {
      return;
    }
    // A hidden window keeps the list this one leaves.
    if (!window_->GetTabStripModel()->SharesList()) {
      OpenHidden(workspace_, /*ahead=*/false, window_->GetProfile());
    }
    // A window just opened joins its workspace first.
    revealing_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&WorkspaceWindow::TakeList, weak_factory_.GetWeakPtr(),
                       partner, std::move(shown), /*again=*/false));
    return;
  }
  workspace_ = partner->workspace_;
  SaveSession();
  changes_.Notify();
  TakeTheme();
  LoadActiveTab();
  Reveals().Notify(window_);
  if (shown) {
    std::move(shown).Run(window_);
  }
}

bool WorkspaceWindow::switching() const {
  if (revealing_) {
    return true;
  }
  for (const WorkspaceWindow* partner : Partners()) {
    if (partner->revealing_) {
      return true;
    }
  }
  return false;
}

void WorkspaceWindow::Slide(std::string_view id) {
  if (slide_) {
    slide_.Run(std::string(id));
    return;
  }
  Switch(id);
}

void WorkspaceWindow::SetSlide(
    base::RepeatingCallback<void(const std::string&)> slide) {
  slide_ = std::move(slide);
}

void WorkspaceWindow::WithPartner(std::string_view id,
                                  WindowCallback found,
                                  bool ahead) {
  if (id == workspace_) {
    std::move(found).Run(window_);
    return;
  }
  for (WorkspaceWindow* partner : Partners()) {
    if (partner->workspace_ == id) {
      std::move(found).Run(partner->window_);
      return;
    }
  }
  const WorkspaceList::Workspace* workspace = WorkspaceList::Get().Find(id);
  if (!workspace) {
    return;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  manager->LoadProfileByPath(
      manager->user_data_dir().Append(workspace->profile),
      /*incognito=*/false,
      base::BindOnce(&WorkspaceWindow::OpenPartner, weak_factory_.GetWeakPtr(),
                     workspace->id, ahead, std::move(found)));
}

WorkspaceWindow* WorkspaceWindow::Prepare(std::string_view id) {
  return PrepareFor(id, /*page=*/true);
}

WorkspaceWindow* WorkspaceWindow::PrepareSidebar(std::string_view id) {
  return PrepareFor(id, /*page=*/false);
}

WorkspaceWindow* WorkspaceWindow::PrepareFor(std::string_view id, bool page) {
  if (hidden_) {
    return nullptr;
  }
  for (WorkspaceWindow* partner : Partners()) {
    if (partner->workspace_ == id) {
      partner->GoUnder(this, page);
      SetAnimates(false);
      return partner;
    }
  }
  return nullptr;
}

void WorkspaceWindow::Preload(std::string_view id) {
  WithPartner(id, base::BindOnce(
                      [](base::WeakPtr<WorkspaceWindow> self,
                         BrowserWindowInterface* window) {
                        if (self && window != self->window_) {
                          self->Prepare(From(window)->workspace_);
                        }
                      },
                      weak_factory_.GetWeakPtr()));
}

void WorkspaceWindow::Unprepare() {
  for (WorkspaceWindow* partner : Partners()) {
    partner->GoBehind();
  }
  if (!hidden_ && !switching()) {
    SetAnimates(true);
  }
}

// static
void WorkspaceWindow::Restore(
    BrowserWindowInterface* window,
    const std::map<std::string, std::string>& extra_data) {
  WorkspaceWindow* self = From(window);
  if (!self) {
    return;
  }
  if (const WorkspaceList::Workspace* workspace =
          SavedWorkspace(window->GetProfile(), extra_data)) {
    self->workspace_ = workspace->id;
    if (std::string group = Find(extra_data, kGroupKey);
        !group.empty() && !OneTabList()) {
      self->group_ = std::move(group);
    }
    self->SetHidden(Find(extra_data, kHiddenKey) == "true");
    self->keeper_ = self->hidden_ &&
                    (OneTabList() || Find(extra_data, kKeeperKey) == "true");
  } else {
    // The window of a deleted workspace comes back on its own.
    self->workspace_ = WorkspaceList::Get().FirstFor(window->GetProfile()).id;
  }
  self->SaveSession();
  self->changes_.Notify();
  self->TakeTheme();
  // A window already on screen, as the one a launch after a crash restores
  // into is, goes behind its group.
  if (self->hidden_ && window->GetWindow()->IsVisible()) {
    window->GetWindow()->Hide();
  }
  // A group shows one window. A window revealed before this one came back
  // goes behind it again.
  if (!self->hidden_ && !OneTabList()) {
    for (WorkspaceWindow* partner : self->Partners()) {
      if (!partner->hidden_) {
        partner->SetHidden(true);
        partner->SaveSession();
        partner->window_->GetWindow()->Hide();
      }
    }
  }

  const sessions::TabRestoreService* tab_restore =
      TabRestoreServiceFactory::GetForProfileIfExisting(window->GetProfile());
  if (tab_restore && tab_restore->IsRestoring()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WorkspaceWindow::RestorePartners,
                                  self->weak_factory_.GetWeakPtr()));
    return;
  }
  static base::NoDestructor<base::CallbackListSubscription> restored(
      SessionRestore::RegisterOnSessionRestoredCallback(
          base::BindRepeating([](Profile*, int) {
            base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
                FROM_HERE, base::BindOnce(&WorkspaceWindow::RevealOrphans));
          })));
}

// static
bool WorkspaceWindow::ShowsWorkspaceOf(
    BrowserWindowInterface* window,
    const std::map<std::string, std::string>& extra_data) {
  const WorkspaceWindow* self = From(window);
  Profile* profile = window->GetProfile();
  const WorkspaceList::Workspace* saved = SavedWorkspace(profile, extra_data);
  return !self ||
         self->workspace_ ==
             (saved ? saved->id : WorkspaceList::Get().FirstFor(profile).id);
}

// static
void WorkspaceWindow::AddRestoreData(
    BrowserWindowInterface* window,
    std::map<std::string, std::string>& extra_data) {
  if (const WorkspaceWindow* self = From(window)) {
    extra_data[kWorkspaceKey] = self->workspace_;
    extra_data[kGroupKey] = self->group_;
    extra_data[kHiddenKey] = self->hidden_ ? "true" : "false";
    extra_data[kKeeperKey] = self->keeper_ ? "true" : "false";
  }
}

// static
bool WorkspaceWindow::ClosesWith(BrowserWindowInterface* window,
                                 SessionID closing) {
  const WorkspaceWindow* self = From(window);
  return self && self->hidden_ &&
         std::ranges::any_of(
             self->Partners(), [closing](WorkspaceWindow* partner) {
               return !partner->hidden_ &&
                      partner->window_->GetSessionID() == closing;
             });
}

// static
bool WorkspaceWindow::WillShow(BrowserWindowInterface* window) {
  WorkspaceWindow* self = From(window);
  if (!self || !self->hidden_) {
    return true;
  }
  if (!IsRestoring(window->GetProfile())) {
    WorkspaceWindow* shown = self->ShownPartner();
    if (shown && shown->ChangesListFor(self->workspace_)) {
      shown->Switch(self->workspace_,
                    base::BindOnce([](BrowserWindowInterface* window) {
                      window->GetWindow()->Activate();
                    }));
    } else {
      self->Reveal(shown);
    }
  }
  return false;
}

void WorkspaceWindow::Open() {
  Reveal(nullptr);
}

void WorkspaceWindow::OnWidgetVisibilityChanged(views::Widget* widget,
                                                bool visible) {
  // A reveal or a slide orders the window in under its partner itself.
  if (visible && hidden_ && !revealing_ && !under_) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&WorkspaceWindow::OnShownElsewhere,
                                  weak_factory_.GetWeakPtr()));
  }
}

void WorkspaceWindow::OnWidgetDestroying(views::Widget* widget) {
  widget_observation_.Reset();
}

void WorkspaceWindow::OnShownElsewhere() {
  if (!hidden_ || revealing_ || under_ || !window_->GetWindow()->IsVisible()) {
    return;
  }
  WillShow(window_);
  // A window being restored goes behind its partner again.
  if (hidden_) {
    window_->GetWindow()->Hide();
  }
}

// static
base::CallbackListSubscription WorkspaceWindow::ObserveReveals(
    base::RepeatingCallback<void(BrowserWindowInterface*)> shown) {
  return Reveals().Add(std::move(shown));
}

void WorkspaceWindow::Reveal(WorkspaceWindow* shown,
                             base::OnceClosure revealed) {
  if (revealed) {
    revealed_.push_back(std::move(revealed));
  }
  if (revealing_) {
    return;
  }
  // With nothing to swap with, or once something else has put the window on
  // screen, it comes to the front at once.
  if (!shown || (window_->GetWindow()->IsVisible() && !under_)) {
    Present(shown ? shown->weak_factory_.GetWeakPtr() : nullptr);
    return;
  }
  // Otherwise it goes in just under its partner, where it draws unseen, and
  // comes to the front once it has drawn. Neither window plays macOS's open
  // or close animation.
  revealing_ = true;
  ++reveals_;
  shown->SetAnimates(false);
  GoUnder(shown, /*page=*/true);
  const auto present = base::BindRepeating(
      [](base::WeakPtr<WorkspaceWindow> self,
         base::WeakPtr<WorkspaceWindow> shown, int reveal) {
        if (self && self->revealing_ && self->reveals_ == reveal) {
          self->Present(shown);
        }
      },
      weak_factory_.GetWeakPtr(), shown->weak_factory_.GetWeakPtr(),
      reveals_);
  // The page draws first, then the window shows a frame with it.
  const auto drawn = base::BindRepeating(
      [](base::WeakPtr<WorkspaceWindow> self, base::RepeatingClosure present,
         int reveal) {
        if (!self || !self->revealing_ || self->reveals_ != reveal) {
          return;
        }
        views::Widget* widget = self->GetWidget();
        ui::Compositor* compositor =
            widget ? widget->GetCompositor() : nullptr;
        if (!compositor) {
          present.Run();
          return;
        }
        compositor->RequestSuccessfulPresentationTimeForNextFrame(
            base::BindOnce([](base::RepeatingClosure present,
                              const viz::FrameTimingDetails&) {
              present.Run();
            }, present));
      },
      weak_factory_.GetWeakPtr(), present, reveals_);
  content::WebContents* page =
      window_->GetTabStripModel()->GetActiveWebContents();
  if (page && page->GetPrimaryMainFrame()->IsRenderFrameLive()) {
    page->GetPrimaryMainFrame()->InsertVisualStateCallback(base::BindOnce(
        [](base::RepeatingClosure drawn, bool) { drawn.Run(); }, drawn));
  } else {
    drawn.Run();
  }
  reveal_timer_.Start(FROM_HERE, kRevealWait, present);
}

void WorkspaceWindow::Present(base::WeakPtr<WorkspaceWindow> shown) {
  revealing_ = false;
  under_ = false;
  reveal_timer_.Stop();
  keeper_ = false;
  spare_ = false;
  window_->GetTabStripModel()->SetStandsBy(false);
  SetHidden(false);
  SaveSession();
  SetSaved(true);
  if (shown && shown.get() != this) {
    window_->GetWindow()->SetBounds(shown->window_->GetWindow()->GetBounds());
  }
  SetSeen(true);
  window_->GetWindow()->Show();
  LoadActiveTab();
  page_drawing_.RunAndReset();
  if (shown && shown.get() != this && !shown->hidden_) {
    shown->SetAnimates(false);
    shown->SetHidden(true);
    shown->SaveSession();
    shown->window_->GetWindow()->Hide();
    shown->SetAnimates(true);
  }
  SetAnimates(true);
  Reveals().Notify(window_);
  std::vector<base::OnceClosure> revealed;
  revealed.swap(revealed_);
  for (base::OnceClosure& done : revealed) {
    std::move(done).Run();
  }
}

void WorkspaceWindow::LoadActiveTab() {
  // Its page comes with it, unless another shown window has it.
  TabStripModel* tabs = window_->GetTabStripModel();
  if (tabs::TabInterface* tab = tabs->GetActiveTab();
      tab && !tabs->HoldsPage(tab) && !tabs->IsShownElsewhere(tab)) {
    SelectWithPage(tabs, tab);
  }
  if (content::WebContents* active =
          window_->GetTabStripModel()->GetActiveWebContents()) {
    active->GetController().LoadIfNecessary();
  }
}

void WorkspaceWindow::GoUnder(WorkspaceWindow* shown, bool page) {
  if (!hidden_) {
    return;
  }
  under_ = true;
  SetAnimates(false);
  SetSeen(false);
  window_->GetWindow()->SetBounds(shown->window_->GetWindow()->GetBounds());
  // Chromium loads a page once it shows, so the window's contents stay hidden
  // for a picture of its sidebar. Its views still draw.
  if (!page) {
    OrderBelow(shown);
    return;
  }
  SetContentsHidden(false);
  OrderBelow(shown);
  LoadActiveTab();
  content::WebContents* active =
      window_->GetTabStripModel()->GetActiveWebContents();
  if (active && !page_drawing_) {
    page_drawing_ = active->IncrementCapturerCount(
        gfx::Size(), /*stay_hidden=*/true, /*stay_awake=*/false,
        /*is_activity=*/false);
  }
}

void WorkspaceWindow::GoBehind() {
  if (!under_ || revealing_ || !hidden_) {
    return;
  }
  under_ = false;
  page_drawing_.RunAndReset();
  window_->GetWindow()->Hide();
  SetSeen(true);
  SetContentsHidden(true);
  SetAnimates(true);
}

views::Widget* WorkspaceWindow::GetWidget() {
  return views::Widget::GetWidgetForNativeWindow(
      window_->GetWindow()->GetNativeWindow());
}

void WorkspaceWindow::SetAnimates(bool animates) {
  if (views::Widget* widget = GetWidget()) {
    widget->SetVisibilityChangedAnimationsEnabled(animates);
  }
}

void WorkspaceWindow::OpenPartner(const std::string& id,
                                  bool ahead,
                                  WindowCallback found,
                                  Profile* profile) {
  if (!profile || window_->IsDeleteScheduled()) {
    return;
  }
  // A second switch may have opened it while the profile loaded.
  for (WorkspaceWindow* partner : Partners()) {
    if (partner->workspace_ == id) {
      std::move(found).Run(partner->window_);
      return;
    }
  }
  if (BrowserWindowInterface* opened = OpenHidden(id, ahead, profile)) {
    std::move(found).Run(opened);
  }
}

BrowserWindowInterface* WorkspaceWindow::OpenHidden(const std::string& id,
                                                    bool ahead,
                                                    Profile* profile) {
  BrowserWindowCreateParams params(*profile, /*from_user_gesture=*/true);
  params.initial_bounds = window_->GetWindow()->GetBounds();
  if (OneTabList()) {
    // It takes another window's state if it shows, and its part once it has
    // joined its workspace.
    params.initial_show_state = ui::mojom::WindowShowState::kNormal;
    params.omit_from_session_restore = true;
  }
  BrowserWindowInterface* opened = CreateBrowserWindow(std::move(params));
  WorkspaceWindow* partner = From(opened);
  if (!partner) {
    return nullptr;
  }
  partner->workspace_ = id;
  partner->group_ = group_;
  partner->opened_ahead_ = ahead;
  partner->SetHidden(true);
  if (OneTabList()) {
    partner->SetSpare(true);
  }
  partner->SaveSession();
  partner->changes_.Notify();
  partner->TakeTheme();
  NavigateParams new_tab(opened, GURL(chrome::kChromeUINewTabURL),
                         ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
  new_tab.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
  Navigate(&new_tab);
  return opened;
}

// static
void WorkspaceWindow::Create(BrowserWindowInterface* window,
                             std::string name,
                             std::string icon,
                             const base::FilePath& profile,
                             const std::u16string& new_profile,
                             WindowCallback shown) {
  WorkspaceWindow* self = From(window);
  if (!self) {
    return;
  }
  auto add = base::BindOnce(
      [](base::WeakPtr<WorkspaceWindow> self, std::string name,
         std::string icon, WindowCallback shown, Profile* profile) {
        if (!self || !profile) {
          return;
        }
        const std::string id = WorkspaceList::Get().Add(
            std::move(name), std::move(icon), profile->GetBaseName());
        WorkspaceList::Get().SetTheme(
            id, NewWorkspaceTheme(ThemeOfWindow(self->window_)));
        self->Switch(id, std::move(shown));
      },
      self->weak_factory_.GetWeakPtr(), std::move(name), std::move(icon),
      std::move(shown));
  ProfileManager* manager = g_browser_process->profile_manager();
  if (!profile.empty()) {
    manager->LoadProfileByPath(manager->user_data_dir().Append(profile),
                               /*incognito=*/false, std::move(add));
    return;
  }
  ProfileManager::CreateMultiProfileAsync(new_profile,
                                          profiles::GetPlaceholderAvatarIndex(),
                                          /*is_hidden=*/false, std::move(add));
}

// static
void WorkspaceWindow::Delete(std::string_view id, bool with_profile) {
  WorkspaceList& list = WorkspaceList::Get();
  const int index = list.IndexOf(id);
  if (index < 0 || list.workspaces().size() < 2) {
    return;
  }
  const std::string deleted(id);
  const base::FilePath profile = list.workspaces()[index].profile;
  const std::string before = list.workspaces()[index > 0 ? index - 1 : 1].id;
  list.Remove(deleted);
  for (Profile* loaded :
       g_browser_process->profile_manager()->GetLoadedProfiles()) {
    ForgetClosedWindows(loaded, deleted);
  }

  const auto windows = [](std::string_view id) {
    std::vector<WorkspaceWindow*> windows;
    for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
      if (WorkspaceWindow* self = From(window);
          self && self->workspace_ == id && !window->IsDeleteScheduled()) {
        windows.push_back(self);
      }
    }
    return windows;
  };
  std::vector<WorkspaceWindow*> shown = windows(deleted);
  std::erase_if(shown,
                [](const WorkspaceWindow* self) { return self->hidden_; });
  // The workspace's windows close, and its profile goes, once every window that
  // showed it has switched away, so no window of another workspace closes with
  // it.
  const base::RepeatingClosure switched = base::BarrierClosure(
      shown.size(), base::BindOnce(
                        [](decltype(windows) windows, std::string deleted,
                           base::OnceClosure after) {
                          for (WorkspaceWindow* self : windows(deleted)) {
                            self->forget_ = true;
                            self->window_->GetWindow()->Close();
                          }
                          std::move(after).Run();
                        },
                        windows, deleted,
                        with_profile ? base::BindOnce(&DeleteProfile, profile)
                                     : base::DoNothing()));
  for (WorkspaceWindow* self : shown) {
    self->Switch(before, base::IgnoreArgs<BrowserWindowInterface*>(switched));
  }
}

// static
int WorkspaceWindow::CountTabs(std::string_view id) {
  int tabs = 0;
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    const WorkspaceWindow* self = From(window);
    const TabStripModel* strip = window->GetTabStripModel();
    if (self && self->workspace_ == id && strip->LeadsList()) {
      tabs += strip->count() - strip->IndexOfFirstNonPinnedTab();
    }
  }
  return tabs;
}

// static
// static
void WorkspaceWindow::OpenWindow(std::string_view id, WindowCallback opened) {
  const WorkspaceList::Workspace* workspace = WorkspaceList::Get().Find(id);
  if (!workspace) {
    return;
  }
  ProfileManager* manager = g_browser_process->profile_manager();
  manager->LoadProfileByPath(
      manager->user_data_dir().Append(workspace->profile),
      /*incognito=*/false,
      base::BindOnce(
          [](std::string id, WindowCallback opened, Profile* profile) {
            if (!profile || !WorkspaceList::Get().Find(id)) {
              return;
            }
            BrowserWindowInterface* window = CreateBrowserWindow(
                BrowserWindowCreateParams(*profile, /*from_user_gesture=*/true));
            WorkspaceWindow* self = From(window);
            if (!self) {
              return;
            }
            if (self->workspace_ != id) {
              self->workspace_ = id;
              self->SaveSession();
              self->changes_.Notify();
              self->TakeTheme();
            }
            std::move(opened).Run(window);
          },
          std::string(id), std::move(opened)));
}

void WorkspaceWindow::MoveTab(tabs::TabInterface* tab, std::string_view id) {
  WorkspaceWindow* self = From(tab->GetBrowserWindowInterface());
  if (!self || tab->IsPinned() || id == self->workspace_) {
    return;
  }
  self->WithPartner(
      id,
      base::BindOnce(
          [](base::WeakPtr<tabs::TabInterface> tab,
             BrowserWindowInterface* to) {
            if (!tab) {
              return;
            }
            BrowserWindowInterface* from = tab->GetBrowserWindowInterface();
            TabStripModel* source = from->GetTabStripModel();
            // The window keeps a tab, so it stays open.
            if (source->count() == 1) {
              NavigateParams new_tab(from, GURL(chrome::kChromeUINewTabURL),
                                     ui::PAGE_TRANSITION_AUTO_TOPLEVEL);
              new_tab.disposition = WindowOpenDisposition::NEW_BACKGROUND_TAB;
              Navigate(&new_tab);
            }
            const int index = source->GetIndexOfTab(tab.get());
            TabStripModel* target = to->GetTabStripModel();
            if (to->GetProfile() == from->GetProfile()) {
              target->InsertDetachedTabAt(
                  target->count(), source->DetachTabAtForInsertion(index),
                  AddTabTypes::ADD_ACTIVE);
              return;
            }
            NavigateParams params(to, tab->GetContents()->GetLastCommittedURL(),
                                  ui::PAGE_TRANSITION_LINK);
            params.disposition = WindowOpenDisposition::NEW_FOREGROUND_TAB;
            Navigate(&params);
            source->CloseWebContentsAt(index,
                                       TabCloseTypes::CLOSE_USER_GESTURE);
          },
          tab->GetWeakPtr()));
}

void WorkspaceWindow::SaveSession() {
  SessionService* service =
      SessionServiceFactory::GetForProfile(window_->GetProfile());
  if (!service) {
    return;
  }
  std::map<std::string, std::string> data;
  AddRestoreData(window_, data);
  for (const auto& [key, value] : data) {
    service->AddWindowExtraData(window_->GetSessionID(), key.c_str(), value);
  }
}

// Closing the window that shows closes its whole group. Quitting leaves the
// group to the session, which brings it back at launch.
void WorkspaceWindow::OnClosed(BrowserWindowInterface* window) {
  if (forget_) {
    ForgetClosedWindows(window->GetProfile(), workspace_);
    return;
  }
  if (hidden_ || browser_shutdown::IsTryingToQuit() || OneTabList()) {
    return;
  }
  for (WorkspaceWindow* partner : Partners()) {
    partner->window_->GetWindow()->Close();
  }
}

void WorkspaceWindow::RestorePartners() {
  for (Profile* profile :
       g_browser_process->profile_manager()->GetLoadedProfiles()) {
    sessions::TabRestoreService* service =
        TabRestoreServiceFactory::GetForProfileIfExisting(profile);
    if (!service) {
      continue;
    }
    std::vector<SessionID> partners;
    for (const auto& entry : service->entries()) {
      if (entry->type == sessions::tab_restore::Type::WINDOW &&
          Find(entry->extra_data, kGroupKey) == group_) {
        partners.push_back(entry->id);
      }
    }
    for (SessionID id : partners) {
      service->RestoreEntryById(nullptr, id, WindowOpenDisposition::NEW_WINDOW);
    }
  }
  RevealOrphans();
}

// static
void WorkspaceWindow::RevealOrphans() {
  std::set<std::string> shown;
  std::vector<WorkspaceWindow*> hidden;
  std::vector<WorkspaceWindow*> keepers;
  for (BrowserWindowInterface* window : GetAllBrowserWindowInterfaces()) {
    if (WorkspaceWindow* self = From(window);
        self && !self->spare_ && !window->IsDeleteScheduled()) {
      if (self->keeper_) {
        keepers.push_back(self);
      } else if (self->hidden_) {
        hidden.push_back(self);
      } else {
        shown.insert(self->group_);
      }
    }
  }
  for (WorkspaceWindow* self : hidden) {
    if (shown.insert(self->group_).second) {
      self->Reveal(nullptr);
    }
  }
  // A window the user closed stays closed, unless no other window would
  // show at all.
  if (shown.empty() && !keepers.empty()) {
    keepers.front()->Reveal(nullptr);
  }
}

void WorkspaceWindow::SetHidden(bool hidden) {
  hidden_ = hidden;
  SetContentsHidden(hidden);
}

void WorkspaceWindow::SetSpare(bool spare) {
  spare_ = spare;
  keeper_ = !spare;
  window_->GetTabStripModel()->SetStandsBy(spare);
  SaveSession();
  SetSaved(!spare);
}

void WorkspaceWindow::SetSaved(bool saved) {
  BrowserInitState* state = BrowserInitState::From(window_);
  if (state->omit_from_session_restore() != saved) {
    return;
  }
  state->set_omit_from_session_restore(!saved);
  if (SessionService* service =
          SessionServiceFactory::GetForProfile(window_->GetProfile())) {
    service->ResetFromCurrentBrowsers();
  }
}

void WorkspaceWindow::Keep() {
  if (!hidden_ && !OneTabList()) {
    for (WorkspaceWindow* partner : Partners()) {
      partner->window_->GetWindow()->Close();
    }
  }
  group_ = base::Uuid::GenerateRandomV4().AsLowercaseString();
  keeper_ = true;
  SetHidden(true);
  window_->GetWindow()->Hide();
  SaveSession();
}

}  // namespace uw
