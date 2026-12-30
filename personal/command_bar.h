// Copyright 2026 Dandy Browser Authors.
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
#include "personal/tab_finder.h"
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
  kMirrorWindow,
  kIncognito,
  kDownloads,
  kSettings,
  kPrivacy,
  kEfficiency,
  kPerformance,
  kPasswords,
  kExtensions,
  kHistory,
  kDefaultBrowser,
  kDownloadSettings,
  kSiteSettings,
  kSearchEngine,
  kModelAccess,
  kSpaceOptions,
  kSpaceColor,
  kSpaceIcon,
  kAppearance,
  kImport,
  kAbout,
  kReportProblem,
  kTour,
  kWhatsNew,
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
  enum class Mode { kNewTab, kEditAddress, kFindTabs };
  using ActionCallback = base::RepeatingCallback<void(CommandBarAction)>;

  static base::WeakPtr<CommandBar> Show(
      BrowserWindowInterface* browser,
      ActionCallback action,
      std::vector<std::string> recent_tab_ids = {},
      Mode mode = Mode::kNewTab,
      const FinderLabel& label = {});
  ~CommandBar() override;

  bool Refocus(Mode mode);
  void FocusQuery();
  bool SuggestionsDoneForTesting() const;
  bool HasSuggestionForTesting(const std::string& url) const;
  void SetQueryForTesting(std::u16string query);
  void SelectNextForTesting();
  void SubmitForTesting();

 private:
  CommandBar(BrowserWindowInterface* browser,
             ActionCallback action,
             std::vector<std::string> recent_tab_ids,
             Mode mode,
             int width,
             const FinderLabel& label);
  void Submit();
  void SubmitQuery();
  void OpenSuggestion(size_t index);
  void ShowSuggestions();
  class AddressModel;
  std::unique_ptr<AddressModel> address_;
  void RunAction(CommandBarAction action);
  void RunTab(std::string tab_id);
  void UpdateActions();
  void ShowCommands();
  void ShowFinder();
  void SetFinder(bool enabled, std::u16string text);
  void ExitFinder();
  void ShowResultPage(size_t index);
  void ChangeResultPage(bool forward);
  void SplitSelected();
  bool CanSplitSelected() const;
  void UpdateTabSuggestions(std::u16string_view query, bool show_recent);
  void MoveSelection(int direction);
  void UpdateSelection();
  bool HandleKeyEvent(views::Textfield* sender,
                      const ui::KeyEvent& event) override;
  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& new_contents) override;

  const raw_ptr<BrowserWindowInterface> browser_;
  Mode mode_;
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
  };
  std::vector<ActionRow> action_rows_;
  class ActionModel;
  std::unique_ptr<ActionModel> action_model_;
  raw_ptr<views::Label> tabs_title_ = nullptr;
  raw_ptr<views::View> tabs_rows_ = nullptr;
  raw_ptr<views::View> result_header_ = nullptr;
  raw_ptr<views::View> scope_ = nullptr;
  raw_ptr<views::View> search_icon_ = nullptr;
  raw_ptr<views::View> find_tabs_ = nullptr;
  raw_ptr<views::View> split_selected_ = nullptr;
  raw_ptr<views::View> previous_ = nullptr;
  raw_ptr<views::View> next_ = nullptr;
  base::WeakPtr<content::WebContents> original_tab_;
  bool InFinder() const { return mode_ == Mode::kFindTabs; }
  std::vector<FinderPage> pages_;
  std::vector<size_t> matches_;
  size_t page_start_ = 0;
  std::vector<std::string> visible_tab_ids_;
  std::vector<raw_ptr<CommandTabButton>> tab_buttons_;
  int selected_action_index_ = -1;
  int selected_tab_index_ = -1;
  base::WeakPtrFactory<CommandBar> weak_factory_{this};
};

}  // namespace personal
#endif  // PERSONAL_COMMAND_BAR_H_
