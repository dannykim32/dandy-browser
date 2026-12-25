// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_ORGANIZATION_ROW_H_
#define PERSONAL_ORGANIZATION_ROW_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "personal/shell_style.h"
#include "ui/base/models/image_model.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

namespace views {
class ContextMenuController;
class DragController;
class Textfield;
class LabelButton;
}  // namespace views
namespace personal {
struct OrganizationRowActions {
  base::RepeatingClosure activate;
  base::RepeatingClosure open_copy;
  base::RepeatingClosure close;
  base::RepeatingClosure begin_rename;
  base::RepeatingCallback<bool(std::u16string)> commit_rename;
  base::RepeatingClosure cancel_rename;
  base::RepeatingCallback<bool(const ui::KeyEvent&)> key;
  base::RepeatingClosure drag_done;
  raw_ptr<views::ContextMenuController> context = nullptr;
  raw_ptr<views::DragController> drag = nullptr;
};

// Native row presentation and editing. The sidebar owns all durable state.
class OrganizationRow final : public views::View,
                              public views::TextfieldController {
  METADATA_HEADER(OrganizationRow, views::View)
 public:
  enum class Presentation { kNormal, kSplitSegment };
  enum class DropIndicator { kNone, kBefore, kInside, kAfter, kSplit };
  OrganizationRow(std::u16string title,
                  ui::ImageModel icon,
                  int depth,
                  bool folder,
                  bool selected,
                  bool collapsed,
                  ShellPalette palette,
                  OrganizationRowActions actions,
                  Presentation presentation = Presentation::kNormal);
  ~OrganizationRow() override;
  views::View* button() const;
  bool ContainsFocus() const;
  bool MatchesTemporaryTab(std::u16string_view title,
                           const ui::ImageModel& icon,
                           bool selected,
                           const ShellPalette& palette) const;
  void StartEditing(const std::u16string& original);
  void MarkOtherWindow();
  void SetSmartNameHint(std::u16string_view original);
  void SetDropIndicator(DropIndicator indicator);
  void OnMouseEntered(const ui::MouseEvent&) override;
  void OnMouseExited(const ui::MouseEvent&) override;
  bool HandleKeyEvent(views::Textfield*, const ui::KeyEvent&) override;

 private:
  void UpdateSurface();
  void FinishEditing(bool commit);
  void OnPaintBorder(gfx::Canvas* canvas) override;
  raw_ptr<views::LabelButton> button_ = nullptr;
  raw_ptr<views::LabelButton> close_ = nullptr;
  raw_ptr<views::LabelButton> disclosure_ = nullptr;
  raw_ptr<views::Textfield> editor_ = nullptr;
  std::u16string title_;
  bool selected_;
  bool split_segment_;
  bool hovered_ = false;
  bool smart_name_ = false;
  bool other_window_ = false;
  bool finishing_edit_ = false;
  DropIndicator drop_indicator_ = DropIndicator::kNone;
  ShellPalette palette_;
  OrganizationRowActions actions_;
  base::WeakPtrFactory<OrganizationRow> weak_factory_{this};
};
}  // namespace personal
#endif
