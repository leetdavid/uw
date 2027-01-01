// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_WORKSPACES_WORKSPACE_WINDOW_H_
#define UW_BROWSER_WORKSPACES_WORKSPACE_WINDOW_H_

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "base/callback_list.h"
#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/themes/theme_service_observer.h"
#include "components/sessions/core/session_id.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

class BrowserWindowInterface;
class Profile;

namespace content {
class WebContents;
}

namespace tabs {
class TabInterface;
}

class ThemeService;

namespace uw {

// Owned by EmbedderBrowserWindowFeatures for each normal window that is not
// private, from before the window's views are built. Says which workspace the
// window shows, and groups it with its partners: a window for each other
// workspace the user switched to from it, in the same place, of which one shows
// at a time. Switching shows the partner and hides this window, per ADR 0009.
// The workspace, the group, and whether the window is hidden are saved with the
// session, so a restart or Cmd+Shift+T brings the whole group back.
//
// With one list of tabs for each workspace, per ADR 0037, there are no groups.
// The window itself switches between the workspaces of its profile, by showing
// another list. All windows share one hidden window for each workspace, which
// keeps the workspace's list while no window shows it. Only a switch to another
// profile swaps the window for a hidden one.
class WorkspaceWindow : public views::WidgetObserver,
                        public ThemeServiceObserver {
 public:
  DECLARE_USER_DATA(WorkspaceWindow);
  static constexpr char kWorkspaceKey[] = "uw.workspace";
  static constexpr char kGroupKey[] = "uw.workspace_group";
  static constexpr char kHiddenKey[] = "uw.workspace_hidden";
  // Set on a window that keeps its workspace's tabs, hidden, after the user
  // closed it, since no other window shows the workspace. See Keep().
  static constexpr char kKeeperKey[] = "uw.workspace_keeper";

  explicit WorkspaceWindow(BrowserWindowInterface* window);
  WorkspaceWindow(const WorkspaceWindow&) = delete;
  WorkspaceWindow& operator=(const WorkspaceWindow&) = delete;
  ~WorkspaceWindow() override;

  static WorkspaceWindow* From(BrowserWindowInterface* window);
  // Whether `window` is a workspace window kept hidden behind its partner.
  // Its restored tabs load once it shows.
  static bool IsHidden(BrowserWindowInterface* window);
  // The workspace a new window of `profile` shows.
  static std::string ForNewWindow(Profile* profile);
  // Shows the saved icon of `page`, a restored tab of a hidden window, until
  // it loads, as Chromium does for the restored tabs it loads later.
  static void ShowSavedIcon(content::WebContents* page);

  // Called once the window is built and its session tracks it.
  void Start();
  // Tells `changed` when a restore gives the window another workspace.
  base::CallbackListSubscription ObserveChanges(base::RepeatingClosure changed);
  // Tells `shown` each time a hidden window becomes the one its group shows,
  // once its partner is hidden, or a window shows another list.
  static base::CallbackListSubscription ObserveReveals(
      base::RepeatingCallback<void(BrowserWindowInterface*)> shown);

  BrowserWindowInterface* window() { return window_; }
  const std::string& workspace() const { return workspace_; }
  bool hidden() const { return hidden_; }
  bool keeper() const { return keeper_; }
  // Whether the window waits, hidden, for the next Cmd+N or switch, while
  // another one shows its workspace. See spare_window.h.
  bool spare() const { return spare_; }
  // Makes this hidden window its workspace's spare, or its keeper.
  void SetSpare(bool spare);
  // Shows this hidden window as a window of its own.
  void Open();
  // Whether the window was opened before anything needed it, so it may take
  // its time.
  bool opened_ahead() const { return opened_ahead_; }
  // True while the window closes for a deleted workspace.
  bool forgetting() const { return forget_; }
  // In place of closing, with shared tabs: the window hides and keeps its
  // workspace's tabs, since no other window shows the workspace. To the user
  // it has closed, so its group's other windows close with it, and it leaves
  // the group. It stays hidden at launch while another window shows, and a
  // window that shows it, as the Dock does, brings it back.
  void Keep();
  // The other windows of this window's group. With one list: the hidden
  // windows, and for a hidden window the shown one it would show in, which is
  // the one used last.
  std::vector<WorkspaceWindow*> Partners() const;

  using WindowCallback = base::OnceCallback<void(BrowserWindowInterface*)>;

  // Shows workspace `id` where this window is, then gives `shown` the window
  // that shows it. Its partner for `id` opens on the first switch, once the
  // profile has loaded.
  // False when it cannot switch now, as while the group is mid-switch.
  bool Switch(std::string_view id, WindowCallback shown = {});
  // Whether a window of this group is on its way to the front.
  bool switching() const;
  // Whether this window stays and shows another list as it switches to
  // workspace `id`.
  bool ChangesListFor(std::string_view id) const;
  // Shows the list of the window it is given in this one. False when it can't
  // yet, as while one of the two has yet to join its workspace.
  void SetChangeList(
      base::RepeatingCallback<bool(BrowserWindowInterface*)> change);
  // Switches to workspace `id` as a key or a click asks: with the sidebar's
  // slide when the window has one, and at once otherwise.
  void Slide(std::string_view id);
  // The sidebar's slide, which ends in Switch. Null takes it away.
  void SetSlide(base::RepeatingCallback<void(const std::string&)> slide);
  // Gives `found` this group's window for workspace `id`, opened hidden if
  // there is none yet, and `ahead` of any need for it.
  void WithPartner(std::string_view id,
                   WindowCallback found,
                   bool ahead = false);
  // Opens a hidden window for workspace `id` of `profile`, `ahead` of any
  // need for it or not.
  BrowserWindowInterface* OpenHidden(const std::string& id,
                                     bool ahead,
                                     Profile* profile);
  // Puts this group's window for workspace `id` just under this one, where
  // it draws unseen and its page loads, and returns it. Neither window plays
  // macOS's animation while both are on screen. Null when it is not open yet.
  WorkspaceWindow* Prepare(std::string_view id);
  // As Prepare, for a picture of the window's sidebar only: its views draw,
  // and its page stays hidden, so it neither draws nor loads.
  WorkspaceWindow* PrepareSidebar(std::string_view id);
  // As Prepare, opening the window first if there is none yet.
  void Preload(std::string_view id);
  // Sends the windows Prepare put under this one behind again, unless one is
  // on its way to the front.
  void Unprepare();

  // Adds a workspace on `profile`, or on a new profile named `new_profile`
  // when `profile` is empty, and switches `window` to it.
  static void Create(BrowserWindowInterface* window,
                     std::string name,
                     std::string icon,
                     const base::FilePath& profile,
                     const std::u16string& new_profile,
                     WindowCallback shown);
  // Removes workspace `id` and closes its windows, each after it switches
  // to the workspace before it. Cmd+Shift+T does not bring them back, nor
  // the workspace's windows that closed before. With `with_profile`, the
  // profile goes too, once its windows are gone.
  static void Delete(std::string_view id, bool with_profile);
  // The tabs, besides pins, that deleting workspace `id` closes.
  static int CountTabs(std::string_view id);
  // Opens a window that shows workspace `id`, with no tab yet, once its
  // profile has loaded, and gives it to `opened`. A little window's page
  // goes there when no window shows its workspace.
  static void OpenWindow(std::string_view id, WindowCallback opened);
  // Moves `tab` to the window for workspace `id` in its window's group.
  // Within a profile the page moves with its state. Across profiles its address
  // opens there and the tab closes here.
  static void MoveTab(tabs::TabInterface* tab, std::string_view id);

  // A window that session restore or Cmd+Shift+T brings back rejoins its
  // workspace and group. Cmd+Shift+T brings back the rest of the group too.
  // A window whose workspace is gone shows on its own, in its profile's first
  // workspace.
  static void Restore(BrowserWindowInterface* window,
                      const std::map<std::string, std::string>& extra_data);
  // Whether `window` shows the workspace Restore would give it. If not, a
  // saved window can't come back in it, with its tabs already in its
  // workspace.
  static bool ShowsWorkspaceOf(
      BrowserWindowInterface* window,
      const std::map<std::string, std::string>& extra_data);
  // What Cmd+Shift+T needs to bring `window` back with its group.
  static void AddRestoreData(BrowserWindowInterface* window,
                             std::map<std::string, std::string>& extra_data);
  // Whether `window` is a hidden partner of the shown window `closing`, so
  // the session keeps both when they close as the last windows.
  static bool ClosesWith(BrowserWindowInterface* window, SessionID closing);
  // Asked before `window` shows or activates. A hidden window stays hidden
  // while it is being restored. Otherwise showing it shows its workspace in
  // place of the one its group shows, and it shows itself.
  static bool WillShow(BrowserWindowInterface* window);

  // views::WidgetObserver:
  void OnWidgetVisibilityChanged(views::Widget* widget, bool visible) override;
  void OnWidgetDestroying(views::Widget* widget) override;

  // ThemeServiceObserver:
  void OnThemeChanged() override;

 private:
  // The window that shows in the place this hidden one would, if any.
  WorkspaceWindow* ShownPartner() const;
  // Puts this window where `shown` is, shows it, and hides that one. It goes
  // in just under the shown window first and comes to the front once it has
  // drawn, or after 200ms, so the swap never shows it still drawing. Neither
  // window plays macOS's open or close animation. `revealed` runs once it is
  // in front.
  void Reveal(WorkspaceWindow* shown, base::OnceClosure revealed = {});
  // Shows the list of `partner` in this window, then gives `shown` this
  // window. Tries `again` once a window opened for it has joined.
  void TakeList(base::WeakPtr<WorkspaceWindow> partner,
                WindowCallback shown,
                bool again);
  // Brings this window to the front and hides `shown`.
  void Present(base::WeakPtr<WorkspaceWindow> shown);
  void LoadActiveTab();
  WorkspaceWindow* PrepareFor(std::string_view id, bool page);
  // Orders this hidden window in just under `shown`, at its place and size,
  // with its page drawing and loading, or with `page` false, hidden.
  void GoUnder(WorkspaceWindow* shown, bool page);
  // Undoes GoUnder.
  void GoBehind();
  views::Widget* GetWidget();
  // Whether macOS animates the window as it is ordered in or out.
  void SetAnimates(bool animates);
  // Hides the window's pages with it, so they neither load nor draw while it
  // is behind its partner. macOS counts a page in a window that is only
  // ordered out as visible.
  void SetHidden(bool hidden);
  void SetContentsHidden(bool hidden);
  // Whether the screen shows the window. Unseen, it still draws, as under its
  // partner, where a see-through theme would otherwise let it show.
  void SetSeen(bool seen);
  // Orders the window in just under `above`, where it draws unseen.
  void OrderBelow(WorkspaceWindow* above);
  // Asked once something past BrowserView, such as macOS's Window menu,
  // showed the window while it is hidden.
  void OnShownElsewhere();
  void OpenPartner(const std::string& id,
                   bool ahead,
                   WindowCallback found,
                   Profile* profile);
  void SaveSession();
  // Whether the session saves the window at all.
  void SetSaved(bool saved);
  // Shows the theme of the workspace the window shows now.
  void TakeTheme();
  void OnClosed(BrowserWindowInterface* window);
  void RestorePartners();
  // Shows a window of each group no window shows, as when a group's shown
  // window did not come back with the session.
  static void RevealOrphans();

  const raw_ptr<BrowserWindowInterface> window_;
  std::string workspace_;
  std::string group_;
  bool hidden_ = false;
  bool keeper_ = false;
  bool spare_ = false;
  bool opened_ahead_ = false;
  // Set while the window waits under its partner to draw.
  bool revealing_ = false;
  // Set while the window is under its partner, hidden or on its way up.
  bool under_ = false;
  // Keeps the selected page drawing while the window is under its partner,
  // which macOS counts as covering it.
  base::ScopedClosureRunner page_drawing_;
  // Counts reveals, so a late frame of an older one is left.
  int reveals_ = 0;
  base::OneShotTimer reveal_timer_;
  std::vector<base::OnceClosure> revealed_;
  // Set when the window closes for a deleted workspace, which Cmd+Shift+T
  // does not bring back.
  bool forget_ = false;
  base::CallbackListSubscription close_subscription_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::ScopedObservation<ThemeService, ThemeServiceObserver>
      theme_observation_{this};
  base::RepeatingClosureList changes_;
  base::RepeatingCallback<void(const std::string&)> slide_;
  base::RepeatingCallback<bool(BrowserWindowInterface*)> change_list_;
  ui::ScopedUnownedUserData<WorkspaceWindow> user_data_;
  base::WeakPtrFactory<WorkspaceWindow> weak_factory_{this};
};

}  // namespace uw

#endif  // UW_BROWSER_WORKSPACES_WORKSPACE_WINDOW_H_
