// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/organization_row.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"

namespace personal {
namespace {
class RowButton final : public views::LabelButton {
  METADATA_HEADER(RowButton, views::LabelButton)
 public:
  using LabelButton::label;
  RowButton(PressedCallback activate,
            std::u16string_view title,
            base::RepeatingClosure focus,
            base::RepeatingCallback<bool(const ui::KeyEvent&)> key,
            base::RepeatingClosure rename = {},
            base::RepeatingClosure drag_done = {})
      : LabelButton(std::move(activate), title),
        focus_(std::move(focus)),
        key_(std::move(key)),
        rename_(std::move(rename)),
        drag_done_(std::move(drag_done)) {}
  void OnFocus() override {
    LabelButton::OnFocus();
    focus_.Run();
  }
  void OnBlur() override {
    LabelButton::OnBlur();
    focus_.Run();
  }
  bool OnKeyPressed(const ui::KeyEvent& event) override {
    return (key_ && key_.Run(event)) || LabelButton::OnKeyPressed(event);
  }
  bool OnMousePressed(const ui::MouseEvent& event) override {
    if (rename_ && event.IsOnlyLeftMouseButton() &&
        event.GetClickCount() == 2) {
      rename_.Run();
      return true;
    }
    return LabelButton::OnMousePressed(event);
  }
  void OnDragDone() override {
    LabelButton::OnDragDone();
    if (drag_done_)
      drag_done_.Run();
  }

 private:
  base::RepeatingClosure focus_;
  base::RepeatingCallback<bool(const ui::KeyEvent&)> key_;
  base::RepeatingClosure rename_, drag_done_;
};
BEGIN_METADATA(RowButton)
END_METADATA

class RenameField final : public views::Textfield {
  METADATA_HEADER(RenameField, views::Textfield)
 public:
  explicit RenameField(base::RepeatingClosure blur) : blur_(std::move(blur)) {}
  void OnBlur() override {
    Textfield::OnBlur();
    blur_.Run();
  }

 private:
  base::RepeatingClosure blur_;
};
BEGIN_METADATA(RenameField)
END_METADATA
}  // namespace

OrganizationRow::OrganizationRow(std::u16string title,
                                 ui::ImageModel icon,
                                 int depth,
                                 bool folder,
                                 bool selected,
                                 bool collapsed,
                                 ShellPalette palette,
                                 OrganizationRowActions actions,
                                 Presentation presentation)
    : title_(std::move(title)),
      selected_(selected),
      split_segment_(presentation == Presentation::kSplitSegment),
      palette_(palette),
      actions_(std::move(actions)) {
  if (split_segment_)
    SetPreferredSize(gfx::Size(0, 32));  // Equal flex bases for the two halves.
  SetNotifyEnterExitOnChild(true);
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::TLBR(0, split_segment_ ? 0 : 4 + depth * 18, 0,
                        split_segment_ ? 2 : 4),
      0));
  auto focus = base::BindRepeating(&OrganizationRow::UpdateSurface,
                                   weak_factory_.GetWeakPtr());
  if (folder) {
    disclosure_ = AddChildView(std::make_unique<RowButton>(
        actions_.activate, u"", focus,
        base::RepeatingCallback<bool(const ui::KeyEvent&)>()));
    disclosure_->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromVectorIcon(
            collapsed ? vector_icons::kKeyboardArrowRightFlippableIcon
                      : vector_icons::kKeyboardArrowDownIcon,
            palette_.muted, 12));
    disclosure_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    disclosure_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    disclosure_->SetMinSize(gfx::Size(16, 32));
    disclosure_->SetMaxSize(gfx::Size(16, 32));
    disclosure_->GetViewAccessibility().SetName(
        (collapsed ? u"Expand " : u"Collapse ") + title_);
    disclosure_->SetTooltipText((collapsed ? u"Expand " : u"Collapse ") +
                                title_);
  } else {
    // Reserve the same disclosure column for every tab. The split group's
    // outer 4-point inset supplies the normal row's leading inset, so its
    // segments start at zero above. Icons and titles then align at each depth.
    auto* indent = AddChildView(std::make_unique<views::View>());
    indent->SetPreferredSize(gfx::Size(16, 1));
  }
  auto button = std::make_unique<RowButton>(actions_.activate, title_, focus,
                                            actions_.key, actions_.begin_rename,
                                            actions_.drag_done);
  if (actions_.open_copy) {
    button->SetCallback(base::BindRepeating(
        [](base::RepeatingClosure activate, base::RepeatingClosure copy,
           const ui::Event& event) {
          if (event.IsMouseEvent() && event.IsAltDown()) {
            copy.Run();
          } else {
            activate.Run();
          }
        },
        actions_.activate, actions_.open_copy));
  }
  // Leave the favicon column blank on a miss. Titles stay aligned as
  // Chromium learns new icons, including inside a split row.
  button->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::TLBR(0, icon.IsEmpty() ? 29 : 4, 0, 4)));
  button->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  button->SetMinSize(gfx::Size(0, split_segment_ ? 32 : 36));
  button->SetImageLabelSpacing(9);
  button->SetImageModel(views::Button::STATE_NORMAL, icon);
  button->SetTooltipText(title_);
  button->label()->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(1));
  button->set_context_menu_controller(actions_.context);
  button->set_drag_controller(actions_.drag);
  if (folder) {
    button->label()->SetFontList(button->label()->font_list().DeriveWithWeight(
        gfx::Font::Weight::MEDIUM));
    if (collapsed)
      button->GetViewAccessibility().SetIsCollapsed();
    else
      button->GetViewAccessibility().SetIsExpanded();
  } else
    button->GetViewAccessibility().SetIsSelected(selected);
  button_ = AddChildView(std::move(button));
  layout->SetFlexForView(button_, 1);
  if (!folder && actions_.close) {
    close_ = AddChildView(std::make_unique<RowButton>(
        actions_.close, u"×", focus,
        base::RepeatingCallback<bool(const ui::KeyEvent&)>()));
    close_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    close_->SetLabelStyle(views::style::STYLE_BODY_1);
    close_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    close_->SetMinSize(gfx::Size(split_segment_ ? 20 : 24, 28));
    close_->SetMaxSize(gfx::Size(split_segment_ ? 20 : 24, 28));
    close_->SetTooltipText(u"Close tab");
    close_->GetViewAccessibility().SetName(u"Close " + title_);
  }
  UpdateSurface();
}
OrganizationRow::~OrganizationRow() = default;
views::View* OrganizationRow::button() const {
  return button_;
}
bool OrganizationRow::MatchesTemporaryTab(std::u16string_view title,
                                          const ui::ImageModel& icon,
                                          bool selected,
                                          const ShellPalette& palette) const {
  return !editor_ && !other_window_ && !smart_name_ && !split_segment_ &&
         close_ && drop_indicator_ == DropIndicator::kNone &&
         selected_ == selected && palette_ == palette && title_ == title &&
         button_->GetImageModel(views::Button::STATE_NORMAL) == icon;
}
bool OrganizationRow::ContainsFocus() const {
  return button_->HasFocus() || (close_ && close_->HasFocus()) ||
         (disclosure_ && disclosure_->HasFocus()) ||
         (editor_ && editor_->HasFocus());
}
void OrganizationRow::StartEditing(const std::u16string& original) {
  if (editor_)
    return;
  button_->SetVisible(false);
  if (close_)
    close_->SetVisible(false);
  auto field = std::make_unique<RenameField>(base::BindRepeating(
      &OrganizationRow::FinishEditing, weak_factory_.GetWeakPtr(), true));
  field->SetController(this);
  field->SetText(original);
  field->GetViewAccessibility().SetName(u"Rename " + original);
  field->SetBackgroundColor(palette_.selected);
  field->SetColor(palette_.ink);
  field->SetPreferredSize(gfx::Size(0, 36));
  editor_ = AddChildView(std::move(field));
  static_cast<views::BoxLayout*>(GetLayoutManager())
      ->SetFlexForView(editor_, 1);
  editor_->RequestFocus();
  editor_->SelectAll(false);
  UpdateSurface();
}
void OrganizationRow::FinishEditing(bool commit) {
  if (!editor_ || finishing_edit_)
    return;
  finishing_edit_ = true;
  if (commit &&
      !actions_.commit_rename.Run(std::u16string(editor_->GetText()))) {
    finishing_edit_ = false;
    return;
  }
  if (!commit)
    actions_.cancel_rename.Run();
}
bool OrganizationRow::HandleKeyEvent(views::Textfield*,
                                     const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed)
    return false;
  if (event.key_code() == ui::VKEY_RETURN ||
      event.key_code() == ui::VKEY_ESCAPE) {
    FinishEditing(event.key_code() == ui::VKEY_RETURN);
    return true;
  }
  return false;
}
void OrganizationRow::OnMouseEntered(const ui::MouseEvent&) {
  hovered_ = true;
  UpdateSurface();
}
void OrganizationRow::OnMouseExited(const ui::MouseEvent&) {
  hovered_ = false;
  UpdateSurface();
}
void OrganizationRow::MarkOtherWindow() {
  other_window_ = true;
  button_->GetViewAccessibility().SetDescription(
      u"Selected in the other window.");
  SchedulePaint();
}
void OrganizationRow::SetSmartNameHint(std::u16string_view original) {
  smart_name_ = true;
  const auto description =
      u"Smart name · Original title: " + std::u16string(original);
  button_->GetViewAccessibility().SetName(title_);
  button_->GetViewAccessibility().SetDescription(description);
  SchedulePaint();
}

void OrganizationRow::UpdateSurface() {
  const bool focused = ContainsFocus();
  if (smart_name_)
    SchedulePaint();
  const auto surface =
      (selected_ || drop_indicator_ == DropIndicator::kSplit)
          ? (split_segment_ ? palette_.hover : palette_.selected)
          : (hovered_ || focused ? palette_.hover : palette_.surface);
  SetBackground(views::CreateRoundedRectBackground(surface, 8));
  button_->SetEnabledTextColors(palette_.ink);
  static_cast<RowButton*>(button_.get())->label()->SetBackgroundColor(surface);
  if (close_) {
    close_->SetEnabledTextColors(
        split_segment_ || selected_ || hovered_ || focused ? palette_.muted
                                                           : surface);
    static_cast<RowButton*>(close_.get())->label()->SetBackgroundColor(surface);
  }
}
void OrganizationRow::SetDropIndicator(DropIndicator indicator) {
  if (drop_indicator_ == indicator)
    return;
  drop_indicator_ = indicator;
  UpdateSurface();
  SchedulePaint();
}
void OrganizationRow::OnPaintBorder(gfx::Canvas* canvas) {
  View::OnPaintBorder(canvas);
  if (other_window_ && button_->GetVisible()) {
    cc::PaintFlags outline;
    outline.setColor(palette_.accent);
    outline.setStyle(cc::PaintFlags::kStroke_Style);
    outline.setStrokeWidth(1.25f);
    outline.setAntiAlias(true);
    const int x = button_->x() - 13;
    const int y = (height() - 8) / 2;
    canvas->DrawRoundRect(gfx::Rect(x, y, 10, 8), 2, outline);
    canvas->DrawLine(gfx::Point(x, y + 3), gfx::Point(x + 10, y + 3), outline);
  }
  // Use the existing disclosure gutter. No text, favicon or hit target moves.
  if (smart_name_ && button_->GetVisible() &&
      (selected_ || hovered_ || ContainsFocus())) {
    cc::PaintFlags mark;
    mark.setColor(palette_.accent);
    mark.setAntiAlias(true);
    canvas->Save();
    canvas->Translate(gfx::Vector2d(button_->x() - 8, height() / 2));
    gfx::Transform rotation;
    rotation.Rotate(45);
    canvas->Transform(rotation);
    canvas->DrawRect(gfx::Rect(-2, -2, 4, 4), mark);
    canvas->Restore();
  }
  if (drop_indicator_ == DropIndicator::kNone)
    return;
  cc::PaintFlags flags;
  flags.setColor(palette_.muted);
  flags.setAntiAlias(true);
  if (drop_indicator_ == DropIndicator::kInside ||
      drop_indicator_ == DropIndicator::kSplit) {
    flags.setStyle(cc::PaintFlags::kStroke_Style);
    flags.setStrokeWidth(1.5f);
    auto bounds = gfx::RectF(GetLocalBounds());
    bounds.Inset(1);
    canvas->DrawRoundRect(bounds, 8, flags);
    if (drop_indicator_ == DropIndicator::kSplit)
      canvas->DrawLine(gfx::Point(width() / 2, 5),
                       gfx::Point(width() / 2, height() - 5), flags);
  } else {
    canvas->DrawRect(
        gfx::Rect(4,
                  drop_indicator_ == DropIndicator::kBefore ? 0 : height() - 2,
                  std::max(0, width() - 8), 2),
        flags);
  }
}
BEGIN_METADATA(OrganizationRow)
END_METADATA
}  // namespace personal
