// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/workspace.h"

#include "base/functional/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "personal/windows_window.h"
#include "ui/base/base_window.h"
#include "ui/display/screen.h"
#include "ui/views/widget/widget.h"
#include "ui/views/win/hwnd_util.h"

namespace personal {
namespace {
views::Widget* TopLevel(BrowserWindowInterface* browser) {
  return views::Widget::GetWidgetForNativeWindow(
      browser->GetWindow()->GetNativeWindow());
}
}  // namespace

base::ScopedClosureRunner PauseSpaceWindowAnimation(
    BrowserWindowInterface* browser) {
  auto* widget = TopLevel(browser);
  if (!widget || widget->IsClosed())
    return {};
  widget->SetVisibilityChangedAnimationsEnabled(false);
  return base::ScopedClosureRunner(base::BindOnce(
      [](base::WeakPtr<views::Widget> target) {
        if (target && !target->IsClosed())
          target->SetVisibilityChangedAnimationsEnabled(true);
      },
      widget->GetWeakPtr()));
}

bool NativeWindowWaitingForFrame(BrowserWindowInterface* browser) {
  if (display::Screen::Get()->IsHeadless())
    return false;
  auto* widget = TopLevel(browser);
  // Keep the old Space in place if Windows has mapped the destination
  // without making it visible on the current desktop.
  return !widget || widget->IsClosed() || !widget->IsVisibleOnScreen();
}

bool NativeWindowIsBusy(BrowserWindowInterface* browser) {
  auto* widget = TopLevel(browser);
  if (!widget || widget->IsClosed())
    return true;
  return !display::Screen::Get()->IsHeadless() &&
         win::Busy(views::HWNDForWidget(widget));
}

void SetWindowParked(BrowserWindowInterface*, bool) {
  // The system taskbar and Alt+Tab track the controller's Show/Hide calls.
  // There is no separate application Window menu to update on Windows.
}
}  // namespace personal
