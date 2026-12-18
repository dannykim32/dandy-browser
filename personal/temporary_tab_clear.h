// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_TEMPORARY_TAB_CLEAR_H_
#define PERSONAL_TEMPORARY_TAB_CLEAR_H_

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/timer/timer.h"
#include "components/sessions/core/session_id.h"

class BrowserWindowInterface;
namespace tabs {
class TabModel;
}

namespace personal {
class OrganizationModel;

// Owns one reversible batch in a single browser window. Chromium owns tabs
// while they are visible; this module briefly holds detached TabModels for an
// exact in-memory Undo. Chromium's restore service keeps durable history.
class TemporaryTabClear final {
 public:
  TemporaryTabClear(BrowserWindowInterface* browser,
                    base::RepeatingClosure on_changed);
  ~TemporaryTabClear();

  TemporaryTabClear(const TemporaryTabClear&) = delete;
  TemporaryTabClear& operator=(const TemporaryTabClear&) = delete;

  bool can_undo() const { return !cleared_tabs_.empty(); }
  // Returns feedback for skipped tabs or a refusal. Check can_undo() for
  // success.
  std::string Clear(const OrganizationModel& organization);
  void Undo();

 private:
  struct ClearedTab {
    int index;
    std::string id;
    std::optional<SessionID> history_id;
    std::unique_ptr<tabs::TabModel> tab;
  };
  void Commit();
  int ResolveTab(const std::string& id) const;

  const raw_ptr<BrowserWindowInterface> browser_;
  base::RepeatingClosure on_changed_;
  std::string active_id_;
  std::string placeholder_id_;
  std::vector<ClearedTab> cleared_tabs_;
  base::OneShotTimer timer_;
};

}  // namespace personal
#endif  // PERSONAL_TEMPORARY_TAB_CLEAR_H_
