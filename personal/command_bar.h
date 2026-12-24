// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_COMMAND_BAR_H_
#define PERSONAL_COMMAND_BAR_H_

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "ui/base/models/image_model.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/textfield/textfield_controller.h"

class BrowserWindowInterface;
namespace content {
class WebContents;
}  // namespace content

namespace views {
class BubbleDialogDelegate;
class Label;
class Textfield;
class View;
}  // namespace views

namespace personal {

enum class CommandBarAction {
  kNewTab,  // Empty Return in new-tab mode only.
  kAddSplit,
  kRemoveSplit,
  kMoveTab,
  kPinTab,
  kUnpinTab,
  kNewFolder,
  kNewSpace,
  kDuplicateTab,
  kRestoreTab,
  kSwitchSpace,
  kCopyURL,
  kFavorite,
  kResetPin,
  kQuickWindow,
  kBlankWindow,
  kIncognito,
  kSettings,
  kModelAccess,
};
// Shared availability is re-evaluated by both the palette and its owning
// sidebar handler. A stale action never falls back to another browser.
std::vector<CommandBarAction> AvailableCommandBarActions(
    BrowserWindowInterface* browser);
bool CanRunCommandBarAction(BrowserWindowInterface* browser,
                            CommandBarAction action);

class CommandActionButton;
class CommandTabButton;

class CommandBar final : public views::View, public views::TextfieldController {
 public:
  enum class Mode { kNewTab, kEditAddress };
  using ActionCallback = base::RepeatingCallback<void(CommandBarAction)>;

  static base::WeakPtr<CommandBar> Show(
      BrowserWindowInterface* browser,
      ActionCallback action,
      std::vector<std::string> recent_tab_ids = {},
      Mode mode = Mode::kNewTab);
  ~CommandBar() override;

  Mode mode() const { return mode_; }
  void FocusQuery();
  void SetQueryForTesting(std::u16string query);
  void SelectNextForTesting();
  void SubmitForTesting();

 private:
  CommandBar(BrowserWindowInterface* browser,
             ActionCallback action,
             std::vector<std::string> recent_tab_ids,
             Mode mode,
             int width);
  void Submit();
  void SubmitQuery();
  void RunAction(CommandBarAction action);
  void RunTab(std::string tab_id);
  void UpdateActions();
  void ShowCommands();
  void UpdateTabSuggestions(std::u16string_view query, bool show_recent);
  void MoveSelection(int direction);
  void UpdateSelection();
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override;
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;

  const raw_ptr<BrowserWindowInterface> browser_;
  const Mode mode_;
  base::WeakPtr<content::WebContents> address_target_;
  std::u16string initial_address_;
  ActionCallback action_;
  raw_ptr<views::BubbleDialogDelegate> bubble_ = nullptr;
  raw_ptr<views::Textfield> query_ = nullptr;
  raw_ptr<CommandActionButton> query_row_ = nullptr;
  raw_ptr<views::View> commands_ = nullptr;
  raw_ptr<views::Label> command_hint_ = nullptr;
  struct ActionRow {
    CommandBarAction action;
    raw_ptr<CommandActionButton> button;
    std::u16string_view keywords;
  };
  std::vector<ActionRow> action_rows_;
  class ActionModel;
  std::unique_ptr<ActionModel> action_model_;
  raw_ptr<views::Label> tabs_title_ = nullptr;
  raw_ptr<views::View> tabs_rows_ = nullptr;
  struct PageSuggestion {
    std::string id;
    std::u16string title;
    std::u16string url;
    std::u16string host;
    std::u16string location;
    bool open = true;
    ui::ImageModel icon;
    std::u16string search_title;
    std::u16string search_url;
    std::u16string search_location;
  };
  std::vector<PageSuggestion> pages_;
  std::vector<std::string> visible_tab_ids_;
  std::vector<raw_ptr<CommandTabButton>> tab_buttons_;
  int selected_action_index_ = -1;
  int selected_tab_index_ = -1;
  base::WeakPtrFactory<CommandBar> weak_factory_{this};
};

}  // namespace personal
#endif  // PERSONAL_COMMAND_BAR_H_
