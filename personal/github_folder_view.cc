// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/github_folder_view.h"
#include <algorithm>
#include "base/functional/bind.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/time/time.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/performance_manager/public/graph/page_node.h"
#include "components/performance_manager/public/performance_manager.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "personal/github_folder.h"
#include "personal/github_pr_row.h"
#include "personal/identity.h"
#include "personal/workspace.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/base/window_open_disposition.h"
#include "ui/gfx/animation/animation.h"
#include "ui/gfx/color_utils.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/throbber.h"
#include "ui/views/layout/box_layout.h"
namespace personal {
namespace {
std::unique_ptr<views::LabelButton> Button(std::u16string_view text,
                                           base::RepeatingClosure action) {
  auto b = std::make_unique<views::LabelButton>(std::move(action), text);
  b->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  b->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
  b->SetMinSize(gfx::Size(0, 30));
  b->SetFocusRingCornerRadius(7);
  return b;
}
class FolderButton final : public views::LabelButton {
  METADATA_HEADER(FolderButton, views::LabelButton)
 public:
  explicit FolderButton(PressedCallback action)
      : LabelButton(std::move(action), u"Pull Requests") {
    label()->SetFontList(
        label()->font_list().DeriveWithSizeDelta(1).DeriveWithWeight(
            gfx::Font::Weight::MEDIUM));
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetImageLabelSpacing(9);
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
    SetMinSize(gfx::Size(0, 36));
    SetFocusRingCornerRadius(8);
  }
};
BEGIN_METADATA(FolderButton)
END_METADATA
bool MatchesPR(const GURL& url, const GURL& target) {
  return url.DeprecatedGetOriginAsURL() == target.DeprecatedGetOriginAsURL() &&
         (url.path() == target.path() ||
          url.path().starts_with(std::string(target.path()) + "/"));
}
}  // namespace
GitHubFolderView::GitHubFolderView(
    BrowserWindowInterface* browser,
    base::RepeatingCallback<bool(const std::string&)> has_explicit_placement)
    : browser_(browser),
      has_explicit_placement_(std::move(has_explicit_placement)),
      folder_(GitHubFolder::ForProfile(browser->GetProfile())) {
  if (!folder_) {
    SetVisible(false);
    return;
  }
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(3, 0), 1));
  auto* top = AddChildView(std::make_unique<views::View>());
  auto* layout = top->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal));
  header_ =
      top->AddChildView(std::make_unique<FolderButton>(base::BindRepeating(
          [](GitHubFolderView* self) {
            self->folder_->ToggleCollapsed(self->space_);
          },
          base::Unretained(this))));
  header_->set_context_menu_controller(this);
  layout->SetFlexForView(header_, 1);
  assignments_ = top->AddChildView(
      Button(u"", base::BindRepeating(
                      [](GitHubFolderView* self) {
                        self->folder_->ToggleAssignments(self->space_);
                      },
                      base::Unretained(this))));
  assignments_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  assignments_->SetPreferredSize(gfx::Size(32, 32));
  auto* status = top->AddChildView(std::make_unique<views::View>());
  status->SetPreferredSize(gfx::Size(32, 36));
  auto* status_layout = status->SetLayoutManager(
      std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal));
  status_layout->set_main_axis_alignment(
      views::BoxLayout::MainAxisAlignment::kCenter);
  status_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  refresh_ = status->AddChildView(Button(
      u"↻", base::BindRepeating(&GitHubFolderView::RequestRefresh,
                                base::Unretained(this))));
  refresh_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  refresh_->SetLabelStyle(views::style::STYLE_BODY_1);
  refresh_->SetTooltipText(u"Refresh pull requests");
  refresh_->GetViewAccessibility().SetName(u"Refresh pull requests");
  key_ = status->AddChildView(Button(
      u"", base::BindRepeating(&GitHubFolderView::Open,
                                base::Unretained(this),
                                std::string("https://github.com/login"))));
  key_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  key_->SetTooltipText(u"Sign in to GitHub for Pull Requests");
  key_->GetViewAccessibility().SetName(
      u"Sign in to GitHub for Pull Requests");
  key_->SetVisible(false);
  throbber_ = status->AddChildView(std::make_unique<views::Throbber>(14));
  throbber_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
  throbber_->SetVisible(false);
  body_ = AddChildView(std::make_unique<views::View>());
  body_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::TLBR(0, 0, 4, 0),
      2));
  message_ = body_->AddChildView(std::make_unique<views::Label>());
  message_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  message_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(3, 8)));
  message_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
  results_ = body_->AddChildView(std::make_unique<views::View>());
  results_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
  changed_ = folder_->Observe(base::BindRepeating(
      &GitHubFolderView::QueueRefresh, weak_factory_.GetWeakPtr()));
  SetVisible(false);
}
GitHubFolderView::~GitHubFolderView() = default;
void GitHubFolderView::SetSpace(std::string space, ShellPalette palette) {
  if (!folder_)
    return;
  if (space_ != space) {
    refresh_feedback_timer_.Stop();
    showing_refresh_feedback_ = false;
  }
  space_ = std::move(space);
  palette_ = palette;
  Refresh();
}
bool GitHubFolderView::RepresentsTab(int index) const {
  if (!folder_ || !folder_->Enabled(space_) || folder_->Collapsed(space_))
    return false;
  auto* tabs = browser_->GetTabStripModel();
  if (index < 0 || index >= tabs->count() ||
      tabs->GetTabAtIndex(index)->IsPinned() ||
      has_explicit_placement_.Run(
          TabIdentity::ExistingId(tabs->GetWebContentsAt(index))))
    return false;
  const GURL url = tabs->GetWebContentsAt(index)->GetLastCommittedURL();
  for (const auto& item : folder_->items()) {
    const GURL target(item.url);
    // Filtered-out PRs must still be reachable as ordinary open tabs.
    if (item.AssignedOnly() && !folder_->IncludeAssignments(space_))
      continue;
    if (!MatchesPR(url, target))
      continue;
    for (int previous = 0; previous < index; ++previous)
      if (MatchesPR(tabs->GetWebContentsAt(previous)->GetLastCommittedURL(),
                    target))
        return false;
    return true;
  }
  return false;
}
void GitHubFolderView::QueueRefresh() {
  if (showing_refresh_feedback_ && !folder_->loading() &&
      !refresh_feedback_timer_.IsRunning()) {
    refresh_feedback_timer_.Start(
        FROM_HERE, base::Milliseconds(1200), this,
        &GitHubFolderView::HideRefreshFeedback);
  }
  if (queued_)
    return;
  queued_ = true;
  base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(&GitHubFolderView::Refresh, weak_factory_.GetWeakPtr()));
}
void GitHubFolderView::RequestRefresh() {
  if (!folder_ || folder_->loading())
    return;
  refresh_feedback_timer_.Stop();
  showing_refresh_feedback_ = true;
  folder_->Refresh();
  QueueRefresh();
}
void GitHubFolderView::HideRefreshFeedback() {
  showing_refresh_feedback_ = false;
  QueueRefresh();
}
int GitHubFolderView::OpenTab(std::string_view url) const {
  auto* tabs = browser_->GetTabStripModel();
  const GURL target(url);
  for (int i = 0; i < tabs->count(); ++i)
    if (MatchesPR(tabs->GetWebContentsAt(i)->GetLastCommittedURL(), target))
      return i;
  return TabStripModel::kNoTab;
}
void GitHubFolderView::Refresh() {
  queued_ = false;
  SetVisible(folder_ && folder_->Enabled(space_));
  if (!GetVisible())
    return;
  const bool collapsed = folder_->Collapsed(space_);
  header_->SetEnabledTextColors(palette_.ink);
  header_->SetImageModel(views::Button::STATE_NORMAL,
                         ui::ImageModel::FromVectorIcon(
                             collapsed ? vector_icons::kFolderFlippableIcon
                                       : vector_icons::kFolderOpenIcon,
                             palette_.ink, 20));
  std::string info = folder_->message();
  if (!folder_->login().empty()) {
    info = (folder_->connected() && !folder_->error() ? "Signed in as @"
                                                      : "Cached for @") +
           folder_->login() + "\n" + info;
  }
  header_->SetTooltipText(
      base::UTF8ToUTF16(info + "\nRight-click for GitHub actions."));
  header_->GetViewAccessibility().SetDescription(base::UTF8ToUTF16(info));
  if (collapsed)
    header_->GetViewAccessibility().SetIsCollapsed();
  else
    header_->GetViewAccessibility().SetIsExpanded();
  body_->SetVisible(!collapsed);
  const bool loading = folder_->loading();
  const bool sign_in = folder_->needs_sign_in() && !loading;
  const bool acknowledged =
      showing_refresh_feedback_ && !loading && !folder_->error();
  const bool spinning = loading && gfx::Animation::ShouldRenderRichAnimation();
  refresh_->SetVisible(!sign_in && !spinning && !acknowledged);
  refresh_->SetEnabled(!loading);
  refresh_->SetText(loading ? u"…" : u"↻");
  refresh_->GetViewAccessibility().SetName(
      loading ? u"Checking GitHub pull requests" : u"Refresh pull requests");
  const bool stale = folder_->error() && !loading && !sign_in;
  refresh_->SetEnabledTextColors(
      stale ? (color_utils::IsDark(palette_.surface) ? 0xffffcd89 : 0xff91501a)
            : palette_.muted);
  refresh_->SetTooltipText(base::UTF8ToUTF16("Refresh pull requests\n" + info));
  key_->SetVisible(sign_in);
  key_->SetImageModel(views::Button::STATE_NORMAL,
                      ui::ImageModel::FromVectorIcon(kKeyOldIcon,
                                                    palette_.ink, 18));
  throbber_->SetVisible(spinning || acknowledged);
  throbber_->GetViewAccessibility().SetName(
      acknowledged ? u"GitHub pull requests checked"
                   : u"Checking GitHub pull requests");
  if (spinning) {
    throbber_->SetChecked(false);
    throbber_->Start();
  } else {
    throbber_->Stop();
    throbber_->SetChecked(acknowledged);
  }
  const auto count =
      std::ranges::count_if(folder_->items(), &GitHubPullRequest::AssignedOnly);
  const bool include = folder_->IncludeAssignments(space_);
  assignments_->SetVisible(count > 0 && !collapsed && !sign_in);
  const auto filter =
      base::UTF8ToUTF16(std::string(include ? "Hide" : "Show") +
                        " assigned only (" + std::to_string(count) + ")");
  assignments_->GetViewAccessibility().SetName(filter);
  assignments_->SetTooltipText(
      filter + u"\nPRs assigned to you without a review request.");
  assignments_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(vector_icons::kTuneIcon,
                                     include ? palette_.accent : palette_.muted,
                                     16));
  assignments_->SetBackground(
      include ? views::CreateRoundedRectBackground(palette_.selected, 7)
              : nullptr);
  results_->RemoveAllChildViews();
  auto* tabs = browser_->GetTabStripModel();
  for (const auto& item : folder_->items()) {
    if (item.AssignedOnly() && !include)
      continue;
    const int open_index = OpenTab(item.url);
    const bool selected = open_index == tabs->active_index() &&
                          RepresentsTab(open_index);
    results_->AddChildView(std::make_unique<GitHubPRRow>(
        item, selected, open_index != TabStripModel::kNoTab, palette_,
        base::BindRepeating(&GitHubFolderView::Open, weak_factory_.GetWeakPtr(),
                            item.url),
        base::BindRepeating(&GitHubFolderView::Close,
                            weak_factory_.GetWeakPtr(), item.url)));
  }
  // Keep cached rows usable during outages. Only an empty list needs a caption.
  message_->SetVisible(!sign_in && !loading && results_->children().empty());
  message_->SetText(stale   ? u"Couldn’t refresh"
                    : count ? u"Only assigned PRs · use the filter"
                            : u"No open PRs here");
  message_->SetBackgroundColor(palette_.surface);
  message_->SetEnabledColor(palette_.muted);
  PreferredSizeChanged();
}
void GitHubFolderView::Open(std::string url) {
  if (!CanChangeTabLayout(browser_))
    return;
  const int i = OpenTab(url);
  if (i != TabStripModel::kNoTab) {
    browser_->GetTabStripModel()->ActivateTabAt(i);
    return;
  }
  content::OpenURLParams params(GURL(url), content::Referrer(),
                                WindowOpenDisposition::kNewForegroundTab,
                                ui::PAGE_TRANSITION_LINK, false);
  auto self = weak_factory_.GetWeakPtr();
  auto* tab = browser_->OpenURL(params, base::NullCallback());
  if (!self || !tab || !folder_)
    return;
  folder_->WatchOpenedPR(
      url, space_, tab->GetWeakPtr(),
      base::BindOnce(&GitHubFolderView::CloseFinishedPR, self, space_,
                     folder_->login(), url, tab->GetWeakPtr()));
}
void GitHubFolderView::CloseFinishedPR(
    std::string space,
    std::string login,
    std::string url,
    base::WeakPtr<content::WebContents> tab) {
  if (!tab || space != space_ || !folder_->Enabled(space) ||
      !folder_->connected() || login != folder_->login() ||
      !CanChangeTabLayout(browser_) || tab->IsBeingDestroyed() ||
      tab->IsLoading() || !MatchesPR(tab->GetLastCommittedURL(), GURL(url)) ||
      tab->IsBeingCaptured() || tab->IsCurrentlyAudible() ||
      tab->NeedToFireBeforeUnload())
    return;
  auto* tabs = browser_->GetTabStripModel();
  const int i = tabs->GetIndexOfWebContents(tab.get());
  // A tab the user took over is theirs, even after GitHub drops the result.
  if (i == TabStripModel::kNoTab || i == tabs->active_index() ||
      tabs->IsTabPinned(i) || tabs->IsTabBlocked(i) || tabs->GetSplitForTab(i) ||
      tabs->GetTabGroupForTab(i) ||
      has_explicit_placement_.Run(TabIdentity::ExistingId(tab.get())))
    return;
  auto page = performance_manager::PerformanceManager::
      GetPrimaryPageNodeForWebContents(tab.get());
  if (!page || page->HadUserEdits())
    return;
  tabs->CloseWebContentsAt(i, TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
}
void GitHubFolderView::Close(std::string url) {
  if (!CanChangeTabLayout(browser_))
    return;
  const int i = OpenTab(url);
  if (i != TabStripModel::kNoTab)
    browser_->GetTabStripModel()->CloseWebContentsAt(
        i, TabCloseTypes::CLOSE_USER_GESTURE |
               TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
}
void GitHubFolderView::ShowContextMenuForViewImpl(
    views::View*,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source) {
  menu_runner_.reset();
  menu_ = std::make_unique<ui::SimpleMenuModel>(this);
  menu_->AddItem(1, u"Open GitHub");
  menu_->AddItem(2, u"Refresh pull requests");
  menu_->AddSeparator(ui::NORMAL_SEPARATOR);
  menu_->AddItem(3, u"Hide this folder");
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_.get(), views::MenuRunner::CONTEXT_MENU);
  menu_runner_->RunMenuAt(GetWidget(), nullptr, gfx::Rect(point, gfx::Size()),
                          views::MenuAnchorPosition::kTopLeft, source);
}
void GitHubFolderView::ExecuteCommand(int command, int) {
  if (command == 1)
    Open("https://github.com/pulls");
  else if (command == 2)
    RequestRefresh();
  else if (command == 3)
    folder_->SetEnabled(space_, false);
}
BEGIN_METADATA(GitHubFolderView)
END_METADATA
}  // namespace personal
