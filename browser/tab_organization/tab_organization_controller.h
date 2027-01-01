// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_TAB_ORGANIZATION_CONTROLLER_H_
#define UW_BROWSER_TAB_ORGANIZATION_TAB_ORGANIZATION_CONTROLLER_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/auto_reset.h"
#include "base/callback_list.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "components/sessions/core/session_id.h"
#include "components/tab_groups/tab_group_id.h"
#include "components/tab_groups/tab_group_visual_data.h"
#include "components/tabs/public/tab_interface.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/gfx/image/image_skia.h"
#include "uw/browser/tab_organization/hidden_tabs.h"
#include "uw/components/tab_organization/page_tree.h"
#include "uw/components/tab_organization/placement.h"

class BrowserWindowInterface;
class TabStripModel;

namespace content {
class WebContents;
}

namespace ui {
class SimpleMenuModel;
}

namespace uw {

class SharedTree;

// Owned by EmbedderBrowserWindowFeatures. Mirrors the window's unpinned tabs
// into a PageTree and applies tree changes back through TabStripModel. A task
// is a native tab group; this class never draws one. With shared tabs, the
// tree is its workspace's SharedTree, which every window on the workspace
// follows, and each window maps its own tab groups to the tree's tasks.
class TabOrganizationController : public TabStripModelObserver,
                                  public HiddenTabs {
 public:
  DECLARE_USER_DATA(TabOrganizationController);
  static constexpr char kSessionKey[] = "uw.page_tree";
  // Who asked for a move. User moves are reported to ObserveManualMoves.
  enum class Origin { kUser, kOrganizer };
  enum Command {
    kNewTask = 56000,
    kScratchpad,
    kNest,
    kOutdent,
    kCloseBranch,
    kUndo,
    kMoveUp,
    kMoveDown,
    kToggleBranch,
    kNewChildTab,
    kKeepHere,
    kMoveToPreviousTask,
    kMoveToNextTask,
    kLastCommand = kMoveToNextTask,
  };
  static bool IsCommand(int command);

  // Adds the commands to the menu of a tab whose commands act on `ids`, each
  // beside the Chromium items it goes with, per the tab menu of the keyboard
  // and mouse plan.
  void AddCommands(ui::SimpleMenuModel* menu,
                   const std::vector<PageId>& ids) const;

  explicit TabOrganizationController(BrowserWindowInterface* window);
  ~TabOrganizationController() override;

  static TabOrganizationController* From(BrowserWindowInterface* window);
  static TabOrganizationController* From(TabStripModel* model);
  // Called after a tab opens in `window`. `source` is the page whose link
  // opened it, or null for a blank tab.
  static void DidOpenTab(BrowserWindowInterface* window,
                         content::WebContents* page,
                         content::WebContents* source);
  // While one lives, the tabs that open are links from another app, or what
  // the Inbox or a notification opens. They open at the top of the Scratchpad
  // in the order they come.
  class LinksFromAnotherApp {
   public:
    LinksFromAnotherApp();
    LinksFromAnotherApp(const LinksFromAnotherApp&) = delete;
    LinksFromAnotherApp& operator=(const LinksFromAnotherApp&) = delete;
    ~LinksFromAnotherApp();

   private:
    friend class TabOrganizationController;
    base::AutoReset<LinksFromAnotherApp*> current_;
    std::optional<PageId> last_;
  };
  // While one lives, the tabs that open are links or files dropped on the
  // sidebar. They stay where they were dropped, as a dragged tab does.
  class DroppedLinks {
   public:
    DroppedLinks();
    DroppedLinks(const DroppedLinks&) = delete;
    DroppedLinks& operator=(const DroppedLinks&) = delete;
    ~DroppedLinks();

   private:
    base::AutoReset<bool> current_;
  };
  // Takes back what the session saved for a restored tab. A tab that held a
  // copy comes back as one before it loads, and the page it returns stands in
  // for `page`.
  static content::WebContents* RestoreTab(
      BrowserWindowInterface* window,
      content::WebContents* page,
      const std::map<std::string, std::string>& extra_data);
  // True while a window takes in its workspace's tabs, which its sidebar shows
  // where they are instead of sliding each one in.
  static bool IsFillingAWindow();
  // Asked before `window` closes. With shared tabs, another window on its
  // workspace takes the window's live pages, and the window closes. The last
  // window on the workspace keeps the workspace's tabs instead: it hides, and
  // its pages that are doing nothing unload. True when it stays.
  static bool KeepsWindow(BrowserWindowInterface* window);
  // Unloads the idle pages of every workspace of `profile` once its last window
  // closed, as closing each workspace's last window does.
  static void UnloadClosedWorkspaces(Profile* profile);
  // True for a window that shares its tabs, so closing it closes none.
  static bool ClosesNoTabs(BrowserWindowInterface* window);
  // Opens a new tab in a new task of its own. Returns false when `window`
  // has no tab tree, in which case nothing opened.
  static bool OpenNewTask(BrowserWindowInterface* window);
  // Closes the selected tab's task, as CloseTask does. Returns false when
  // `window` has no tab tree, in which case nothing closed.
  static bool CloseSelectedTask(BrowserWindowInterface* window);
  // Moves the task `group` shows in `window` to `workspace`, after its
  // tasks. To a workspace on the profile, the task moves as it is: its live
  // pages, name, color, nesting, folded branches, and kept and held tabs. To
  // one on another profile, its web pages reopen there as one task with the
  // same name, color, and nesting, and close here; its terminals and chats
  // stay, at the end of the Scratchpad. A task that holds every tab leaves a
  // blank tab behind, so the window stays.
  static void MoveTaskToWorkspace(BrowserWindowInterface* window,
                                  const tab_groups::TabGroupId& group,
                                  const std::string& workspace);
  // Moves `tabs` of `window` to the end of the Scratchpad of `workspace`, as
  // a drop on its icon does, by the same rules. A kept tab is let go, and
  // terminals and chats on their own stay where they are.
  static void MoveTabsToWorkspace(BrowserWindowInterface* window,
                                  const std::vector<tabs::TabHandle>& tabs,
                                  const std::string& workspace);

  const PageTree& tree() const;
  std::optional<PageId> IdFor(const tabs::TabInterface* tab) const;
  tabs::TabInterface* TabFor(const PageId& id) const;
  // What page `id` shows: its live page in whichever window holds it, or
  // else this window's tab for it.
  content::WebContents* PageContents(const PageId& id) const;
  BrowserWindowInterface* window() const { return window_; }
  // The blank tab the window opened with beside its workspace's tabs, while
  // it may be unused. No other window takes a copy of it, unless the workspace
  // has nothing else.
  const std::optional<PageId>& unused_blank() const { return unused_blank_; }
  // Selects a new blank tab like that in a window that joined without one, as
  // a spare window does, and shows the command bar over it once the window's
  // next frame is on screen. False when the window has not taken in its
  // workspace's tabs yet.
  bool OpenBlank();
  // The windows that share this window's tree, the first to join first.
  // Only this one when it shares none.
  std::vector<BrowserWindowInterface*> Windows() const;
  // Nesting level under parent pages. 0 for a top-level or untracked tab.
  int DepthFor(const tabs::TabInterface* tab) const;
  // True for a tab opened by a link or a new-tab command, in this window or,
  // with shared tabs, in another on its workspace, as opposed to one that was
  // restored or dragged in.
  bool WasOpenedHere(const PageId& id) const;
  // The selected pages when `context` is selected or null; else `context`.
  std::vector<PageId> SelectionFor(
      const tabs::TabInterface* context = nullptr) const;
  // The pages `command` acts on from the menu of `context`, or from the menu
  // bar when `context` is null. "New child tab" takes one page, not the
  // selection.
  std::vector<PageId> TargetsFor(
      int command,
      const tabs::TabInterface* context = nullptr) const;

  bool CanExecute(int command, const std::vector<PageId>& ids) const;
  void Execute(int command, const std::vector<PageId>& ids);

  // Each call is one undoable organization action over whole branches.
  // `staying` are pages inside those branches that do not go along. Each
  // moves up to where the top page of its branch was, with the tabs under it.
  std::optional<tab_groups::TabGroupId> MoveToNewTask(
      const std::vector<PageId>& ids,
      std::u16string title,
      Origin origin = Origin::kUser,
      const std::vector<PageId>& staying = {});
  bool MoveToTask(const std::vector<PageId>& ids,
                  const tab_groups::TabGroupId& group,
                  Origin origin = Origin::kUser,
                  const std::vector<PageId>& staying = {});
  bool MoveToScratchpad(const std::vector<PageId>& ids,
                        Origin origin = Origin::kUser,
                        const std::vector<PageId>& staying = {});
  // Moves branches of one task to the top of the next task, or of the
  // Scratchpad after the last task, or to the bottom of the previous task.
  bool MoveToAdjacentTask(const std::vector<PageId>& ids, bool next);
  // Tidy's moves, in order, as one undoable organization action of uw's. A
  // new task starts the first time its name comes up, after every other
  // task, under that name as one uw gave.
  bool ApplyTidy(const std::vector<TidyMove>& moves);
  bool Nest(const PageId& id);
  bool Outdent(const PageId& id);
  // Open a selected blank tab first under `id`, or below its branch.
  void OpenChild(const PageId& id);
  void OpenBelow(const PageId& id);
  // Swaps a branch with the sibling branch above or below it.
  bool MoveUp(const PageId& id);
  bool MoveDown(const PageId& id);
  void CloseBranches(const std::vector<PageId>& ids);
  // Closes `task` and its tabs. A task that holds every tab leaves a blank
  // tab behind, so the window stays. While a program runs in one of its
  // terminals, the user is asked first.
  void CloseTask(const tab_groups::TabGroupId& task);
  // The Scratchpad's tabs that Clear closes: all but kept tabs and terminals
  // running a command. Each terminal's shell is asked, so `done` runs later.
  void FindClearable(base::OnceCallback<void(std::vector<PageId>)> done) const;
  // Clear: closes the tabs FindClearable finds that are still in the
  // Scratchpad when the shells answer. Closing every tab of the window
  // leaves a blank tab behind, so the window stays.
  void ClearScratchpad();
  // Opens a selected blank tab at the end of `task`.
  void OpenInTask(const tab_groups::TabGroupId& task);
  // Moves `tab`, just opened, to the end of `task` at its top level, and
  // opens the task if it is collapsed.
  void PlaceInTask(const tabs::TabInterface* tab,
                   const tab_groups::TabGroupId& task);

  // A collapsed branch hides the tabs under its top page. Collapsing is not
  // an organization action, so undo leaves it alone.
  bool IsCollapsed(const PageId& id) const;
  // True when a collapsed branch hides `id` below its top page.
  bool IsHidden(const PageId& id) const;
  bool IsHidden(const tabs::TabInterface* tab) const override;
  // True when ToggleBranches would collapse the branches of `ids`, false
  // when it would expand them.
  bool CollapsesBranches(const std::vector<PageId>& ids) const;
  // Collapses the branches of `ids` that have tabs under them, or expands
  // them when all are collapsed. The selected tab never hides: the top page
  // of its branch is selected in its place.
  void ToggleBranches(const std::vector<PageId>& ids);
  // A kept tab stays where the user left it: the organizer neither asks about
  // it nor moves it, until the user lets it go or moves it to another task or
  // to the Scratchpad. Keeping a tab is not an organization action, so undo
  // leaves it alone.
  bool IsKept(const PageId& id) const;
  // A kept tab, or a tab in a split view in any window, which the organizer
  // treats as kept until the split ends. Tidy and Clear leave it alone too.
  bool IsLeftAlone(const PageId& id) const;
  // True when ToggleKept would keep the tabs of `ids`, false when it would
  // let them go.
  bool KeepsTabs(const std::vector<PageId>& ids) const;
  // Keeps the tabs of `ids`, or lets them go when all are kept.
  void ToggleKept(const std::vector<PageId>& ids);
  // A held tab is a child the user nested by hand, with "New child tab" or
  // "Nest under previous tab". The organizer does not ask about it, and it
  // goes wherever its parent goes, until the user moves it or its parent
  // closes.
  bool IsHeld(const PageId& id) const;

  // Selects the tab used last in `task`, or in the Scratchpad when `task` is
  // empty. Returns false when it holds no tab.
  bool SelectTask(const std::string& task);
  bool CanUndo() const;
  void Undo();
  // What Undo would reverse: the title of the first tab the action moved, and
  // the task it went to, or the Scratchpad. `place` is empty for a move
  // within the tree, such as nesting a tab. `step` tells the action from
  // every other.
  struct UndoMove {
    std::u16string tab;
    std::u16string place;
    uint64_t step = 0;
  };
  std::optional<UndoMove> NextUndo() const;

  // A tab drag reorders the strip natively. The tree follows each step, and
  // the strip is put in tree order once the drag ends. A dragged parent
  // carries its branch, unless `alone`, as with Option held.
  void BeginTabDrag(bool alone);
  // The tabs a drag of `tabs` moves, in strip order: each with its branch.
  std::vector<tabs::TabInterface*> DraggedTabs(
      std::vector<tabs::TabInterface*> tabs);
  // The drag's pointer is at `x` on the screen. Moving it sideways from where
  // the drag began nests the dragged tabs deeper or shallower, unless the
  // switch for it is off.
  void ContinueTabDrag(int x);
  // Chromium is putting the tabs of a cancelled drag back. The tree goes back
  // to how it was when the drag began, depths included.
  void CancelTabDrag();
  // A drop that gave a dragged tab a new parent nests it by hand.
  void EndTabDrag();

  std::optional<tab_groups::TabGroupId> GroupFor(const std::string& task) const;
  std::u16string TaskTitle(const std::string& task) const;
  // Gives a task a name of uw's own. It is not an organization action, so
  // undo leaves the name alone.
  void NameTask(const std::string& task, const std::u16string& title);
  // False for a task that still has the name every new task starts with. The
  // model is not offered such a task: its name says nothing about it.
  bool HasName(const std::string& task) const;
  // True while `task` has the name uw gave it, in this session or an earlier
  // one. Any other name is the user's.
  bool HasGeneratedName(const std::string& task) const;
  // True while `task` has a name the user typed, which uw never replaces. A
  // task that still has the name every new task starts with has neither.
  bool HasManualName(const std::string& task) const;
  // Hands the name of `task` back to uw. The task keeps the name it has, as
  // one uw gave: uw replaces it once the task has outgrown it.
  void NameAutomatically(const std::string& task);

  // Asks the row of `task` in the sidebar to turn its name into a field, now
  // or once the row is shown. Rows that show tasks observe the requests and
  // take the one for their task.
  void RenameOnItsRow(const std::string& task);
  bool TakeRename(const std::string& task);
  base::CallbackListSubscription ObserveRenames(
      base::RepeatingClosure callback);

  base::CallbackListSubscription Observe(base::RepeatingClosure callback);
  // Runs with the pages the user moved by a command, a drag, a native group
  // change, or an undo. Each moved branch is listed in full.
  using ManualMoveCallback =
      base::RepeatingCallback<void(const std::vector<PageId>&)>;
  base::CallbackListSubscription ObserveManualMoves(
      ManualMoveCallback callback);

  // Whether `tab` holds a copy of a page whose live page is in another
  // window, or in none.
  static bool IsCopy(const tabs::TabInterface* tab);
  // Whether lists of open tabs, such as tab search, leave `tab` out because
  // another tab already stands for its page: the page's live page in another
  // window, or, when no window holds it, the first window's copy.
  static bool IsListedElsewhere(tabs::TabInterface* tab);
  // `windows` without each window that shows the tasks of `window` or of a
  // window before it, as windows on one workspace do, so lists of tasks, such
  // as Move to Task, show each task once.
  static std::vector<BrowserWindowInterface*> WindowsWithOtherTasks(
      BrowserWindowInterface* window,
      const std::vector<BrowserWindowInterface*>& windows);
  // Moves the live page of the copy `tab` holds into it.
  void BringLivePage(tabs::TabInterface* tab);
  // The picture of the copy `tab` holds, as its page last left a window, for
  // the hazed view.
  gfx::ImageSkia PictureOf(const tabs::TabInterface* tab) const;
  base::CallbackListSubscription ObservePictures(
      base::RepeatingClosure callback);
  // Runs when the window should open its command bar, as a new window on a
  // workspace with tabs does over its blank tab.
  base::CallbackListSubscription ObserveCommandBarRequests(
      base::RepeatingClosure callback);
  bool dragging() const { return dragging_; }
  // Whether a workspace's window still lacks some of the workspace's tabs, as
  // it is about to join it or has just joined.
  bool filling() const;
  // A drag of a parent that leaves its branch behind, as with Option held.
  bool dragging_alone() const { return dragging_ && drag_alone_; }
  // Runs as a drag begins and ends.
  base::CallbackListSubscription ObserveDrags(base::RepeatingClosure callback);
  // The tree's key for the task `group` shows in this window.
  std::string KeyOf(const tab_groups::TabGroupId& group) const;
  // The same for `window`, or `group`'s own id when it has no tree.
  static std::string TaskKey(BrowserWindowInterface* window,
                             const tab_groups::TabGroupId& group);

 private:
  friend class SharedTree;

  struct PendingTask {
    std::u16string title;
    std::optional<tab_groups::TabGroupVisualData> visuals;
  };

  // CloseTask, once nothing needs asking or the user agreed.
  void CloseTaskNow(const tab_groups::TabGroupId& task);

  void OnTabStripModelChanged(
      TabStripModel* model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabPinnedStateChanged(tabs::TabInterface* tab, int index) override;
  void OnTabGroupChanged(const TabGroupChange& change) override;
  void TabGroupedStateChanged(TabStripModel* model,
                              std::optional<tab_groups::TabGroupId> old_group,
                              std::optional<tab_groups::TabGroupId> new_group,
                              tabs::TabInterface* tab,
                              int index) override;
  void OnSplitTabChanged(const SplitTabChange& change) override;
  // A page is in one split on its workspace, since the windows list its pages
  // in one order. `split`, just made or changed here, ends each split another
  // window has with one of its pages (T407).
  void EndOtherSplits(split_tabs::SplitTabId split);
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;
  void OnPageLeaving(TabStripModel* model,
                     tabs::TabInterface* tab,
                     bool active) override;
  void OnListReplaced(TabStripModel* model) override;
  void OnLeadsList(TabStripModel* model) override;

  // The page each tab shows, and the key of each task another window made:
  // the tree's with one list, and otherwise this window's own.
  std::map<tabs::TabHandle, PageId>& ids() const;
  std::map<tab_groups::TabGroupId, std::string>& keys() const;
  // The tree's key for the task `tab` is in, empty for the Scratchpad.
  std::string TaskOf(const tabs::TabInterface* tab) const;
  // Joins the tree of the window's workspace once the window has a tab, with
  // shared tabs on.
  void JoinWorkspace();
  // Joins `shared`, whose windows have a list of tabs already, with this
  // window's own tabs. One whose page the list has gives way to the list's.
  void JoinList(scoped_refptr<SharedTree> shared);
  // Shows the list and tree of `window`, on another workspace, in place of
  // this window's, with the tab it has selected. The hidden window left on
  // this one's keeps its pages. False when it can't yet.
  bool ChangeList(BrowserWindowInterface* window);
  // Closes `blank`, the unused blank tab of a window that just left the list,
  // or else selects `selected` as that window had it, if this one is hidden.
  void TakeOver(tabs::TabHandle selected, tabs::TabHandle blank);
  // Whether the window's tabs come before the ones `shared` already has.
  bool GoesFirstIn(SharedTree& shared) const;
  // The tab in the list of `other` that shows the page or pin `tab` does, now
  // with that page if it only stood in for it. Null when there is none.
  tabs::TabInterface* TabInListOf(tabs::TabInterface* tab,
                                  TabOrganizationController& other);
  // The page that the most recently used other window on the workspace shows.
  std::optional<PageId> LastShownPage() const;
  // Leaves the workspace's tree as the window closes, so closing it closes no
  // tab in another window, and once it has closed, so it takes no copies
  // while it waits to be deleted.
  void Leave();
  // Gives this window a copy of each page it lacks, and closes its tabs for
  // pages that left the tree. A window that just joined shows first and fills
  // in a slice at a time.
  void ApplyCopies();
  // Adds a tab with a copy of `page`, another window's tab for `id`.
  void AddCopy(const PageId& id, content::WebContents* page);
  // Fills in every copy the window still lacks at once, as before it takes
  // the pages of a window that closes.
  void FillNow();
  // `strip` with the pages the window has yet to copy, while it fills in, and
  // the blank tabs it leaves out, each after the page it follows in the tree.
  std::vector<Page> WithPagesToCopy(std::vector<Page> strip);
  // Brings this window up to date with a tree another window changed.
  void Follow();
  std::optional<tab_groups::TabGroupVisualData> VisualsOf(
      const std::string& task) const;
  void SetTaskVisuals(const std::string& task,
                      const tab_groups::TabGroupVisualData& visuals);
  // Puts `page` in `tab` in place of the page it holds, and returns that.
  std::unique_ptr<content::WebContents> ReplacePage(
      tabs::TabInterface* tab,
      std::unique_ptr<content::WebContents> page);
  // A selected copy shows the live page instead: always when the user chose
  // it, and otherwise when no shown window holds it.
  void BringSelectedPage(bool chosen);
  void OnRevealed(BrowserWindowInterface* window);
  void NotifyPictures();
  base::WeakPtr<TabOrganizationController> GetWeakPtr();
  // Closes this window's copies of pages whose tab came here from another
  // window.
  void CloseLeaving();
  // Whether page `id` is a blank tab nothing was opened in yet.
  bool IsBlank(const PageId& id) const;
  // Closes the blank tab the window opened with, once the user leaves it
  // unused: picks another tab, or closes the window.
  void CloseUnusedBlank(bool closing);
  // Keeps that tab like any other, which the other windows show too.
  void KeepBlank();
  // After a drag ends, a window opened during it joins, and the other
  // windows follow.
  void SettleDrag();
  // A window opened for some tabs, and used for no other, closes once they
  // have all gone to another window.
  void CloseIfLeft();

  // Moves the branches of `ids` to `task`, or to the Scratchpad when it is
  // empty.
  bool MoveTo(const std::vector<PageId>& ids,
              const std::string& task,
              Origin origin,
              const std::vector<PageId>& staying);
  // Makes `move` on the tree as one undoable action of the user's.
  bool MoveInTree(const PageId& id, bool (PageTree::*move)(const PageId&));
  // Branch roots of `ids`: pages with no selected ancestor, in tree order.
  std::vector<PageId> Roots(const std::vector<PageId>& ids) const;
  // The task MoveToAdjacentTask would move `ids` to, empty for the
  // Scratchpad, or none when they are in different tasks or at the end.
  std::optional<std::string> AdjacentTask(const std::vector<PageId>& ids,
                                          bool next) const;
  // Roots of `ids` with tabs under them.
  std::vector<PageId> Parents(const std::vector<PageId>& ids) const;
  // Closes the tabs of `ids` as Chromium's Close Tabs does.
  void Close(std::vector<PageId> ids);
  // Expands every collapsed branch that holds the selected tab below its top
  // page.
  void RevealSelected();
  // Opens a selected blank tab after `anchor` in the strip and returns it.
  std::optional<PageId> OpenBlankTab(const PageId& anchor);
  // Opens a blank tab when `leaving` tabs are all of the window's tabs but
  // its pins, so the window keeps one.
  void KeepATab(size_t leaving);
  // The index after the last task in the strip.
  int EndOfTasks() const;
  std::vector<PageId> PagesOfTask(const std::string& task) const;
  // Moves `pages` to `workspace`: as the task `group` shows here, after its
  // tasks, or else to the end of its Scratchpad.
  void MoveToWorkspace(const std::vector<PageId>& pages,
                       const std::optional<tab_groups::TabGroupId>& group,
                       const std::string& workspace);
  // To `to`, a window on another workspace of the profile, with their live
  // pages.
  void TakeTo(const std::vector<PageId>& pages,
              const std::optional<tab_groups::TabGroupId>& group,
              TabOrganizationController* to);
  // To `to`, a window on another profile: opens them there and closes them
  // here.
  void ReopenIn(const std::vector<PageId>& pages,
                const std::optional<tab_groups::TabGroupId>& group,
                TabOrganizationController* to);
  // Takes each of `staying` out of the branches of `roots`.
  void LeaveBehind(const std::vector<PageId>& roots,
                   const std::vector<PageId>& staying);
  void NotifyManualMove(const std::vector<PageId>& roots);
  // Puts `id` first among the recently selected pages.
  void Remember(const std::optional<PageId>& id);
  void NotifyNativeMoves(const std::set<PageId>& moved);
  // Brings `tree_` up to date with the strip. Never changes the strip.
  void Mirror(const std::set<PageId>& moved);
  void LinkRestoredPages();
  // Makes the strip match `tree_`: group membership first, then order.
  void Apply();
  void ApplyTasks();
  void ApplyOrder();
  void ScheduleApply();
  // Applies the tree to this window later, without telling the others.
  void ScheduleOwnApply();
  void ApplyWhenIdle();
  void RestoreDragSelection(std::vector<tabs::TabHandle> handles);
  // Saves the window for Undo before an action that moves `roots`, into
  // `task` when the action changes their task.
  void Record(const std::vector<PageId>& roots,
              std::optional<std::string> task = std::nullopt);
  // Has every window on the tree save its tabs and redraw them.
  void ScheduleUpdate();
  void ScheduleOwnUpdate();
  void Update();
  // Saves what the session needs to bring the tabs back as they are, or, for
  // a window that follows another's list, the tab it shows.
  void SaveTabs();
  void SaveShownTab();

  const raw_ptr<BrowserWindowInterface> window_;
  const raw_ptr<TabStripModel> tabs_;
  scoped_refptr<SharedTree> shared_;
  bool joined_ = false;
  // This window's tab groups for tasks another window made, each with the
  // task's key in the tree. A group missing here is keyed by its own id. With
  // one list, the tree has them, as it does `ids_`.
  mutable std::map<tab_groups::TabGroupId, std::string> keys_;
  base::CallbackListSubscription reveals_;
  base::CallbackListSubscription closing_all_;
  base::CallbackListSubscription did_close_;
  base::CallbackListSubscription did_become_active_;
  base::RepeatingClosureList pictures_changed_;
  base::RepeatingClosureList command_bar_requests_;
  base::RepeatingClosureList drags_;
  // This window's copies of pages whose tab came here from another window.
  // They are no page of this window's, and close.
  std::set<tabs::TabHandle> leaving_;
  // The pages this window was opened for by moving their tabs out of
  // another, until the user picks another tab in it.
  std::set<PageId> opened_for_;
  // The tree the window's first tabs left, which puts them back in place.
  std::optional<PageTree> opened_from_;
  // The tree a task coming from another workspace left, which keeps its
  // pages nested as they were.
  std::optional<PageTree> arriving_;
  std::optional<PageId> unused_blank_;
  // Other windows' unused blank tabs, which this window shows no tab for.
  std::set<PageId> left_out_;
  mutable std::map<tabs::TabHandle, PageId> ids_;
  // Set while the window fills in after it joined, with the pages it has had
  // a tab for since. A page in the tree it does not know is one still to
  // copy.
  bool filling_ = false;
  bool fill_now_ = false;
  // The page a window that is filling in takes first.
  std::optional<PageId> fill_first_;
  std::set<PageId> known_;
  std::optional<PageId> active_;
  std::optional<PageId> previous_active_;
  // Pages in the order they were last selected, most recent first.
  std::vector<PageId> recent_;
  // Parent links from session restore or another window, kept until both
  // pages are in this window.
  std::map<PageId, PageId> restored_parents_;
  // What the session last saved for each tab. A tab whose page is replaced,
  // as when a live page moves, has a new session id and saves again.
  std::map<SessionID, std::string> saved_states_;
  // The tab SaveShownTab last saved.
  tabs::TabHandle saved_shown_;
  // Set once the session brings back one of the window's tabs.
  bool restored_ = false;
  // Pages first seen since the last update. Chromium groups a new tab as it
  // inserts it, which is not a move the user made.
  std::set<PageId> fresh_;
  std::map<std::string, PendingTask> pending_tasks_;
  bool applying_ = false;
  // Set while the tab strip reports a change, when it may not change itself.
  bool observing_ = false;
  // Set while the tab strip reports a tab pinned or unpinned.
  bool pinning_ = false;
  // Set while the tab strip reports tabs leaving for another window.
  bool departing_ = false;
  bool apply_pending_ = false;
  bool dragging_ = false;
  bool drag_alone_ = false;
  // The tabs the user had selected when a drag carried a branch. Chromium
  // selects everything it drags, and the user's selection comes back after.
  std::vector<tabs::TabHandle> drag_selection_;
  // The tabs a drag carries, the tree when it began, where its pointer was
  // first seen, and how many levels the pointer has moved sideways since.
  std::set<PageId> drag_carried_;
  PageTree drag_before_;
  std::optional<int> drag_x_;
  int drag_levels_ = 0;
  bool drag_canceled_ = false;
  bool update_pending_ = false;
  base::RepeatingClosureList changed_;
  // The task whose row should turn its name into a field.
  std::string rename_;
  base::RepeatingClosureList renames_;
  base::RepeatingCallbackList<void(const std::vector<PageId>&)> manual_moves_;
  ui::ScopedUnownedUserData<TabOrganizationController> user_data_;
  base::WeakPtrFactory<TabOrganizationController> weak_factory_{this};
};

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_TAB_ORGANIZATION_CONTROLLER_H_
