// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/github_pr_row.h"
#include "base/functional/bind.h"
#include "base/i18n/time_formatting.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_flags.h"
#include "personal/github_folder.h"
#include "personal/github_mark.h"
#include "third_party/skia/include/core/SkPath.h"
#include "third_party/skia/include/utils/SkParsePath.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/image/canvas_image_source.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/highlight_path_generator.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/layout/box_layout.h"
namespace personal {
namespace {
std::u16string Age(base::Time since) {
  const auto age = base::Time::Now() - since;
  if (age < base::Minutes(1))
    return u"now";
  if (age < base::Hours(1))
    return base::NumberToString16(age.InMinutes()) + u"m";
  if (age < base::Days(1))
    return base::NumberToString16(age.InHours()) + u"h";
  if (age < base::Days(14))
    return base::NumberToString16(age.InDays()) + u"d";
  if (age < base::Days(365))
    return base::NumberToString16(age.InDays() / 7) + u"w";
  return base::NumberToString16(age.InDays() / 365) + u"y";
}

std::u16string Status(GitHubStatus status) {
  switch (status) {
    case GitHubStatus::kDraft:
      return u"Draft";
    case GitHubStatus::kApproved:
      return u"Approved";
    case GitHubStatus::kReady:
      return u"Ready";
    case GitHubStatus::kUnknown:
      return {};
  }
}

class GitHubMark final : public gfx::CanvasImageSource {
 public:
  explicit GitHubMark(SkColor color)
      : CanvasImageSource(gfx::Size(18, 18)), color_(color) {}
  void Draw(gfx::Canvas* canvas) override {
    SkPath path;
    if (!SkParsePath::FromSVGString(kGitHubMarkPath, &path))
      return;
    cc::PaintFlags flags;
    flags.setColor(color_);
    flags.setAntiAlias(true);
    canvas->Save();
    canvas->Scale(18.0f / 24, 18.0f / 24);
    canvas->DrawPath(path, flags);
    canvas->Restore();
  }

 private:
  SkColor color_;
};
class PRButton final : public views::Button {
  METADATA_HEADER(PRButton, views::Button)
 public:
  PRButton(PressedCallback action, base::RepeatingClosure focus)
      : Button(std::move(action)), focus_(std::move(focus)) {}
  void OnFocus() override {
    Button::OnFocus();
    focus_.Run();
  }
  void OnBlur() override {
    Button::OnBlur();
    focus_.Run();
  }

 private:
  base::RepeatingClosure focus_;
};
BEGIN_METADATA(PRButton)
END_METADATA
class CloseButton final : public views::LabelButton {
  METADATA_HEADER(CloseButton, views::LabelButton)
 public:
  CloseButton(PressedCallback action, base::RepeatingClosure focus)
      : LabelButton(std::move(action), u"×"), focus_(std::move(focus)) {}
  using LabelButton::label;
  void OnFocus() override {
    LabelButton::OnFocus();
    focus_.Run();
  }
  void OnBlur() override {
    LabelButton::OnBlur();
    focus_.Run();
  }

 private:
  base::RepeatingClosure focus_;
};
BEGIN_METADATA(CloseButton)
END_METADATA
}  // namespace
GitHubPRRow::GitHubPRRow(const GitHubPullRequest& item,
                         GitHubSort sort,
                         bool selected,
                         bool open,
                         ShellPalette palette,
                         base::RepeatingClosure activate,
                         base::RepeatingClosure close)
    : palette_(palette), selected_(selected), open_(open) {
  SetNotifyEnterExitOnChild(true);
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::TLBR(0, 18, 0, 4), 0));
  auto focus = base::BindRepeating(&GitHubPRRow::UpdateSurface,
                                   weak_factory_.GetWeakPtr());
  auto button = std::make_unique<PRButton>(std::move(activate), focus);
  button->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(4, 6), 9));
  button->SetPreferredSize(gfx::Size(0, 44));
  views::InstallRoundRectHighlightPathGenerator(button.get(), gfx::Insets(), 8);
  auto* icon = button->AddChildView(
      std::make_unique<views::ImageView>(ui::ImageModel::FromImageSkia(
          gfx::CanvasImageSource::MakeImageSkia<GitHubMark>(palette.ink))));
  icon->SetCanProcessEventsWithinSubtree(false);
  auto* text = button->AddChildView(std::make_unique<views::View>());
  text->SetCanProcessEventsWithinSubtree(false);
  auto* lines = text->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical));
  lines->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  static_cast<views::BoxLayout*>(button->GetLayoutManager())
      ->SetFlexForView(text, 1);
  title_ = text->AddChildView(
      std::make_unique<views::Label>(base::UTF8ToUTF16(item.title)));
  auto* meta = text->AddChildView(std::make_unique<views::View>());
  auto* meta_layout = meta->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 5));
  author_ = meta->AddChildView(std::make_unique<views::Label>(base::UTF8ToUTF16(
      item.authored || item.author.empty() ? item.repository
                                           : "@" + item.author)));
  meta_layout->SetFlexForView(author_, 1);
  const bool waiting = sort == GitHubSort::kLongestReview &&
                       item.Section() == GitHubFilter::kReview;
  const auto since = waiting ? item.review_seen : item.created;
  auto detail = Status(item.status);
  std::u16string description =
      item.status == GitHubStatus::kReady ? u"Ready for review" : detail;
  if (!since.is_null()) {
    if (!detail.empty())
      detail += u" · ";
    detail += Age(since);
    if (!description.empty())
      description += u" · ";
    description += (waiting ? u"Review first seen " : u"Opened ") +
                   base::TimeFormatShortDateAndTime(since);
  }
  detail_ = meta->AddChildView(std::make_unique<views::Label>(detail));
  detail_->SetFontList(gfx::FontList().DeriveWithSizeDelta(-1));
  detail_->SetVisible(!detail.empty());
  detail_->SetEnabledColor(item.status == GitHubStatus::kApproved
                               ? palette_.accent
                               : palette_.muted);
  title_->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
  author_->SetFontList(gfx::FontList());
  for (auto* label : {title_.get(), author_.get()}) {
    label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    label->SetElideBehavior(gfx::ELIDE_TAIL);
    label->SetMultiLine(false);
  }
  button->SetTooltipText(
      base::UTF8ToUTF16(item.title + "\n" + item.repository + " #" +
                        std::to_string(item.number) +
                        (item.review ? " · Review requested" : "") +
                        (item.assigned ? " · Assigned" : "") +
                        (item.authored ? " · Authored by you" : "")) +
      (description.empty() ? std::u16string() : u"\n" + description));
  if (!description.empty())
    button->GetViewAccessibility().SetDescription(description);
  button->GetViewAccessibility().SetName(
      base::UTF8ToUTF16(item.title + ", " + item.repository + " #" +
                        std::to_string(item.number)));
  button->GetViewAccessibility().SetIsSelected(selected);
  button_ = AddChildView(std::move(button));
  layout->SetFlexForView(button_, 1);
  auto* close_slot = AddChildView(std::make_unique<views::View>());
  close_slot->SetPreferredSize(gfx::Size(24, 28));
  auto* close_layout = close_slot->SetLayoutManager(
      std::make_unique<views::BoxLayout>(views::BoxLayout::Orientation::kHorizontal));
  close_layout->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  close_ = close_slot->AddChildView(
      std::make_unique<CloseButton>(std::move(close), focus));
  close_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
  close_->SetLabelStyle(views::style::STYLE_BODY_1);
  close_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
  close_->SetMinSize(gfx::Size(24, 28));
  close_->SetMaxSize(gfx::Size(24, 28));
  close_->SetVisible(open);
  close_->SetEnabled(open);
  close_->SetText(open ? u"×" : u"");
  close_->SetTooltipText(u"Close PR tab");
  close_->GetViewAccessibility().SetName(u"Close PR tab: " +
                                         base::UTF8ToUTF16(item.title));
  UpdateSurface();
}
GitHubPRRow::~GitHubPRRow() = default;
void GitHubPRRow::OnMouseEntered(const ui::MouseEvent&) {
  hovered_ = true;
  UpdateSurface();
}
void GitHubPRRow::OnMouseExited(const ui::MouseEvent&) {
  hovered_ = false;
  UpdateSurface();
}
void GitHubPRRow::UpdateSurface() {
  if (!button_ || !close_)
    return;
  bool focus = button_->HasFocus() || close_->HasFocus();
  auto surface = selected_
                     ? palette_.selected
                     : (hovered_ || focus ? palette_.hover : palette_.surface);
  SetBackground(views::CreateRoundedRectBackground(surface, 8));
  title_->SetBackgroundColor(surface);
  author_->SetBackgroundColor(surface);
  detail_->SetBackgroundColor(surface);
  title_->SetEnabledColor(palette_.ink);
  author_->SetEnabledColor(palette_.muted);
  static_cast<CloseButton*>(close_.get())->label()->SetBackgroundColor(surface);
  close_->SetEnabledTextColors(
      open_ && (selected_ || hovered_ || focus) ? palette_.muted : surface);
}
BEGIN_METADATA(GitHubPRRow)
END_METADATA
}  // namespace personal
