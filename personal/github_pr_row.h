// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_GITHUB_PR_ROW_H_
#define PERSONAL_GITHUB_PR_ROW_H_
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "personal/shell_style.h"
#include "ui/views/view.h"
namespace views {
class Button;
class Label;
class LabelButton;
}  // namespace views
namespace personal {
struct GitHubPullRequest;
enum class GitHubSort;
// Compact title/author row using the shell's existing colors and focus
// behavior.
class GitHubPRRow final : public views::View {
  METADATA_HEADER(GitHubPRRow, views::View)
 public:
  GitHubPRRow(const GitHubPullRequest& item,
              GitHubSort sort,
              bool selected,
              bool open,
              ShellPalette palette,
              base::RepeatingClosure activate,
              base::RepeatingClosure close);
  ~GitHubPRRow() override;
  void OnMouseEntered(const ui::MouseEvent&) override;
  void OnMouseExited(const ui::MouseEvent&) override;

 private:
  void UpdateSurface();
  raw_ptr<views::Button> button_ = nullptr;
  raw_ptr<views::LabelButton> close_ = nullptr;
  raw_ptr<views::Label> title_ = nullptr, author_ = nullptr, detail_ = nullptr;
  ShellPalette palette_;
  bool selected_, open_, hovered_ = false;
  base::WeakPtrFactory<GitHubPRRow> weak_factory_{this};
};
}  // namespace personal
#endif
