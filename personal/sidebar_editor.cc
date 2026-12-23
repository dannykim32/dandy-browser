// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/sidebar_editor.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/events/event.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/checkbox.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"

namespace personal {
SidebarEditor::SidebarEditor(Accept accept, base::RepeatingClosure cancel)
    : accept_(std::move(accept)), cancel_(std::move(cancel)) {
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 9), 8));
  title_ = AddChildView(std::make_unique<views::Label>());
  title_->SetMultiLine(true);
  title_->SetMaxLines(3);
  title_->SetAllowCharacterBreak(true);
  title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title_->SetFontList(
      gfx::FontList().DeriveWithSizeDelta(1).DeriveWithWeight(
          gfx::Font::Weight::MEDIUM));
  name_ = AddChildView(std::make_unique<views::Textfield>());
  name_->SetController(this);
  name_->SetPreferredSize(gfx::Size(0, 34));
  share_ = AddChildView(std::make_unique<views::Checkbox>(
      u"", base::BindRepeating(&SidebarEditor::UpdateAccountNote,
                               weak_factory_.GetWeakPtr())));
  share_->SetMultiLine(true);
  account_note_ = AddChildView(std::make_unique<views::Label>());
  account_note_->SetMultiLine(true);
  account_note_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  error_ = AddChildView(std::make_unique<views::Label>());
  error_->SetMultiLine(true);
  error_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  error_->GetViewAccessibility().SetRole(ax::mojom::Role::kAlert);
  error_->SetVisible(false);
  auto* buttons = AddChildView(std::make_unique<views::View>());
  auto* layout = buttons->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
  accept_button_ = buttons->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&SidebarEditor::Submit, weak_factory_.GetWeakPtr()),
      u"Create space"));
  cancel_button_ = buttons->AddChildView(
      std::make_unique<views::LabelButton>(cancel_, u"Cancel"));
  for (auto* button : {accept_button_.get(), cancel_button_.get()}) {
    button->SetFocusBehavior(FocusBehavior::ALWAYS);
    button->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    button->SetLabelStyle(views::style::STYLE_BODY_3_MEDIUM);
    button->SetMinSize(gfx::Size(0, 32));
    button->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
    layout->SetFlexForView(button, 1);
  }
  SetVisible(false);
}
SidebarEditor::~SidebarEditor() = default;

void SidebarEditor::Open(Purpose purpose,
                         std::u16string_view name,
                         std::u16string accounts) {
  purpose_ = purpose;
  accounts_ = std::move(accounts);
  const bool creating = purpose == Purpose::kNewSpace;
  const bool pinned = purpose == Purpose::kRenamePinnedTab;
  title_->SetText(creating ? u"New space"
                  : pinned ? u"Rename pinned tab"
                           : u"Rename space");
  title_->SetTooltipText(u"");
  name_->SetVisible(true);
  name_->SetText(name);
  name_->SetPlaceholderText(pinned ? u"Tab name" : u"Space name");
  name_->GetViewAccessibility().SetName(pinned ? u"Pinned tab name"
                                               : u"Space name");
  share_->SetText(u"Use " + accounts_ + u" accounts");
  share_->SetChecked(false);
  share_->SetVisible(creating);
  account_note_->SetVisible(creating);
  UpdateAccountNote();
  accept_button_->SetVisible(true);
  cancel_button_->SetText(u"Cancel");
  SetPalette(palette_);
  accept_button_->SetText(creating ? u"Create space" : u"Save name");
  SetError(u"");
  SetVisible(true);
  FocusName();
  name_->SelectAll(false);
}
void SidebarEditor::Confirm(Purpose purpose,
                            std::u16string title,
                            std::u16string detail,
                            bool blocked) {
  purpose_ = purpose;
  title_->SetText(title);
  title_->SetTooltipText(title);
  name_->SetVisible(false);
  share_->SetVisible(false);
  account_note_->SetText(detail);
  account_note_->SetVisible(true);
  accept_button_->SetText(purpose == Purpose::kDeleteFolder ? u"Delete folder"
                                                            : u"Delete Space");
  accept_button_->SetVisible(!blocked);
  cancel_button_->SetText(blocked ? u"OK" : u"Cancel");
  SetPalette(palette_);
  SetError(u"");
  SetVisible(true);
  // Native menus restore the previous focus when their run loop exits.
  base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
      FROM_HERE, base::BindOnce(&SidebarEditor::FocusConfirmation,
                                weak_factory_.GetWeakPtr()));
}
void SidebarEditor::FocusConfirmation() {
  if (GetVisible() && !name_->GetVisible())
    cancel_button_->RequestFocus();
}
bool SidebarEditor::OnKeyPressed(const ui::KeyEvent& event) {
  if (event.key_code() != ui::VKEY_ESCAPE)
    return false;
  cancel_.Run();
  return true;
}
void SidebarEditor::SetPalette(ShellPalette palette) {
  palette_ = palette;
  const bool deleting =
      purpose_ == Purpose::kDeleteSpace || purpose_ == Purpose::kDeleteFolder;
  const bool dark = color_utils::IsDark(palette.surface);
  const SkColor warning = dark ? 0xffffb8b0 : 0xff9c2925;
  const SkColor surface =
      deleting ? (dark ? 0xff392826 : 0xfffff6f3) : palette.hover;
  SetBackground(views::CreateRoundedRectBackground(surface, 10));
  SetBorder(deleting ? views::CreateRoundedRectBorder(
                           1, 10, dark ? 0xff995751 : 0xffd88e84)
                     : nullptr);
  for (auto* label : {title_.get(), account_note_.get(), error_.get()}) {
    label->SetBackgroundColor(surface);
    label->SetEnabledColor((label == title_ && deleting) || label == error_
                               ? warning
                           : label == title_ || deleting ? palette.ink
                                                         : palette.muted);
  }
  share_->SetEnabledTextColors(palette.ink);
  accept_button_->SetEnabledTextColors(deleting ? SK_ColorWHITE : palette.ink);
  accept_button_->SetBackground(views::CreateRoundedRectBackground(
      deleting ? 0xffb42320 : palette.selected, 7));
  cancel_button_->SetEnabledTextColors(deleting ? palette.ink : palette.muted);
}
void SidebarEditor::SetError(std::u16string_view error) {
  error_->SetText(error);
  error_->SetVisible(!error.empty());
}
void SidebarEditor::FocusName() {
  if (name_->GetVisible())
    name_->RequestFocus();
  else
    cancel_button_->RequestFocus();
}
void SidebarEditor::UpdateAccountNote() {
  account_note_->SetText(share_->GetChecked()
                             ? u"Logins and extensions are shared with " +
                                   accounts_ + u"."
                             : u"Starts with separate logins and extensions.");
}
void SidebarEditor::Submit() {
  if (!accept_.Run(purpose_, std::u16string(name_->GetText()),
                   share_->GetChecked()))
    FocusName();
}
bool SidebarEditor::HandleKeyEvent(views::Textfield*,
                                   const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed)
    return false;
  if (event.key_code() == ui::VKEY_RETURN) {
    Submit();
    return true;
  }
  if (event.key_code() == ui::VKEY_ESCAPE) {
    cancel_.Run();
    return true;
  }
  return false;
}
BEGIN_METADATA(SidebarEditor)
END_METADATA
}  // namespace personal
