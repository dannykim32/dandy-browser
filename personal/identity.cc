// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/identity.h"

#include <algorithm>
#include <set>

#include "base/no_destructor.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_service.h"
#include "components/sessions/core/session_types.h"

namespace personal {
namespace {
// Deliberately outside the UUID namespace. Empty input still means startup.
constexpr char kStandaloneWindow[] = "standalone-window-v1";

constexpr std::string_view kMirrorPrefix = "mirror-window-v1:";

// A second reservation is allowed only for an explicit same-profile view.
// Either window can close first. The final owner releases the primary ID.
std::set<std::string>& PairedSpaces() {
  static base::NoDestructor<std::set<std::string>> ids;
  return *ids;
}

std::set<std::string>& LiveTabIds() {
  static base::NoDestructor<std::set<std::string>> ids;
  return *ids;
}
std::set<std::string>& LiveSpaceIds() {
  static base::NoDestructor<std::set<std::string>> ids;
  return *ids;
}
std::string NewId(std::set<std::string>& live) {
  std::string id;
  do {
    id = base::Uuid::GenerateRandomV4().AsLowercaseString();
  } while (!live.insert(id).second);
  return id;
}
void RestoreId(std::set<std::string>& live,
               std::string& current,
               const std::string& restored) {
  if (restored == current)
    return;
  if (!base::Uuid::ParseLowercase(restored).is_valid() ||
      live.contains(restored))
    return;  // A collision must never merge two live tabs or windows.
  live.erase(current);
  current = restored;
  live.insert(current);
}

bool SameSelectedPage(const sessions::SessionTab& a,
                      const sessions::SessionTab& b) {
  auto x = a.extra_data.find(kTabIdKey);
  auto y = b.extra_data.find(kTabIdKey);
  if (x == a.extra_data.end() || y == b.extra_data.end() ||
      x->second != y->second ||
      !base::Uuid::ParseLowercase(x->second).is_valid() || a.group || b.group ||
      a.split_id || b.split_id || a.navigations.empty() ||
      b.navigations.empty()) {
    return false;
  }
  const auto& url =
      a.navigations[a.normalized_navigation_index()].virtual_url();
  return url.is_valid() &&
         url == b.navigations[b.normalized_navigation_index()].virtual_url();
}
}  // namespace

WEB_CONTENTS_USER_DATA_KEY_IMPL(TabIdentity);
TabIdentity::TabIdentity(content::WebContents* contents)
    : content::WebContentsUserData<TabIdentity>(*contents),
      content::WebContentsObserver(contents),
      id_(NewId(LiveTabIds())) {}
TabIdentity::~TabIdentity() {
  LiveTabIds().erase(id_);
}
std::string TabIdentity::GetId(content::WebContents* contents) {
  return GetOrCreateForWebContents(contents)->id();
}
std::string TabIdentity::ExistingId(content::WebContents* contents) {
  auto* identity = FromWebContents(contents);
  return identity ? identity->id() : std::string();
}
void TabIdentity::Share(content::WebContents* original,
                        content::WebContents* copy) {
  GetOrCreateForWebContents(copy)->shared_id_ = GetId(original);
}
void TabIdentity::Unshare(content::WebContents* original,
                          content::WebContents* copy,
                          bool keep_copy) {
  auto* view = FromWebContents(copy);
  if (!view || view->shared_id_.empty()) {
    return;
  }
  if (keep_copy) {
    auto* old = original ? FromWebContents(original) : nullptr;
    if (old && old->id_ == view->shared_id_) {
      std::swap(old->id_, view->id_);
    } else {
      RestoreId(LiveTabIds(), view->id_, view->shared_id_);
    }
  }
  view->shared_id_.clear();
}
void TabIdentity::SetRestoredId(const std::string& id) {
  RestoreId(LiveTabIds(), id_, id);
}
void TabIdentity::Restore(content::WebContents* contents,
                          const std::map<std::string, std::string>& data) {
  auto* identity = GetOrCreateForWebContents(contents);
  if (auto it = data.find(kTabIdKey); it != data.end())
    identity->SetRestoredId(it->second);
}
void TabIdentity::AboutToBeDiscarded(content::WebContents* replacement) {
  if (replacement == web_contents())
    return;  // In-place discard retains the same tab and its reservation.
  // Transfer the reservation before the old WebContents is destroyed.
  auto* next = GetOrCreateForWebContents(replacement);
  LiveTabIds().erase(next->id_);
  next->id_ = id_;
  id_.clear();
}

DEFINE_USER_DATA(SpaceIdentity);
SpaceIdentity::SpaceIdentity(BrowserWindowInterface* browser,
                             const std::string& restored)
    : scoped_data_(browser->GetUnownedUserDataHost(), *this) {
  if (restored == kStandaloneWindow)
    return;
  if (restored.starts_with(kMirrorPrefix)) {
    const auto id = restored.substr(kMirrorPrefix.size());
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* owner) {
          if (owner != browser &&
              owner->GetProfile() == browser->GetProfile() &&
              owner->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
              browser->GetProfile()->IsRegularProfile() &&
              !owner->IsDeleteScheduled() && LiveSpaceIds().contains(id) &&
              GetId(owner) == id && PairedSpaces().insert(id).second) {
            id_ = id;
            mirror_ = true;
            return false;
          }
          return true;
        });
    return;
  }
  id_ = NewId(LiveSpaceIds());
  SetRestoredId(restored.empty() ? browser->GetProfile()->GetPrefs()->GetString(
                                       "personal.last_active_space")
                                 : restored);
}
SpaceIdentity::~SpaceIdentity() {
  if (!PairedSpaces().erase(id_)) {
    LiveSpaceIds().erase(id_);
  }
}
void SpaceIdentity::SetRestoredId(const std::string& id) {
  if (!id_.empty() && !PairedSpaces().contains(id_)) {
    RestoreId(LiveSpaceIds(), id_, id);
  }
}
std::string SpaceIdentity::GetId(BrowserWindowInterface* browser) {
  auto* identity = Get(browser->GetUnownedUserDataHost());
  return identity ? identity->id() : std::string();
}
std::string SpaceIdentity::MirrorToken(BrowserWindowInterface* source) {
  return std::string(kMirrorPrefix) + GetId(source);
}

void MergeMirroredSessionWindows(
    std::vector<std::unique_ptr<sessions::SessionWindow>>& windows,
    SessionID& active) {
  using Window = sessions::SessionWindow;
  std::map<std::string, Window*> owners;
  for (const auto& window : windows) {
    auto it = window->extra_data.find(kSpaceIdKey);
    if (window->type == Window::TYPE_NORMAL && it != window->extra_data.end() &&
        base::Uuid::ParseLowercase(it->second).is_valid()) {
      owners.emplace(it->second, window.get());
    }
  }
  for (auto& window : windows) {
    auto it = window->extra_data.find(kSpaceIdKey);
    if (window->type != Window::TYPE_NORMAL || it == window->extra_data.end() ||
        !it->second.starts_with(kMirrorPrefix)) {
      continue;
    }
    auto id = it->second.substr(kMirrorPrefix.size());
    if (!base::Uuid::ParseLowercase(id).is_valid()) {
      it->second = kStandaloneWindow;
      continue;
    }
    // A closed original or an interrupted session may leave only the view.
    auto [entry, first] = owners.emplace(id, window.get());
    if (first) {
      it->second = id;
      continue;
    }
    Window* dest = entry->second;
    const bool focused = active == window->window_id;
    if (focused) {
      active = dest->window_id;
    }
    // The two selected views may be a single logical tab at shutdown.
    // Never coalesce two independent tabs just because their URLs match.
    for (size_t i = 0; i < window->tabs.size(); ++i) {
      auto& tab = window->tabs[i];
      if (static_cast<int>(i) == window->selected_tab_index) {
        if (dest->selected_tab_index >= 0 &&
            static_cast<size_t>(dest->selected_tab_index) < dest->tabs.size()) {
          auto& other = dest->tabs[dest->selected_tab_index];
          if (SameSelectedPage(*tab, *other)) {
            if (focused) {
              tab->window_id = dest->window_id;
              tab->tab_visual_index = dest->selected_tab_index;
              other = std::move(tab);
            }
            continue;
          }
        }
        if (focused) {
          dest->selected_tab_index = static_cast<int>(dest->tabs.size());
        }
      }
      tab->window_id = dest->window_id;
      tab->tab_visual_index = static_cast<int>(dest->tabs.size());
      dest->tabs.push_back(std::move(tab));
    }
    for (auto& group : window->tab_groups) {
      dest->tab_groups.push_back(std::move(group));
    }
    for (auto& split : window->split_tabs) {
      dest->split_tabs.push_back(std::move(split));
    }
    window.reset();
  }
  std::erase(windows, nullptr);
}

std::string SpaceIdentity::ForNewWindow(Profile* profile) {
  if (!profile->IsRegularProfile())
    return {};
  // The first window must still bootstrap the profile's Space. New Space,
  // tab tear-out and restored windows have separate creation paths.
  bool has_space = false;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        has_space = candidate->GetProfile() == profile &&
                    !candidate->IsDeleteScheduled() && !GetId(candidate).empty();
        return !has_space;
      });
  return has_space ? kStandaloneWindow : std::string();
}
bool SpaceIdentity::IsStandalone(BrowserWindowInterface* browser) {
  auto* identity = Get(browser->GetUnownedUserDataHost());
  return identity && identity->id().empty();
}
std::string SpaceIdentity::SessionValue(BrowserWindowInterface* browser) {
  auto* identity = Get(browser->GetUnownedUserDataHost());
  if (identity && identity->mirror_) {
    return MirrorToken(browser);
  }
  return IsStandalone(browser) ? kStandaloneWindow : GetId(browser);
}
void SpaceIdentity::Restore(BrowserWindowInterface* browser,
                            const std::map<std::string, std::string>& data) {
  auto* identity = Get(browser->GetUnownedUserDataHost());
  if (auto it = data.find(kSpaceIdKey); identity && it != data.end())
    identity->SetRestoredId(it->second);
}
}  // namespace personal
