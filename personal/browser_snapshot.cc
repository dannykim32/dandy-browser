// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/browser_snapshot.h"

#include <algorithm>
#include <memory>
#include <unordered_set>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/time/time.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_node.h"
#include "components/bookmarks/browser/titled_url_match.h"
#include "components/query_parser/query_parser.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/page_read_scope.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_mode.h"
#include "ui/accessibility/ax_tree_update.h"

namespace personal {
namespace {
constexpr size_t kPageTextMaxBytes = 16 * 1024;
constexpr size_t kSpaceMaxTabs = 512;
constexpr size_t kSpaceMaxFolders = 256;
constexpr size_t kSpaceMaxBytes = 256 * 1024;

bool Fail(std::string message, std::string* error) {
  if (error)
    *error = std::move(message);
  return false;
}

bool FitsSpaceSnapshot(size_t current_bytes, size_t added_bytes) {
  return current_bytes <= kSpaceMaxBytes &&
         added_bytes <= kSpaceMaxBytes - current_bytes;
}

bool IsRegularSpaceBrowser(BrowserWindowInterface* browser) {
  return browser &&
         browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile() && browser->GetProfile()->IsRegularProfile() &&
         !SpaceIdentity::GetId(browser).empty();
}

void FinishPageText(std::unique_ptr<PageReadScope> scope,
                    base::WeakPtr<content::WebContents> contents,
                    std::string tab_id,
                    std::string url,
                    std::string title,
                    PageTextCallback callback,
                    ui::AXTreeUpdate& update) {
  if (!scope->unchanged() || !contents ||
      TabIdentity::ExistingId(contents.get()) != tab_id ||
      contents->GetLastCommittedURL().spec() != url) {
    std::move(callback).Run({std::nullopt, "Page changed during capture."});
    return;
  }
  if (update.nodes.empty()) {
    std::move(callback).Run({std::nullopt, "Page text is unavailable."});
    return;
  }
  SnapshotPageText page{std::move(tab_id), std::move(title), std::move(url),
                        "", false};
  for (const auto& node : update.nodes) {
    if (node.role != ax::mojom::Role::kStaticText || node.IsIgnored() ||
        node.HasState(ax::mojom::State::kInvisible))
      continue;
    const auto& name = node.GetStringAttribute(ax::mojom::StringAttribute::kName);
    if (name.empty())
      continue;
    if (!page.text.empty())
      page.text.push_back('\n');
    page.text.append(name);
    if (page.text.size() > kPageTextMaxBytes) {
      page.text.resize(
          base::TruncateUTF8ToByteSize(page.text, kPageTextMaxBytes).size());
      page.truncated = true;
      break;
    }
  }
  std::move(callback).Run({std::move(page), ""});
}
}  // namespace

bool CaptureBrowserSpaceSnapshot(BrowserWindowInterface* browser,
                                 BrowserSpaceSnapshot* result,
                                 std::string* error) {
  if (!result || !IsRegularSpaceBrowser(browser)) {
    return Fail("A regular space browser is required.", error);
  }
  const auto space_id = SpaceIdentity::GetId(browser);
  if (space_id.empty())
    return Fail("This browser has no space identity.", error);

  OrganizationModel organization;
  if (!ReadOrganization(browser->GetProfile()->GetPrefs(), space_id,
                        &organization, error))
    return false;

  BrowserSpaceSnapshot snapshot;
  const auto space = WorkspaceController::Get().SpaceForBrowser(browser);
  if (space.id != space_id)
    return Fail("The space identity changed during capture.", error);
  snapshot.space_id = space_id;
  snapshot.space_name = space.name;
  snapshot.account_name = WorkspaceController::Get().AccountName(browser);
  size_t bytes = snapshot.space_id.size() + snapshot.space_name.size() +
                 snapshot.account_name.size();
  for (const auto& node : organization.snapshot()) {
    if (node.kind == Node::Kind::kFolder) {
      const size_t added = node.id.size() + node.parent.size() +
                           node.title.size();
      if (snapshot.folders.size() == kSpaceMaxFolders ||
          !FitsSpaceSnapshot(bytes, added)) {
        return Fail("This space is too large for one model snapshot.", error);
      }
      bytes += added;
      snapshot.folders.push_back(
          {node.id, node.parent, node.title, node.collapsed});
    }
  }

  auto* strip = browser->GetTabStripModel();
  if (!strip)
    return Fail("This browser has no tab strip.", error);
  std::unordered_set<std::string> live_ids;
  for (int index = 0; index < strip->count(); ++index) {
    auto* contents = strip->GetWebContentsAt(index);
    if (!contents)
      return Fail("A tab disappeared during capture.", error);
    const auto id = TabIdentity::ExistingId(contents);
    if (id.empty())
      return Fail("A tab has no stable identity yet.", error);
    live_ids.insert(id);
    const auto* node = organization.Find(id);
    if (node && node->kind != Node::Kind::kTab)
      return Fail("A tab identity conflicts with a folder.", error);
    const auto title = node && !node->title.empty()
                           ? node->title
                           : base::UTF16ToUTF8(contents->GetTitle());
    const auto url = contents->GetLastCommittedURL().spec();
    const auto folder_id = node ? node->parent : std::string();
    const size_t added = id.size() + title.size() + url.size() +
                         folder_id.size();
    if (snapshot.tabs.size() == kSpaceMaxTabs ||
        !FitsSpaceSnapshot(bytes, added)) {
      return Fail("This space is too large for one model snapshot.", error);
    }
    bytes += added;
    snapshot.tabs.push_back({
        id, title, url, folder_id,
        strip->GetTabAtIndex(index)->IsPinned(),
        node && node->saved,
        index == strip->active_index(),
    });
  }
  for (const auto& node : organization.snapshot()) {
    if (node.kind != Node::Kind::kTab || !node.saved ||
        node.saved_url.empty() || live_ids.contains(node.id))
      continue;
    const auto& title = !node.title.empty()         ? node.title
                        : !node.saved_title.empty() ? node.saved_title
                                                    : node.saved_url;
    const size_t added = node.id.size() + title.size() + node.saved_url.size() +
                         node.parent.size();
    if (snapshot.tabs.size() == kSpaceMaxTabs ||
        !FitsSpaceSnapshot(bytes, added))
      return Fail("This space is too large for one model snapshot.", error);
    bytes += added;
    snapshot.tabs.push_back({node.id, title, node.saved_url, node.parent, false,
                             true, false, false});
  }
  *result = std::move(snapshot);
  if (error)
    error->clear();
  return true;
}

bool SearchBrowserBookmarks(BrowserWindowInterface* browser,
                            std::u16string_view query,
                            size_t max_count,
                            std::vector<SnapshotBookmark>* result,
                            std::string* error) {
  if (!result || !IsRegularSpaceBrowser(browser)) {
    return Fail("A regular space browser is required.", error);
  }
  if (query.empty() || query.size() > 256 || max_count == 0)
    return Fail("Enter a bookmark query of at most 256 characters.", error);
  auto* model = BookmarkModelFactory::GetForBrowserContext(
      browser->GetProfile());
  if (!model || !model->loaded())
    return Fail("Bookmarks are still loading.", error);
  std::vector<SnapshotBookmark> matches;
  for (const auto& match : model->GetBookmarksMatching(
           std::u16string(query), std::min(max_count, size_t{50}),
           query_parser::MatchingAlgorithm::DEFAULT)) {
    const auto* node = static_cast<const bookmarks::BookmarkNode*>(
        match.node.get());
    matches.push_back({node->uuid().AsLowercaseString(),
                       base::UTF16ToUTF8(node->GetTitle()),
                       node->url().spec()});
  }
  *result = std::move(matches);
  if (error)
    error->clear();
  return true;
}

void CaptureActivePageText(BrowserWindowInterface* browser,
                           PageTextCallback callback) {
  if (!IsRegularSpaceBrowser(browser)) {
    std::move(callback).Run({std::nullopt,
                             "A regular space browser is required."});
    return;
  }
  auto* strip = browser->GetTabStripModel();
  auto* contents = strip ? strip->GetActiveWebContents() : nullptr;
  if (!contents || !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
    std::move(callback).Run({std::nullopt,
                             "Choose an active HTTP or HTTPS page."});
    return;
  }
  const auto tab_id = TabIdentity::ExistingId(contents);
  if (tab_id.empty()) {
    std::move(callback).Run({std::nullopt,
                             "The active tab has no stable identity yet."});
    return;
  }
  const auto url = contents->GetLastCommittedURL().spec();
  contents->RequestAXTreeSnapshot(
      base::BindOnce(&FinishPageText, std::make_unique<PageReadScope>(contents),
                     contents->GetWeakPtr(), tab_id, url,
                     base::UTF16ToUTF8(contents->GetTitle()),
                     std::move(callback)),
      ui::kAXModeComplete, 2000, base::Seconds(5),
      content::WebContents::AXTreeSnapshotPolicy::kAll);
}

}  // namespace personal
