// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/saved_pages.h"

#include <algorithm>
#include <optional>
#include <unordered_map>

#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/navigator/browser_navigator.h"
#include "chrome/browser/ui/navigator/browser_navigator_params.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/organization_model.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"
#include "url/gurl.h"

namespace personal {
namespace {
int Find(BrowserWindowInterface* browser, const std::string& id) {
  auto* tabs = browser->GetTabStripModel();
  for (int i = 0; i < tabs->count(); ++i)
    if (TabIdentity::ExistingId(tabs->GetWebContentsAt(i)) == id)
      return i;
  return -1;
}
bool Reopenable(const GURL& url) {
  // Never turn arbitrary persisted script/data/custom-scheme strings into
  // executable reopen actions. Ordinary local files retain Chromium handling.
  return url.is_valid() && url.spec().size() <= 16384 && !url.has_username() &&
         !url.has_password() &&
         (url.SchemeIsHTTPOrHTTPS() || url.SchemeIsFile() ||
          url.SchemeIs("chrome") || url == GURL("about:blank"));
}
std::string SavedTitle(content::WebContents* contents) {
  auto text =
      base::UTF16ToUTF8(base::CollapseWhitespace(contents->GetTitle(), false));
  std::erase_if(text, [](unsigned char c) { return c < 32 || c == 127; });
  // A page title is presentation metadata, not a prerequisite for retaining a
  // valid original URL. Bound bytes on a UTF-8 boundary, independently of it.
  return std::string(base::TruncateUTF8ToByteSize(text, 4096));
}
BrowserWindowInterface* OtherOwner(BrowserWindowInterface* source,
                                   const std::string& id) {
  BrowserWindowInterface* found = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate != source &&
            candidate->GetProfile() == source->GetProfile() &&
            UseShell(candidate) && Find(candidate, id) >= 0)
          found = candidate;
        return !found;
      });
  return found;
}
base::WeakPtr<content::WebContents> Reveal(BrowserWindowInterface* owner,
                                           const std::string& id) {
  if (!owner->GetWindow() || NativeWindowIsBusy(owner))
    return {};
  const int index = Find(owner, id);
  if (index < 0)
    return {};
  const auto owner_alive = owner->GetWeakPtr();
  auto target =
      owner->GetTabStripModel()->GetWebContentsAt(index)->GetWeakPtr();
  WorkspaceController::Get().Select(SpaceIdentity::GetId(owner));
  if (!owner_alive || !target || !CanChangeTabLayout(owner))
    return {};
  // Showing a different window enters native callbacks. The tab can move or
  // close there, so the index accepted before presentation is no longer safe.
  const int current = Find(owner, id);
  if (current < 0 ||
      owner->GetTabStripModel()->GetWebContentsAt(current) != target.get())
    return {};
  owner->GetTabStripModel()->ActivateTabAt(current);
  if (!owner_alive || !target || !CanChangeTabLayout(owner) ||
      owner->GetTabStripModel()->GetActiveWebContents() != target.get())
    return {};
  return target;
}
}  // namespace
bool IsFailedSavedPage(content::WebContents* contents,
                       const std::string& saved_url) {
  return !saved_url.empty() &&
         contents->GetLastCommittedURL().spec() == saved_url &&
         contents->GetPrimaryMainFrame()->IsErrorDocument();
}
void CaptureSavedPages(BrowserWindowInterface* browser,
                       OrganizationModel* model) {
  std::unordered_map<std::string, content::WebContents*> live;
  auto* tabs = browser->GetTabStripModel();
  for (int i = 0; i < tabs->count(); ++i) {
    auto* contents = tabs->GetWebContentsAt(i);
    live.emplace(TabIdentity::ExistingId(contents), contents);
  }
  std::optional<std::vector<Node>> next;
  const auto& nodes = model->snapshot();
  for (size_t i = 0; i < nodes.size(); ++i) {
    const auto& node = nodes[i];
    if (!node.saved && !node.favorite)
      continue;
    const auto found = live.find(node.id);
    if (found == live.end())
      continue;
    auto* contents = found->second;
    const auto committed = contents->GetLastCommittedURL();
    // Pin the destination shown to the user, including browser-initiated
    // pending navigation. Subsequent capture may only refresh that original's
    // title after commit; it must never silently replace an existing intent.
    const auto url =
        node.saved_url.empty() ? contents->GetVisibleURL() : committed;
    if (!Reopenable(url) || IsFailedSavedPage(contents, node.saved_url) ||
        (!node.saved_url.empty() && node.saved_url != url.spec()))
      continue;
    const auto title = url == committed ? SavedTitle(contents) : std::string();
    if (node.saved_url == url.spec() && node.saved_title == title)
      continue;
    if (!next)
      next = nodes;
    (*next)[i].saved_url = url.spec();
    (*next)[i].saved_title = title;
  }
  // One validation/commit for the whole capture, even during legacy seeding.
  if (next)
    model->Restore(4, std::move(*next), nullptr);
}
bool OpenSavedPage(BrowserWindowInterface* browser,
                   const OrganizationModel& model,
                   const std::string& id,
                   SavedPageOpenMode mode) {
  const auto* node = model.Find(id);
  if (!node || (!node->saved && !node->favorite) ||
      !CanChangeTabLayout(browser))
    return false;
  const int index = Find(browser, id);
  if (index >= 0) {
    browser->GetTabStripModel()->ActivateTabAt(index);
    return true;
  }
  // The user explicitly moved this live tab. Reveal its same-profile owner,
  // keeping both its UUID and window placement rather than cloning/moving it.
  if (auto* owner = OtherOwner(browser, id))
    return mode == SavedPageOpenMode::kRevealExisting &&
           static_cast<bool>(Reveal(owner, id));
  const GURL url(node->saved_url);
  if (!Reopenable(url))
    return false;
  const bool favorite = node->favorite;
  auto contents = content::WebContents::Create(
      content::WebContents::CreateParams(browser->GetProfile()));
  // Bind before insertion so Chromium's incremental session command records
  // the durable identity. Live identity collisions are refused by TabIdentity.
  TabIdentity::Restore(contents.get(), {{kTabIdKey, id}});
  if (TabIdentity::ExistingId(contents.get()) != id)
    return false;
  NavigateParams params(browser, std::move(contents));
  params.disposition = WindowOpenDisposition::kNewForegroundTab;
  params.transition = ui::PAGE_TRANSITION_AUTO_BOOKMARK;
  params.user_gesture = true;
  Navigate(&params);
  if (!params.navigated_or_inserted_contents)
    return false;
  if (favorite) {
    const int reopened = Find(browser, id);
    if (reopened < 0)
      return false;
    browser->GetTabStripModel()->SetTabPinned(reopened, true);
  }
  params.navigated_or_inserted_contents->GetController().LoadURL(
      url, content::Referrer(), ui::PAGE_TRANSITION_AUTO_BOOKMARK,
      std::string());
  return true;
}
bool CanRunSavedPageAction(BrowserWindowInterface* browser,
                           const OrganizationModel& model,
                           const std::string& id,
                           SavedPageAction action) {
  const auto* node = model.Find(id);
  if (!node || (!node->saved && !node->favorite) ||
      !CanChangeTabLayout(browser))
    return false;
  if (action == SavedPageAction::kReset)
    return Reopenable(GURL(node->saved_url));
  const int index = Find(browser, id);
  return index >= 0 && Reopenable(browser->GetTabStripModel()
                                      ->GetWebContentsAt(index)
                                      ->GetVisibleURL());
}
bool ResetSavedPage(BrowserWindowInterface* browser,
                    const OrganizationModel& model,
                    const std::string& id) {
  if (!CanRunSavedPageAction(browser, model, id, SavedPageAction::kReset))
    return false;
  // The source model may be replaced and its window may close while a moved
  // page is presented. Copy the accepted destination before either happens.
  const GURL url(model.Find(id)->saved_url);
  const auto origin_alive = browser->GetWeakPtr();
  const int index = Find(browser, id);
  if (index < 0) {
    if (auto* owner = OtherOwner(browser, id)) {
      auto target = Reveal(owner, id);
      if (!origin_alive || !target)
        return false;
      target->GetController().LoadURL(url, content::Referrer(),
                                      ui::PAGE_TRANSITION_AUTO_BOOKMARK,
                                      std::string());
      return true;
    }
    return OpenSavedPage(browser, model, id);
  }
  browser->GetTabStripModel()->GetWebContentsAt(index)->GetController().LoadURL(
      url, content::Referrer(), ui::PAGE_TRANSITION_AUTO_BOOKMARK,
      std::string());
  return true;
}
bool ReplaceSavedPage(BrowserWindowInterface* browser,
                      OrganizationModel* model,
                      const std::string& id) {
  if (!CanRunSavedPageAction(browser, *model, id, SavedPageAction::kReplace))
    return false;
  const int index = Find(browser, id);
  auto* contents = browser->GetTabStripModel()->GetWebContentsAt(index);
  const auto url = contents->GetVisibleURL();
  return model->SetSavedPage(id, url.spec(),
                             url == contents->GetLastCommittedURL()
                                 ? SavedTitle(contents)
                                 : std::string(),
                             nullptr);
}
}  // namespace personal
