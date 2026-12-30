// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/tab_organization/page_copy.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/functional/callback.h"
#include "base/task/bind_post_task.h"
#include "base/time/time.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/viz/common/frame_sinks/copy_output_result.h"
#include "content/public/browser/favicon_status.h"
#include "content/public/browser/invalidate_type.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/render_widget_host_view.h"
#include "content/public/browser/restore_type.h"
#include "content/public/browser/visibility.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/referrer.h"
#include "services/network/public/cpp/shared_url_loader_factory.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/base/page_transition_types.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/size.h"
#include "ui/gfx/image/image.h"
#include "ui/gfx/image/image_skia.h"
#include "url/gurl.h"

namespace uw {

std::unique_ptr<content::WebContents> CopyHistory(content::WebContents* page,
                                                  bool needs_reload) {
  content::WebContents::CreateParams params(page->GetBrowserContext());
  params.initially_hidden = true;
  params.desired_renderer_state =
      content::WebContents::CreateParams::kNoRendererProcess;
  std::unique_ptr<content::WebContents> copy =
      content::WebContents::Create(params);
  copy->GetController().CopyStateFrom(&page->GetController(), needs_reload);
  return copy;
}

std::unique_ptr<content::WebContents> PageAt(content::BrowserContext* context,
                                             const GURL& url,
                                             const std::u16string& title) {
  content::WebContents::CreateParams params(context);
  params.initially_hidden = true;
  params.desired_renderer_state =
      content::WebContents::CreateParams::kNoRendererProcess;
  std::unique_ptr<content::WebContents> page =
      content::WebContents::Create(params);
  std::vector<std::unique_ptr<content::NavigationEntry>> entries;
  entries.push_back(content::NavigationController::CreateNavigationEntry(
      url, content::Referrer(), /*initiator_origin=*/std::nullopt,
      /*initiator_base_url=*/std::nullopt, ui::PAGE_TRANSITION_RELOAD,
      /*is_renderer_initiated=*/false, /*extra_headers=*/std::string(), context,
      /*blob_url_loader_factory=*/nullptr));
  entries.back()->SetTitle(title);
  page->GetController().Restore(0, content::RestoreType::kRestored, &entries);
  return page;
}

std::unique_ptr<content::WebContents> SwapPage(
    TabStripModel* tabs,
    content::WebContents* old,
    std::unique_ptr<content::WebContents> page) {
  content::WebContents* shown = page.get();
  if (shown->WasDiscarded()) {
    shown->GetController().SetNeedsReload();
  }
  std::unique_ptr<content::WebContents> replaced =
      tabs->DiscardWebContents(old, std::move(page));
  shown->NotifyNavigationStateChanged(content::INVALIDATE_TYPE_TAB);
  return replaced;
}

void SelectWithPage(TabStripModel* tabs, tabs::TabInterface* tab) {
  const int index = tabs->GetIndexOfTab(tab);
  if (tab != tabs->GetActiveTab()) {
    tabs->ActivateTabAt(index);
  }
  // Selected again, the tab brings its page.
  if (!tabs->HoldsPage(tab)) {
    tabs->ActivateTabAt(index);
  }
}

bool SameHistory(content::WebContents* a, content::WebContents* b) {
  content::NavigationController& one = a->GetController();
  content::NavigationController& two = b->GetController();
  if (one.GetEntryCount() != two.GetEntryCount() ||
      one.GetLastCommittedEntryIndex() != two.GetLastCommittedEntryIndex()) {
    return false;
  }
  content::NavigationEntry* first = one.GetLastCommittedEntry();
  content::NavigationEntry* second = two.GetLastCommittedEntry();
  if (!first || !second) {
    return first == second;
  }
  const content::FaviconStatus& icon = first->GetFavicon();
  const content::FaviconStatus& other = second->GetFavicon();
  return first->GetURL() == second->GetURL() &&
         first->GetTitle() == second->GetTitle() && icon.valid == other.valid &&
         icon.image.AsImageSkia().BackedBySameObjectAs(
             other.image.AsImageSkia());
}

void TakePicture(content::WebContents* page,
                 base::OnceCallback<void(gfx::ImageSkia)> taken) {
  content::RenderWidgetHostView* view = page->GetRenderWidgetHostView();
  if (!view || !view->IsSurfaceAvailableForCopy() ||
      page->GetVisibility() != content::Visibility::VISIBLE) {
    return;
  }
  view->CopyFromSurface(
      gfx::Rect(), gfx::Size(), base::TimeDelta(),
      base::BindPostTaskToCurrentDefault(base::BindOnce(
          [](base::OnceCallback<void(gfx::ImageSkia)> taken, float scale,
             const content::CopyFromSurfaceResult& result) {
            if (result.has_value() && !result->bitmap.drawsNothing()) {
              std::move(taken).Run(
                  gfx::ImageSkia::CreateFromBitmap(result->bitmap, scale));
            }
          },
          std::move(taken), view->GetDeviceScaleFactor())));
}

}  // namespace uw
