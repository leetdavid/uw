// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_SHARED_TREE_H_
#define UW_BROWSER_TAB_ORGANIZATION_SHARED_TREE_H_

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "base/memory/ref_counted.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/gfx/image/image_skia.h"
#include "uw/browser/tab_organization/one_tab_list.h"
#include "uw/components/tab_organization/page_tree.h"

namespace content {
class WebContents;
}

namespace uw {

class TabOrganizationController;

// The tab tree of one workspace and what goes with it: collapsed branches,
// kept and held tabs, and the names uw gave tasks. Every window showing the
// workspace has a tab for each page. One of them holds the page's live page;
// the others hold a copy of its history with no renderer. A change one window
// makes reaches the others at once. A window with no workspace, or any window
// while kUwSharedTabs is off, has a tree of its own.
class SharedTree : public base::RefCounted<SharedTree> {
 public:
  SharedTree();
  SharedTree(const SharedTree&) = delete;
  SharedTree& operator=(const SharedTree&) = delete;

  // The tree of `workspace`, made on first use. A workspace belongs to one
  // profile, so its id is enough.
  static scoped_refptr<SharedTree> For(const std::string& workspace);

  PageTree& tree() { return tree_; }
  // With one list, the page each of its tabs shows, and the key of each task
  // that is not keyed by its own tab group's id.
  std::map<tabs::TabHandle, PageId>& ids() { return ids_; }
  std::map<tab_groups::TabGroupId, std::string>& keys() { return keys_; }
  // With one list, pages the session brought back only to say which tab a
  // window showed. The page itself comes with the window that led the list.
  std::set<PageId>& stand_ins() { return stand_ins_; }
  std::set<PageId>& collapsed() { return collapsed_; }
  // Kept tabs, each with the task it was kept in.
  std::map<PageId, std::string>& kept() { return kept_; }
  // Held tabs, each with the parent it was nested under.
  std::map<PageId, PageId>& held() { return held_; }
  // The name uw gave each task.
  std::map<std::string, std::u16string>& generated_names() {
    return generated_names_;
  }
  // Pages opened by a link or a new-tab command in a window on the
  // workspace, as opposed to restored or dragged in.
  std::set<PageId>& opened() { return opened_; }
  // Pages a window closed that another window may still have a tab for, as
  // when the windows have not followed yet during a drag. They stay closed.
  std::set<PageId>& closed() { return closed_; }

  // What Undo takes back: the tree and the tasks' looks before an action,
  // the title of the first tab it moved, and the task it moved them into,
  // empty for the Scratchpad. `id` tells the step from every other.
  struct Step {
    Step();
    Step(Step&&);
    Step& operator=(Step&&);
    ~Step();
    PageTree tree;
    std::map<std::string, tab_groups::TabGroupVisualData> tasks;
    std::u16string tab;
    std::optional<std::string> task;
    uint64_t id = 0;
  };
  // The workspace's actions Undo can take back, the last one last.
  std::vector<Step>& undo() { return undo_; }
  uint64_t NewUndoId() { return ++undo_ids_; }

  // The windows on the tree, the first to join first.
  const std::vector<raw_ptr<TabOrganizationController>>& windows() const {
    return windows_;
  }
  void Add(TabOrganizationController* window);
  void Remove(TabOrganizationController* window);
  // Takes in `other`'s pages, after this tree's own in each place, or before
  // them with `other_first`.
  void Merge(SharedTree& other, bool other_first);
  // Gives each task that `names` has the name it says.
  void RenameTasks(const std::map<std::string, std::string>& names);

  // Brings every other window up to date with the tree once it has changed,
  // unless a drag is under way: Chromium ends a drag when a tab strip gains
  // a tab. The window that drags brings them up to date when it ends.
  void Propagate(TabOrganizationController* from);
  // Brings them up to date though the tree is the same, as when a blank tab
  // they left out is used.
  void PropagateAgain(TabOrganizationController* from);
  // Whether page `id` is the blank tab another window than `except` opened
  // with and the user has yet to use. Only its own window shows it.
  bool IsUnusedBlank(const PageId& id,
                     const TabOrganizationController* except) const;
  // Has every window save its tabs and redraw them.
  void Touch();
  // The look of `task` in the first window but `except` that shows it.
  std::optional<tab_groups::TabGroupVisualData> VisualsOf(
      const std::string& task,
      const TabOrganizationController* except) const;
  // Gives `task` the look `from` gave it, in every other window.
  void SetVisuals(TabOrganizationController* from,
                  const std::string& task,
                  const tab_groups::TabGroupVisualData& visuals);

  // A copy of `live` to stand in for it in another window.
  static std::unique_ptr<content::WebContents> MakeCopy(
      content::WebContents* live);
  static bool IsCopy(content::WebContents* page);
  // `page` without its renderer, as a hidden workspace keeps it: a copy, or
  // with one list, a page that loads once it shows. And whether `page` is one.
  static std::unique_ptr<content::WebContents> Unloaded(
      content::WebContents* page);
  static bool IsUnloaded(content::WebContents* page);
  // Page `id` in a window but `except`: its live page where one holds it.
  content::WebContents* PageOf(const PageId& id,
                               const TabOrganizationController* except) const;
  // The window but `except` holding page `id`'s live page, or null.
  TabOrganizationController* HolderOf(
      const PageId& id,
      const TabOrganizationController* except) const;
  // Moves page `id`'s live page into `window`'s copy of it, leaving a copy
  // where it was. Loads the copy when no window holds the live page.
  void BringLivePage(TabOrganizationController* window, const PageId& id);
  // Gives the copies of page `id` its live page's history, title, and icon, a
  // moment after the live page changes them.
  void ScheduleRefresh(const PageId& id);
  // Page `id`'s picture as it last left a window, empty if there is none.
  gfx::ImageSkia PictureOf(const PageId& id) const;
  // Keeps a picture of page `id` as `page` shows it now.
  void KeepPicture(const PageId& id, content::WebContents* page);

  // Before `from` closes, another window on the workspace takes each live
  // page `from` holds, so closing it closes no page.
  void HandOver(TabOrganizationController* from);
  // While no window shows the workspace, as after its last window closed,
  // unloads each page that is doing nothing, and looks again each minute at
  // the ones that were: those Memory Saver keeps for sound, the mini player,
  // capture, devices, notifications, a title or icon that changes out of
  // sight, or unsaved input, and busy terminals and tabs the agent works in.
  void UnloadIdlePages();
  // Once the workspace has no tab left besides pins, closes every window on
  // it, unless the last tab was `pinned`: the windows stay with their pins,
  // as in Chrome.
  void CloseIfEmpty(bool pinned);

  // A tab that leaves a window for another, as in a drag, keeps its page: the
  // window it leaves notes it, and the window it reaches takes it.
  struct Transit {
    Transit();
    Transit(const Transit&);
    Transit& operator=(const Transit&);
    ~Transit();
    PageId page;
    // The tree the tab left, and that tree just before, with the page in
    // its place.
    scoped_refptr<SharedTree> from;
    PageTree before;
  };
  // `before` is the tree with the page in its place, as when a drag began.
  static void Depart(const tabs::TabHandle& tab,
                     const PageId& page,
                     SharedTree* from,
                     PageTree before);
  static std::optional<Transit> Arrive(const tabs::TabHandle& tab);
  // `window` joins once the drag under way on the tree ends, since Chromium
  // ends a drag when a tab strip gains a tab.
  void WaitToJoin(TabOrganizationController* window);
  void JoinWaiting();

 private:
  friend class base::RefCounted<SharedTree>;
  ~SharedTree();

  void Refresh(const PageId& id);
  // Unloads page `id` in a window that shows no workspace, now that its
  // terminal has said whether a command runs in it.
  void UnloadTerminal(const PageId& id, bool busy);
  // Whether every window on the tree keeps it for a workspace no window
  // shows.
  bool Unseen() const;
  void SetPicture(const PageId& id, gfx::ImageSkia picture);

  // The workspace this tree is listed under, empty for a window's own.
  std::string workspace_;
  PageTree tree_;
  std::map<tabs::TabHandle, PageId> ids_;
  std::map<tab_groups::TabGroupId, std::string> keys_;
  std::set<PageId> stand_ins_;
  std::set<PageId> collapsed_;
  std::map<PageId, std::string> kept_;
  std::map<PageId, PageId> held_;
  std::map<std::string, std::u16string> generated_names_;
  std::set<PageId> opened_;
  std::set<PageId> closed_;
  std::vector<Step> undo_;
  uint64_t undo_ids_ = 0;
  std::vector<raw_ptr<TabOrganizationController>> windows_;
  // The tree as the other windows last followed it.
  PageTree propagated_;
  bool propagating_ = false;
  std::set<PageId> refreshing_;
  std::map<PageId, gfx::ImageSkia> pictures_;
  bool had_pages_ = false;
  std::vector<base::WeakPtr<TabOrganizationController>> waiting_;
  base::RepeatingTimer unloading_;
  base::WeakPtrFactory<SharedTree> weak_factory_{this};
};

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_SHARED_TREE_H_
