// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/split_view.h"

#include <algorithm>
#include <optional>

#include "base/functional/bind.h"
#include "base/memory/weak_ptr.h"
#include "base/task/sequenced_task_runner.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/split_tabs/split_tab_id.h"
#include "components/split_tabs/split_tab_visual_data.h"
#include "components/tabs/public/split_tab_data.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"

namespace personal {
namespace {
int FindTab(BrowserWindowInterface* browser, std::string_view id) {
  if (id.empty())
    return TabStripModel::kNoTab;
  auto* tabs = browser->GetTabStripModel();
  for (int i = 0; i < tabs->count(); ++i)
    if (TabIdentity::GetId(tabs->GetWebContentsAt(i)) == id)
      return i;
  return TabStripModel::kNoTab;
}
}  // namespace

std::vector<std::string> SplitTabIds(BrowserWindowInterface* browser,
                                     int index) {
  auto* tabs = browser->GetTabStripModel();
  if (index < 0 || index >= tabs->count())
    return {};
  const auto split = tabs->GetSplitForTab(index);
  if (!split)
    return {};
  const auto members = tabs->GetSplitData(*split)->ListTabs();
  if (members.size() != 2)
    return {};
  std::vector<std::string> ids;
  for (auto* tab : members) {
    if (tab->IsPinned())
      return {};
    const auto id = TabIdentity::ExistingId(tab->GetContents());
    if (id.empty())
      return {};
    ids.push_back(id);
  }
  return ids;
}

bool CanSplitTabs(BrowserWindowInterface* browser,
                  std::string_view source_id,
                  std::string_view target_id) {
  if (!UseShell(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const int source = FindTab(browser, source_id);
  const int target = FindTab(browser, target_id);
  return source != TabStripModel::kNoTab && target != TabStripModel::kNoTab &&
         source != target && tabs->selection_model().size() == 1 &&
         !tabs->IsTabPinned(source) && !tabs->IsTabPinned(target) &&
         !tabs->GetTabGroupForTab(source) && !tabs->GetTabGroupForTab(target) &&
         !tabs->GetSplitForTab(source) && !tabs->GetSplitForTab(target);
}

bool SplitTabs(BrowserWindowInterface* browser,
               std::string_view source_id,
               std::string_view target_id) {
  if (!CanChangeTabLayout(browser) ||
      !CanSplitTabs(browser, source_id, target_id))
    return false;
  auto* tabs = browser->GetTabStripModel();
  // The hovered tab is the destination, even when a third tab was active.
  tabs->ActivateTabAt(FindTab(browser, target_id));
  return RunSplitAction(browser, source_id, SplitAction::kBesideCurrent);
}

bool CanAddSplitView(BrowserWindowInterface* browser) {
  if (!UseShell(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const int active = tabs->active_index();
  return active != TabStripModel::kNoTab &&
         tabs->selection_model().size() == 1 && !tabs->IsTabPinned(active) &&
         !tabs->GetTabGroupForTab(active) && !tabs->GetSplitForTab(active);
}

bool AddSplitView(BrowserWindowInterface* browser) {
  if (!CanChangeTabLayout(browser) || !CanAddSplitView(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const auto original = TabIdentity::GetId(tabs->GetActiveWebContents());
  auto& contents = chrome::NewTab(browser, NewTabTypes::kNewTabCommand);
  const auto added = TabIdentity::GetId(&contents);
  if (!SplitTabs(browser, added, original))
    return false;
  tabs->ActivateTabAt(FindTab(browser, added));
  chrome::FocusLocationBar(browser);
  return true;
}

void QueueSplitViewChange(BrowserWindowInterface* browser,
                          SplitViewChange change) {
  if (!UseShell(browser))
    return;
  auto* tabs = browser->GetTabStripModel();
  auto* contents = tabs->GetActiveWebContents();
  if (!contents || tabs->active_index() == TabStripModel::kNoTab)
    return;
  const auto id = TabIdentity::ExistingId(contents);
  if (id.empty())
    return;
  const auto split = tabs->GetSplitForTab(tabs->active_index());
  auto active_contents = contents->GetWeakPtr();
  base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> browser, std::string space,
             std::string id,
             base::WeakPtr<content::WebContents> expected_contents,
             std::optional<split_tabs::SplitTabId> expected_split,
             SplitViewChange change) {
            if (!browser || !UseShell(browser.get()) ||
                SpaceIdentity::GetId(browser.get()) != space ||
                !CanChangeTabLayout(browser.get()))
              return;
            auto* tabs = browser->GetTabStripModel();
            auto* active = tabs->GetActiveWebContents();
            if (!expected_contents || active != expected_contents.get() ||
                TabIdentity::ExistingId(active) != id ||
                tabs->GetSplitForTab(tabs->active_index()) != expected_split)
              return;
            if (change == SplitViewChange::kAddPane)
              AddSplitView(browser.get());
            else
              RunSplitAction(browser.get(), id, SplitAction::kSeparate);
          },
          browser->GetWeakPtr(), SpaceIdentity::GetId(browser), id,
          std::move(active_contents), split, change));
}

void QueueSplitAction(BrowserWindowInterface* browser,
                      std::string tab_id,
                      SplitAction action,
                      base::OnceCallback<void(bool)> done) {
  if (!CanRunSplitAction(browser, tab_id, action)) {
    std::move(done).Run(false);
    return;
  }
  auto* tabs = browser->GetTabStripModel();
  const int target = FindTab(browser, tab_id);
  // A saved tab can reopen with the same durable ID before this task runs.
  // Keep the queue bound to the original live page in addition to its ID.
  auto target_contents = tabs->GetWebContentsAt(target)->GetWeakPtr();
  const auto expected_split = tabs->GetSplitForTab(target);
  auto active_contents =
      action == SplitAction::kSeparate
          ? base::WeakPtr<content::WebContents>()
          : tabs->GetActiveWebContents()->GetWeakPtr();
  const std::string active_id =
      action == SplitAction::kSeparate
          ? std::string()
          : TabIdentity::GetId(tabs->GetActiveWebContents());
  base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<BrowserWindowInterface> browser, std::string space,
             std::string tab_id, SplitAction action, std::string active_id,
             base::WeakPtr<content::WebContents> expected_target,
             base::WeakPtr<content::WebContents> expected_active,
             std::optional<split_tabs::SplitTabId> expected_split,
             base::OnceCallback<void(bool)> done) {
            bool accepted = false;
            if (browser && UseShell(browser.get()) &&
                SpaceIdentity::GetId(browser.get()) == space &&
                CanChangeTabLayout(browser.get())) {
              auto* tabs = browser->GetTabStripModel();
              const int target = FindTab(browser.get(), tab_id);
              if (target != TabStripModel::kNoTab &&
                  expected_target &&
                  tabs->GetWebContentsAt(target) == expected_target.get() &&
                  tabs->GetSplitForTab(target) == expected_split &&
                  (action == SplitAction::kSeparate ||
                   (expected_active &&
                    tabs->GetActiveWebContents() == expected_active.get() &&
                    TabIdentity::ExistingId(tabs->GetActiveWebContents()) ==
                        active_id))) {
                accepted = RunSplitAction(browser.get(), tab_id, action);
              }
            }
            std::move(done).Run(accepted);
          },
          browser->GetWeakPtr(), SpaceIdentity::GetId(browser),
          std::move(tab_id), action, active_id, std::move(target_contents),
          std::move(active_contents), expected_split,
          std::move(done)));
}

bool FocusSplitPane(BrowserWindowInterface* browser, size_t pane) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const auto members = SplitTabIds(browser, tabs->active_index());
  if (pane >= members.size())
    return false;
  tabs->ActivateTabAt(FindTab(browser, members[pane]));
  // Activation alone is a no-op when this pane is already selected. The
  // explicit focus command must still return typing from browser controls.
  chrome::FocusWebContentsPane(browser);
  return true;
}
bool CycleSplitPane(BrowserWindowInterface* browser, bool previous) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const auto members = SplitTabIds(browser, tabs->active_index());
  if (members.size() != 2)
    return false;
  const auto current = TabIdentity::ExistingId(tabs->GetActiveWebContents());
  const auto at = std::ranges::find(members, current);
  if (at == members.end())
    return false;
  const size_t index = at - members.begin();
  return FocusSplitPane(
      browser, (index + (previous ? members.size() - 1 : 1)) % members.size());
}
bool CloseActiveSplitPane(BrowserWindowInterface* browser) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  if (SplitTabIds(browser, tabs->active_index()).size() != 2)
    return false;
  // Explicit index closes only the active pane even when native split
  // selection contains both members. Ordinary before-unload stays intact.
  tabs->CloseWebContentsAt(tabs->active_index(),
                           TabCloseTypes::CLOSE_USER_GESTURE |
                               TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
  return true;
}

bool CanRunSplitAction(BrowserWindowInterface* browser,
                       std::string_view tab_id,
                       SplitAction action) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const int target = FindTab(browser, tab_id);
  if (target == TabStripModel::kNoTab)
    return false;
  if (action == SplitAction::kSeparate)
    return tabs->GetSplitForTab(target).has_value();
  const int active = tabs->active_index();
  // Keep the first UI cut to a pair of ordinary tabs. In particular, never
  // implicitly pin another page or expand an extension's multi-selection.
  return active != TabStripModel::kNoTab && target != active &&
         tabs->selection_model().size() == 1 && !tabs->IsTabPinned(active) &&
         !tabs->IsTabPinned(target) && !tabs->GetSplitForTab(active) &&
         !tabs->GetSplitForTab(target);
}

bool RunSplitAction(BrowserWindowInterface* browser,
                    std::string_view tab_id,
                    SplitAction action) {
  if (!CanRunSplitAction(browser, tab_id, action))
    return false;
  auto* tabs = browser->GetTabStripModel();
  const int target = FindTab(browser, tab_id);
  if (action == SplitAction::kSeparate) {
    tabs->RemoveSplit(*tabs->GetSplitForTab(target));
  } else {
    tabs->ExecuteAddToNewSplitCommand(
        tabs->GetTabAtIndex(target)->GetHandle(),
        action == SplitAction::kBesideCurrent
            ? split_tabs::SplitTabLayout::kSideBySide
            : split_tabs::SplitTabLayout::kStacked);
  }
  return true;
}
}  // namespace personal
