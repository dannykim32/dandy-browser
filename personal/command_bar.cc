// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/command_bar.h"

#include <algorithm>
#include <array>
#include <unordered_map>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ref.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/view_ids.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/omnibox/browser/location_bar_model.h"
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
#include "ui/views/controls/textarea/textarea.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace personal {
namespace {
constexpr size_t kMaxTabSuggestions = 5;
constexpr int kBarInset = 12;
constexpr int kFieldInset = 13;
constexpr int kSearchIconSize = 18;
constexpr int kIconGap = 10;
constexpr int kSearchDecorations = 2 * kFieldInset + kSearchIconSize + kIconGap;

// Soft-wrap long paths without adding line breaks. Textarea normally consumes
// Return before TextfieldController sees it. Here Return should navigate.
class AddressField final : public views::Textarea {
  METADATA_HEADER(AddressField, views::Textarea)

 public:
  AddressField() {
    GetRenderText()->SetDirectionalityMode(gfx::DIRECTIONALITY_AS_URL);
  }

 private:
  bool PreHandleKeyPressed(const ui::KeyEvent&) override { return false; }
};

BEGIN_METADATA(AddressField)
END_METADATA

std::u16string CurrentAddress(BrowserWindowInterface* browser) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser);
  auto* location = view->GetLocationBar();
  auto* model = location ? location->GetLocationBarModel() : nullptr;
  if (!model || !model->ShouldDisplayURL())
    return {};
  const GURL url = model->GetURL();
  if (!url.SchemeIsHTTPOrHTTPS())
    return model->GetFormattedFullURL();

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
  bool can_replace = false;
  bool can_add_split = false;
  bool split = false;
};
struct ActionDefinition {
  CommandBarAction action;
  std::u16string_view title;
  std::u16string_view keywords;
  raw_ref<const gfx::VectorIcon> icon;
  bool (*available)(const ActionContext&);
};
// One catalog owns ordering, names, search vocabulary and applicability.
// Execution stays with the existing sidebar/window owners.
const std::array kActions = {
    ActionDefinition{CommandBarAction::kNewTab, u"New tab", u"open page",
                     raw_ref(kTabIcon),
                     [](const ActionContext&) { return true; }},
    ActionDefinition{CommandBarAction::kPinTab, u"Pin current tab",
                     u"save page", raw_ref(kKeepIcon),
                     [](const ActionContext& c) {
                       return c.writable && c.ordinary && !c.saved;
                     }},
    ActionDefinition{CommandBarAction::kUnpinTab, u"Unpin current tab",
                     u"move to temporary", raw_ref(kKeepIcon),
                     [](const ActionContext& c) {
                       return c.writable && c.ordinary && c.saved;
                     }},
    ActionDefinition{CommandBarAction::kResetPin, u"Reset to pinned URL",
                     u"reset original page",
                     raw_ref(vector_icons::kRefreshIcon),
                     [](const ActionContext& c) { return c.can_reset; }},
    ActionDefinition{CommandBarAction::kReplacePin,
                     u"Replace pinned URL with current page",
                     u"replace original page", raw_ref(kKeepIcon),
                     [](const ActionContext& c) { return c.can_replace; }},
    ActionDefinition{CommandBarAction::kNewFolder, u"New folder",
                     u"create folder", raw_ref(vector_icons::kFolderOpenIcon),
                     [](const ActionContext& c) { return c.writable; }},
    ActionDefinition{CommandBarAction::kNewSpace, u"New space", u"create space",
                     raw_ref(vector_icons::kWorkIcon),
                     [](const ActionContext&) { return true; }},
    ActionDefinition{CommandBarAction::kImportBrowser, u"Import from Chrome or Arc",
                     u"migrate profile bookmarks history tabs",
                     raw_ref(vector_icons::kFolderOpenIcon),
                     [](const ActionContext& c) { return c.writable; }},
    ActionDefinition{CommandBarAction::kAddSplit, u"Add Split View",
                     u"split pane", raw_ref(kSplitSceneIcon),
                     [](const ActionContext& c) { return c.can_add_split; }},
    ActionDefinition{CommandBarAction::kRemoveSplit, u"Remove Split View",
                     u"separate panes", raw_ref(kSplitSceneIcon),
                     [](const ActionContext& c) { return c.split; }},
    ActionDefinition{CommandBarAction::kModelAccess, u"Model access",
                     u"settings connect codex claude",
                     raw_ref(vector_icons::kSearchIcon),
                     [](const ActionContext&) { return true; }},
    ActionDefinition{CommandBarAction::kOneTimeModelConnection,
                     u"One-time model connection",
                     u"temporary developer socket tabs folders bookmarks",
                     raw_ref(vector_icons::kSearchIcon),
                     [](const ActionContext&) { return true; }},
};
}  // namespace

std::vector<CommandBarAction> AvailableCommandBarActions(
    BrowserWindowInterface* browser) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return {};
  ActionContext context;
  OrganizationModel model;
  context.writable =
      ReadOrganization(browser->GetProfile()->GetPrefs(),
                       SpaceIdentity::GetId(browser), &model, nullptr);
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
    context.can_replace =
        changed && CanRunSavedPageAction(browser, model, node->id,
                                         SavedPageAction::kReplace);
  }
  context.can_add_split = CanAddSplitView(browser);
  context.split = !SplitTabIds(browser, tabs->active_index()).empty();
  std::vector<CommandBarAction> result;
  for (const auto& definition : kActions)
    if (definition.available(context))
      result.push_back(definition.action);
  return result;
}
bool CanRunCommandBarAction(BrowserWindowInterface* browser,
                            CommandBarAction action) {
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
    SetMinSize(gfx::Size(476, 37));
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
                   ShellPalette palette)
      : Button(std::move(callback)), palette_(palette) {
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(3, 12)));
    SetPreferredSize(gfx::Size(476, 50));
    SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 11));
    AddChildView(std::make_unique<views::ImageView>(
        ui::ImageModel::FromVectorIcon(kTabIcon, palette_.muted, 17)));
    auto* labels = AddChildView(std::make_unique<views::View>());
    auto* lines = labels->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical));
    lines->set_main_axis_alignment(
        views::BoxLayout::MainAxisAlignment::kCenter);
    auto* title_label =
        labels->AddChildView(std::make_unique<views::Label>(title));
    title_label->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
    title_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    title_label->SetElideBehavior(gfx::ELIDE_TAIL);
    title_label->SetEnabledColor(palette_.ink);
    auto* detail_label =
        labels->AddChildView(std::make_unique<views::Label>(detail));
    detail_label->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    detail_label->SetElideBehavior(gfx::ELIDE_TAIL);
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
  if (!UseShell(browser) || !CanChangeTabLayout(browser))
    return {};
  auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
  if (!browser_view || !browser_view->GetWidget()) {
    return {};
  }
  const gfx::Rect bounds = browser_view->GetWidget()->GetWindowBoundsInScreen();
  const bool edit = mode == Mode::kEditAddress;
  if (edit && !browser->GetTabStripModel()->GetActiveWebContents())
    return {};
  const int width = edit ? std::clamp(bounds.width() - 48, 280, 800) : 500;
  auto* bar = new CommandBar(browser, std::move(action),
                             std::move(recent_tab_ids), mode, width);
  auto weak = bar->weak_factory_.GetWeakPtr();
  auto* bubble = new views::BubbleDialogDelegate(
      /*anchor_view=*/nullptr, views::BubbleBorder::TOP_CENTER);
  const auto* toolbar = browser_view->GetViewByID(VIEW_ID_TOOLBAR);
  const int sidebar = toolbar ? toolbar->width() : kSidebarWidth;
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
  search->SetPreferredSize(gfx::Size(476, 46));
  search->SetBackground(
      views::CreateRoundedRectBackground(palette.selected, 11));
  search->SetBorder(views::CreateRoundedRectBorder(1, 11, palette.hover));
  search->AddChildView(
      std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
          vector_icons::kSearchIcon, palette.muted, kSearchIconSize)));
  const bool edit = mode_ == Mode::kEditAddress;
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
    // The field has the remaining width after the bubble and search insets,
    // search icon and gap. Give it this width before measuring wrapped lines.
    const int field_width = width - 2 * kBarInset - kSearchDecorations -
                            search->GetInsets().width();
    const int padding = std::max(4, (44 - query_->GetFontList().GetHeight()) / 2);
    query_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(padding, 0)));
    query_->SetBounds(0, 0, field_width, 46);
    query_->SetText(CurrentAddress(browser_));
    ResizeAddressField();
    return;
  }
  query_->SetPreferredSize(gfx::Size(420, 42));

  query_row_ = AddChildView(std::make_unique<CommandActionButton>(
      base::BindRepeating(&CommandBar::SubmitQuery,
                          weak_factory_.GetWeakPtr()),
      u"", palette));
  query_row_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(vector_icons::kSearchIcon,
                                     palette.muted, 17));
  query_row_->SetVisible(false);

  actions_title_ =
      AddChildView(std::make_unique<views::Label>(u"QUICK ACTIONS"));
  actions_title_->SetEnabledColor(palette.muted);
  actions_title_->SetFontList(
      gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
  actions_title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  actions_title_->SetBorder(
      views::CreateEmptyBorder(gfx::Insets::TLBR(10, 11, 3, 0)));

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
  tabs_title_ =
      AddChildView(std::make_unique<views::Label>(u"TABS & PINNED PAGES"));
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
      pages_.push_back(
          {tab.id,
           tab.title.empty() ? u"Untitled tab" : base::UTF8ToUTF16(tab.title),
           base::UTF8ToUTF16(tab.url), host, location, tab.open});
    }
  }
  // Within the same match quality, show the tabs the user used most recently.
  // The sidebar supplies only IDs from this browser window; unlisted tabs
  // retain their tab-strip order, including after a fresh launch.
  const auto rank = [&](const PageSuggestion& tab) {
    if (!tab.open)
      return recent_tab_ids.size();
    const auto found = std::ranges::find(recent_tab_ids, tab.id);
    return static_cast<size_t>(found - recent_tab_ids.begin());
  };
  std::stable_sort(pages_.begin(), pages_.end(),
                   [&](const PageSuggestion& a, const PageSuggestion& b) {
                     return rank(a) < rank(b);
                   });
  UpdateActions();
}

CommandBar::~CommandBar() = default;

void CommandBar::FocusQuery() {
  query_->RequestFocus();
  if (mode_ == Mode::kEditAddress)
    query_->SelectAll(/*reversed=*/true);
}

void CommandBar::ResizeAddressField() {
  auto* field = static_cast<AddressField*>(query_.get());
  const int lines = std::clamp<size_t>(field->GetNumLines(), 1, 6);
  const int line_height = field->GetFontList().GetHeight();
  const int height = lines * line_height + field->GetInsets().height();
  auto* search = field->parent();
  field->SetPreferredSize(gfx::Size(field->width(), height));
  search->SetPreferredSize(gfx::Size(
      field->width() + kSearchDecorations + search->GetInsets().width(),
      height + search->GetInsets().height()));
  if (bubble_ && GetWidget())
    bubble_->SizeToContents();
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
  if (mode_ == Mode::kEditAddress) {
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
  if (query.empty() || query[0] == u'>')
    return;
  if (selected_tab_index_ >= 0 &&
      selected_tab_index_ < static_cast<int>(visible_tab_ids_.size())) {
    RunTab(visible_tab_ids_[selected_tab_index_]);
    return;
  }
  SubmitQuery();
}

void CommandBar::SubmitQuery() {
  if (!UseShell(browser_) || !CanChangeTabLayout(browser_))
    return;
  std::u16string query(query_->GetText());
  base::TrimWhitespace(query, base::TRIM_ALL, &query);
  const bool edit = mode_ == Mode::kEditAddress;
  if (query.empty() || (!edit && query[0] == u'>'))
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
  if (mode_ == Mode::kEditAddress) {
    ResizeAddressField();
    return;
  }
  std::u16string query(query_->GetText());
  base::TrimWhitespace(query, base::TRIM_ALL, &query);
  const bool action_mode = query.empty() || query[0] == u'>';
  query_row_->SetVisible(!action_mode);
  if (!action_mode) {
    query_row_->SetText(query);
    query_row_->GetViewAccessibility().SetName(u"Search or open " + query);
  }
  std::u16string filter =
      !query.empty() && query[0] == u'>' ? query.substr(1) : query;
  base::TrimWhitespace(filter, base::TRIM_ALL, &filter);
  filter = base::i18n::ToLower(filter);
  const auto available = AvailableCommandBarActions(browser_);
  selected_action_index_ = -1;
  bool any = false;
  for (size_t index = 0; index < action_rows_.size(); ++index) {
    auto& row = action_rows_[index];
    const auto title = base::i18n::ToLower(row.button->GetText());
    const bool match = filter.empty() || title.find(filter) != title.npos ||
                       row.keywords.find(filter) != row.keywords.npos;
    const bool visible =
        match && std::ranges::find(available, row.action) != available.end();
    row.button->SetVisible(visible);
    any |= visible;
    if (visible && selected_action_index_ < 0 &&
        (action_mode || title == filter))
      selected_action_index_ = static_cast<int>(index);
  }
  actions_title_->SetVisible(any);
  UpdateTabSuggestions(action_mode ? u"" : query);
  UpdateSelection();
  if (bubble_ && GetWidget())
    bubble_->SizeToContents();
}

void CommandBar::UpdateTabSuggestions(std::u16string_view query) {
  // The text field keeps keyboard focus while results are selected. Drop its
  // assistive reference before destroying the old rows, including on no match.
  query_->GetViewAccessibility().ClearActiveDescendant();
  tab_buttons_.clear();
  visible_tab_ids_.clear();
  tabs_rows_->RemoveAllChildViews();
  selected_tab_index_ = -1;
  tabs_title_->SetVisible(false);
  tabs_rows_->SetVisible(false);
  if (query.empty() || query.size() > 256)
    return;

  struct Match {
    size_t index;
    int score;
  };
  std::vector<Match> matches;
  const std::u16string needle = base::i18n::ToLower(query);
  for (size_t index = 0; index < pages_.size(); ++index) {
    const auto& tab = pages_[index];
    const std::u16string title = base::i18n::ToLower(tab.title);
    const std::u16string url = base::i18n::ToLower(tab.url);
    const std::u16string location = base::i18n::ToLower(tab.location);
    const auto title_hit = title.find(needle);
    const auto url_hit = url.find(needle);
    const auto location_hit = location.find(needle);
    if (title_hit == std::u16string::npos && url_hit == std::u16string::npos &&
        location_hit == std::u16string::npos)
      continue;
    matches.push_back({index, title_hit == 0                      ? 0
                              : title_hit != std::u16string::npos ? 1
                              : url_hit == 0                      ? 2
                              : url_hit != std::u16string::npos   ? 3
                                                                  : 4});
  }
  std::stable_sort(
      matches.begin(), matches.end(),
      [](const Match& a, const Match& b) { return a.score < b.score; });
  const bool dark = BrowserView::GetBrowserViewForBrowser(browser_)
                        ->GetNativeTheme()
                        ->preferred_color_scheme() ==
                    ui::NativeTheme::PreferredColorScheme::kDark;
  const ShellPalette palette = Palette(browser_, dark);
  for (size_t index = 0; index < std::min(matches.size(), kMaxTabSuggestions);
       ++index) {
    const auto& tab = pages_[matches[index].index];
    std::u16string detail = tab.host;
    if (!detail.empty())
      detail += u" · ";
    detail += tab.location;
    if (!tab.open)
      detail += u" · Closed";
    auto* button = tabs_rows_->AddChildView(std::make_unique<CommandTabButton>(
        base::BindRepeating(&CommandBar::RunTab, weak_factory_.GetWeakPtr(),
                            tab.id),
        tab.title, detail, palette));
    button->SetTooltipText(tab.url);
    tab_buttons_.push_back(button);
    visible_tab_ids_.push_back(tab.id);
  }
  tabs_title_->SetVisible(!tab_buttons_.empty());
  tabs_rows_->SetVisible(!tab_buttons_.empty());
}

void CommandBar::MoveSelection(int direction) {
  std::vector<int> choices;
  for (size_t i = 0; i < action_rows_.size(); ++i)
    if (action_rows_[i].button->GetVisible())
      choices.push_back(static_cast<int>(i));
  const int action_count = static_cast<int>(action_rows_.size());
  for (size_t i = 0; i < tab_buttons_.size(); ++i)
    choices.push_back(action_count + static_cast<int>(i));
  std::u16string query(query_->GetText());
  base::TrimWhitespace(query, base::TRIM_ALL, &query);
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
  if (mode_ != Mode::kEditAddress &&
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
