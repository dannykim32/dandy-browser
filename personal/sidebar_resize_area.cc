// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/sidebar_resize_area.h"

#include <algorithm>

#include "base/check_op.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_action_data.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/resize_area.h"
#include "ui/views/controls/resize_area_delegate.h"

namespace personal {
namespace {
class SidebarResizeArea final : public views::ResizeArea {
  METADATA_HEADER(SidebarResizeArea, views::ResizeArea)
 public:
  SidebarResizeArea(views::ResizeAreaDelegate* delegate,
                    BrowserWindowInterface* browser,
                    int keyboard_step)
      : ResizeArea(delegate),
        delegate_(delegate),
        browser_(browser->GetWeakPtr()),
        keyboard_step_(keyboard_step) {
    CHECK_GT(keyboard_step_, 0);
    GetViewAccessibility().AddAction(ax::mojom::Action::kIncrement);
    GetViewAccessibility().AddAction(ax::mojom::Action::kDecrement);
  }
  bool HandleAccessibleAction(const ui::AXActionData& action) override {
    if (action.action != ax::mojom::Action::kIncrement &&
        action.action != ax::mojom::Action::kDecrement)
      return ResizeArea::HandleAccessibleAction(action);
    if (!browser_ || !GetEnabledInViewsSubtree() || !IsDrawn() ||
        is_resizing() || !CanChangeTabLayout(browser_.get()))
      return false;
    delegate_->OnResize(action.action == ax::mojom::Action::kIncrement
                            ? keyboard_step_
                            : -keyboard_step_,
                        true);
    return true;
  }

 private:
  const raw_ptr<views::ResizeAreaDelegate> delegate_;
  const base::WeakPtr<BrowserWindowInterface> browser_;
  const int keyboard_step_;
};
BEGIN_METADATA(SidebarResizeArea)
END_METADATA
}  // namespace

std::unique_ptr<views::ResizeArea> CreateSidebarResizeArea(
    views::ResizeAreaDelegate* delegate,
    BrowserWindowInterface* browser,
    int keyboard_step) {
  return std::make_unique<SidebarResizeArea>(delegate, browser, keyboard_step);
}
void UpdateSidebarResizeAccessibility(views::ResizeArea* area,
                                      int current_width,
                                      int maximum_width) {
  auto& accessibility = area->GetViewAccessibility();
  accessibility.SetValueForRange(current_width);
  accessibility.SetMinValueForRange(std::min(kSidebarWidth, current_width));
  accessibility.SetMaxValueForRange(std::max(current_width, maximum_width));
}
}  // namespace personal
