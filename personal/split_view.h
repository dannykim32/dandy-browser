// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SPLIT_VIEW_H_
#define PERSONAL_SPLIT_VIEW_H_

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"

class BrowserWindowInterface;
namespace personal {
enum class SplitAction { kBesideCurrent, kStackWithCurrent, kSeparate };

// Stable IDs in native pane order, or empty when the tab is not in a pair.
// Presentation only: this never changes either tab's saved organization.
std::vector<std::string> SplitTabIds(BrowserWindowInterface* browser,
                                     int index);

// Structural pair eligibility for drag feedback. Execution additionally checks
// that the browser is ready, after the native drag has released its hold.
bool CanSplitTabs(BrowserWindowInterface* browser,
                  std::string_view source_id,
                  std::string_view target_id);
bool SplitTabs(BrowserWindowInterface* browser,
               std::string_view source_id,
               std::string_view target_id);

// Adds a profile-owned New Tab beside the active ordinary tab.
bool CanAddSplitView(BrowserWindowInterface* browser);
bool AddSplitView(BrowserWindowInterface* browser);

enum class SplitViewChange { kAddPane, kSeparate };
// Release a native palette/menu loop before changing layout. The request is
// bound to its current space, active UUID and native split identity; changed or
// closed contexts refuse rather than acting on a newly selected page.
void QueueSplitViewChange(BrowserWindowInterface* browser,
                          SplitViewChange change);

// Focus and close only members of the active native pair. These never pair
// unrelated tabs or alter either member's saved organization.
bool FocusSplitPane(BrowserWindowInterface* browser, size_t pane);
bool CycleSplitPane(BrowserWindowInterface* browser, bool previous);
bool CloseActiveSplitPane(BrowserWindowInterface* browser);

// The UUID must resolve inside this browser's tab model. These commands retain
// Chromium's split collection, WebContents owners, rendering and session data.
bool CanRunSplitAction(BrowserWindowInterface* browser,
                       std::string_view tab_id,
                       SplitAction action);
bool RunSplitAction(BrowserWindowInterface* browser,
                    std::string_view tab_id,
                    SplitAction action);
// Defer a context-menu mutation until the native menu exits. Bind the
// accepted active page and split identity so a later selection cannot retarget
// the command. The callback reports whether the original action ran.
void QueueSplitAction(BrowserWindowInterface* browser,
                      std::string tab_id,
                      SplitAction action,
                      base::OnceCallback<void(bool)> done);
}  // namespace personal
#endif
