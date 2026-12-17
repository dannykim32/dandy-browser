// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_RECENT_TAB_NAVIGATION_H_
#define PERSONAL_RECENT_TAB_NAVIGATION_H_

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "ui/events/event_observer.h"

class BrowserWindowInterface;
namespace views {
class EventMonitor;
class View;
}  // namespace views

namespace personal {
class RecentTabSwitcher;

// Owns a single window's tab-use history and held-Control chooser. The
// browser's tab strip still owns and activates the actual tabs.
class RecentTabNavigation final : public ui::EventObserver {
 public:
  using TitleCallback =
      base::RepeatingCallback<std::u16string(const std::string&)>;

  RecentTabNavigation(BrowserWindowInterface* browser,
                      views::View* owner,
                      TitleCallback title);
  ~RecentTabNavigation() override;

  void RecordActiveTab();
  void Cycle(bool previous);
  void Finish();
  const std::vector<std::string>& recent_ids() const { return recent_ids_; }

 private:
  void OnEvent(const ui::Event& event) override;
  void Promote(const std::string& id);
  int ResolveTab(const std::string& id) const;
  void CheckCycleTimeout();

  const raw_ptr<BrowserWindowInterface> browser_;
  const raw_ptr<views::View> owner_;
  TitleCallback title_;
  std::vector<std::string> recent_ids_;
  std::vector<std::string> cycle_ids_;
  base::WeakPtr<RecentTabSwitcher> switcher_;
  std::unique_ptr<views::EventMonitor> event_monitor_;
  size_t cycle_index_ = 0;
  std::string observed_active_id_;
  base::OneShotTimer cycle_timer_;
};

}  // namespace personal
#endif  // PERSONAL_RECENT_TAB_NAVIGATION_H_
