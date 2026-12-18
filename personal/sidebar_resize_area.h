// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SIDEBAR_RESIZE_AREA_H_
#define PERSONAL_SIDEBAR_RESIZE_AREA_H_

#include <memory>

class BrowserWindowInterface;
namespace views {
class ResizeArea;
class ResizeAreaDelegate;
}  // namespace views
namespace personal {
// Mouse handling and width/session state remain native. This adapter adds
// assistive actions using the same owning browser and native keyboard step.
std::unique_ptr<views::ResizeArea> CreateSidebarResizeArea(
    views::ResizeAreaDelegate* delegate,
    BrowserWindowInterface* browser,
    int keyboard_step);
// Publish presentation geometry after native layout, including window limits.
void UpdateSidebarResizeAccessibility(views::ResizeArea* area,
                                      int current_width,
                                      int maximum_width);
}  // namespace personal
#endif  // PERSONAL_SIDEBAR_RESIZE_AREA_H_
