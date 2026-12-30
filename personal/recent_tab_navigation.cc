// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/recent_tab_navigation.h"

#include <algorithm>
#include <utility>

#include "build/build_config.h"

#if BUILDFLAG(IS_MAC)
#include <CoreGraphics/CoreGraphics.h>
#elif BUILDFLAG(IS_WIN)
#include <windows.h>
#endif

#include "base/memory/ptr_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/shell_style.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/events/event.h"
#include "ui/gfx/font_list.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/event_monitor.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace personal {
struct RecentTabItem {
  std::u16string title;
  std::u16string host;
  ui::ImageModel icon;
  bool selected = false;
};

class RecentTabSwitcher final : public views::View {
 public:
  ~RecentTabSwitcher() override = default;

  static base::WeakPtr<RecentTabSwitcher> Show(
      BrowserWindowInterface* browser,
      const std::vector<RecentTabItem>& items) {
    auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    if (!browser_view || !browser_view->GetWidget())
      return {};
    const bool dark = browser_view->GetNativeTheme()->preferred_color_scheme() ==
                      ui::NativeTheme::PreferredColorScheme::kDark;
    auto* switcher = new RecentTabSwitcher(Palette(browser, dark));
    auto weak = switcher->weak_factory_.GetWeakPtr();
    auto* bubble = new views::BubbleDialogDelegate(
        /*anchor_view=*/nullptr, views::BubbleBorder::TOP_CENTER);
    const gfx::Rect bounds =
        browser_view->GetWidget()->GetWindowBoundsInScreen();
    const auto* toolbar = browser_view->GetViewByID(VIEW_ID_TOOLBAR);
    const int sidebar = toolbar ? toolbar->width() : kSidebarWidth;
    const int width = std::clamp(bounds.width() - 48, 280, 440);
    bubble->SetAnchorRect(gfx::Rect(ShellOverlayCenterX(bounds, sidebar, width),
                                    bounds.y() + 85, 1, 1));
    bubble->set_parent_window(browser_view->GetWidget()->GetNativeView());
    bubble->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    bubble->SetShowCloseButton(false);
    bubble->SetAccessibleTitle(u"Recent tabs");
    bubble->SetShowTitle(false);
    bubble->set_margins(gfx::Insets());
    bubble->set_corner_radius(14);
    bubble->SetBackgroundColor(switcher->palette_.surface);
    bubble->set_fixed_width(width);
    bubble->set_close_on_deactivate(false);
    switcher->bubble_ = bubble;
    bubble->SetContentsView(base::WrapUnique(switcher));
    auto* widget = views::BubbleDialogDelegate::CreateBubbleDeprecated(
        bubble, views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
    switcher->Update(items);
    widget->ShowInactive();
    return weak;
  }

  void Update(const std::vector<RecentTabItem>& items) {
    RemoveAllChildViews();
    auto* heading =
        AddChildView(std::make_unique<views::Label>(u"Recent tabs"));
    heading->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    heading->SetEnabledColor(palette_.muted);
    heading->SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
    heading->SetBorder(views::CreateEmptyBorder(
        gfx::Insets::TLBR(0, 9, 5, 0)));
    for (const auto& item : items) {
      auto* row = AddChildView(std::make_unique<views::View>());
      auto* row_layout = row->SetLayoutManager(
          std::make_unique<views::BoxLayout>(
              views::BoxLayout::Orientation::kHorizontal,
              gfx::Insets::VH(5, 10), 10));
      row->SetPreferredSize(gfx::Size(336, 46));
      if (item.selected)
        row->SetBackground(views::CreateRoundedRectBackground(
            palette_.selected, 9));
      row->GetViewAccessibility().SetRole(ax::mojom::Role::kListBoxOption);
      row->GetViewAccessibility().SetName(item.title);
      row->GetViewAccessibility().SetDescription(item.host);
      row->SetTooltipText(item.title + u"\n" + item.host);
      row->GetViewAccessibility().SetIsSelected(item.selected);
      auto* icon =
          row->AddChildView(std::make_unique<views::ImageView>(item.icon));
      icon->SetImageSize(gfx::Size(16, 16));
      auto* labels = row->AddChildView(std::make_unique<views::View>());
      auto* lines = labels->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kVertical));
      lines->set_main_axis_alignment(
          views::BoxLayout::MainAxisAlignment::kCenter);
      auto* title = labels->AddChildView(
          std::make_unique<views::Label>(item.title));
      title->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
      title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      title->SetElideBehavior(gfx::ELIDE_MIDDLE);
      title->SetEnabledColor(palette_.ink);
      auto* host = labels->AddChildView(
          std::make_unique<views::Label>(item.host));
      host->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      host->SetElideBehavior(gfx::ELIDE_MIDDLE);
      host->SetEnabledColor(palette_.muted);
      host->SetFontList(gfx::FontList());
      row_layout->SetFlexForView(labels, 1);
    }
    if (bubble_)
      bubble_->SizeToContents();
  }

  void Close() {
    if (GetWidget())
      GetWidget()->Close();
  }

 private:
  explicit RecentTabSwitcher(ShellPalette palette) : palette_(palette) {
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets::TLBR(12, 12, 12, 12), 2));
  }
  const ShellPalette palette_;
  raw_ptr<views::BubbleDialogDelegate> bubble_ = nullptr;
  base::WeakPtrFactory<RecentTabSwitcher> weak_factory_{this};
};

RecentTabNavigation::RecentTabNavigation(BrowserWindowInterface* browser,
                                         views::View* owner,
                                         TitleCallback title)
    : browser_(browser), owner_(owner), title_(std::move(title)) {}

RecentTabNavigation::~RecentTabNavigation() {
  cycle_timer_.Stop();
  event_monitor_.reset();
  if (switcher_)
    switcher_->Close();
}

void RecentTabNavigation::OnEvent(const ui::Event& event) {
  if (!cycle_ids_.empty() &&
      event.type() == ui::EventType::kKeyReleased &&
      !event.IsControlDown()) {
    Finish();
  }
}

int RecentTabNavigation::ResolveTab(const std::string& id) const {
  auto* tabs = browser_->GetTabStripModel();
  for (int index = 0; index < tabs->count(); ++index) {
    if (TabIdentity::ExistingId(tabs->GetWebContentsAt(index)) == id)
      return index;
  }
  return -1;
}

void RecentTabNavigation::Promote(const std::string& id) {
  if (id.empty())
    return;
  std::erase(recent_ids_, id);
  recent_ids_.insert(recent_ids_.begin(), id);
  // A space snapshot, and therefore the command bar, is capped at 512 tabs.
  // Keep closed-tab history from growing without bound between switch cycles.
  if (recent_ids_.size() > 512)
    recent_ids_.resize(512);
}

void RecentTabNavigation::Finish() {
  cycle_timer_.Stop();
  event_monitor_.reset();
  cycle_ids_.clear();
  if (switcher_) {
    switcher_->Close();
    switcher_.reset();
  }
  auto* contents = browser_->GetTabStripModel()->GetActiveWebContents();
  if (contents)
    Promote(TabIdentity::GetId(contents));
}

void RecentTabNavigation::RecordActiveTab() {
  auto* contents = browser_->GetTabStripModel()->GetActiveWebContents();
  const std::string id = contents ? TabIdentity::GetId(contents) : "";
  if (id == observed_active_id_)
    return;
  observed_active_id_ = id;
  if (!cycle_ids_.empty() && id == cycle_ids_[cycle_index_])
    return;
  cycle_timer_.Stop();
  event_monitor_.reset();
  cycle_ids_.clear();
  if (switcher_) {
    switcher_->Close();
    switcher_.reset();
  }
  Promote(id);
}

void RecentTabNavigation::CheckCycleTimeout() {
#if BUILDFLAG(IS_MAC)
  const bool held =
      CGEventSourceFlagsState(kCGEventSourceStateCombinedSessionState) &
      kCGEventFlagMaskControl;
#elif BUILDFLAG(IS_WIN)
  // The key-up can be delivered to another process after Alt+Tab.
  const bool held =
      browser_->IsActive() && (::GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
#else
  const bool held = false;
#endif
  if (held) {
    cycle_timer_.Start(FROM_HERE, base::Milliseconds(100), this,
                       &RecentTabNavigation::CheckCycleTimeout);
    return;
  }
  Finish();
}

void RecentTabNavigation::Cycle(bool previous) {
  RecordActiveTab();
  std::erase_if(recent_ids_,
                [&](const std::string& id) { return ResolveTab(id) < 0; });
  if (cycle_ids_.empty()) {
    if (recent_ids_.size() < 2)
      return;
    cycle_ids_ = recent_ids_;
    cycle_index_ = 0;
  }
  const size_t count = cycle_ids_.size();
  cycle_index_ = (cycle_index_ + (previous ? count - 1 : 1)) % count;
  const int index = ResolveTab(cycle_ids_[cycle_index_]);
  if (index < 0) {
    Finish();
    return;
  }
  browser_->GetTabStripModel()->ActivateTabAt(index);
  std::vector<RecentTabItem> items;
  const size_t first = cycle_index_ >= 6 ? cycle_index_ - 5 : 0;
  auto* tabs = browser_->GetTabStripModel();
  for (size_t i = first; i < cycle_ids_.size() && items.size() < 6; ++i) {
    const auto& id = cycle_ids_[i];
    const int item_index = ResolveTab(id);
    if (item_index < 0)
      continue;
    auto* contents = tabs->GetWebContentsAt(item_index);
    auto title = title_.Run(id);
    if (title.empty())
      title = contents->GetTitle();
    const GURL& url = contents->GetLastCommittedURL();
    const std::u16string host = base::UTF8ToUTF16(
        url.has_host() ? url.host() : url.scheme());
    items.push_back({title.empty() ? u"Untitled tab" : title, host,
                     CommittedSiteIcon(contents), i == cycle_index_});
  }
  if (switcher_)
    switcher_->Update(items);
  else
    switcher_ = RecentTabSwitcher::Show(browser_, items);
  if (!event_monitor_ && owner_->GetWidget()) {
    event_monitor_ = views::EventMonitor::CreateWindowMonitor(
        this, owner_->GetWidget()->GetNativeWindow(),
        {ui::EventType::kKeyReleased});
  }
  cycle_timer_.Start(FROM_HERE, base::Milliseconds(750), this,
                     &RecentTabNavigation::CheckCycleTimeout);
}

}  // namespace personal
