// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SIDEBAR_EDITOR_H_
#define PERSONAL_SIDEBAR_EDITOR_H_

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "personal/shell_style.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/view.h"

namespace views {
class Checkbox;
class Label;
class LabelButton;
class Textfield;
}  // namespace views
namespace personal {
// Temporary native setup, separate from the browsing/organization controls.
class SidebarEditor final : public views::View,
                            public views::TextfieldController {
  METADATA_HEADER(SidebarEditor, views::View)

 public:
  enum class Purpose {
    kNewSpace,
    kRenameSpace,
    kRenamePinnedTab,
    kDeleteFolder,
    kDeleteSpace
  };
  using Accept = base::RepeatingCallback<bool(Purpose, std::u16string, bool)>;
  SidebarEditor(Accept accept, base::RepeatingClosure cancel);
  ~SidebarEditor() override;
  void Open(Purpose purpose,
            std::u16string_view name,
            std::u16string accounts = {});
  void Confirm(Purpose purpose,
               std::u16string title,
               std::u16string detail,
               bool blocked = false);
  void SetPalette(ShellPalette palette);
  void SetError(std::u16string_view error);
  void FocusName();
  bool HandleKeyEvent(views::Textfield*, const ui::KeyEvent&) override;

 private:
  void FocusConfirmation();
  bool OnKeyPressed(const ui::KeyEvent& event) override;
  void Submit();
  void UpdateAccountNote();
  raw_ptr<views::Label> title_ = nullptr;
  raw_ptr<views::Textfield> name_ = nullptr;
  raw_ptr<views::Checkbox> share_ = nullptr;
  raw_ptr<views::Label> account_note_ = nullptr;
  raw_ptr<views::Label> error_ = nullptr;
  raw_ptr<views::LabelButton> accept_button_ = nullptr;
  raw_ptr<views::LabelButton> cancel_button_ = nullptr;
  ShellPalette palette_{};
  Purpose purpose_ = Purpose::kNewSpace;
  std::u16string accounts_;
  Accept accept_;
  base::RepeatingClosure cancel_;
  base::WeakPtrFactory<SidebarEditor> weak_factory_{this};
};
}  // namespace personal
#endif
