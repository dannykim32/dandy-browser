// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/shell_style.h"

#include <algorithm>
#include <utility>

#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/ui_features.h"
#include "personal/workspace.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/views/view.h"

namespace personal {
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kShellCollapsedKey, false)
DEFINE_UI_CLASS_PROPERTY_KEY(bool, kExternalLinkPreviewKey, false)

int ClampSidebarWidth(int requested, int available) {
  return std::clamp(
      requested, kSidebarWidth,
      std::max(kSidebarWidth, std::min(kSidebarMaxWidth, available)));
}

int ShellOverlayCenterX(const gfx::Rect& window, int sidebar, int overlay_width) {
  const int inset = std::min(overlay_width / 2 + 16, window.width() / 2);
  sidebar = std::clamp(sidebar, 0, window.width());
  const int center = window.x() + sidebar + (window.width() - sidebar) / 2;
  return std::clamp(center, window.x() + inset, window.right() - inset);
}

bool UseShell(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile()->IsRegularProfile() &&
         !features::IsWebUIToolbarEnabled();
}
void SetShellCollapsed(views::View* browser_view, bool collapsed) {
  browser_view->SetProperty(kShellCollapsedKey, collapsed);
  browser_view->InvalidateLayout();
}
ShellPalette Palette(BrowserWindowInterface* browser, bool dark) {
  std::string theme =
      WorkspaceController::Get().SpaceForBrowser(browser).theme;
  if (theme.empty())
    theme = browser->GetProfile()->GetPath().BaseName().value() == "Default"
                ? "lavender"
                : "mint";
  if (theme == "sky")
    return dark ? ShellPalette{0xff263445, 0xffe5edf8, 0xffaec0d3,
                               0xff3b5069, 0xff31445b}
                : ShellPalette{0xffdeebf8, 0xff243a50, 0xff536c84,
                               0xfff5f9fd, 0xffcbdff2};
  if (theme == "rose")
    return dark ? ShellPalette{0xff3b2932, 0xfff9e8ef, 0xffd1abbc,
                               0xff59414c, 0xff4c3540}
                : ShellPalette{0xfff5e1e8, 0xff4b2c3b, 0xff80566a,
                               0xfffdf7f9, 0xffead0db};
  if (theme == "sand")
    return dark ? ShellPalette{0xff3a3429, 0xfff2ead8, 0xffc6b899,
                               0xff554c39, 0xff494231}
                : ShellPalette{0xfff1ead8, 0xff473a27, 0xff796c55,
                               0xfffcf9ef, 0xffe7dcc1};
  if (dark) {
    return theme == "lavender"
               ? ShellPalette{0xff292638, 0xffece7fa, 0xffb7afca,
                              0xff464055, 0xff383246}
               : ShellPalette{0xff20352e, 0xffe2f3e9, 0xffa7c4b6,
                              0xff395448, 0xff2e463b};
  }
  return theme == "lavender"
             ? ShellPalette{0xffe9e5f7, 0xff28213e, 0xff6a6179,
                            0xfff8f6fc, 0xffddd7ed}
             : ShellPalette{0xffd6efdf, 0xff203c30, 0xff4d6b59,
                            0xfff3faf5, 0xffc6e4d0};
}

ShellToolbarLayout::ShellToolbarLayout(views::View* browser_view,
                                       ToolbarControls controls,
                                       base::RepeatingCallback<bool()> compact)
    : browser_view_(browser_view),
      controls_(controls),
      compact_(std::move(compact)) {}
ShellToolbarLayout::~ShellToolbarLayout() = default;

views::ProposedLayout ShellToolbarLayout::CalculateProposedLayout(
    const views::SizeBounds& size_bounds) const {
  if (!compact_.Run())
    return views::FlexLayout::CalculateProposedLayout(size_bounds);
  views::ProposedLayout layout;
  const int width = size_bounds.width().value_or(kSidebarWidth);
  layout.host_size = gfx::Size(width, kShellToolbarHeight);
  const auto& c = controls_;
  const bool collapsed = browser_view_->GetProperty(kShellCollapsedKey);
  const bool show_actions =
      c.actions && c.actions->GetPreferredSize().width() > 0;
  const bool show_media = c.media && c.media->GetVisible();
  const int media_width = show_actions && show_media ? 32 : 0;
  const int max_extension_width =
      std::max(36, std::min(112, width - 20 - 140 - media_width));
  // Allocate the final target size. Allocating the interpolated current size
  // can repeatedly shrink/reset the native pin animation before it completes.
  const int extension_width =
      c.extensions ? std::clamp(c.extensions_target_layout
                                    ? c.extensions_target_layout
                                          ->GetPreferredSize(c.extensions)
                                          .width()
                                    : c.extensions->GetPreferredSize().width(),
                                36, max_extension_width)
                   : 0;
  for (auto child : host_view()->children()) {
    gfx::Rect bounds;
    bool visible = false;
    if (child == c.toggle) {
      visible = true;
      bounds =
          collapsed ? gfx::Rect(28, 48, 32, 32) : gfx::Rect(94, 10, 28, 32);
    } else if (child == c.media) {
      // Keep the media controller's visibility state when the rail is
      // collapsed.
      visible = show_media;
      if (!collapsed && show_media)
        bounds = show_actions ? gfx::Rect(198, 53, 28, 32)
                              : gfx::Rect(210, 10, 28, 32);
    } else if (!collapsed) {
      if (child == c.back) {
        visible = true;
        bounds = gfx::Rect(126, 10, 28, 32);
      } else if (child == c.forward) {
        visible = true;
        bounds = gfx::Rect(154, 10, 28, 32);
      } else if (child == c.reload) {
        visible = true;
        bounds = gfx::Rect(182, 10, 28, 32);
      } else if (child == c.menu) {
        visible = true;
        bounds = gfx::Rect(238, 10, 28, 32);
      } else if (child == c.actions && show_actions) {
        visible = true;
        bounds = gfx::Rect(210, 10, 28, 32);
      } else if (child == c.location) {
        visible = true;
        bounds = gfx::Rect(
            10, 51, std::max(0, width - 20 - extension_width - media_width),
            36);
      } else if (child == c.extensions) {
        visible = true;
        bounds =
            gfx::Rect(width - 10 - extension_width, 53, extension_width, 32);
      }
    }
    layout.child_layouts.push_back(
        {.child_view = child.get(),
         .visible = visible,
         .bounds = bounds,
         .available_size = child == c.extensions
                               ? views::SizeBounds(max_extension_width, 32)
                               : views::SizeBounds(bounds.size())});
  }
  return layout;
}
}  // namespace personal
