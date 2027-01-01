// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/tab_organization/shared_tree.h"

#include <algorithm>
#include <utility>

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/browser/actor/actor_keyed_service.h"
#include "chrome/browser/performance_manager/policies/cannot_discard_reason.h"
#include "chrome/browser/performance_manager/policies/discard_eligibility_policy.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface_iterator.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/reload_type.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_contents_observer.h"
#include "content/public/browser/web_contents_user_data.h"
#include "content/public/common/referrer.h"
#include "ui/base/base_window.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"
#include "uw/browser/tab_organization/page_copy.h"
#include "uw/browser/tab_organization/tab_organization_controller.h"
#include "uw/browser/terminal/terminal_shell.h"
#include "uw/browser/workspaces/workspace_window.h"

namespace uw {

namespace {

std::map<std::string, SharedTree*>& Trees() {
  static base::NoDestructor<std::map<std::string, SharedTree*>> trees;
  return *trees;
}

std::map<tabs::TabHandle, SharedTree::Transit>& Transits() {
  static base::NoDestructor<std::map<tabs::TabHandle, SharedTree::Transit>>
      transits;
  return *transits;
}

// What a navigation that started in a copy asked for, to do in the live page
// instead.
struct Redo {
  bool reload = false;
  int offset = 0;
  GURL url;
  ui::PageTransition transition = ui::PAGE_TRANSITION_LINK;
};

void RedoInLivePage(base::WeakPtr<content::WebContents> page, Redo redo) {
  tabs::TabInterface* tab =
      page ? tabs::TabInterface::MaybeGetFromContents(page.get()) : nullptr;
  TabOrganizationController* window =
      tab ? TabOrganizationController::From(tab->GetBrowserWindowInterface())
          : nullptr;
  if (!window || !SharedTree::IsCopy(page.get())) {
    return;
  }
  page->Stop();
  window->BringLivePage(tab);
  content::WebContents* live = tab->GetContents();
  if (live == page.get() || SharedTree::IsCopy(live)) {
    return;
  }
  content::NavigationController& controller = live->GetController();
  if (redo.reload) {
    controller.Reload(content::ReloadType::NORMAL, /*check_for_repost=*/true);
  } else if (redo.offset) {
    if (controller.CanGoToOffset(redo.offset)) {
      controller.GoToOffset(redo.offset);
    }
  } else if (redo.url.is_valid()) {
    controller.LoadURL(redo.url, content::Referrer(), redo.transition,
                       std::string());
  }
}

// Marks a page as a copy. A navigation that starts in one, such as Reload or
// Back, stops there and runs in the live page.
class CopyMark : public content::WebContentsUserData<CopyMark>,
                 public content::WebContentsObserver {
 public:
  ~CopyMark() override = default;

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* handle) override {
    if (!handle->IsInPrimaryMainFrame() || handle->IsSameDocument()) {
      return;
    }
    Redo redo;
    redo.reload = handle->GetReloadType() != content::ReloadType::NONE;
    redo.offset = handle->GetNavigationEntryOffset();
    redo.url = handle->GetURL();
    redo.transition = handle->GetPageTransition();
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&RedoInLivePage, web_contents()->GetWeakPtr(), redo));
  }

 private:
  friend WebContentsUserData;
  explicit CopyMark(content::WebContents* page)
      : WebContentsUserData(*page), content::WebContentsObserver(page) {}

  WEB_CONTENTS_USER_DATA_KEY_DECL();
};

WEB_CONTENTS_USER_DATA_KEY_IMPL(CopyMark);

// Whether the agent works in `tab`.
bool AgentWorksIn(tabs::TabInterface* tab) {
  actor::ActorKeyedService* agent =
      actor::ActorKeyedService::Get(tab->GetContents()->GetBrowserContext());
  return agent && agent->IsActiveOnTab(*tab);
}

// Whether Memory Saver would keep the live page in `tab` for sound, the mini
// player, capture, devices, notifications, a title or icon that changes out
// of sight, unsaved input, an extension or a page that asks, or DevTools.
bool KeptByMemorySaver(tabs::TabInterface* tab) {
  using performance_manager::policies::CannotDiscardReason;
  using performance_manager::policies::DiscardEligibilityPolicy;
  content::WebContents* page = tab->GetContents();
  base::WeakPtr<performance_manager::PageNode> node =
      performance_manager::PerformanceManager::GetPrimaryPageNodeForWebContents(
          page);
  if (!node) {
    return false;
  }
  std::vector<CannotDiscardReason> reasons;
  DiscardEligibilityPolicy::GetFromGraph(node->GetGraph())
      ->CanDiscard(node.get(),
                   DiscardEligibilityPolicy::DiscardReason::PROACTIVE,
                   /*ignore_recent_visibility=*/true, &reasons);
  return std::ranges::any_of(reasons, [](CannotDiscardReason reason) {
    switch (reason) {
      case CannotDiscardReason::kAudible:
      case CannotDiscardReason::kRecentlyAudible:
      case CannotDiscardReason::kPictureInPicture:
      case CannotDiscardReason::kNotificationsEnabled:
      case CannotDiscardReason::kExtensionProtected:
      case CannotDiscardReason::kCapturingVideo:
      case CannotDiscardReason::kCapturingAudio:
      case CannotDiscardReason::kBeingMirrored:
      case CannotDiscardReason::kCapturingWindow:
      case CannotDiscardReason::kCapturingDisplay:
      case CannotDiscardReason::kConnectedToBluetooth:
      case CannotDiscardReason::kConnectedToUSB:
      case CannotDiscardReason::kDevToolsOpen:
      case CannotDiscardReason::kBackgroundActivity:
      case CannotDiscardReason::kFormInteractions:
      case CannotDiscardReason::kUserEdits:
        return true;
      default:
        return false;
    }
  });
}

}  // namespace

SharedTree::Transit::Transit() = default;
SharedTree::Transit::Transit(const Transit&) = default;
SharedTree::Transit& SharedTree::Transit::operator=(const Transit&) = default;
SharedTree::Transit::~Transit() = default;

SharedTree::Step::Step() = default;
SharedTree::Step::Step(Step&&) = default;
SharedTree::Step& SharedTree::Step::operator=(Step&&) = default;
SharedTree::Step::~Step() = default;

SharedTree::SharedTree() = default;

SharedTree::~SharedTree() {
  if (!workspace_.empty()) {
    Trees().erase(workspace_);
  }
}

// static
scoped_refptr<SharedTree> SharedTree::For(const std::string& workspace) {
  SharedTree*& listed = Trees()[workspace];
  if (listed) {
    return base::WrapRefCounted(listed);
  }
  scoped_refptr<SharedTree> made = base::MakeRefCounted<SharedTree>();
  made->workspace_ = workspace;
  listed = made.get();
  return made;
}

void SharedTree::Add(TabOrganizationController* window) {
  windows_.push_back(window);
}

void SharedTree::Remove(TabOrganizationController* window) {
  std::erase(windows_, window);
}

void SharedTree::Merge(SharedTree& other, bool other_first) {
  const PageTree* first = other_first ? &other.tree_ : &tree_;
  const PageTree* second = other_first ? &tree_ : &other.tree_;
  std::vector<Page> pages;
  for (bool in_task : {true, false}) {
    for (const PageTree* from : {first, second}) {
      for (const Page& page : from->pages()) {
        if (page.task.empty() != in_task &&
            (from == first || !first->Find(page.id))) {
          pages.push_back(page);
        }
      }
    }
  }
  tree_ = PageTree(std::move(pages));
  ids_.insert(other.ids_.begin(), other.ids_.end());
  keys_.insert(other.keys_.begin(), other.keys_.end());
  stand_ins_.insert(other.stand_ins_.begin(), other.stand_ins_.end());
  collapsed_.insert(other.collapsed_.begin(), other.collapsed_.end());
  kept_.insert(other.kept_.begin(), other.kept_.end());
  held_.insert(other.held_.begin(), other.held_.end());
  generated_names_.insert(other.generated_names_.begin(),
                          other.generated_names_.end());
  opened_.insert(other.opened_.begin(), other.opened_.end());
}

void SharedTree::RenameTasks(const std::map<std::string, std::string>& names) {
  const auto rename = [&](std::string& task) {
    if (const auto name = names.find(task); name != names.end()) {
      task = name->second;
    }
  };
  std::vector<Page> pages = tree_.pages();
  for (Page& page : pages) {
    rename(page.task);
  }
  tree_ = PageTree(std::move(pages));
  for (auto& [id, task] : kept_) {
    rename(task);
  }
  std::map<std::string, std::u16string> generated;
  for (auto& [task, name] : generated_names_) {
    std::string key = task;
    rename(key);
    generated.emplace(std::move(key), std::move(name));
  }
  generated_names_ = std::move(generated);
}

void SharedTree::Propagate(TabOrganizationController* from) {
  // Windows with one list have nothing to follow.
  if (OneTabList()) {
    return;
  }
  // A closed page is forgotten once no window has a tab for it.
  const auto forget_closed = [this] {
    std::erase_if(closed_, [this](const PageId& id) {
      return std::ranges::none_of(
          windows_, [&id](const auto& window) { return window->TabFor(id); });
    });
  };
  // A window alone has nobody to tell, so the tree as it stands is what every
  // window has seen. A window that joins later is then followed for what it
  // brings, such as a tab that left the first window for it.
  if (windows_.size() < 2) {
    propagated_ = tree_;
    forget_closed();
    return;
  }
  if (propagating_) {
    return;
  }
  // During a drag the windows follow at the drop. Their tabs may change
  // meanwhile, as a tab leaves one of them, while the tree comes back to what
  // they last followed, as when a window opened during the drag joins with
  // that tab. So once a drag held them back, they all follow next time.
  if (std::ranges::any_of(
          windows_, [](const auto& window) { return window->dragging(); })) {
    propagated_ = PageTree();
    return;
  }
  base::AutoReset<bool> guard(&propagating_, true);
  // A window that follows can settle the tree a little; the rest follow that.
  for (int round = 0; round < 3 && tree_ != propagated_; ++round) {
    propagated_ = tree_;
    const std::vector<TabOrganizationController*> windows(windows_.begin(),
                                                          windows_.end());
    for (TabOrganizationController* window : windows) {
      if (window != from) {
        window->Follow();
      }
    }
    from = nullptr;
  }
  forget_closed();
}

void SharedTree::PropagateAgain(TabOrganizationController* from) {
  propagated_ = PageTree();
  Propagate(from);
}

bool SharedTree::IsUnusedBlank(const PageId& id,
                               const TabOrganizationController* except) const {
  const auto unused = [this](const PageId& page,
                             const TabOrganizationController* except) {
    return std::ranges::any_of(windows_, [&](const auto& window) {
      return window != except && window->unused_blank() == page;
    });
  };
  if (!unused(id, except)) {
    return false;
  }
  // One the user put in a task or nested a tab under is used, and one that is
  // all the workspace has left shows in every window.
  const Page* page = tree_.Find(id);
  return page && page->task.empty() && tree_.BranchOf(id).size() < 2 &&
         !std::ranges::all_of(
             tree_.pages(),
             [&](const Page& other) { return unused(other.id, nullptr); });
}

void SharedTree::Touch() {
  std::erase_if(pictures_,
                [this](const auto& entry) { return !tree_.Find(entry.first); });
  // During a drag only the window that drags lays its sidebar out again. The
  // others follow at the drop, as they do with the tree.
  const bool dragging = std::ranges::any_of(
      windows_, [](const auto& window) { return window->dragging(); });
  for (TabOrganizationController* window : windows_) {
    if (!dragging || window->dragging()) {
      window->ScheduleOwnUpdate();
    }
  }
}

std::optional<tab_groups::TabGroupVisualData> SharedTree::VisualsOf(
    const std::string& task,
    const TabOrganizationController* except) const {
  for (TabOrganizationController* window : windows_) {
    if (window == except) {
      continue;
    }
    if (std::optional<tab_groups::TabGroupVisualData> visuals =
            window->VisualsOf(task)) {
      return visuals;
    }
  }
  return std::nullopt;
}

void SharedTree::SetVisuals(TabOrganizationController* from,
                            const std::string& task,
                            const tab_groups::TabGroupVisualData& visuals) {
  for (TabOrganizationController* window : windows_) {
    if (window != from) {
      window->SetTaskVisuals(task, visuals);
    }
  }
}

// static
std::unique_ptr<content::WebContents> SharedTree::MakeCopy(
    content::WebContents* live) {
  std::unique_ptr<content::WebContents> copy =
      CopyHistory(live, /*needs_reload=*/false);
  CopyMark::CreateForWebContents(copy.get());
  return copy;
}

// static
bool SharedTree::IsCopy(content::WebContents* page) {
  return page && CopyMark::FromWebContents(page);
}

// static
std::unique_ptr<content::WebContents> SharedTree::Unloaded(
    content::WebContents* page) {
  return OneTabList() ? CopyHistory(page, /*needs_reload=*/true)
                      : MakeCopy(page);
}

// static
bool SharedTree::IsUnloaded(content::WebContents* page) {
  return OneTabList() ? page->GetController().NeedsReload() : IsCopy(page);
}

content::WebContents* SharedTree::PageOf(
    const PageId& id,
    const TabOrganizationController* except) const {
  content::WebContents* found = nullptr;
  for (TabOrganizationController* window : windows_) {
    tabs::TabInterface* tab = window == except ? nullptr : window->TabFor(id);
    if (!tab) {
      continue;
    }
    if (!IsCopy(tab->GetContents())) {
      return tab->GetContents();
    }
    found = found ? found : tab->GetContents();
  }
  return found;
}

TabOrganizationController* SharedTree::HolderOf(
    const PageId& id,
    const TabOrganizationController* except) const {
  for (TabOrganizationController* window : windows_) {
    tabs::TabInterface* tab = window == except ? nullptr : window->TabFor(id);
    if (tab && !IsCopy(tab->GetContents())) {
      return window;
    }
  }
  return nullptr;
}

void SharedTree::BringLivePage(TabOrganizationController* window,
                               const PageId& id) {
  tabs::TabInterface* here = window->TabFor(id);
  if (!here || !IsCopy(here->GetContents())) {
    return;
  }
  TabOrganizationController* holder = HolderOf(id, window);
  // uw changes no tab strip while it reports a change, which Chromium forbids.
  // The page comes over right after.
  if (window->window()->GetTabStripModel()->IsChanging() ||
      (holder && holder->window()->GetTabStripModel()->IsChanging())) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(
            [](base::WeakPtr<SharedTree> tree,
               base::WeakPtr<BrowserWindowInterface> window, PageId id) {
              TabOrganizationController* controller =
                  window ? TabOrganizationController::From(window.get())
                         : nullptr;
              if (tree && controller &&
                  std::ranges::contains(tree->windows(), controller)) {
                tree->BringLivePage(controller, id);
              }
            },
            weak_factory_.GetWeakPtr(), window->window()->GetWeakPtr(), id));
    return;
  }
  if (holder) {
    tabs::TabInterface* there = holder->TabFor(id);
    content::WebContents* live = there->GetContents();
    KeepPicture(id, live);
    window->ReplacePage(here, holder->ReplacePage(there, MakeCopy(live)));
    // A page that has not loaded since the restart, as one a hidden window
    // held, loads once it shows.
    if (!WorkspaceWindow::IsHidden(window->window()) && here->IsActivated()) {
      live->GetController().LoadIfNecessary();
    }
    return;
  }
  // No window holds it, so a page with the copy's history loads in its place.
  // Swapping it in tells the tab strip, which takes the hazed view down.
  std::unique_ptr<content::WebContents> page =
      CopyHistory(here->GetContents(), /*needs_reload=*/true);
  content::WebContents* loading = page.get();
  window->ReplacePage(here, std::move(page));
  loading->GetController().LoadIfNecessary();
}

void SharedTree::ScheduleRefresh(const PageId& id) {
  if (OneTabList() || windows_.size() < 2 || !refreshing_.insert(id).second) {
    return;
  }
  base::SequencedTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(&SharedTree::Refresh, weak_factory_.GetWeakPtr(), id),
      base::Milliseconds(300));
}

void SharedTree::Refresh(const PageId& id) {
  refreshing_.erase(id);
  TabOrganizationController* holder = HolderOf(id, nullptr);
  if (!holder) {
    return;
  }
  content::WebContents* live = holder->TabFor(id)->GetContents();
  for (TabOrganizationController* window : windows_) {
    tabs::TabInterface* tab = window == holder ? nullptr : window->TabFor(id);
    if (tab && IsCopy(tab->GetContents()) &&
        !SameHistory(tab->GetContents(), live)) {
      window->ReplacePage(tab, MakeCopy(live));
    }
  }
}

gfx::ImageSkia SharedTree::PictureOf(const PageId& id) const {
  const auto picture = pictures_.find(id);
  return picture == pictures_.end() ? gfx::ImageSkia() : picture->second;
}

void SharedTree::KeepPicture(const PageId& id, content::WebContents* page) {
  TakePicture(page, base::BindOnce(&SharedTree::SetPicture,
                                   weak_factory_.GetWeakPtr(), id));
}

void SharedTree::HandOver(TabOrganizationController* from) {
  TabOrganizationController* to = nullptr;
  for (TabOrganizationController* window : windows_) {
    if (window != from &&
        (!to || (WorkspaceWindow::IsHidden(to->window()) &&
                 !WorkspaceWindow::IsHidden(window->window())))) {
      to = window;
    }
  }
  if (!to) {
    return;
  }
  // A window still filling in takes a copy of every page first, while
  // `from` can still give them.
  to->FillNow();
  for (const Page& page : tree_.pages()) {
    const tabs::TabInterface* tab = from->TabFor(page.id);
    if (tab && !IsCopy(tab->GetContents())) {
      BringLivePage(to, page.id);
    }
  }
}

bool SharedTree::Unseen() const {
  return std::ranges::all_of(windows_, [](const auto& window) {
    const WorkspaceWindow* workspace = WorkspaceWindow::From(window->window());
    return workspace && (workspace->keeper() || workspace->spare());
  });
}

void SharedTree::UnloadIdlePages() {
  if (windows_.empty() || !Unseen()) {
    unloading_.Stop();
    return;
  }
  bool at_work = false;
  for (TabOrganizationController* window : windows_) {
    for (const Page& page : tree_.pages()) {
      tabs::TabInterface* tab = window->TabFor(page.id);
      if (!tab || IsUnloaded(tab->GetContents())) {
        continue;
      }
      // A terminal says itself whether a command runs in it. Memory Saver
      // keeps every terminal, which uw marks not to be discarded.
      TerminalShell* shell = TerminalShell::From(tab->GetContents());
      if (AgentWorksIn(tab) || (!shell && KeptByMemorySaver(tab))) {
        at_work = true;
      } else if (shell) {
        at_work = true;
        shell->GetActivity(base::BindOnce(
            [](base::WeakPtr<SharedTree> self, PageId id,
               ShellHost::Activity activity) {
              if (self) {
                self->UnloadTerminal(id, !activity.program.empty());
              }
            },
            weak_factory_.GetWeakPtr(), page.id));
      } else {
        window->ReplacePage(tab, Unloaded(tab->GetContents()));
      }
    }
  }
  if (!at_work) {
    unloading_.Stop();
  } else if (!unloading_.IsRunning()) {
    unloading_.Start(FROM_HERE, base::Minutes(1),
                     base::BindRepeating(&SharedTree::UnloadIdlePages,
                                         base::Unretained(this)));
  }
}

void SharedTree::UnloadTerminal(const PageId& id, bool busy) {
  TabOrganizationController* holder = HolderOf(id, nullptr);
  if (busy || !holder || !Unseen()) {
    return;
  }
  tabs::TabInterface* tab = holder->TabFor(id);
  if (!IsUnloaded(tab->GetContents())) {
    holder->ReplacePage(tab, Unloaded(tab->GetContents()));
  }
}

void SharedTree::CloseIfEmpty(bool pinned) {
  if (!tree_.pages().empty()) {
    had_pages_ = true;
    return;
  }
  if (pinned) {
    had_pages_ = false;
    return;
  }
  if (!had_pages_ || std::ranges::any_of(windows_, [](const auto& window) {
        return window->dragging();
      })) {
    return;
  }
  had_pages_ = false;
  // Closing a window while its tab strip reports a change is not allowed.
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<SharedTree> self) {
            if (!self || !self->tree_.pages().empty()) {
              return;
            }
            std::set<BrowserWindowInterface*> closing;
            for (TabOrganizationController* window : self->windows_) {
              closing.insert(window->window());
            }
            for (BrowserWindowInterface* window :
                 GetAllBrowserWindowInterfaces()) {
              if (closing.contains(window)) {
                window->GetWindow()->Close();
              }
            }
          },
          weak_factory_.GetWeakPtr()));
}

// static
void SharedTree::Depart(const tabs::TabHandle& tab,
                        const PageId& page,
                        SharedTree* from,
                        PageTree before) {
  Transit transit;
  transit.page = page;
  transit.from = from;
  transit.before = std::move(before);
  Transits()[tab] = std::move(transit);
}

// static
std::optional<SharedTree::Transit> SharedTree::Arrive(
    const tabs::TabHandle& tab) {
  const auto found = Transits().find(tab);
  if (found == Transits().end()) {
    return std::nullopt;
  }
  Transit transit = std::move(found->second);
  Transits().erase(found);
  return transit;
}

void SharedTree::WaitToJoin(TabOrganizationController* window) {
  waiting_.push_back(window->GetWeakPtr());
}

void SharedTree::JoinWaiting() {
  std::vector<base::WeakPtr<TabOrganizationController>> waiting;
  waiting.swap(waiting_);
  for (const base::WeakPtr<TabOrganizationController>& window : waiting) {
    if (window) {
      window->JoinWorkspace();
    }
  }
}

void SharedTree::SetPicture(const PageId& id, gfx::ImageSkia picture) {
  pictures_[id] = std::move(picture);
  for (TabOrganizationController* window : windows_) {
    window->NotifyPictures();
  }
}

}  // namespace uw
