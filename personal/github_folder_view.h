// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_GITHUB_FOLDER_VIEW_H_
#define PERSONAL_GITHUB_FOLDER_VIEW_H_
#include <memory>
#include <string>
#include <vector>
#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "personal/shell_style.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/view.h"
class BrowserWindowInterface;
namespace content {
class WebContents;
}
namespace views {
class Checkbox;
class Combobox;
class Label;
class LabelButton;
class MenuRunner;
class Throbber;
}  // namespace views
namespace personal {
class GitHubFolder;
enum class GitHubFilter;
class GitHubFolderView final : public views::View,
                               public views::ContextMenuController,
                               public ui::SimpleMenuModel::Delegate {
  METADATA_HEADER(GitHubFolderView, views::View)
 public:
  GitHubFolderView(
      BrowserWindowInterface* browser,
      base::RepeatingCallback<bool(const std::string&)> has_explicit_placement);
  ~GitHubFolderView() override;
  void SetSpace(std::string space, ShellPalette palette);
  // True when an expanded live result is the primary visible owner of this tab.
  bool RepresentsTab(int index) const;

 private:
  void Refresh();
  void QueueRefresh();
  void RequestRefresh();
  void HideRefreshFeedback();
  void Open(std::string url);
  void Close(std::string url);
  void CloseFinishedPR(std::string space,
                       std::string login,
                       std::string url,
                       base::WeakPtr<content::WebContents> tab);
  int OpenTab(std::string_view url) const;
  void ExecuteCommand(int command, int event_flags) override;
  void ShowContextMenuForViewImpl(views::View*,
                                  const gfx::Point&,
                                  ui::mojom::MenuSourceType) override;
  raw_ptr<BrowserWindowInterface> browser_;
  const base::RepeatingCallback<bool(const std::string&)>
      has_explicit_placement_;
  raw_ptr<GitHubFolder> folder_;
  raw_ptr<views::LabelButton> header_, refresh_, key_, settings_;
  raw_ptr<views::View> options_;
  raw_ptr<views::Combobox> sort_, activity_;
  raw_ptr<views::LabelButton> org_sign_in_;
  raw_ptr<views::Checkbox> grouping_, assignments_;
  raw_ptr<views::Throbber> throbber_;
  raw_ptr<views::View> body_;
  struct Section {
    GitHubFilter filter;
    std::u16string title;
    raw_ptr<views::LabelButton> header;
    raw_ptr<views::View> rows;
  };
  std::vector<Section> sections_;
  raw_ptr<views::Label> message_;
  std::string space_;
  ShellPalette palette_{};
  bool queued_ = false;
  bool showing_refresh_feedback_ = false;
  base::OneShotTimer refresh_feedback_timer_;
  base::CallbackListSubscription changed_;
  std::unique_ptr<ui::SimpleMenuModel> menu_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::WeakPtrFactory<GitHubFolderView> weak_factory_{this};
};
}  // namespace personal
#endif
