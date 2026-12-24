// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/command_bar.h"

#include <algorithm>
#include <array>
#include <optional>
#include <unordered_map>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ref.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/omnibox/browser/location_bar_model.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "personal/browser_snapshot.h"
#include "personal/command_bar_navigation.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/saved_pages.h"
#include "personal/shell_style.h"
#include "personal/split_view.h"
#include "personal/workspace.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/events/event.h"
#include "ui/gfx/render_text.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace personal {
namespace {
constexpr size_t kMaxResults = 5;
constexpr int kBarInset = 12;
constexpr int kFieldInset = 13;
constexpr int kSearchIconSize = 18;
constexpr int kIconGap = 10;

class AddressField final : public views::Textfield {
  METADATA_HEADER(AddressField, views::Textfield)

 public:
  AddressField() {
    GetRenderText()->SetDirectionalityMode(gfx::DIRECTIONALITY_AS_URL);
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
  }
};

BEGIN_METADATA(AddressField)
END_METADATA

// Only Dandy's temporary link window can use the editor without a sidebar.
// It never gains access to Space actions, tab suggestions or new-tab mode.
bool CanUseBar(BrowserWindowInterface* browser, CommandBar::Mode mode) {
  if (!browser || browser->IsDeleteScheduled())
    return false;
  if (browser->GetType() != BrowserWindowInterface::TYPE_POPUP)
    return UseShell(browser) && CanChangeTabLayout(browser);
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  return mode == CommandBar::Mode::kEditAddress && view &&
         view->GetProperty(kExternalLinkPreviewKey) && view->GetWidget() &&
         view->GetWidget()->IsVisible();
}

std::u16string CurrentAddress(BrowserWindowInterface* browser) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  auto* location = view->GetLocationBar();
  auto* model = location ? location->GetLocationBarModel() : nullptr;
  GURL url;
  if (view->GetProperty(kExternalLinkPreviewKey)) {
    url = browser->GetTabStripModel()->GetActiveWebContents()->GetVisibleURL();
    if (!url.SchemeIsHTTPOrHTTPS())
      return {};
  } else {
    if (!model || !model->ShouldDisplayURL())
      return {};
    url = model->GetURL();
    if (!url.SchemeIsHTTPOrHTTPS())
      return model->GetFormattedFullURL();
  }

  // Preserve the scheme, escaped path, query and fragment for round trips.
  // Never expose userinfo in this editor or its accessibility tree.
  GURL::Replacements omit_credentials;
  omit_credentials.ClearUsername();
  omit_credentials.ClearPassword();
  return base::UTF8ToUTF16(url.ReplaceComponents(omit_credentials).spec());
}

struct ActionContext {
  bool writable = false;
  bool ordinary = false;
  bool saved = false;
  bool can_reset = false;
  bool can_duplicate = false;
  bool can_restore = false;
  bool can_switch = false;
  bool can_copy = false;
  bool can_move = false;
  bool can_open_private = false;
  bool can_add_split = false;
  bool split = false;
};
struct ActionDefinition {
  CommandBarAction action;
  std::u16string_view title;
  std::u16string_view keywords;
  raw_ref<const gfx::VectorIcon> icon;
  bool (*available)(const ActionContext&);
  bool quick_action = false;
};
// One catalog owns ordering, names, search vocabulary and applicability.
// Execution stays with the existing sidebar/window owners.
const std::array kActions = {
    ActionDefinition{
        CommandBarAction::kAddSplit, u"Add Split View",
        u"split side by side pane", raw_ref(kSplitSceneIcon),
        [](const ActionContext& c) { return c.can_add_split && !c.split; },
        true},
    ActionDefinition{CommandBarAction::kRemoveSplit, u"Remove Split View",
                     u"unsplit separate panes", raw_ref(kSplitSceneIcon),
                     [](const ActionContext& c) { return c.split; }, true},
    ActionDefinition{CommandBarAction::kMoveTab, u"Move tab to…",
                     u"move to folder space organize", raw_ref(kTabMoveIcon),
                     [](const ActionContext& c) { return c.can_move; }, true},
    ActionDefinition{CommandBarAction::kPinTab, u"Pin current tab",
                     u"save page", raw_ref(kKeepIcon),
                     [](const ActionContext& c) {
                       return c.writable && c.ordinary && !c.saved;
                     },
                     true},
    ActionDefinition{CommandBarAction::kUnpinTab, u"Unpin current tab",
                     u"move to temporary", raw_ref(kKeepOffIcon),
                     [](const ActionContext& c) {
                       return c.writable && c.ordinary && c.saved;
                     },
                     true},
    ActionDefinition{CommandBarAction::kNewFolder, u"New folder",
                     u"create folder", raw_ref(vector_icons::kFolderOpenIcon),
                     [](const ActionContext& c) { return c.writable; }, true},
    ActionDefinition{CommandBarAction::kNewSpace, u"New space", u"create space",
                     raw_ref(vector_icons::kWorkIcon),
                     [](const ActionContext&) { return true; }, true},
    ActionDefinition{CommandBarAction::kDuplicateTab, u"Duplicate tab",
                     u"clone tab", raw_ref(vector_icons::kContentCopyIcon),
                     [](const ActionContext& c) { return c.can_duplicate; }},
    ActionDefinition{CommandBarAction::kRestoreTab, u"Reopen closed tab",
                     u"restore undo close", raw_ref(vector_icons::kHistoryIcon),
                     [](const ActionContext& c) { return c.can_restore; }},
    ActionDefinition{CommandBarAction::kSwitchSpace, u"Switch Space…",
                     u"change workspace", raw_ref(vector_icons::kWorkIcon),
                     [](const ActionContext& c) { return c.can_switch; }},
    ActionDefinition{CommandBarAction::kCopyURL, u"Copy URL",
                     u"copy link address", raw_ref(vector_icons::kLinkIcon),
                     [](const ActionContext& c) { return c.can_copy; }},
    ActionDefinition{
        CommandBarAction::kFavorite, u"Add to Favorites", u"favorite favourite",
        raw_ref(kStarIcon),
        [](const ActionContext& c) { return c.writable && c.ordinary; }},
    ActionDefinition{CommandBarAction::kResetPin, u"Reset to pinned URL",
                     u"restore original page",
                     raw_ref(vector_icons::kRefreshIcon),
                     [](const ActionContext& c) { return c.can_reset; }},
    ActionDefinition{CommandBarAction::kQuickWindow, u"Quick lookup window",
                     u"temporary preview", raw_ref(kOpenInNewIcon),
                     [](const ActionContext&) { return true; }},
    ActionDefinition{CommandBarAction::kBlankWindow, u"New blank window",
                     u"standalone independent window", raw_ref(kNewWindowIcon),
                     [](const ActionContext&) { return true; }},
    ActionDefinition{CommandBarAction::kIncognito, u"New incognito window",
                     u"private browsing", raw_ref(kIncognitoIcon),
                     [](const ActionContext& c) { return c.can_open_private; }},
    ActionDefinition{
        CommandBarAction::kSettings, u"Settings",
        u"preferences privacy performance efficiency cookies memory",
        raw_ref(vector_icons::kSettingsIcon),
        [](const ActionContext&) { return true; }},
    ActionDefinition{CommandBarAction::kModelAccess, u"Model access",
                     u"connect assistant claude codex mcp ai",
                     raw_ref(vector_icons::kCodeIcon),
                     [](const ActionContext&) { return true; }},
};

std::vector<CommandBarAction> ActionsFor(BrowserWindowInterface* browser,
                                         const OrganizationModel& model,
                                         bool writable) {
  ActionContext context;
  context.writable = writable;
  auto* tabs = browser->GetTabStripModel();
  auto* active = tabs->GetActiveWebContents();
  context.ordinary = active && !tabs->GetActiveTab()->IsPinned();
  if (const auto* node =
          active ? model.Find(TabIdentity::ExistingId(active)) : nullptr) {
    context.saved = node->saved;
    const bool changed =
        context.writable && context.ordinary && node->saved &&
        !node->saved_url.empty() &&
        active->GetVisibleURL().spec() != node->saved_url;
    context.can_reset =
        changed && CanRunSavedPageAction(browser, model, node->id,
                                         SavedPageAction::kReset);
    context.can_move = writable && context.ordinary;
  }
  context.can_duplicate =
      active && chrome::CanDuplicateTabAt(browser, tabs->active_index());
  context.can_restore = chrome::IsCommandEnabled(browser, IDC_RESTORE_TAB);
  context.can_switch = WorkspaceController::Get().Spaces().size() > 1;
  context.can_copy = active && active->GetVisibleURL().SchemeIsHTTPOrHTTPS() &&
                     !active->GetVisibleURL().has_username() &&
                     !active->GetVisibleURL().has_password() &&
                     chrome::CanCopyUrl(browser);
  context.can_open_private =
      chrome::IsCommandEnabled(browser, IDC_NEW_INCOGNITO_WINDOW);
  context.can_add_split = CanAddSplitView(browser);
  context.split = !SplitTabIds(browser, tabs->active_index()).empty();
  std::vector<CommandBarAction> result;
  for (const auto& definition : kActions)
    if (definition.available(context))
      result.push_back(definition.action);
  return result;
}
}  // namespace

std::vector<CommandBarAction> AvailableCommandBarActions(
    BrowserWindowInterface* browser) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return {};
  OrganizationModel model;
  const bool writable = ReadOrganization(browser->GetProfile()->GetPrefs(),
                                         SpaceIdentity::GetId(browser), &model,
                                         nullptr);
  return ActionsFor(browser, model, writable);
}

// Decoding hundreds of saved pages on each keystroke dominates search time.
// Cache just the parsed preferences for this bar. Re-evaluate live tab state
// on every edit and validate the selected command from scratch on execution.
class CommandBar::ActionModel {
 public:
  explicit ActionModel(PrefService* prefs) {
    changes_.Init(prefs);
    changes_.Add(kOrganizationPref,
                 base::BindRepeating(&ActionModel::Invalidate,
                                     base::Unretained(this)));
  }

  std::vector<CommandBarAction> Actions(BrowserWindowInterface* browser) {
    if (!UseShell(browser) || !CanChangeTabLayout(browser))
      return {};
    const auto space = SpaceIdentity::GetId(browser);
    if (!model_ || space != space_) {
      space_ = space;
      writable_ = ReadOrganization(browser->GetProfile()->GetPrefs(), space,
                                   &model_.emplace(), nullptr);
    }
    return ActionsFor(browser, *model_, writable_);
  }

 private:
  void Invalidate() { model_.reset(); }

  std::string space_;
  std::optional<OrganizationModel> model_;
  bool writable_ = false;
  PrefChangeRegistrar changes_;
};

bool CanRunCommandBarAction(BrowserWindowInterface* browser,
                            CommandBarAction action) {
  if (action == CommandBarAction::kNewTab) {
    return UseShell(browser) && CanChangeTabLayout(browser);
  }
  const auto available = AvailableCommandBarActions(browser);
  return std::ranges::find(available, action) != available.end();
}

class CommandActionButton final : public views::LabelButton {
  METADATA_HEADER(CommandActionButton, views::LabelButton)

 public:
  CommandActionButton(PressedCallback callback,
                      std::u16string_view title,
                      ShellPalette palette)
      : LabelButton(std::move(callback), title), palette_(palette) {
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 12)));
    SetMinSize(gfx::Size(0, 38));
    SetHorizontalAlignment(gfx::ALIGN_LEFT);
    SetImageLabelSpacing(11);
    SetEnabledTextColors(palette_.ink);
    label()->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
    label()->SetElideBehavior(gfx::ELIDE_TAIL);
    SetFocusRingCornerRadius(9);
    GetViewAccessibility().SetName(std::u16string(title));
  }

  void SetKeyboardSelected(bool selected) {
    if (selected_ == selected) {
      return;
    }
    selected_ = selected;
    GetViewAccessibility().SetIsSelected(selected);
    RefreshBackground();
  }

 protected:
  void StateChanged(ButtonState old_state) override {
    LabelButton::StateChanged(old_state);
    RefreshBackground();
  }

 private:
  void RefreshBackground() {
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    SetBackground(selected_ || hovered
                      ? views::CreateRoundedRectBackground(
                            hovered ? palette_.hover : palette_.selected, 9)
                      : nullptr);
  }

  const ShellPalette palette_;
  bool selected_ = false;
};
BEGIN_METADATA(CommandActionButton)
END_METADATA

class CommandTabButton final : public views::Button {
  METADATA_HEADER(CommandTabButton, views::Button)

 public:
  CommandTabButton(PressedCallback callback,
                   std::u16string title,
                   std::u16string detail,
                   const ui::ImageModel& icon,
                   ShellPalette palette)
      : Button(std::move(callback)), palette_(palette) {
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(3, 12)));
    SetPreferredSize(gfx::Size(476, 50));
    SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 11));
    auto* image = AddChildView(std::make_unique<views::ImageView>(icon));
    image->SetImageSize(gfx::Size(16, 16));
    auto* labels = AddChildView(std::make_unique<views::View>());
    auto* lines = labels->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
    lines->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kCenter);
    auto* title_label =
        labels->AddChildView(std::make_unique<views::Label>(title));
    title_label->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
    title_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_label->SetElideBehavior(gfx::ELIDE_MIDDLE);
    title_label->SetTooltipText(title);
    title_label->SetEnabledColor(palette_.ink);
    auto* detail_label =
        labels->AddChildView(std::make_unique<views::Label>(detail));
    detail_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    detail_label->SetElideBehavior(gfx::ELIDE_TAIL);
    detail_label->SetTooltipText(detail);
    detail_label->SetEnabledColor(palette_.muted);
    detail_label->SetFontList(gfx::FontList());
    layout->SetFlexForView(labels, 1);
    GetViewAccessibility().SetName(title + u" · " + detail);
  }

  void SetKeyboardSelected(bool selected) {
    if (selected_ == selected)
      return;
    selected_ = selected;
    GetViewAccessibility().SetIsSelected(selected);
    RefreshBackground();
  }

 protected:
  void StateChanged(ButtonState old_state) override {
    Button::StateChanged(old_state);
    RefreshBackground();
  }

 private:
  void RefreshBackground() {
    const bool hovered =
        GetState() == STATE_HOVERED || GetState() == STATE_PRESSED;
    SetBackground(selected_ || hovered
                      ? views::CreateRoundedRectBackground(
                            hovered ? palette_.hover : palette_.selected, 9)
                      : nullptr);
  }

  const ShellPalette palette_;
  bool selected_ = false;
};
BEGIN_METADATA(CommandTabButton)
END_METADATA

base::WeakPtr<CommandBar> CommandBar::Show(
    BrowserWindowInterface* browser,
    ActionCallback action,
    std::vector<std::string> recent_tab_ids,
    Mode mode) {
  if (!CanUseBar(browser, mode))
    return {};
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return {};
  }
  const gfx::Rect bounds = browser_view->GetWidget()->GetWindowBoundsInScreen();
  const bool edit = mode == Mode::kEditAddress;
  if (edit && !browser->GetTabStripModel()->GetActiveWebContents())
    return {};
  const bool preview = browser_view->GetProperty(kExternalLinkPreviewKey);
  const int width = std::clamp(bounds.width() - 48, 280, preview ? 800 : 640);
  auto* bar = new CommandBar(browser, std::move(action),
                             std::move(recent_tab_ids), mode, width);
  auto weak = bar->weak_factory_.GetWeakPtr();
  auto* bubble = new views::BubbleDialogDelegate(
      /*anchor_view=*/nullptr, views::BubbleBorder::TOP_CENTER);
  const auto* toolbar = browser_view->GetViewByID(VIEW_ID_TOOLBAR);
  const int sidebar = preview ? 0 : (toolbar ? toolbar->width() : kSidebarWidth);
  bubble->SetAnchorRect(
      gfx::Rect(ShellOverlayCenterX(bounds, sidebar, width),
                bounds.y() + 70, 1, 1));
  bubble->set_parent_window(browser_view->GetWidget()->GetNativeView());
  bubble->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  bubble->SetShowCloseButton(false);
  bubble->SetAccessibleTitle(edit ? u"Edit address" : u"Open or search");
  bubble->SetShowTitle(false);
  bubble->set_margins(gfx::Insets());
  bubble->set_corner_radius(16);
  bubble->SetBackgroundColor(
      Palette(browser,
              browser_view->GetNativeTheme()->preferred_color_scheme() ==
                  ui::NativeTheme::PreferredColorScheme::kDark)
          .surface);
  bubble->set_fixed_width(width);
  bubble->set_close_on_deactivate(true);
  bar->bubble_ = bubble;
  bubble->SetContentsView(base::WrapUnique(bar));
  auto* widget = views::BubbleDialogDelegate::CreateBubbleDeprecated(
      bubble, views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
  widget->Show();
  bar->FocusQuery();
  return weak;
}

CommandBar::CommandBar(BrowserWindowInterface* browser,
                       ActionCallback action,
                       std::vector<std::string> recent_tab_ids,
                       Mode mode,
                       int width)
    : browser_(browser), mode_(mode), action_(std::move(action)) {
  const bool dark = BrowserView::GetBrowserViewForBrowser(browser_)
                        ->GetNativeTheme()
                        ->preferred_color_scheme() ==
                    ui::NativeTheme::PreferredColorScheme::kDark;
  const ShellPalette palette = Palette(browser_, dark);
  SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets::TLBR(12, kBarInset, 11, kBarInset), 3));
  auto* search = AddChildView(std::make_unique<views::View>());
  auto* search_layout =
      search->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(0, kFieldInset),
          kIconGap));
  search->SetPreferredSize(gfx::Size(width - 2 * kBarInset, 46));
  search->SetBackground(
      views::CreateRoundedRectBackground(palette.selected, 11));
  search->SetBorder(views::CreateRoundedRectBorder(1, 11, palette.hover));
  const bool edit = mode_ == Mode::kEditAddress;
  // Give the address the full row so the URL is centered in the palette.
  if (!edit) {
    search->AddChildView(
        std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
            vector_icons::kSearchIcon, palette.muted, kSearchIconSize)));
  }
  query_ = edit ? search->AddChildView(std::make_unique<AddressField>())
                : search->AddChildView(std::make_unique<views::Textfield>());
  search_layout->SetFlexForView(query_, 1);
  query_->SetController(this);
  query_->SetPlaceholderText(u"Search or enter a URL");
  query_->GetViewAccessibility().SetName(edit ? u"Edit address"
                                               : u"Search or enter a URL");
  query_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
  query_->SetBackgroundEnabled(false);
  query_->SetFontList(query_->GetFontList().DeriveWithSizeDelta(2));
  if (edit) {
    address_target_ =
        browser_->GetTabStripModel()->GetActiveWebContents()->GetWeakPtr();
    initial_address_ = CurrentAddress(browser_);
    query_->SetText(initial_address_);
    if (browser_->GetType() == BrowserWindowInterface::TYPE_POPUP)
      return;
  }

  query_row_ = AddChildView(std::make_unique<CommandActionButton>(
      base::BindRepeating(&CommandBar::SubmitQuery,
                          weak_factory_.GetWeakPtr()),
      u"", palette));
  query_row_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(vector_icons::kSearchIcon,
                                     palette.muted, 17));
  query_row_->SetVisible(false);

  if (!edit) {
    auto* button = search->AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(&CommandBar::ShowCommands,
                            weak_factory_.GetWeakPtr()),
        u"Commands  >"));
    button->SetEnabledTextColors(palette.muted);
    button->SetTooltipText(u"Type > to find a command");
    button->GetViewAccessibility().SetName(u"Show commands");
    commands_ = button;
  }

  for (const auto& definition : kActions) {
    auto* button = AddChildView(std::make_unique<CommandActionButton>(
        base::BindRepeating(&CommandBar::RunAction, weak_factory_.GetWeakPtr(),
                            definition.action),
        definition.title, palette));
    button->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromVectorIcon(*definition.icon, palette.muted, 17));
    action_rows_.push_back({definition.action, button, definition.keywords});
  }
  command_hint_ = AddChildView(std::make_unique<views::Label>());
  command_hint_->SetEnabledColor(palette.muted);
  command_hint_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  command_hint_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 12)));
  tabs_title_ = AddChildView(std::make_unique<views::Label>());
  tabs_title_->SetEnabledColor(palette.muted);
  tabs_title_->SetFontList(
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
  tabs_title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  tabs_title_->SetBorder(
      views::CreateEmptyBorder(gfx::Insets::TLBR(10, 11, 3, 0)));
  tabs_rows_ = AddChildView(std::make_unique<views::View>());
  tabs_rows_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical, gfx::Insets(), 3));
  tabs_title_->SetVisible(false);
  tabs_rows_->SetVisible(false);
  BrowserSpaceSnapshot snapshot;
  if (CaptureBrowserSpaceSnapshot(browser_, &snapshot, nullptr)) {
    std::unordered_map<std::string, ui::ImageModel> icons;
    auto* tabs = browser_->GetTabStripModel();
    for (int i = 0; i < tabs->count(); ++i) {
      auto* page = tabs->GetWebContentsAt(i);
      auto icon = CommittedSiteIcon(page);
      if (!icon.IsEmpty()) {
        icons.emplace(TabIdentity::ExistingId(page), std::move(icon));
      }
    }
    std::unordered_map<std::string, std::u16string> folder_names;
    for (const auto& folder : snapshot.folders)
      folder_names.emplace(folder.id, base::UTF8ToUTF16(folder.name));
    for (const auto& tab : snapshot.tabs) {
      if (tab.active)
        continue;
      const GURL url(tab.url);
      const std::u16string host =
          base::UTF8ToUTF16(url.has_host() ? url.host() : url.scheme());
      const auto folder = folder_names.find(tab.folder_id);
      const std::u16string location = tab.favorite ? u"Favorites"
                                      : folder != folder_names.end()
                                          ? folder->second
                                      : tab.saved ? u"Pinned"
                                                  : u"Temporary";
      const auto title = tab.title.empty() ? u"Untitled tab"
                                           : base::UTF8ToUTF16(tab.title);
      const auto address = base::UTF8ToUTF16(tab.url);
      auto icon = icons.find(tab.id);
      pages_.push_back({tab.id, title, address, host, location, tab.open,
                        icon != icons.end() ? icon->second : ui::ImageModel(),
                        base::i18n::ToLower(title),
                        base::i18n::ToLower(address),
                        base::i18n::ToLower(location)});
    }
  }
  // Preserve the original order for dormant pins and unranked live tabs.
  std::unordered_map<std::string, size_t> ranks;
  for (size_t i = 0; i < recent_tab_ids.size(); ++i)
    ranks.try_emplace(recent_tab_ids[i], i);
  const auto rank = [&](const PageSuggestion& tab) {
    auto it = ranks.find(tab.id);
    return tab.open && it != ranks.end() ? it->second : recent_tab_ids.size();
  };
  if (!ranks.empty()) {
    std::stable_sort(pages_.begin(), pages_.end(),
                     [&](const PageSuggestion& a, const PageSuggestion& b) {
                       return rank(a) < rank(b);
                     });
  }
  action_model_ = std::make_unique<ActionModel>(browser_->GetProfile()->GetPrefs());
  UpdateActions();
}

CommandBar::~CommandBar() = default;

void CommandBar::FocusQuery() {
  query_->RequestFocus();
  if (mode_ == Mode::kEditAddress) {
    query_->SelectAll(/*reversed=*/true);
    // Re-focusing the address must cancel a prior arrow-key selection.
    if (query_row_) {
      selected_action_index_ = selected_tab_index_ = -1;
      UpdateSelection();
    }
  }
}

void CommandBar::ShowCommands() {
  query_->SetText(u">");
  query_->RequestFocus();
  UpdateActions();
}

void CommandBar::SetQueryForTesting(std::u16string query) {
  query_->SetText(query);
  UpdateActions();
}

void CommandBar::SelectNextForTesting() {
  MoveSelection(1);
}

void CommandBar::SubmitForTesting() {
  Submit();
}

void CommandBar::RunAction(CommandBarAction action) {
  if (!CanRunCommandBarAction(browser_, action)) {
    UpdateActions();
    return;
  }
  auto weak = weak_factory_.GetWeakPtr();
  if (action_) {
    action_.Run(action);
  }
  if (weak && weak->GetWidget()) {
    weak->GetWidget()->Close();
  }
}

void CommandBar::RunTab(std::string tab_id) {
  if (!CanChangeTabLayout(browser_))
    return;
  auto weak = weak_factory_.GetWeakPtr();
  auto* tabs = browser_->GetTabStripModel();
  bool opened = false;
  for (int index = 0; index < tabs->count(); ++index) {
    if (TabIdentity::ExistingId(tabs->GetWebContentsAt(index)) == tab_id) {
      tabs->ActivateTabAt(index);
      chrome::FocusWebContentsPane(browser_);
      opened = true;
      break;
    }
  }
  if (!opened) {
    OrganizationModel current;
    if (ReadOrganization(browser_->GetProfile()->GetPrefs(),
                         SpaceIdentity::GetId(browser_), &current, nullptr))
      opened = OpenSavedPage(browser_, current, tab_id);
  }
  if (!weak)
    return;
  if (opened && GetWidget()) {
    GetWidget()->Close();
  } else {
    // A removed/stale result never opens its cached URL as a new page.
    std::erase_if(pages_, [&](const auto& page) { return page.id == tab_id; });
    UpdateActions();
  }
}

void CommandBar::Submit() {
  if (!query_row_) {
    SubmitQuery();
    return;
  }
  if (!UseShell(browser_) || !CanChangeTabLayout(browser_))
    return;
  std::u16string query(query_->GetText());
  base::TrimWhitespace(query, base::TRIM_ALL, &query);
  if (selected_action_index_ >= 0 &&
      selected_action_index_ < static_cast<int>(action_rows_.size())) {
    RunAction(action_rows_[selected_action_index_].action);
    return;
  }
  if (selected_tab_index_ >= 0 &&
      selected_tab_index_ < static_cast<int>(visible_tab_ids_.size())) {
    RunTab(visible_tab_ids_[selected_tab_index_]);
    return;
  }
  if (query.empty() && mode_ == Mode::kNewTab) {
    RunAction(CommandBarAction::kNewTab);
    return;
  }
  SubmitQuery();
}

void CommandBar::SubmitQuery() {
  if (!CanUseBar(browser_, mode_))
    return;
  std::u16string query(query_->GetText());
  base::TrimWhitespace(query, base::TRIM_ALL, &query);
  const bool edit = mode_ == Mode::kEditAddress;
  if (query.empty() || (query_row_ && query[0] == u'>'))
    return;
  if (edit && (!address_target_ ||
               browser_->GetTabStripModel()->GetActiveWebContents() !=
                   address_target_.get())) {
    GetWidget()->Close();
    return;
  }
  auto weak = weak_factory_.GetWeakPtr();
  const auto disposition = edit ? WindowOpenDisposition::kCurrentTab
                                : WindowOpenDisposition::kNewForegroundTab;
  if (OpenCommandBarQuery(browser_, query, disposition) && weak &&
      weak->GetWidget())
    weak->GetWidget()->Close();
}

void CommandBar::UpdateActions() {
  if (!query_row_)
    return;
  // An untouched address is a selection for editing, not a search filter.
  // Return still targets the original tab until an action is chosen.
  const bool prefilled = mode_ == Mode::kEditAddress &&
                         query_->GetText() == initial_address_;
  std::u16string query(prefilled ? u"" : query_->GetText());
  base::TrimWhitespace(query, base::TRIM_ALL, &query);
  const bool action_mode = !query.empty() && query.front() == u'>';
  const bool recent = query.empty() && mode_ == Mode::kNewTab;
  if (commands_) {
    commands_->SetVisible(recent);
  }
  query_row_->SetVisible(!action_mode && !query.empty());
  if (query_row_->GetVisible()) {
    query_row_->SetText(u"Search or open “" + query + u"”");
    query_row_->GetViewAccessibility().SetName(u"Search or open " + query);
  }
  selected_action_index_ = -1;
  for (auto& row : action_rows_) {
    row.button->SetVisible(false);
  }
  command_hint_->SetVisible(false);
  if (action_mode) {
    std::u16string filter = query.substr(1);
    base::TrimWhitespace(filter, base::TRIM_ALL, &filter);
    filter = base::i18n::ToLower(filter);
    const auto available = action_model_->Actions(browser_);
    size_t shown = 0;
    for (size_t i = 0; i < action_rows_.size() && shown < kMaxResults; ++i) {
      auto& row = action_rows_[i];
      const bool match =
          filter.empty()
              ? kActions[i].quick_action
              : base::i18n::ToLower(row.button->GetText()).contains(filter) ||
                    row.keywords.contains(filter);
      if (!match ||
          std::ranges::find(available, row.action) == available.end()) {
        continue;
      }
      row.button->SetVisible(true);
      if (shown++ == 0) {
        selected_action_index_ = static_cast<int>(i);
      }
    }
    if (filter.empty() || !shown) {
      command_hint_->SetText(shown ? u"Try >model or >copy for more"
                                   : u"No matching commands");
      command_hint_->SetVisible(true);
    }
  }
  UpdateTabSuggestions(action_mode ? u"" : query, recent);
  UpdateSelection();
  if (bubble_ && GetWidget())
    bubble_->SizeToContents();
}

void CommandBar::UpdateTabSuggestions(std::u16string_view query,
                                      bool show_recent) {
  tabs_title_->SetText(show_recent ? u"Recent tabs" : u"Tabs and pins");
  selected_tab_index_ = -1;
  // Visit in recency order. Keep at most five candidates per score and stop
  // once no later page can beat the visible set.
  std::array<std::vector<size_t>, 5> groups;
  if (show_recent) {
    for (size_t i = 0; i < pages_.size() && groups[0].size() < kMaxResults;
         ++i) {
      if (pages_[i].open) {
        groups[0].push_back(i);
      }
    }
  } else if (!query.empty() && query.size() <= 256) {
    const auto needle = base::i18n::ToLower(query);
    for (size_t i = 0; i < pages_.size(); ++i) {
      const auto& tab = pages_[i];
      const auto title = tab.search_title.find(needle);
      const auto url = tab.search_url.find(needle);
      size_t score;
      if (title != std::u16string::npos)
        score = title == 0 ? 0 : 1;
      else if (url != std::u16string::npos)
        score = url == 0 ? 2 : 3;
      else if (tab.search_location.find(needle) != std::u16string::npos)
        score = 4;
      else
        continue;
      if (groups[score].size() < kMaxResults) {
        groups[score].push_back(i);
      }
      if (groups[0].size() == kMaxResults) {
        break;
      }
    }
  }
  std::vector<size_t> matches;
  for (const auto& group : groups) {
    for (size_t index : group) {
      if (matches.size() == kMaxResults) {
        break;
      }
      matches.push_back(index);
    }
  }
  // Results are immutable for the lifetime of this bar. An unchanged set can
  // keep its Views and accessibility nodes as the user continues typing.
  if (matches.size() == visible_tab_ids_.size() &&
      std::ranges::equal(matches, visible_tab_ids_, {},
                         [&](size_t i) -> const std::string& { return pages_[i].id; }))
    return;
  query_->GetViewAccessibility().ClearActiveDescendant();
  tab_buttons_.clear();
  visible_tab_ids_.clear();
  tabs_rows_->RemoveAllChildViews();
  tabs_title_->SetVisible(!matches.empty());
  tabs_rows_->SetVisible(!matches.empty());
  if (matches.empty())
    return;

  const bool dark = BrowserView::GetBrowserViewForBrowser(browser_)
                        ->GetNativeTheme()
                        ->preferred_color_scheme() ==
                    ui::NativeTheme::PreferredColorScheme::kDark;
  const ShellPalette palette = Palette(browser_, dark);
  for (size_t index : matches) {
    const auto& tab = pages_[index];
    std::u16string detail = tab.host;
    if (!detail.empty())
      detail += u" · ";
    detail += tab.location;
    if (!tab.open)
      detail += u" · Closed";
    auto* button = tabs_rows_->AddChildView(std::make_unique<CommandTabButton>(
        base::BindRepeating(&CommandBar::RunTab, weak_factory_.GetWeakPtr(),
                            tab.id),
        tab.title, detail, tab.icon, palette));
    button->SetTooltipText(tab.title + u"\n" + tab.url);
    tab_buttons_.push_back(button);
    visible_tab_ids_.push_back(tab.id);
  }
}

void CommandBar::MoveSelection(int direction) {
  std::vector<int> choices;
  for (size_t i = 0; i < action_rows_.size(); ++i)
    if (action_rows_[i].button->GetVisible())
      choices.push_back(static_cast<int>(i));
  const int action_count = static_cast<int>(action_rows_.size());
  for (size_t i = 0; i < tab_buttons_.size(); ++i)
    choices.push_back(action_count + static_cast<int>(i));
  // Plain queries include the visible URL/search row in the cycle.
  if (query_row_->GetVisible())
    choices.insert(choices.begin(), -1);
  if (choices.empty())
    return;
  const int current = selected_tab_index_ >= 0
                          ? action_count + selected_tab_index_
                          : selected_action_index_;
  const auto found = std::ranges::find(choices, current);
  const int position = found == choices.end() ? (direction > 0 ? -1 : 0)
                                              : found - choices.begin();
  const int next =
      choices[(position + direction + choices.size()) % choices.size()];
  selected_action_index_ = next >= 0 && next < action_count ? next : -1;
  selected_tab_index_ = next >= action_count ? next - action_count : -1;
  UpdateSelection();
}

void CommandBar::UpdateSelection() {
  const bool query_selected = query_row_->GetVisible() &&
                              selected_action_index_ < 0 &&
                              selected_tab_index_ < 0;
  query_row_->SetKeyboardSelected(query_selected);
  for (size_t i = 0; i < action_rows_.size(); ++i)
    action_rows_[i].button->SetKeyboardSelected(static_cast<int>(i) ==
                                                selected_action_index_);
  for (size_t i = 0; i < tab_buttons_.size(); ++i)
    tab_buttons_[i]->SetKeyboardSelected(static_cast<int>(i) ==
                                         selected_tab_index_);
  // Use the same native relationship as the omnibox: assistive focus follows
  // the highlighted choice while typing and ordinary keyboard focus stay here.
  auto& accessibility = query_->GetViewAccessibility();
  if (selected_tab_index_ >= 0) {
    accessibility.SetActiveDescendant(*tab_buttons_[selected_tab_index_]);
  } else if (selected_action_index_ >= 0) {
    accessibility.SetActiveDescendant(
        *action_rows_[selected_action_index_].button);
  } else if (query_selected) {
    accessibility.SetActiveDescendant(*query_row_);
  } else {
    accessibility.ClearActiveDescendant();
  }
}

bool CommandBar::HandleKeyEvent(views::Textfield*, const ui::KeyEvent& event) {
  if (event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if (query_->IsIMEComposing())
    return false;
  if (event.key_code() == ui::VKEY_RETURN) {
    Submit();
    return true;
  }
  if (mode_ == Mode::kEditAddress && event.key_code() == ui::VKEY_L &&
      (event.IsCommandDown() || event.IsControlDown()) &&
      !event.IsShiftDown() && !event.IsAltDown()) {
    FocusQuery();
    return true;
  }
  if (query_row_ && !event.IsShiftDown() && !event.IsAltDown() &&
      !event.IsCommandDown() && !event.IsControlDown() &&
      (event.key_code() == ui::VKEY_DOWN || event.key_code() == ui::VKEY_UP)) {
    MoveSelection(event.key_code() == ui::VKEY_DOWN ? 1 : -1);
    return true;
  }
  if (event.key_code() == ui::VKEY_ESCAPE) {
    if (GetWidget()) {
      GetWidget()->Close();
    }
    return true;
  }
  return false;
}

void CommandBar::ContentsChanged(views::Textfield*, const std::u16string&) {
  UpdateActions();
}

}  // namespace personal
