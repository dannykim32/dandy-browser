// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SHELL_LAYOUT_H_
#define PERSONAL_SHELL_LAYOUT_H_

#include <cstdint>

#include "chrome/browser/ui/views/frame/layout/browser_view_tabbed_layout_impl.h"

namespace personal {
// Reuses Chromium's full tabbed layout for panels/infobars/fullscreen, then
// relocates its existing controls. No browsing objects change owners.
class ShellLayout final : public BrowserViewTabbedLayoutImpl {
 public:
  ShellLayout(std::unique_ptr<BrowserViewLayoutDelegate> delegate,
              BrowserViewLayoutViews views,
              BrowserWindowInterface* browser);
  ~ShellLayout() override;

 protected:
  gfx::Size GetMinimumSize(const views::View* host) const override;
  ProposedLayout CalculateProposedLayout(
      const BrowserLayoutParams& params) const override;
  void ConfigureTopContainerBackground(
      const BrowserLayoutParams& params,
      CustomCornersBackground* background) override;
  void DoPostLayoutVisualAdjustments(
      const BrowserLayoutParams& params) override;

 private:
  bool SidebarLayout() const;
  const raw_ptr<BrowserWindowInterface> browser_;
  uint32_t frame_color_ = 0;
};
}  // namespace personal
#endif
