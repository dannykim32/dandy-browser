// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/identity.h"

#include <set>

#include "base/no_destructor.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "components/prefs/pref_service.h"

namespace personal {
namespace {
// Deliberately outside the UUID namespace. Empty input still means startup.
constexpr char kStandaloneWindow[] = "standalone-window-v1";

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
  id_ = NewId(LiveSpaceIds());
  SetRestoredId(restored.empty() ? browser->GetProfile()->GetPrefs()->GetString(
                                       "personal.last_active_space")
                                 : restored);
}
SpaceIdentity::~SpaceIdentity() {
  LiveSpaceIds().erase(id_);
}
void SpaceIdentity::SetRestoredId(const std::string& id) {
  if (!id_.empty())
    RestoreId(LiveSpaceIds(), id_, id);
}
std::string SpaceIdentity::GetId(BrowserWindowInterface* browser) {
  auto* identity = Get(browser->GetUnownedUserDataHost());
  return identity ? identity->id() : std::string();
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
  return IsStandalone(browser) ? kStandaloneWindow : GetId(browser);
}
void SpaceIdentity::Restore(BrowserWindowInterface* browser,
                            const std::map<std::string, std::string>& data) {
  auto* identity = Get(browser->GetUnownedUserDataHost());
  if (auto it = data.find(kSpaceIdKey); identity && it != data.end())
    identity->SetRestoredId(it->second);
}
}  // namespace personal
