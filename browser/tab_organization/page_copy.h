// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_PAGE_COPY_H_
#define UW_BROWSER_TAB_ORGANIZATION_PAGE_COPY_H_

#include <memory>
#include <string>

#include "base/functional/callback_forward.h"

class GURL;
class TabStripModel;

namespace content {
class BrowserContext;
class WebContents;
}  // namespace content

namespace gfx {
class ImageSkia;
}

namespace tabs {
class TabInterface;
}

namespace uw {

// A page with `page`'s history and no renderer. With `needs_reload`, it loads
// that history once it shows. A pin's placeholder and a shared tab's copy in
// another window are both one.
std::unique_ptr<content::WebContents> CopyHistory(content::WebContents* page,
                                                  bool needs_reload);

// A page at `url` in `context`, with `title` and no renderer. It loads once
// it shows, as a restored tab does.
std::unique_ptr<content::WebContents> PageAt(content::BrowserContext* context,
                                             const GURL& url,
                                             const std::u16string& title);

// Puts `page` in the tab of `old` and returns `old`. The tab's row shows
// `page`'s title and icon at once: Chromium reads them only as a page changes
// them, which a copy never does.
std::unique_ptr<content::WebContents> SwapPage(
    TabStripModel* tabs,
    content::WebContents* old,
    std::unique_ptr<content::WebContents> page);

// Selects `tab` in the window of `tabs`, and brings its page there from the
// window that has it.
void SelectWithPage(TabStripModel* tabs, tabs::TabInterface* tab);

// Whether `a` and `b` show the same history, title, and icon.
bool SameHistory(content::WebContents* a, content::WebContents* b);

// Gives `taken` a picture of `page` as it looks now, for the hazed view other
// windows show once it leaves. Nothing comes when `page` is not on screen.
void TakePicture(content::WebContents* page,
                 base::OnceCallback<void(gfx::ImageSkia)> taken);

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_PAGE_COPY_H_
