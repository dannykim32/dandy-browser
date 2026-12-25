// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/workspace.h"

#import <AppKit/AppKit.h>
#include "base/functional/bind.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/remote_cocoa/app_shim/native_widget_ns_window_bridge.h"
#include "ui/base/base_window.h"
#include "ui/display/screen.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/cocoa/native_widget_mac_ns_window_host.h"

namespace personal {
base::ScopedClosureRunner PauseSpaceWindowAnimation(
    BrowserWindowInterface* browser) {
  const auto native = browser->GetWindow()->GetNativeWindow();
  NSWindow* window = native.GetNativeNSWindow();
  if (!window)
    return {};
  const auto behavior = window.animationBehavior;
  window.animationBehavior = NSWindowAnimationBehaviorNone;
  return base::ScopedClosureRunner(base::BindOnce(
      [](gfx::NativeWindow target, NSWindowAnimationBehavior original) {
        target.GetNativeNSWindow().animationBehavior = original;
      },
      native, behavior));
}

bool NativeWindowWaitingForFrame(BrowserWindowInterface* browser) {
  // Headless windows emulate visibility but never present an AppKit frame.
  if (display::Screen::Get()->IsHeadless())
    return false;
  NSWindow* window =
      browser->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  return window && window.alphaValue == 0;
}
bool NativeWindowIsBusy(BrowserWindowInterface* browser) {
  NSWindow* window =
      browser->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  if (!window || NSApp.modalWindow != nil || window.attachedSheet != nil)
    return true;
  auto* host = views::NativeWidgetMacNSWindowHost::GetFromNativeWindow(
      browser->GetWindow()->GetNativeWindow());
  auto* bridge = host ? host->GetInProcessNSWindowBridge() : nullptr;
  return !bridge || bridge->in_fullscreen_transition();
}
void SetWindowParked(BrowserWindowInterface* browser, bool parked) {
  NSWindow* window =
      browser->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  window.excludedFromWindowsMenu = parked;
}
}  // namespace personal
