// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/shell_style.h"

#include <algorithm>
#include <utility>

#include "build/build_config.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/ui_features.h"
#include "content/public/browser/favicon_status.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/workspace.h"
#include "ui/base/models/image_model.h"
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

ui::ImageModel CommittedSiteIcon(content::WebContents* contents) {
  auto* entry = contents->GetController().GetLastCommittedEntry();
  if (!entry || entry->GetVirtualURL() != contents->GetVisibleURL() ||
      !entry->GetFavicon().valid || entry->GetFavicon().image.IsEmpty()) {
    return {};
  }
  return ui::ImageModel::FromImage(entry->GetFavicon().image);
}

bool UseShell(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile()->IsRegularProfile() &&
         !SpaceIdentity::IsStandalone(browser) &&
         !features::IsWebUIToolbarEnabled();
}
void SetShellCollapsed(views::View* browser_view, bool collapsed) {
  browser_view->SetProperty(kShellCollapsedKey, collapsed);
  browser_view->InvalidateLayout();
}
ShellPalette Palette(BrowserWindowInterface* browser, bool dark) {
  const auto& theme = WorkspaceController::Get().SpaceForBrowser(browser).theme;
  // The native toolbar follows system appearance. Keep a separate mint
  // default for other profiles, even when a user renames their Space.
  if (theme.empty() &&
      browser->GetProfile()->GetPath().BaseName().AsUTF8Unsafe() == "Default") {
    return dark ? ShellPalette{0xff10231f, 0xffeefff9, 0xffb6d8cd,
                               0xff26584b, 0xff1b3932, 0xffffd36a}
                : ShellPalette{0xffe1eee7, 0xff102d26, 0xff3b5e54,
                               0xfffbfffc, 0xffccdfd5, 0xff12634e};
  }
  if (theme == "sky")
    return dark ? ShellPalette{0xff263445, 0xffe5edf8, 0xffc1d5ea,
                               0xff3b5069, 0xff31445b}
                : ShellPalette{0xffdeebf8, 0xff243a50, 0xff435d76,
                               0xfff5f9fd, 0xffcbdff2};
  if (theme == "rose")
    return dark ? ShellPalette{0xff3b2932, 0xfff9e8ef, 0xffebc2d4,
                               0xff59414c, 0xff4c3540}
                : ShellPalette{0xfff5e1e8, 0xff4b2c3b, 0xff714459,
                               0xfffdf7f9, 0xffead0db};
  if (theme == "sand")
    return dark ? ShellPalette{0xff3a3429, 0xfff2ead8, 0xffe1d2b0,
                               0xff554c39, 0xff494231}
                : ShellPalette{0xfff1ead8, 0xff473a27, 0xff67583f,
                               0xfffcf9ef, 0xffe7dcc1};
  if (dark) {
    return theme == "lavender"
               ? ShellPalette{0xff25233b, 0xfff5f2ff, 0xffcec8f2, 0xff49416a,
                              0xff353054}
               : ShellPalette{0xff142f2b, 0xffeefff9, 0xffbce5d8,
                              0xff28574b, 0xff1c4239, 0xff9adbdc};
  }
  return theme == "lavender" ? ShellPalette{0xffe6e3ff, 0xff261e51, 0xff564d80,
                                            0xfffdfcff, 0xffd5cff9}
                             : ShellPalette{0xffdcf0e8, 0xff123931, 0xff3c6056,
                                            0xfffbfffd, 0xffc4e3d8, 0xff206578};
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
  // Windows caption buttons live above the rail in the native frame.
  constexpr bool kSeparateCaption = BUILDFLAG(IS_WIN);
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
      bounds = collapsed ? gfx::Rect((kCollapsedWidth - 32) / 2,
                                     kSeparateCaption ? 10 : 48, 32, 32)
                         : gfx::Rect(kSeparateCaption ? 10 : 94, 10, 28, 32);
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
        bounds = gfx::Rect(kSeparateCaption ? 50 : 126, 10, 28, 32);
      } else if (child == c.forward) {
        visible = true;
        bounds = gfx::Rect(kSeparateCaption ? 88 : 154, 10, 28, 32);
      } else if (child == c.reload) {
        visible = true;
        bounds = gfx::Rect(kSeparateCaption ? 126 : 182, 10, 28, 32);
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
