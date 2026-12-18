// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/tab_shortcut_dispatch.h"

#include <utility>

#include "base/check.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"

namespace personal {

DEFINE_USER_DATA(TabShortcutDispatch);

TabShortcutDispatch::TabShortcutDispatch(
    BrowserWindowInterface* browser,
    base::RepeatingCallback<void(bool)> handler,
    base::RepeatingCallback<void(TabShortcutAction)> command_handler,
    base::RepeatingCallback<bool()> close_saved_handler)
    : handler_(std::move(handler)),
      command_handler_(std::move(command_handler)),
      close_saved_handler_(std::move(close_saved_handler)),
      scoped_data_(browser->GetUnownedUserDataHost(), *this) {
  CHECK(handler_);
  CHECK(command_handler_);
}

TabShortcutDispatch::~TabShortcutDispatch() = default;

void TabShortcutDispatch::Cycle(bool previous) {
  handler_.Run(previous);
}

void TabShortcutDispatch::Run(TabShortcutAction action) {
  command_handler_.Run(action);
}

bool TabShortcutDispatch::CloseLastSavedPage() {
  return close_saved_handler_ && close_saved_handler_.Run();
}
bool CloseLastSavedPageIfRegistered(BrowserWindowInterface* browser) {
  auto* dispatch = TabShortcutDispatch::Get(browser->GetUnownedUserDataHost());
  return dispatch && dispatch->CloseLastSavedPage();
}

bool CycleRecentTabIfRegistered(BrowserWindowInterface* browser,
                                bool previous) {
  auto* dispatch = TabShortcutDispatch::Get(browser->GetUnownedUserDataHost());
  if (!dispatch)
    return false;
  dispatch->Cycle(previous);
  return true;
}

bool RunTabShortcutIfRegistered(BrowserWindowInterface* browser,
                                TabShortcutAction action) {
  auto* dispatch = TabShortcutDispatch::Get(browser->GetUnownedUserDataHost());
  if (!dispatch)
    return false;
  dispatch->Run(action);
  return true;
}
bool ShowCommandBarIfRegistered(BrowserWindowInterface* browser) {
  return RunTabShortcutIfRegistered(browser, TabShortcutAction::kCommandBar);
}

}  // namespace personal
