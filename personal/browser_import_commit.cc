// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/uuid.h"
#include "chrome/browser/bookmarks/bookmark_model_factory.h"
#include "chrome/browser/history/history_service_factory.h"
#include "chrome/browser/profiles/keep_alive/profile_keep_alive_types.h"
#include "chrome/browser/profiles/keep_alive/scoped_profile_keep_alive.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/profiles/profile_avatar_icon_util.h"
#include "chrome/browser/profiles/profile_manager.h"
#include "components/bookmarks/browser/bookmark_model.h"
#include "components/bookmarks/browser/bookmark_model_load_waiter.h"
#include "components/history/core/browser/history_service.h"
#include "components/prefs/pref_service.h"
#include "personal/browser_import.h"
#include "personal/github_folder.h"
#include "personal/workspace.h"

namespace personal::migration {
namespace {
using Done = base::OnceCallback<void(std::string)>;
void AddBookmarks(bookmarks::BookmarkModel* model,
                  const bookmarks::BookmarkNode* parent,
                  const std::vector<Bookmark>& items) {
  for (const auto& item : items) {
    auto title = base::UTF8ToUTF16(item.title);
    size_t index = parent->children().size();
    if (item.url.is_empty()) {
      AddBookmarks(model, model->AddFolder(parent, index, title),
                   item.children);
    } else {
      model->AddURL(parent, index, title, item.url);
    }
  }
}

void Populate(Plan plan,
              Done done,
              base::WeakPtr<Profile> profile,
              std::unique_ptr<ScopedProfileKeepAlive> keep_alive) {
  if (!profile || profile->ShutdownStarted()) {
    std::move(done).Run({});
    return;
  }
  auto* prefs = profile->GetPrefs();
  auto* model = BookmarkModelFactory::GetForBrowserContext(profile.get());
  auto* history_service =
      plan.history.empty()
          ? nullptr
          : HistoryServiceFactory::GetForProfile(
                profile.get(), ServiceAccessType::EXPLICIT_ACCESS);
  if (!model || !model->loaded() ||
      (!plan.history.empty() && !history_service) ||
      !prefs->GetDict(kOrganizationPref).empty()) {
    std::move(done).Run({});
    return;
  }
  std::vector<Space> spaces;
  for (const auto& entry : plan.spaces) {
    std::string id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    OrganizationModel check;
    if (!WriteOrganization(prefs, id, entry.model) ||
        !ReadOrganization(prefs, id, &check, nullptr) ||
        check.snapshot() != entry.model.snapshot()) {
      std::move(done).Run({});
      return;
    }
    spaces.push_back({id, entry.name,
                      profile->GetPath().BaseName().AsUTF8Unsafe(), entry.theme,
                      ""});
  }
  for (const auto [key, value] : plan.settings) {
    auto* pref = prefs->FindPreference(key);
    if (pref && pref->IsUserModifiable() && pref->GetType() == value.type())
      prefs->Set(key, value);
  }
  if (!plan.bookmarks.empty()) {
    model->BeginExtensiveChanges();
    auto* bar = model->bookmark_bar_node();
    auto* folder = model->AddFolder(bar, bar->children().size(),
                                    base::UTF8ToUTF16(plan.name));
    AddBookmarks(model, folder, plan.bookmarks);
    model->EndExtensiveChanges();
  }
  if (history_service)
    history_service->AddPagesWithDetails(plan.history,
                                         history::SOURCE_OS_MIGRATION_IMPORTED);
  prefs->CommitPendingWrite();
  bool published =
      WorkspaceController::Get().PublishImportedSpaces(profile.get(), spaces);
  if (published && !plan.icons.empty())
    ImportSiteIcons(profile.get(), std::move(plan.icons));
  // No provider is started while preparing a plan or on failed publication.
  if (published && plan.enable_live_github) {
    if (auto* folder = GitHubFolder::ForProfile(profile.get())) {
      for (size_t i = 0; i < spaces.size(); ++i) {
        if (plan.spaces[i].had_github_folder) {
          folder->SetEnabled(spaces[i].id, true);
        }
      }
    }
  }
  std::move(done).Run(published ? spaces.front().id : std::string());
}

void Created(Plan plan, Done done, Profile* profile) {
  if (!profile || !profile->IsRegularProfile() || profile->ShutdownStarted()) {
    std::move(done).Run({});
    return;
  }
  auto* model = BookmarkModelFactory::GetForBrowserContext(profile);
  if (!model) {
    std::move(done).Run({});
    return;
  }
  auto hold = ScopedProfileKeepAlive::TryAcquire(
      profile, ProfileKeepAliveOrigin::kWaitingForBookmarksImportOnFirstRun);
  if (!hold) {
    std::move(done).Run({});
    return;
  }
  bookmarks::ScheduleCallbackOnBookmarkModelLoad(
      *model, base::BindOnce(&Populate, std::move(plan), std::move(done),
                             profile->GetWeakPtr(), std::move(hold)));
}
}  // namespace

void Commit(Plan plan, Done done) {
  if (!plan.error.empty() || plan.spaces.empty() ||
      !IsValidSpaceName(plan.name)) {
    std::move(done).Run({});
    return;
  }
  auto label = base::UTF8ToUTF16(plan.name);
  ProfileManager::CreateMultiProfileAsync(
      label, profiles::GetPlaceholderAvatarIndex(),
      /*is_hidden=*/false,
      base::BindOnce(&Created, std::move(plan), std::move(done)));
}
}  // namespace personal::migration
