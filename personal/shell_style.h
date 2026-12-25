// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SHELL_STYLE_H_
#define PERSONAL_SHELL_STYLE_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/class_property.h"
#include "ui/views/layout/flex_layout.h"

class BrowserWindowInterface;
namespace content {
class WebContents;
}
namespace ui {
class ImageModel;
}
namespace views {
class View;
}

namespace personal {
inline constexpr int kSidebarWidth = 276;
inline constexpr int kSidebarMaxWidth = 400;
// Widening uses Chromium's native window/session state. Retain the accepted
// default as the minimum and leave enough space for page content.
int ClampSidebarWidth(int requested, int available = kSidebarMaxWidth);
// Center an overlay over page content, keeping its edges inside the window.
int ShellOverlayCenterX(const gfx::Rect& window, int sidebar, int overlay_width);
inline constexpr int kShellToolbarHeight = 96;
inline constexpr int kPageInset = 8;
inline constexpr int kCollapsedWidth = 78;
extern const ui::ClassProperty<bool>* const kShellCollapsedKey;
// Only the transient external-link preview hides Chromium's normal toolbar.
extern const ui::ClassProperty<bool>* const kExternalLinkPreviewKey;

// Use only an already-loaded icon belonging to the visible navigation.
ui::ImageModel CommittedSiteIcon(content::WebContents* contents);

bool UseShell(BrowserWindowInterface* browser);
void SetShellCollapsed(views::View* browser_view, bool collapsed);
struct ShellPalette {
  SkColor surface;
  SkColor ink;
  SkColor muted;
  SkColor selected;
  SkColor hover;
  SkColor accent = ink;
  bool operator==(const ShellPalette&) const = default;
};
ShellPalette Palette(BrowserWindowInterface* browser, bool dark);

// These are the existing ToolbarView children, never replacement controls.
struct ToolbarControls {
  raw_ptr<views::View> back;
  raw_ptr<views::View> forward;
  raw_ptr<views::View> reload;
  raw_ptr<views::View> location;
  raw_ptr<views::View> extensions;
  raw_ptr<views::View> actions;
  raw_ptr<views::View> media;
  raw_ptr<views::View> menu;
  raw_ptr<views::View> toggle;
  raw_ptr<views::LayoutManager> extensions_target_layout;
};
// Participates in Views' invalidation/cache lifecycle, including extension
// animations and pinning after startup. Fullscreen keeps the upstream layout.
class ShellToolbarLayout final : public views::FlexLayout {
 public:
  ShellToolbarLayout(views::View* browser_view,
                     ToolbarControls controls,
                     base::RepeatingCallback<bool()> compact);
  ~ShellToolbarLayout() override;

 protected:
  views::ProposedLayout CalculateProposedLayout(
      const views::SizeBounds& size_bounds) const override;

 private:
  const raw_ptr<views::View> browser_view_;
  const ToolbarControls controls_;
  base::RepeatingCallback<bool()> compact_;
};
}  // namespace personal
#endif
