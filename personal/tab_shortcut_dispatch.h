// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_TAB_SHORTCUT_DISPATCH_H_
#define PERSONAL_TAB_SHORTCUT_DISPATCH_H_

#include "base/component_export.h"
#include "base/functional/callback.h"
#include "ui/base/unowned_user_data/scoped_unowned_user_data.h"

class BrowserWindowInterface;

namespace personal {

// Native menu actions can bypass a sidebar View's accelerator handler. Store
// their callbacks on the exact BrowserWindowInterface, not in process globals.
enum class TabShortcutAction {
  kCommandBar,
  kEditAddress,
  kToggleSidebar,
  kAddSplit,
  kFindTabs
};

class COMPONENT_EXPORT(TAB_SHORTCUT_DISPATCH) TabShortcutDispatch {
 public:
  DECLARE_USER_DATA(TabShortcutDispatch);

  TabShortcutDispatch(
      BrowserWindowInterface* browser,
      base::RepeatingCallback<void(bool)> handler,
      base::RepeatingCallback<void(TabShortcutAction)> command_handler,
      base::RepeatingCallback<bool()> close_saved_handler = {});
  ~TabShortcutDispatch();

  void Cycle(bool previous);
  void Run(TabShortcutAction action);
  bool CloseLastSavedPage();

 private:
  base::RepeatingCallback<void(bool)> handler_;
  base::RepeatingCallback<void(TabShortcutAction)> command_handler_;
  base::RepeatingCallback<bool()> close_saved_handler_;
  ui::ScopedUnownedUserData<TabShortcutDispatch> scoped_data_;
};

COMPONENT_EXPORT(TAB_SHORTCUT_DISPATCH)
bool CycleRecentTabIfRegistered(BrowserWindowInterface* browser, bool previous);

COMPONENT_EXPORT(TAB_SHORTCUT_DISPATCH)
bool RunTabShortcutIfRegistered(BrowserWindowInterface* browser,
                                TabShortcutAction action);

COMPONENT_EXPORT(TAB_SHORTCUT_DISPATCH)
bool ShowCommandBarIfRegistered(BrowserWindowInterface* browser);

COMPONENT_EXPORT(TAB_SHORTCUT_DISPATCH)
bool CloseLastSavedPageIfRegistered(BrowserWindowInterface* browser);

}  // namespace personal
#endif  // PERSONAL_TAB_SHORTCUT_DISPATCH_H_
