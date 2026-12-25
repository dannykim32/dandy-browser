// SPDX-License-Identifier: MPL-2.0
#include "personal/tab_finder.h"

#include <algorithm>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "base/i18n/case_conversion.h"
#include "base/strings/string_split.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "url/gurl.h"

namespace personal {
namespace {
std::u16string DisplayAddress(const GURL& url) {
  // Never put URL credentials, queries, fragments or opaque data URLs into
  // finder tooltips or the matching index. Activation uses identity only.
  if (!url.is_valid() || !url.has_host()) {
    return base::UTF8ToUTF16(url.scheme());
  }
  GURL::Replacements omit;
  omit.ClearUsername();
  omit.ClearPassword();
  omit.ClearQuery();
  omit.ClearRef();
  return base::UTF8ToUTF16(url.ReplaceComponents(omit).spec().substr(0, 2048));
}

std::u16string Location(const OrganizationModel& model,
                        const Node* node,
                        bool favorite) {
  if (favorite) {
    return u"Favorites";
  }
  if (!node || node->parent.empty()) {
    return node && node->saved ? u"Pinned" : u"Temporary";
  }
  std::vector<std::u16string> parts;
  // Bound repeated path data in large, deeply nested imports. Keep the
  // closest folder names when a path is exceptionally long.
  size_t remaining = 1024;
  for (auto* folder = model.Find(node->parent); folder;
       folder = model.Find(folder->parent)) {
    auto name = base::TruncateUTF8ToByteSize(folder->title, remaining);
    if (!name.empty()) {
      parts.push_back(base::UTF8ToUTF16(name));
    }
    remaining -= name.size();
    if (name.size() < folder->title.size() ||
        (!remaining && !folder->parent.empty())) {
      parts.emplace_back(u"…");
      break;
    }
  }
  std::ranges::reverse(parts);
  return base::JoinString(parts, u" › ");
}

int Score(const FinderPage& page,
          std::u16string_view phrase,
          const std::vector<std::u16string_view>& terms) {
  const auto title = page.search_title.find(phrase);
  if (title != std::u16string::npos) {
    return title == 0 ? 0 : 1;
  }
  const auto address = page.search_address.find(phrase);
  if (address != std::u16string::npos) {
    return address == 0 ? 2 : 3;
  }
  if (page.search_location.contains(phrase)) {
    return 4;
  }
  if (terms.size() < 2) {
    return -1;
  }
  bool title_only = true;
  for (auto word : terms) {
    if (page.search_title.contains(word)) {
      continue;
    }
    if (!page.search_address.contains(word) &&
        !page.search_location.contains(word)) {
      return -1;
    }
    title_only = false;
  }
  return title_only ? 5 : 6;
}
}  // namespace

std::vector<FinderPage> CollectFinderPages(
    BrowserWindowInterface* browser,
    const std::vector<std::string>& recent_ids,
    const FinderLabel& label) {
  std::vector<FinderPage> pages;
  const auto space = SpaceIdentity::GetId(browser);
  if (space.empty() || !browser->GetProfile()->IsRegularProfile() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL) {
    return pages;
  }
  OrganizationModel model;
  if (!ReadOrganization(browser->GetProfile()->GetPrefs(), space, &model,
                        nullptr)) {
    return pages;
  }

  auto add = [&](const std::string& id, const Node* node,
                 content::WebContents* live, bool favorite) {
    const GURL url = live ? live->GetLastCommittedURL() : GURL(node->saved_url);
    auto address = DisplayAddress(url);
    auto original =
        live ? live->GetTitle() : base::UTF8ToUTF16(node->saved_title);
    std::u16string title;
    if (node && !node->title.empty()) {
      title = base::UTF8ToUTF16(node->title);
    } else if (live && label) {
      title = label.Run(live);
    }
    if (title.empty()) {
      title = original;
    }
    if (title.empty()) {
      title = address.empty() ? u"Untitled tab" : address;
    }
    auto searchable = base::i18n::ToLower(title);
    if (title != original && !original.empty()) {
      searchable += u"\n" + base::i18n::ToLower(original);
    }
    auto location = Location(model, node, favorite);
    pages.push_back(
        {id, title, address,
         base::UTF8ToUTF16(url.has_host() ? url.host() : url.scheme()),
         location, live != nullptr,
         live ? CommittedSiteIcon(live) : ui::ImageModel(),
         live ? live->GetWeakPtr() : base::WeakPtr<content::WebContents>(),
         std::move(searchable), base::i18n::ToLower(address),
         base::i18n::ToLower(location)});
  };
  std::unordered_set<std::string> live_ids;
  for (auto* owner :
       {browser, WorkspaceController::Get().MirrorPeer(browser)}) {
    if (!owner) {
      continue;
    }
    auto* tabs = owner->GetTabStripModel();
    for (int i = 0; i < tabs->count(); ++i) {
      auto* live = tabs->GetWebContentsAt(i);
      auto id = TabIdentity::ExistingId(live);
      if (id.empty()) {
        continue;
      }
      const auto* node = model.Find(id);
      if (owner != browser && live_ids.contains(id) &&
          WorkspaceController::Get().SharesPage(live)) {
        continue;
      }
      if (!live_ids.insert(id).second ||
          (node && node->kind != Node::Kind::kTab)) {
        return {};
      }
      if (owner != browser || i != tabs->active_index()) {
        add(id, node, live, tabs->IsTabPinned(i));
      }
    }
  }
  // Sort only live tabs. Closed pins stay in folder order even if they used
  // to be recent, and large imports don't pay for a sort on every opening.
  if (!recent_ids.empty()) {
    std::unordered_map<std::string, size_t> ranks;
    for (size_t i = 0; i < recent_ids.size(); ++i) {
      ranks.try_emplace(recent_ids[i], i);
    }
    const auto rank = [&](const FinderPage& page) {
      const auto it = ranks.find(page.id);
      return it == ranks.end() ? recent_ids.size() : it->second;
    };
    std::stable_sort(
        pages.begin(), pages.end(),
        [&](const auto& a, const auto& b) { return rank(a) < rank(b); });
  }
  for (const auto& node : model.snapshot()) {
    if (node.kind == Node::Kind::kTab && node.saved &&
        !node.saved_url.empty() && !live_ids.contains(node.id)) {
      add(node.id, &node, nullptr, false);
    }
  }
  return pages;
}

std::vector<size_t> FindPages(const std::vector<FinderPage>& pages,
                              std::u16string_view query,
                              bool recent_only,
                              size_t limit) {
  if (!limit || query.size() > 256) {
    return {};
  }
  const auto phrase = base::i18n::ToLower(query);
  const auto terms =
      base::SplitStringPiece(phrase, base::kWhitespaceUTF16,
                             base::TRIM_WHITESPACE, base::SPLIT_WANT_NONEMPTY);
  std::array<std::vector<size_t>, 7> groups;
  for (size_t i = 0; i < pages.size(); ++i) {
    if (recent_only && !pages[i].open) {
      break;
    }
    int tier = phrase.empty() ? 0 : Score(pages[i], phrase, terms);
    if (tier >= 0 && groups[tier].size() < limit) {
      groups[tier].push_back(i);
    }
    if (groups[0].size() == limit) {
      break;
    }
  }
  std::vector<size_t> matches;
  for (auto& group : groups) {
    for (auto index : group) {
      matches.push_back(index);
      if (matches.size() == limit) {
        return matches;
      }
    }
  }
  return matches;
}
}  // namespace personal
