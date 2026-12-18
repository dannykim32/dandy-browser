// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/temporary_tab_clear.h"

#include <algorithm>
#include <utility>

#include "base/time/time.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/tab_restore_service_factory.h"
#include "chrome/browser/ui/browser_live_tab_context.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/sessions/core/tab_restore_service.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/organization_model.h"
#include "ui/base/page_transition_types.h"
#include "ui/base/window_open_disposition.h"
#include "url/gurl.h"

namespace personal {
namespace {
bool IsNewTabURL(const GURL& url) {
  return url.SchemeIs("chrome") &&
         (url.host() == "newtab" || url.host() == "new-tab-page");
}

bool IsBlankNewTab(const GURL& url) {
  return url.is_empty() || IsNewTabURL(url);
}

bool IsUnrestorableNewTab(content::WebContents* contents) {
  auto& controller = contents->GetController();
  const auto* pending = controller.GetPendingEntry();
  const auto& committed = contents->GetLastCommittedURL();
  return (IsNewTabURL(committed) ||
          (committed.is_empty() && controller.IsInitialBlankNavigation())) &&
         IsNewTabURL(contents->GetVisibleURL()) &&
         (!pending || (IsNewTabURL(pending->GetURL()) &&
                       IsNewTabURL(pending->GetVirtualURL())));
}
// Native Recently Closed serializes committed entries, then filters a lone
// New Tab entry. A pending destination does not make that entry restorable yet.
// Detect this before recording an earlier candidate: recording at the native
// 25-entry cap would otherwise evict old history even if Clear then refuses.
bool PendingDestinationWithoutHistory(content::WebContents* contents) {
  auto& controller = contents->GetController();
  if (!controller.GetPendingEntry() || IsUnrestorableNewTab(contents))
    return false;
  if (controller.IsInitialBlankNavigation() || controller.GetEntryCount() == 0)
    return true;
  if (controller.GetEntryCount() != 1)
    return false;
  const auto* entry = controller.GetEntryAtIndex(0);
  return entry && IsNewTabURL(entry->GetVirtualURL());
}
}  // namespace

TemporaryTabClear::TemporaryTabClear(BrowserWindowInterface* browser,
                                     base::RepeatingClosure on_changed)
    : browser_(browser), on_changed_(std::move(on_changed)) {}

TemporaryTabClear::~TemporaryTabClear() = default;

std::string TemporaryTabClear::Clear(const OrganizationModel& organization) {
  if (can_undo()) {
    return "Undo the previous clear first.";
  }
  auto* tabs = browser_->GetTabStripModel();
  auto* context = BrowserLiveTabContext::From(browser_);
  auto* history =
      TabRestoreServiceFactory::GetForProfile(browser_->GetProfile());
  if (!context || !history) {
    return "Tab restore is unavailable in this profile.";
  }

  // The view may not have reconciled a fresh duplicate or incoming tab yet.
  // Use normal adoption defaults in a local snapshot, without writing intent.
  OrganizationModel current = organization;
  std::vector<ClearedTab> candidates;
  bool kept_layout = false;
  bool kept_page = false;
  for (int index = 0; index < tabs->count(); ++index) {
    auto* contents = tabs->GetWebContentsAt(index);
    const auto id = TabIdentity::GetId(contents);
    std::string error;
    if (!current.AdoptTab(id, &error))
      return error;
    const auto* node = current.Find(id);
    if (!node->parent.empty() || node->saved ||
        tabs->GetTabAtIndex(index)->IsPinned()) {
      continue;
    }
    if (tabs->GetSplitForTab(index) || tabs->GetTabGroupForTab(index)) {
      kept_layout = true;
      continue;
    }
    // Even a pagehide listener can require the normal close path. Never
    // detach those pages, but let the user clear other recoverable tabs.
    if (contents->NeedToFireBeforeUnloadOrUnloadEvents()) {
      kept_page = true;
      continue;
    }
    if (PendingDestinationWithoutHistory(contents))
      return "One temporary tab could not be saved for recovery.";
    candidates.push_back({index, id, std::nullopt, nullptr});
  }
  const std::string kept =
      kept_page && kept_layout
          ? "Kept splits, groups and pages that need individual closing."
      : kept_page   ? "Some pages need to be closed individually."
      : kept_layout ? "Split and grouped tabs stay open."
                    : "";
  if (candidates.empty()) {
    return kept.empty() ? "No temporary tabs to clear." : kept;
  }
  // Chromium retains 25 recently closed entries. Bound this batch below
  // that cap so all of its restorable tabs survive until Undo expires.
  if (candidates.size() > 20) {
    return "Clear up to 20 temporary tabs at a time.";
  }

  auto rollback_history = [&] {
    for (const auto& candidate : candidates) {
      if (candidate.history_id) {
        history->RemoveEntryById(*candidate.history_id);
      }
    }
  };
  for (auto& candidate : candidates) {
    candidate.history_id = history->CreateHistoricalTab(
        context->GetLiveTabAt(candidate.index), candidate.index);
    if (candidate.history_id) {
      continue;
    }
    // A fresh New Tab has no restorable page state. It remains available to
    // exact in-memory Undo while the batch is held, even before its first
    // commit. Never exempt an ordinary pending destination from recovery.
    if (IsUnrestorableNewTab(tabs->GetWebContentsAt(candidate.index))) {
      continue;
    }
    rollback_history();
    return "One temporary tab could not be saved for recovery.";
  }

  active_id_ = tabs->GetActiveWebContents()
                   ? TabIdentity::GetId(tabs->GetActiveWebContents())
                   : "";
  if (candidates.size() == static_cast<size_t>(tabs->count())) {
    const int before = tabs->count();
    content::OpenURLParams params(GURL("chrome://newtab/"), content::Referrer(),
                                  WindowOpenDisposition::kNewForegroundTab,
                                  ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
    browser_->OpenURL(params, {});
    if (tabs->count() != before + 1) {
      rollback_history();
      active_id_.clear();
      return "Could not keep this window open for Undo.";
    }
    placeholder_id_ = TabIdentity::GetId(tabs->GetActiveWebContents());
  }
  // Descending detach leaves every captured original index valid. These
  // TabModels keep the exact pages, including in-page state, alive for Undo.
  for (auto it = candidates.rbegin(); it != candidates.rend(); ++it) {
    it->tab = tabs->DetachTabAtForInsertion(it->index);
  }
  cleared_tabs_ = std::move(candidates);
  timer_.Start(FROM_HERE, base::Seconds(20), this, &TemporaryTabClear::Commit);
  on_changed_.Run();
  return kept;
}

void TemporaryTabClear::Undo() {
  if (!can_undo()) {
    return;
  }
  timer_.Stop();
  auto tabs_to_restore = std::move(cleared_tabs_);
  cleared_tabs_.clear();
  auto* tabs = browser_->GetTabStripModel();
  auto* history =
      TabRestoreServiceFactory::GetForProfileIfExisting(browser_->GetProfile());
  for (auto& item : tabs_to_restore) {
    tabs->InsertDetachedTabAt(
        std::min(item.index, tabs->count()), std::move(item.tab),
        ADD_FORCE_INDEX | (item.id == active_id_ ? ADD_ACTIVE : ADD_NONE));
    if (history && item.history_id) {
      history->RemoveEntryById(*item.history_id);
    }
  }
  if (!placeholder_id_.empty()) {
    const int placeholder = ResolveTab(placeholder_id_);
    if (placeholder >= 0) {
      auto* contents = tabs->GetWebContentsAt(placeholder);
      // The replacement page may still be loading when Undo is pressed.
      // Keep it if either URL has moved beyond the blank page.
      if (IsBlankNewTab(contents->GetLastCommittedURL()) &&
          IsBlankNewTab(contents->GetVisibleURL())) {
        tabs->CloseWebContentsAt(placeholder,
                                 TabCloseTypes::CLOSE_USER_GESTURE);
      }
    }
  }
  if (const int active = ResolveTab(active_id_); active >= 0) {
    tabs->ActivateTabAt(active);
  }
  active_id_.clear();
  placeholder_id_.clear();
  on_changed_.Run();
}

void TemporaryTabClear::Commit() {
  cleared_tabs_.clear();
  active_id_.clear();
  placeholder_id_.clear();
  on_changed_.Run();
}

int TemporaryTabClear::ResolveTab(const std::string& id) const {
  auto* tabs = browser_->GetTabStripModel();
  for (int index = 0; index < tabs->count(); ++index) {
    if (TabIdentity::GetId(tabs->GetWebContentsAt(index)) == id) {
      return index;
    }
  }
  return -1;
}

}  // namespace personal
