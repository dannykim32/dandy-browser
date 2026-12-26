// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/shell_layout.h"

#include <algorithm>
#include <utility>

#include "chrome/browser/ui/views/bookmarks/bookmark_bar_view.h"
#include "chrome/browser/ui/views/frame/multi_contents_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/browser/ui/views/infobars/infobar_container_view.h"
#include "chrome/browser/ui/views/side_panel/side_panel.h"
#include "chrome/browser/ui/views/side_panel/side_panel_animation_content_view.h"
#include "personal/shell_style.h"
#include "ui/gfx/geometry/rounded_corners_f.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/background.h"

namespace personal {
ShellLayout::ShellLayout(std::unique_ptr<BrowserViewLayoutDelegate> delegate,
                         BrowserViewLayoutViews views,
                         BrowserWindowInterface* browser)
    : BrowserViewTabbedLayoutImpl(std::move(delegate), std::move(views)),
      browser_(browser) {}
ShellLayout::~ShellLayout() = default;

bool ShellLayout::SidebarLayout() const {
  // Immersive fullscreen owns a separate overlay widget. Keep Chromium's
  // layout there; the sidebar layout resumes when that transition completes.
  return IsParentedTo(views().top_container, views().browser_view) &&
         !is_fullscreen(delegate().GetBrowserWindowState()) &&
         delegate().GetTabStripType() == TabStripType::kVertical;
}
gfx::Size ShellLayout::GetMinimumSize(const views::View* host) const {
  return gfx::Size(
      kSidebarWidth + kMainBrowserContentsMinimumWidth + kPageInset, 400);
}

BrowserViewLayoutImpl::ProposedLayout ShellLayout::CalculateProposedLayout(
    const BrowserLayoutParams& params) const {
  auto layout = BrowserViewTabbedLayoutImpl::CalculateProposedLayout(params);
  if (!SidebarLayout())
    return layout;
  // Chromium reserves a separator below the horizontal toolbar. Clear it
  // before applying bounds. Hiding it in post-layout briefly shrinks the
  // page by one pixel and dismisses extension menus that close on resize.
  views().multi_contents_view->SetShouldShowTopSeparator(false);
  const bool collapsed = views().browser_view->GetProperty(kShellCollapsedKey);
  const auto area = params.visual_client_area;
  const int sidebar_width =
      collapsed
          ? kCollapsedWidth
          : ClampSidebarWidth(
                views().vertical_tab_strip_region_view->uncollapsed_width(),
                area.width() - kMainBrowserContentsMinimumWidth - kPageInset);
  auto& top = layout.children.at(views().top_container.get());
  const int old_content_top = top.bounds.bottom();
  top.bounds =
      gfx::Rect(area.x(), area.y(), sidebar_width, kShellToolbarHeight);
  auto& toolbar = top.children.at(views().toolbar.get());
  toolbar.bounds = gfx::Rect(0, 0, sidebar_width, kShellToolbarHeight);
  toolbar.visibility = true;
  // A user-enabled bookmark bar stays available below navigation in the
  // sidebar. It never creates a full-width strip above the page.
  if (views().bookmark_bar &&
      top.children.contains(views().bookmark_bar.get())) {
    auto& bookmarks = top.children.at(views().bookmark_bar.get());
    if (bookmarks.visibility.value_or(false)) {
      bookmarks.bounds = gfx::Rect(10, top.bounds.height(), sidebar_width - 20,
                                   bookmarks.bounds.height());
      top.bounds.set_height(top.bounds.height() + bookmarks.bounds.height());
    }
  }
  if (views().top_container_separator &&
      top.children.contains(views().top_container_separator.get()))
    top.children.at(views().top_container_separator.get()).visibility = false;

  auto& sidebar =
      layout.children.at(views().vertical_tab_strip_region_view.get());
  const int old_sidebar_width = sidebar.bounds.width();
  sidebar.bounds = gfx::Rect(area.x(), top.bounds.bottom(), sidebar_width,
                             std::max(0, area.bottom() - top.bounds.bottom()));
  sidebar.visibility = !collapsed;
  for (auto* decoration :
       {static_cast<views::View*>(views().vertical_tab_strip_top_corner),
        static_cast<views::View*>(views().vertical_tab_strip_bottom_corner),
        views().main_shadow_overlay.get(),
        views().main_background_region.get()}) {
    if (decoration && layout.children.contains(decoration))
      layout.children.at(decoration).visibility = false;
  }
  auto& contents = layout.children.at(views().multi_contents_view.get());
  // Keep upstream side-panel width and infobar height, while removing the
  // horizontal toolbar allocation and adding the narrow colored page frame.
  const int dx = sidebar_width - old_sidebar_width;
  const int dy = area.y() + kPageInset - old_content_top;
  contents.bounds.Offset(dx, dy);
  contents.bounds.set_width(
      std::max(0, contents.bounds.width() - dx - kPageInset));
  contents.bounds.set_height(
      std::max(0, area.bottom() - kPageInset - contents.bounds.y()));
  if (views().infobar_container &&
      layout.children.contains(views().infobar_container.get())) {
    auto& infobar = layout.children.at(views().infobar_container.get());
    if (infobar.visibility.value_or(false)) {
      infobar.bounds.Offset(dx, dy);
      infobar.bounds.set_width(contents.bounds.width());
    }
  }
  for (auto* panel : {static_cast<views::View*>(views().side_panel.get()),
                      static_cast<views::View*>(
                          views().side_panel_animation_content.get())}) {
    if (!panel || !layout.children.contains(panel))
      continue;
    auto& panel_layout = layout.children.at(panel);
    if (panel_layout.bounds.IsEmpty())
      continue;
    const bool leading =
        panel_layout.bounds.x() < area.x() + old_sidebar_width + 10;
    panel_layout.bounds.Offset(leading ? dx : -kPageInset, dy);
    panel_layout.bounds.set_height(
        std::max(0, area.bottom() - kPageInset - panel_layout.bounds.y()));
  }
  return layout;
}

void ShellLayout::ConfigureTopContainerBackground(
    const BrowserLayoutParams& params,
    CustomCornersBackground* background) {
  BrowserViewTabbedLayoutImpl::ConfigureTopContainerBackground(params,
                                                               background);
  if (SidebarLayout())
    background->SetVisible(false);
}
void ShellLayout::DoPostLayoutVisualAdjustments(
    const BrowserLayoutParams& params) {
  BrowserViewTabbedLayoutImpl::DoPostLayoutVisualAdjustments(params);
  if (!SidebarLayout())
    return;
  const auto palette = Palette(
      browser_,
      views().browser_view->GetNativeTheme()->preferred_color_scheme() ==
          ui::NativeTheme::PreferredColorScheme::kDark);
  if (frame_color_ != palette.surface) {
    frame_color_ = palette.surface;
    views().browser_view->SetBackground(
        views::CreateSolidBackground(palette.surface));
  }
  for (auto* view :
       {views().toolbar.get(),
        static_cast<views::View*>(views().vertical_tab_strip_region_view)}) {
    if (auto* background = view->background()->AsA<CustomCornersBackground>())
      background->SetVisible(false);
  }
  views().multi_contents_view->SetBackgroundRadii(gfx::RoundedCornersF(10));
}
}  // namespace personal
