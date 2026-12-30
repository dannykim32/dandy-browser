// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/sidebar.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>

#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/pickle.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/cancelable_task_tracker.h"
#include "base/task/sequenced_task_runner.h"
#include "base/timer/timer.h"
#include "base/uuid.h"
#include "build/build_config.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/favicon/favicon_service_factory.h"
#include "chrome/browser/first_run/first_run.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/chrome_pages.h"
#include "chrome/browser/ui/tabs/tab_change_type.h"
#include "chrome/browser/ui/tabs/tab_data.h"
#include "chrome/browser/ui/tabs/tab_enums.h"
#include "chrome/browser/ui/tabs/tab_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/favicon/core/favicon_service.h"
#include "components/favicon_base/favicon_types.h"
#include "components/prefs/pref_change_registrar.h"
#include "components/prefs/pref_service.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_entry.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "personal/browser_import.h"
#include "personal/command_bar.h"
#include "personal/external_link_preview.h"
#include "personal/github_folder.h"
#include "personal/github_folder_view.h"
#include "personal/identity.h"
#include "personal/model_bridge.h"
#include "personal/model_frame_snapshot.h"
#include "personal/model_pairing.h"
#include "personal/organization_drop.h"
#include "personal/organization_model.h"
#include "personal/organization_row.h"
#include "personal/organization_undo.h"
#include "personal/recent_tab_navigation.h"
#include "personal/saved_pages.h"
#include "personal/shell_style.h"
#include "personal/sidebar_editor.h"
#include "personal/sidebar_move_menu.h"
#include "personal/site_icons.h"
#include "personal/site_notices.h"
#include "personal/smart_tab_names.h"
#include "personal/space_choices.h"
#include "personal/space_icon.h"
#include "personal/split_view.h"
#include "personal/tab_shortcut_dispatch.h"
#include "personal/temporary_tab_clear.h"
#include "personal/updates.h"
#include "personal/workspace.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/clipboard/clipboard_format_type.h"
#include "ui/base/dragdrop/drag_drop_types.h"
#include "ui/base/dragdrop/drop_target_event.h"
#include "ui/base/dragdrop/mojom/drag_drop_types.mojom.h"
#include "ui/base/dragdrop/os_exchange_data.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/dialog_model_field.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/compositor/layer_tree_owner.h"
#include "ui/events/event.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/image/image.h"
#include "ui/menus/simple_menu_model.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/bubble/bubble_dialog_model_host.h"
#include "ui/views/button_drag_utils.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/drag_controller.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace personal {
namespace {
enum SavedPageMenuCommand {
  kRemoveSavedPage = 32,
  kResetSavedPage = 33,
  kReplaceSavedPage = 34,
};
constexpr int kSplitWithNewTab = 35;
constexpr int kImportBrowser = 36;
constexpr int kCheckUpdates = 37;
constexpr int kAutomaticUpdates = 38;
constexpr int kUseLivePRs = 39;
constexpr int kDeleteFolder = 40;
constexpr int kDeleteSpace = 41;
constexpr int kSmartTabNames = 42;
constexpr int kFetchSiteIcons = 43;
constexpr int kUseOriginalTitle = 44;
constexpr int kUseSmartName = 45;
constexpr int kDuplicateTab = 46;
constexpr int kMoveTo = 47;
#if BUILDFLAG(IS_MAC)
constexpr int kAccessMenu = 48;
constexpr int kAssistantSettings = 49;
constexpr int kOneTimeConnection = 50;
#endif
constexpr int kSiteNotices = 51;
constexpr int kWindowsMenu = 52;
constexpr int kQuickLookup = 53;
constexpr int kBlankWindow = 54;
constexpr int kOneWindow = 55;
constexpr int kMirrorWindow = 56;
constexpr int kMirrorTab = 57;
constexpr int kCopyHere = 58;
constexpr int kReportProblem = 59;
constexpr int kOpenSettings = 60;
// Advance only when a new set of highlights ships, independent of engine bumps.
constexpr int kHighlightsRevision = 19;
constexpr char kHighlightsSeen[] = "personal.whats_new_seen";
constexpr int kOtherWindowFirst = 2000;
constexpr int kOtherWindowEnd = 3000;
// Mac-only aliases rely on Command and Control being different keys.
// On Windows retain Ctrl+N, Ctrl+S, Ctrl+digits and Ctrl+Shift+/- for
// New Window, Save, tab selection and zoom.
constexpr bool kMacShortcuts = BUILDFLAG(IS_MAC);
constexpr int kSpaceModifiers = ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN;
ui::Accelerator SpaceAccelerator(size_t index) {
  return ui::Accelerator(static_cast<ui::KeyboardCode>(ui::VKEY_1 + index),
                         kSpaceModifiers);
}
ui::Accelerator ArcSpaceAccelerator(size_t index) {
  return ui::Accelerator(static_cast<ui::KeyboardCode>(ui::VKEY_1 + index),
                         ui::EF_CONTROL_DOWN);
}
ui::Accelerator AdjacentSpaceAccelerator(bool next) {
  return ui::Accelerator(next ? ui::VKEY_RIGHT : ui::VKEY_LEFT,
                         kSpaceModifiers);
}
ui::Accelerator BlankWindowAccelerator() {
  return ui::Accelerator(ui::VKEY_N,
                         ui::EF_PLATFORM_ACCELERATOR | ui::EF_CONTROL_DOWN);
}
ui::Accelerator QuickWindowAccelerator() {
  return ui::Accelerator(ui::VKEY_N, ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN);
}
ui::Accelerator TildeAccelerator() {
  return ui::Accelerator(ui::VKEY_OEM_3, kSpaceModifiers);
}
ui::Accelerator ArcSidebarAccelerator() {
  return ui::Accelerator(ui::VKEY_S, ui::EF_PLATFORM_ACCELERATOR);
}
ui::Accelerator AddSplitAccelerator() {
  return ui::Accelerator(ui::VKEY_OEM_PLUS,
                         ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN);
}
ui::Accelerator CloseSplitAccelerator() {
  return ui::Accelerator(ui::VKEY_OEM_MINUS,
                         ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN);
}
ui::Accelerator SplitPaneAccelerator(size_t pane) {
  return ui::Accelerator(static_cast<ui::KeyboardCode>(ui::VKEY_1 + pane),
                         ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN);
}
ui::Accelerator CycleSplitAccelerator(bool previous) {
  return ui::Accelerator(previous ? ui::VKEY_OEM_4 : ui::VKEY_OEM_6,
                         ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN);
}
ui::Accelerator SidebarAccelerator() {
  return ui::Accelerator(ui::VKEY_S, kSpaceModifiers);
}
ui::Accelerator PinTabAccelerator() {
  return ui::Accelerator(ui::VKEY_D, ui::EF_PLATFORM_ACCELERATOR);
}
ui::Accelerator SidebarItemAccelerator(size_t index, bool numpad = false) {
  return ui::Accelerator(static_cast<ui::KeyboardCode>(
                             (numpad ? ui::VKEY_NUMPAD1 : ui::VKEY_1) + index),
                         ui::EF_PLATFORM_ACCELERATOR);
}
ui::Accelerator LastSidebarItemAccelerator(bool numpad = false) {
  return ui::Accelerator(numpad ? ui::VKEY_NUMPAD9 : ui::VKEY_9,
                         ui::EF_PLATFORM_ACCELERATOR);
}
ui::Accelerator RecentTabAccelerator(bool previous) {
  return ui::Accelerator(ui::VKEY_TAB,
                         ui::EF_CONTROL_DOWN |
                             (previous ? ui::EF_SHIFT_DOWN : 0));
}
ui::Accelerator ClearTemporaryAccelerator() {
  return ui::Accelerator(ui::VKEY_K,
                         ui::EF_PLATFORM_ACCELERATOR | ui::EF_SHIFT_DOWN);
}
const ui::ClipboardFormatType& OrganizationDragFormat() {
  static const base::NoDestructor<ui::ClipboardFormatType> format(
      ui::ClipboardFormatType::CustomPlatformType(
          "io.github.dannykim32.dandy.organization-node"));
  return *format;
}

// A drop either changes saved organization or pairs two live tabs. Keeping the
// operations distinct prevents a split gesture from moving either saved node.
struct SplitDrop {
  std::string item;
  std::string target;
};
using SidebarDrop = std::variant<OrganizationMove, SplitDrop>;

class FavoriteTile final : public views::LabelButton {
  METADATA_HEADER(FavoriteTile, views::LabelButton)
 public:
  FavoriteTile(PressedCallback callback,
               const ui::ImageModel& icon,
               std::u16string_view title)
      : LabelButton(std::move(callback), icon.IsEmpty() ? title : u"") {
    SetHorizontalAlignment(gfx::ALIGN_CENTER);
    SetFocusRingCornerRadius(12);
    SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(3, 2)));
    if (icon.IsEmpty()) {
      label()->SetFontList(label()->font_list().DeriveWithSizeDelta(-1));
      label()->SetHorizontalAlignment(gfx::ALIGN_CENTER);
      label()->SetMultiLine(true);
      label()->SetMaxLines(2);
    } else {
      SetImageModel(views::Button::STATE_NORMAL, icon);
    }
  }
};
BEGIN_METADATA(FavoriteTile)
END_METADATA

class Sidebar final : public views::View,
                      public views::ContextMenuController,
                      public views::DragController,
                      public ui::SimpleMenuModel::Delegate,
                      public TabStripModelObserver {
 public:
  DECLARE_USER_DATA(Sidebar);

  explicit Sidebar(BrowserWindowInterface* browser)
      : browser_(browser),
        scoped_data_(browser->GetUnownedUserDataHost(), *this) {
    palette_ = Palette(browser_, false);
    SetBackground(views::CreateSolidBackground(palette_.surface));
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets::TLBR(0, 10, 8, 10), 6));
    pins_ = AddChildView(std::make_unique<views::View>());
    pins_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(3, 0), 8));
    auto* heading_row = AddChildView(std::make_unique<views::View>());
    auto* heading_layout =
        heading_row->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::TLBR(8, 9, 6, 0), 8));
    heading_icon_ =
        heading_row->AddChildView(std::make_unique<views::ImageView>());
    heading_icon_->GetViewAccessibility().SetIsIgnored(true);
    auto* identity = heading_row->AddChildView(std::make_unique<views::View>());
    identity->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 2));
    heading_layout->SetFlexForView(identity, 1);
    heading_ = identity->AddChildView(std::make_unique<views::Label>());
    heading_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    heading_->SetFontList(
        gfx::FontList().DeriveWithSizeDelta(2).DeriveWithWeight(
            gfx::Font::Weight::SEMIBOLD));
    account_label_ = identity->AddChildView(std::make_unique<views::Label>());
    account_label_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    space_options_ = heading_row->AddChildView(MakeButton(
        u"···", base::BindRepeating(&Sidebar::OpenSpaceOptions,
                                    base::Unretained(this))));
    space_options_->SetLabelStyle(views::style::STYLE_BODY_1_BOLD);
    space_options_->SetMinSize(gfx::Size(34, 34));
    space_options_->SetTooltipText(u"Space options, appearance and settings");
    space_options_->GetViewAccessibility().SetName(u"Space options");
    editor_ = AddChildView(std::make_unique<SidebarEditor>(
        base::BindRepeating(
            [](base::WeakPtr<Sidebar> self, SidebarEditor::Purpose purpose,
               std::u16string text, bool share) {
              return self &&
                     self->AcceptEditor(purpose, std::move(text), share);
            },
            weak_factory_.GetWeakPtr()),
        base::BindRepeating(&Sidebar::CloseEditor,
                            weak_factory_.GetWeakPtr())));
    // Keep recovery in the same fixed location as the confirmation, even
    // when the Pinned header is scrolled offscreen.
    folder_recovery_ = AddChildView(
        MakeButton(u"Folder deleted · Undo",
                   base::BindRepeating(&Sidebar::UndoOrganizationEdit,
                                       weak_factory_.GetWeakPtr())));
    folder_recovery_->SetVisible(false);
    scroll_ = AddChildView(std::make_unique<views::ScrollView>());
    scroll_->SetHorizontalScrollBarMode(
        views::ScrollView::ScrollBarMode::kDisabled);
    // BoxLayout allocates the remaining height to the viewport. Measure the
    // list independently at that width so expanded rows can scroll past it.
    scroll_->ClipHeightTo(0, 0);
    scroll_->SetDrawOverflowIndicator(false);
    auto* contents = scroll_->SetContents(std::make_unique<views::View>());
    contents->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 5));
    // Chromium's first-run sentinel handles restarts. A populated catalog
    // also excludes upgrades, later windows and profile switches in this run.
    if (first_run::IsChromeFirstRun() && UseShell(browser_) &&
        browser_->GetProfile()->GetPath().BaseName().AsUTF8Unsafe() ==
            "Default" &&
        WorkspaceController::Get().Spaces().empty()) {
      AddWelcome(contents);
    }
    auto* pinned_heading_row =
        contents->AddChildView(std::make_unique<views::View>());
    auto* pinned_heading_layout = pinned_heading_row->SetLayoutManager(
        std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 0));
    saved_heading_ = pinned_heading_row->AddChildView(
        std::make_unique<views::Label>(u"Pinned"));
    saved_heading_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    saved_heading_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 9)));
    saved_heading_->SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
    pinned_heading_layout->SetFlexForView(saved_heading_, 1);
    new_folder_ = pinned_heading_row->AddChildView(MakeButton(
        u"", base::BindRepeating(&Sidebar::NewFolder,
                                  base::Unretained(this), false)));
    new_folder_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 4)));
    new_folder_->SetImageModel(views::Button::STATE_NORMAL,
                               ui::ImageModel::FromVectorIcon(kAddIcon,
                                                                palette_.muted,
                                                                16));
    new_folder_->SetMinSize(gfx::Size(28, 28));
    new_folder_->SetMaxSize(gfx::Size(28, 28));
    new_folder_->SetTooltipText(u"New folder in Pinned");
    new_folder_->GetViewAccessibility().SetName(u"New folder in Pinned");
    undo_organization_ = pinned_heading_row->AddChildView(
        MakeButton(u"Undo", base::BindRepeating(&Sidebar::UndoOrganizationEdit,
                                                weak_factory_.GetWeakPtr())));
    undo_organization_->SetBorder(
        views::CreateEmptyBorder(gfx::Insets::VH(0, 4)));
    undo_organization_->SetMinSize(gfx::Size(44, 28));
    undo_organization_->SetTooltipText(u"Undo last sidebar organization edit");
    undo_organization_->GetViewAccessibility().SetName(
        u"Undo last sidebar organization edit");
    undo_organization_->SetVisible(false);
    empty_saved_ = contents->AddChildView(std::make_unique<views::Label>(
        PinTabAccelerator().GetShortcutText() +
        u" to pin · Right-click a tab for Favorites"));
    empty_saved_->SetMultiLine(true);
    empty_saved_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    empty_saved_->SetBorder(
        views::CreateEmptyBorder(gfx::Insets::TLBR(0, 9, 8, 9)));
    github_ = contents->AddChildView(std::make_unique<GitHubFolderView>(
        browser_, base::BindRepeating(
                      [](base::WeakPtr<Sidebar> self, const std::string& id) {
                        const auto* node =
                            self ? self->organization_.Find(id) : nullptr;
                        return node && (node->saved || !node->parent.empty() ||
                                        !node->title.empty());
                      },
                      weak_factory_.GetWeakPtr())));
    saved_rows_ = contents->AddChildView(std::make_unique<views::View>());
    saved_rows_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 3));
    saved_rows_->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    saved_rows_->GetViewAccessibility().SetName(u"Pinned tabs and folders");
    temporary_rule_ = contents->AddChildView(std::make_unique<views::View>());
    temporary_rule_->SetPreferredSize(gfx::Size(0, 1));
    auto* temporary_heading_row =
        contents->AddChildView(std::make_unique<views::View>());
    auto* temporary_heading_layout = temporary_heading_row->SetLayoutManager(
        std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 0));
    temporary_heading_ = temporary_heading_row->AddChildView(
        std::make_unique<views::Label>(u"Temporary"));
    temporary_heading_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    temporary_heading_->SetBorder(
        views::CreateEmptyBorder(gfx::Insets::VH(0, 9)));
    temporary_heading_->SetFontList(
        gfx::FontList().DeriveWithWeight(gfx::Font::Weight::MEDIUM));
    temporary_heading_layout->SetFlexForView(temporary_heading_, 1);
    clear_temporary_ = temporary_heading_row->AddChildView(MakeButton(
        u"Clear", base::BindRepeating(&Sidebar::ClearOrUndoTemporary,
                                       weak_factory_.GetWeakPtr())));
    clear_temporary_->SetBorder(
        views::CreateEmptyBorder(gfx::Insets::VH(0, 4)));
    clear_temporary_->SetMinSize(gfx::Size(48, 28));
    clear_temporary_->SetMaxSize(gfx::Size(60, 28));
    temporary_rows_ = contents->AddChildView(std::make_unique<views::View>());
    temporary_rows_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(), 3));
    temporary_rows_->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    temporary_rows_->GetViewAccessibility().SetName(u"Temporary tabs");
    layout->SetFlexForView(scroll_, 1);
    if (kMacShortcuts && UseShell(browser_))
      AddWhatsNew();
    new_tab_ = AddChildView(MakeButton(
        u"＋ New tab",
        base::BindRepeating(&Sidebar::NewTab, base::Unretained(this))));
    new_tab_->SetLabelStyle(views::style::STYLE_BODY_2_MEDIUM);
    new_tab_->SetTooltipText(
        u"New tab (" +
        ui::Accelerator(ui::VKEY_T, ui::EF_PLATFORM_ACCELERATOR)
            .GetShortcutText() +
        u")");
    status_ = AddChildView(std::make_unique<views::Label>());
    status_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
    status_->SetMultiLine(true);
    status_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    status_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(0, 9)));
    status_->SetVisible(false);
    site_notice_ = AddChildView(
        MakeButton(u"Site security notice",
                   base::BindRepeating(&Sidebar::ShowSiteNotice,
                                       weak_factory_.GetWeakPtr())));
    site_notice_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    notice_subscription_ =
        notices::Observe(browser_->GetProfile(),
                         base::BindRepeating(&Sidebar::RefreshSiteNotice,
                                             weak_factory_.GetWeakPtr()));
    RefreshSiteNotice();
    restart_ = AddChildView(MakeButton(
        u"Restart to update", base::BindRepeating(&updates::Restart)));
    restart_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    restart_->SetMinSize(gfx::Size(0, 32));
    update_changed_ = updates::Observe(base::BindRepeating(
        &Sidebar::RefreshUpdate, weak_factory_.GetWeakPtr()));
    RefreshUpdate();
    // Downloads belongs to the profile, outside the Spaces toolbar. Keep
    // its trailing edge fixed even when the Space shortcuts are rebuilt.
    auto* footer = AddChildView(std::make_unique<views::View>());
    auto* footer_layout =
        footer->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(4, 2),
            8));
    dock_ = footer->AddChildView(std::make_unique<views::View>());
    footer_layout->SetFlexForView(dock_, 1);
    dock_layout_ = dock_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal));
    dock_->GetViewAccessibility().SetRole(ax::mojom::Role::kToolbar);
    dock_->GetViewAccessibility().SetName(u"Spaces");
    // Keep New space live across tab refreshes. Replacing the button loses
    // focus and leaves accessibility clicks with empty bounds until layout.
    all_spaces_ = dock_->AddChildView(MakeButton(
        u"All",
        base::BindRepeating(&Sidebar::OpenAllSpaces, base::Unretained(this))));
    all_spaces_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 4)));
    all_spaces_->SetMinSize(gfx::Size(34, 34));
    all_spaces_->SetMaxSize(gfx::Size(34, 34));
    all_spaces_->SetVisible(false);
    manage_spaces_ = dock_->AddChildView(
        MakeButton(u"＋", base::BindRepeating(&Sidebar::OpenSpaceEditor,
                                              base::Unretained(this), true)));
    manage_spaces_->SetLabelStyle(views::style::STYLE_BODY_1);
    manage_spaces_->SetMinSize(gfx::Size(34, 34));
    manage_spaces_->SetMaxSize(gfx::Size(34, 34));
    manage_spaces_->SetTooltipText(
        u"New space · Right-click to manage and customize spaces");
    manage_spaces_->GetViewAccessibility().SetName(u"New space");
    manage_spaces_->set_context_menu_controller(this);
    downloads_ = footer->AddChildView(MakeButton(
        u"", base::BindRepeating(&Sidebar::RunCommandBarAction,
                                 weak_factory_.GetWeakPtr(),
                                 CommandBarAction::kDownloads)));
    downloads_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    downloads_->SetMinSize(gfx::Size(34, 34));
    downloads_->SetMaxSize(gfx::Size(34, 34));
    downloads_->GetViewAccessibility().SetName(u"Downloads");
    downloads_->SetTooltipText(kMacShortcuts ? u"Show downloads (⇧⌘J)"
                                             : u"Show downloads (Ctrl+J)");
    recent_tabs_ = std::make_unique<RecentTabNavigation>(
        browser_, this,
        base::BindRepeating(&Sidebar::RecentTitle, base::Unretained(this)));
    temporary_clear_ = std::make_unique<TemporaryTabClear>(
        browser_, base::BindRepeating(&Sidebar::QueueRefresh,
                                      weak_factory_.GetWeakPtr()));
    browser_->GetTabStripModel()->AddObserver(this);
    recent_tab_dispatch_ = std::make_unique<TabShortcutDispatch>(
        browser_,
        base::BindRepeating(&Sidebar::HandleRecentTabCommand,
                            weak_factory_.GetWeakPtr()),
        base::BindRepeating(&Sidebar::HandleNativeTabShortcut,
                            weak_factory_.GetWeakPtr()),
        base::BindRepeating(
            [](base::WeakPtr<Sidebar> self) {
              return self && self->CloseLastSavedPage();
            },
            weak_factory_.GetWeakPtr()));
    icons_changed_ =
        ObserveSiteIcons(browser_->GetProfile(),
                         base::BindRepeating(&Sidebar::OnSiteIconStored,
                                             weak_factory_.GetWeakPtr()));
    deletion_changed_ =
        WorkspaceController::Get().ObserveSpaceDeletion(base::BindRepeating(
            [](base::WeakPtr<Sidebar> self, const std::string& message) {
              if (self && self->browser_ ==
                              WorkspaceController::Get().presented_browser())
                self->SetStatus(message, base::Seconds(6));
            },
            weak_factory_.GetWeakPtr()));
    workspace_changed_ = WorkspaceController::Get().Observe(
        base::BindRepeating(&Sidebar::QueueRefresh, base::Unretained(this)));
    if (auto* folder = GitHubFolder::ForProfile(browser_->GetProfile()))
      github_changed_ = folder->Observe(base::BindRepeating(
          &Sidebar::QueueRefresh, weak_factory_.GetWeakPtr()));
    AddAccelerator(ui::Accelerator(ui::VKEY_L, ui::EF_CONTROL_DOWN));
    AddAccelerator(SidebarAccelerator());
    if constexpr (kMacShortcuts) {
      AddAccelerator(ArcSidebarAccelerator());
      AddAccelerator(BlankWindowAccelerator());
      AddAccelerator(AddSplitAccelerator());
      AddAccelerator(CloseSplitAccelerator());
    }
    AddAccelerator(QuickWindowAccelerator());
    for (size_t i = 0; i < 2; ++i)
      AddAccelerator(SplitPaneAccelerator(i));
    AddAccelerator(CycleSplitAccelerator(false));
    AddAccelerator(CycleSplitAccelerator(true));
    AddAccelerator(PinTabAccelerator());
    AddAccelerator(AdjacentSpaceAccelerator(false));
    AddAccelerator(AdjacentSpaceAccelerator(true));
    AddAccelerator(RecentTabAccelerator(false));
    AddAccelerator(RecentTabAccelerator(true));
    AddAccelerator(ClearTemporaryAccelerator());
    for (size_t i = 0; i < 8; ++i) {
      AddAccelerator(SidebarItemAccelerator(i));
      AddAccelerator(SidebarItemAccelerator(i, true));
    }
    AddAccelerator(LastSidebarItemAccelerator());
    AddAccelerator(LastSidebarItemAccelerator(true));
    for (size_t i = 0; i < 9; ++i) {
      AddAccelerator(SpaceAccelerator(i));
      if constexpr (kMacShortcuts)
        AddAccelerator(ArcSpaceAccelerator(i));
    }
    Refresh();
    recent_tabs_->RecordActiveTab();
  }
  ~Sidebar() override {
    recent_tabs_.reset();
    recent_tab_dispatch_.reset();
    browser_->GetTabStripModel()->RemoveObserver(this);
  }
  void AddedToWidget() override {
    views::View::AddedToWidget();
    // Option-N can be consumed as a composition key by the first responder.
    // Reserve this exact chord only while the Space sidebar is attached.
    if constexpr (kMacShortcuts)
      GetFocusManager()->RegisterAccelerator(
          TildeAccelerator(), ui::AcceleratorManager::kHighPriority, this);
#if BUILDFLAG(IS_MAC)
    RestoreModelPairings(browser_);
#endif
    QueueRefresh();
  }
  void RemovedFromWidget() override {
    if constexpr (kMacShortcuts)
      GetFocusManager()->UnregisterAccelerator(TildeAccelerator(), this);
    if (recent_tabs_)
      recent_tabs_->Finish();
    views::View::RemovedFromWidget();
  }
  void OnThemeChanged() override {
    views::View::OnThemeChanged();
    QueueRefresh();
  }
  bool CanHandleAccelerators() const override {
    // Space shortcuts also work when this sidebar is collapsed. Registration
    // and teardown still belong to View/FocusManager's normal lifecycle.
    return GetWidget() && GetEnabledInViewsSubtree() &&
           CanChangeTabLayout(browser_);
  }
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (!CanHandleAccelerators())
      return false;
    if (accelerator == ui::Accelerator(ui::VKEY_L, ui::EF_CONTROL_DOWN)) {
      ShowCommandBar(CommandBar::Mode::kEditAddress);
      return true;
    }
    bool lookup = accelerator == QuickWindowAccelerator();
#if BUILDFLAG(IS_MAC)
    lookup |= accelerator == TildeAccelerator() && IsQuickLookupDeadKey(browser_);
#endif
    if (lookup) {
      RunCommandBarAction(CommandBarAction::kQuickWindow);
      return true;
    }
    if (accelerator == SidebarAccelerator() ||
        (kMacShortcuts && accelerator == ArcSidebarAccelerator())) {
      ToggleSidebar();
      return true;
    }
    if constexpr (kMacShortcuts) {
      if (accelerator == BlankWindowAccelerator()) {
        RunCommandBarAction(CommandBarAction::kBlankWindow);
        return true;
      }
      if (accelerator == AddSplitAccelerator()) {
        AddSplitView(browser_);
        return true;
      }
      if (accelerator == CloseSplitAccelerator()) {
        CloseActiveSplitPane(browser_);
        return true;
      }
    }
    for (size_t i = 0; i < 2; ++i)
      if (accelerator == SplitPaneAccelerator(i)) {
        FocusSplitPane(browser_, i);
        return true;
      }
    if (accelerator == CycleSplitAccelerator(false) ||
        accelerator == CycleSplitAccelerator(true)) {
      CycleSplitPane(browser_, accelerator == CycleSplitAccelerator(true));
      return true;
    }
    if (accelerator == PinTabAccelerator()) {
      PinActiveTab(true);
      return true;
    }
    if (accelerator == ClearTemporaryAccelerator()) {
      ClearOrUndoTemporary();
      return true;
    }
    if (accelerator == RecentTabAccelerator(false) ||
        accelerator == RecentTabAccelerator(true)) {
      recent_tabs_->Cycle(accelerator == RecentTabAccelerator(true));
      return true;
    }
    for (size_t i = 0; i < 8; ++i) {
      if (accelerator == SidebarItemAccelerator(i) ||
          accelerator == SidebarItemAccelerator(i, true)) {
        SelectSidebarItem(i);
        return true;
      }
    }
    if (accelerator == LastSidebarItemAccelerator() ||
        accelerator == LastSidebarItemAccelerator(true)) {
      const auto ids = SidebarItemIds();
      if (!ids.empty())
        Activate(ids.back());
      return true;
    }
    const auto spaces = WorkspaceController::Get().Spaces();
    for (size_t i = 0; i < spaces.size() && i < 9; ++i) {
      if (accelerator == SpaceAccelerator(i) ||
          (kMacShortcuts && accelerator == ArcSpaceAccelerator(i))) {
        SelectSpace(spaces[i].id);
        return true;
      }
    }
    if (accelerator == AdjacentSpaceAccelerator(false) ||
        accelerator == AdjacentSpaceAccelerator(true)) {
      const auto current = SpaceIdentity::GetId(browser_);
      const auto at = std::ranges::find(spaces, current, &Space::id);
      if (at == spaces.end())
        return false;
      const bool next = accelerator == AdjacentSpaceAccelerator(true);
      if ((next && at + 1 == spaces.end()) || (!next && at == spaces.begin()))
        return true;
      SelectSpace((next ? at + 1 : at - 1)->id);
      return true;
    }
    return false;
  }
  bool GetAcceleratorForCommandId(int command,
                                  ui::Accelerator* accelerator) const override {
    if (command == kQuickLookup || (kMacShortcuts && command == kBlankWindow)) {
      *accelerator = command == kQuickLookup ? QuickWindowAccelerator()
                                             : BlankWindowAccelerator();
      return true;
    }
    if (command == 13) {
      *accelerator =
          kMacShortcuts ? ArcSidebarAccelerator() : SidebarAccelerator();
      return true;
    }
    if (command >= 1000 && command < 1009) {
      *accelerator = SpaceAccelerator(command - 1000);
      return true;
    }
    return false;
  }
  void OnTabStripModelChanged(TabStripModel*,
                              const TabStripModelChange&,
                              const TabStripSelectionChange&) override {
    WorkspaceController::Get().ScheduleSharedPageCheck();
    RefreshPeer();
    tab_indices_.clear();
    ClearMissingFavicons();
    recent_tabs_->RecordActiveTab();
    QueueRefresh();
  }
  void OnTabChanged(tabs::TabHandle handle, TabChangeType change) override {
    // No resource counter is displayed. Keep the existing buttons and focus.
    // Loading signals still reconcile saved destinations and titles even when
    // no favicon or title notification follows.
    auto* tab = handle.Get();
    if (!tab || change == TabChangeType::kResourceUsageOnly)
      return;
    WorkspaceController::Get().ScheduleSharedPageCheck();
    RefreshPeer();
    ClearMissingFavicons();
    if (queued_)
      return;
    // Never delay the final title or a saved destination. A pin can finish
    // loading and close before the next frame.
    const auto* node =
        organization_.Find(TabIdentity::ExistingId(tab->GetContents()));
    if (!tab->GetContents()->IsLoading() || !node || node->saved ||
        node->favorite) {
      QueueRefresh();
      return;
    }
    // One navigation can report loading, title and favicon changes in
    // separate tasks. Render their latest state together on a bounded delay.
    // Never restart the timer, even under continuous page updates.
    if (!tab_update_.IsRunning())
      tab_update_.Start(FROM_HERE, base::Milliseconds(16), this,
                        &Sidebar::QueueRefresh);
  }
  void OnTabPinnedStateChanged(tabs::TabHandle tab) override {
    auto* tabs = browser_->GetTabStripModel();
    const int index = tabs->GetIndexOfTab(tab);
    if (writable_ && space_id_ == SpaceIdentity::GetId(browser_) &&
        index >= 0 && index < tabs->count()) {
      const auto id = TabIdentity::GetId(tabs->GetWebContentsAt(index));
      std::string error;
      if (organization_.AdoptTab(id, &error) &&
          organization_.SetFavorite(id, tabs->GetTabAtIndex(index)->IsPinned(),
                                    &error)) {
        // Native pinning is a separate live-tab edit; organization Undo must
        // not undo only its persisted half.
        organization_undo_.Clear();
        Persist();
      } else {
        SetStatus(error);
      }
    }
    QueueRefresh();
  }
  void OnSplitTabChanged(const SplitTabChange&) override {
    RefreshPeer();
    QueueRefresh();
  }
  void ExecuteCommand(int command, int) override {
    if (command == kQuickLookup || command == kBlankWindow ||
        command == kOneWindow || command == kMirrorWindow ||
        command == kMirrorTab ||
        (command >= kOtherWindowFirst && command < kOtherWindowEnd)) {
      std::string target;
      if (command == kMirrorTab) {
        target = context_id_;
      }
      if (command >= kOtherWindowFirst) {
        const size_t index = command - kOtherWindowFirst;
        if (index >= menu_spaces_.size()) {
          return;
        }
        target = menu_spaces_[index].id;
      }
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE,
          base::BindOnce(&Sidebar::RunWindowCommand, weak_factory_.GetWeakPtr(),
                         command, target));
      return;
    }
    if (command == kDeleteFolder || command == kDeleteSpace) {
      const bool space = command == kDeleteSpace;
      const auto* node = space ? nullptr : organization_.Find(context_id_);
      if (!writable_ || drag_hold_ || !editing_node_.empty() ||
          (!space && (!node || node->kind != Node::Kind::kFolder))) {
        SetStatus("Finish the current edit and try again.");
        return;
      }
      const auto reason = space ? WorkspaceController::Get().SpaceDeletionError(
                                      browser_, space_id_)
                                : std::string();
      RevealEditor();
      editing_id_ = space ? space_id_ : context_id_;
      if (!space)
        deletion_snapshot_ = organization_;
      editor_->SetPalette(palette_);
      editor_->Confirm(space ? SidebarEditor::Purpose::kDeleteSpace
                             : SidebarEditor::Purpose::kDeleteFolder,
                       !reason.empty()
                           ? u"Can’t delete this Space"
                           : u"Delete “" +
                                 (space ? std::u16string(heading_->GetText())
                                        : Title(*node)) +
                                 u"”?",
                       !reason.empty() ? base::UTF8ToUTF16(reason)
                       : space ? u"This Space is empty. Your profile and "
                                 u"logins stay on this Mac."
                               : u"Pins and subfolders will be removed. Open "
                                 u"tabs and Favorites stay.",
                       !reason.empty());
      QueueRefresh();
      return;
    }
    if (command == kFetchSiteIcons) {
      auto& controller = WorkspaceController::Get();
      controller.SetFetchSiteIcons(
          browser_, !controller.SpaceForBrowser(browser_).fetch_site_icons);
      return;
    }
    if (command == kSmartTabNames) {
      auto& controller = WorkspaceController::Get();
      const bool enable = !controller.SpaceForBrowser(browser_).smart_tab_names;
      controller.SetSmartTabNames(browser_, enable);
      SetStatus(enable ? "◆ Smart names on" : "Smart names off",
                base::Seconds(3));
      return;
    }
    if (command == kOpenSettings) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, base::BindOnce(&Sidebar::RunCommandBarAction,
                                    weak_factory_.GetWeakPtr(),
                                    CommandBarAction::kSettings));
      return;
    }
    if (command == kReportProblem) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, base::BindOnce(&Sidebar::ReportProblem,
                                    weak_factory_.GetWeakPtr()));
      return;
    }
    if (command == kSiteNotices) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, base::BindOnce(&Sidebar::ConfigureSiteNotices,
                                    weak_factory_.GetWeakPtr()));
      return;
    }
    if (command == kCheckUpdates) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, base::BindOnce([](bool restart) {
            if (restart)
              updates::Restart();
            else
              updates::Check();
          }, updates::Ready()));
      return;
    }
    if (command == kAutomaticUpdates) {
      updates::SetAutomatic(!updates::Automatic());
      return;
    }
#if BUILDFLAG(IS_MAC)
    if (command == kAssistantSettings || command == kOneTimeConnection) {
      // Finish the Cocoa menu loop before moving focus or opening a panel.
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<Sidebar> self, int command) {
                if (!self || !self->CanHandleAccelerators()) {
                  return;
                }
                if (command == kAssistantSettings) {
                  self->RunCommandBarAction(CommandBarAction::kModelAccess);
                } else {
                  ShowOneTimeModelBridge(self->browser_);
                }
              },
              weak_factory_.GetWeakPtr(), command));
      return;
    }
#endif
    if (command == kImportBrowser) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, base::BindOnce([](base::WeakPtr<BrowserWindowInterface> owner) {
            if (owner) migration::ShowImport(owner.get());
          }, browser_->GetWeakPtr()));
      return;
    }
    if (command == 13) {
      ToggleSidebar();
      return;
    }
    if (command >= 1000 && command < 2000) {
      const size_t index = command - 1000;
      if (index < menu_spaces_.size())
        SelectSpace(menu_spaces_[index].id);
      return;
    }
    if (command == 10 || command == 12) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, base::BindOnce(&Sidebar::OpenSpaceEditor,
                                    weak_factory_.GetWeakPtr(), command == 10));
      return;
    }
    if (command == 14) {
      if (auto* folder = GitHubFolder::ForProfile(browser_->GetProfile())) {
        const auto space = SpaceIdentity::GetId(browser_);
        folder->SetEnabled(space, !folder->Enabled(space));
      }
      QueueRefresh();
      return;
    }
    if (command >= 3000 && command < 3006) {
      WorkspaceController::Get().SetTheme(
          browser_, std::string(kThemeKeys.at(command - 3000)));
      QueueRefresh();
      return;
    }
    if (command >= 3100 && command < 3106) {
      WorkspaceController::Get().SetIcon(
          browser_, std::string(kIconKeys.at(command - 3100)));
      QueueRefresh();
      return;
    }
    if (!writable_)
      return;
    if (command == kCopyHere) {
      OpenCopyHere(context_id_);
      return;
    }
    if (command == kDuplicateTab) {
      const int index = ResolveTab(context_id_);
      if (index >= 0 && CanChangeTabLayout(browser_) &&
          chrome::CanDuplicateTabAt(browser_, index))
        chrome::DuplicateTabAt(browser_, index);
      return;
    }
    const auto before = BeginOrganizationEdit();
    const auto id = context_id_;
    const auto* node = organization_.Find(id);
    if (!node)
      return;
    std::string error;
    if (command == 20) {
      NewFolder(true);
      return;
    }
    if (command == kUseOriginalTitle || command == kUseSmartName) {
      const int index = ResolveTab(id);
      if (smart_names_ && index >= 0 && node->title.empty())
        smart_names_->SetUseOriginal(
            browser_->GetTabStripModel()->GetWebContentsAt(index),
            command == kUseOriginalTitle);
      return;
    }
    if (command == 21) {
      BeginNodeRename(id);
      return;
    }
    if (command == kUseLivePRs) {
      auto* folder = GitHubFolder::ForProfile(browser_->GetProfile());
      if (!folder || space_id_ != SpaceIdentity::GetId(browser_) ||
          folder->Enabled(space_id_) ||
          !migration::ArchiveSavedPRs(organization_, id)) {
        return;
      }
      CommitOrganizationEdit(before);
      if (writable_) {
        folder->SetEnabled(space_id_, true);
      }
      QueueRefresh();
      return;
    }
    if (command == 22 && node->kind == Node::Kind::kFolder)
      organization_.DissolveFolder(id, &error);
    if (command == kRemoveSavedPage) {
      if (ResolveTab(id) < 0 && !RemotePage(id)) {
        organization_.ForgetTab(id, &error);
      } else {
        organization_.Move(id, "", "", &error);
        organization_.SetSaved(id, false, &error);
      }
      CommitOrganizationEdit(before);
      QueueRefresh();
      return;
    }
    if (command == kResetSavedPage || command == kReplaceSavedPage) {
      RunSavedPageCommand(id, static_cast<SavedPageMenuCommand>(command));
      return;
    }
    const int index = ResolveTab(id);
    if (command == kSplitWithNewTab) {
      if (index >= 0 && index == browser_->GetTabStripModel()->active_index()) {
        QueueSplitViewChange(browser_, SplitViewChange::kAddPane);
      }
      return;
    }
    if (command >= 28 && command <= 30) {
      const auto action = command == 28   ? SplitAction::kBesideCurrent
                          : command == 29 ? SplitAction::kStackWithCurrent
                                          : SplitAction::kSeparate;
      QueueSplitAction(
          browser_, id, action,
          base::BindOnce(
              [](base::WeakPtr<Sidebar> self, bool accepted) {
                if (!self)
                  return;
                self->SetStatus(
                    accepted ? "" : "Choose two ordinary tabs in this space.");
                self->QueueRefresh();
              },
              weak_factory_.GetWeakPtr()));
      return;
    }
    if (command == 23) {
      CloseTab(id);
      return;
    }
    if (command == 24) {
      // Chromium owns the live Favorite bit. Change it on the owning strip,
      // including when this menu was opened on the other window's tile.
      auto* owner = index >= 0 ? this : PeerSidebar();
      const int target = owner ? owner->ResolveTab(id) : -1;
      if (target >= 0) {
        if (CanChangeTabLayout(owner->browser_)) {
          auto* tabs = owner->browser_->GetTabStripModel();
          tabs->SetTabPinned(target, !tabs->IsTabPinned(target));
        }
      } else if (node->favorite &&
                 organization_.SetFavorite(id, false, &error)) {
        CommitOrganizationEdit(before);
        QueueRefresh();
      }
      return;
    }
    if (command == 31 && node->kind == Node::Kind::kTab &&
        node->parent.empty())
      organization_.SetSaved(id, !node->saved, &error);
    if (command >= SidebarMoveMenu::kFirstCommand) {
      auto* target = move_menu_ ? move_menu_->Lookup(command) : nullptr;
      if (!target || space_id_ != SpaceIdentity::GetId(browser_) ||
          !CanChangeTabLayout(browser_))
        return;
      if (target->space != space_id_) {
        // Tear down Cocoa's tracking loop before changing window ownership.
        base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
            FROM_HERE,
            base::BindOnce(&Sidebar::StartTransfer, weak_factory_.GetWeakPtr(),
                           space_id_, id, *target));
        return;
      }
      organization_.Move(id, target->folder, "", &error);
    }
    if (command == SidebarMoveMenu::kUp || command == SidebarMoveMenu::kDown) {
      auto siblings = organization_.Children(node->parent);
      auto at = std::ranges::find(siblings, id);
      if (at != siblings.end()) {
        if (command == SidebarMoveMenu::kUp && at != siblings.begin())
          organization_.Move(id, node->parent, *(at - 1), &error);
        if (command == SidebarMoveMenu::kDown && at + 1 != siblings.end())
          organization_.Move(id, node->parent,
                             at + 2 == siblings.end() ? "" : *(at + 2), &error);
      }
    }
    CommitOrganizationEdit(before);
    SetStatus(error);
    QueueRefresh();
  }
  bool IsCommandIdEnabled(int command) const override {
    if ((command >= kWindowsMenu && command <= kMirrorTab) ||
        (command >= kOtherWindowFirst && command < kOtherWindowEnd)) {
      return CanChangeTabLayout(browser_);
    }
    if (command == kSplitWithNewTab) {
      return writable_ && CanChangeTabLayout(browser_) &&
             CanAddSplitView(browser_) &&
             ResolveTab(context_id_) ==
                 browser_->GetTabStripModel()->active_index();
    }
    if (command == kResetSavedPage || command == kReplaceSavedPage)
      return writable_ &&
             CanRunSavedPageAction(browser_, organization_, context_id_,
                                   command == kResetSavedPage
                                       ? SavedPageAction::kReset
                                       : SavedPageAction::kReplace);
    if (command >= 28 && command <= 30) {
      const auto action = command == 28   ? SplitAction::kBesideCurrent
                          : command == 29 ? SplitAction::kStackWithCurrent
                                          : SplitAction::kSeparate;
      return writable_ && CanRunSplitAction(browser_, context_id_, action);
    }
    if (command == kReportProblem || command == kCheckUpdates ||
        command == kAutomaticUpdates || command == kOpenSettings)
      return true;
    if (command == 13)
      return CanChangeTabLayout(browser_);
    return command < 20 || (command >= 1000 && command < 2000) || writable_;
  }

 private:
  void ClearOrUndoTemporary() {
    if (!writable_ || drag_hold_ || !editing_node_.empty()) {
      SetStatus(!writable_
                    ? "Temporary tabs are read-only."
                    : "Finish editing or dragging before clearing tabs.");
      return;
    }
    if (temporary_clear_->can_undo()) {
      temporary_clear_->Undo();
      SetStatus("");
    } else {
      SetStatus(temporary_clear_->Clear(organization_));
    }
    QueueRefresh();
  }

  void ToggleSidebar() {
    if (!CanChangeTabLayout(browser_) || !editing_node_.empty() || drag_hold_)
      return;
    if (auto* shell = BrowserView::GetBrowserViewForBrowser(browser_))
      SetShellCollapsed(shell, !shell->GetProperty(kShellCollapsedKey));
  }
  void AddWelcome(views::View* contents) {
    welcome_ = contents->AddChildView(std::make_unique<views::View>());
    welcome_->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets::VH(8, 9), 8));
    welcome_->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    welcome_->GetViewAccessibility().SetName(u"Browser setup");
    welcome_title_ = welcome_->AddChildView(
        std::make_unique<views::Label>(u"Welcome to Dandy"));
    welcome_title_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    welcome_title_->SetFontList(
        gfx::FontList().DeriveWithSizeDelta(4).DeriveWithWeight(
            gfx::Font::Weight::SEMIBOLD));
    welcome_detail_ = welcome_->AddChildView(std::make_unique<views::Label>(
        u"Try this beta on non-sensitive pages. Live download checks are "
        u"unavailable. Imports leave passwords and sign-ins behind."));
    welcome_detail_->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
    welcome_detail_->SetMultiLine(true);
    welcome_detail_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    auto* sources = welcome_->AddChildView(std::make_unique<views::View>());
    auto* layout = sources->SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets(), 8));
    for (auto source : {migration::Source::kArc, migration::Source::kChrome}) {
      const bool arc = source == migration::Source::kArc;
      auto* button = sources->AddChildView(
          MakeButton(arc ? u"From Arc" : u"From Chrome",
                     base::BindRepeating(
                         [](base::WeakPtr<BrowserWindowInterface> owner,
                            migration::Source source) {
                           if (owner)
                             migration::ShowProfilePicker(owner.get(), source);
                         },
                         browser_->GetWeakPtr(), source)));
      button->SetLabelStyle(views::style::STYLE_BODY_3_BOLD);
      button->SetMinSize(gfx::Size(0, 36));
      button->GetViewAccessibility().SetName(arc ? u"Import from Arc"
                                                 : u"Import from Chrome");
      layout->SetFlexForView(button, 1);
      welcome_sources_.push_back(button);
    }
    gfx::Size source_size;
    for (const auto& button : welcome_sources_)
      source_size.SetToMax(button->GetPreferredSize());
    for (auto& button : welcome_sources_)
      button->SetPreferredSize(source_size);
    welcome_tour_ = welcome_->AddChildView(
        MakeButton(u"Take the Dandy tour",
                   base::BindRepeating(&Sidebar::OpenTour,
                                       weak_factory_.GetWeakPtr())));
    welcome_tour_->SetTooltipText(
        kMacShortcuts
            ? u"Explore tabs, site protection and optional assistants."
            : u"Explore tabs, Spaces and split view.");
    welcome_skip_ = welcome_->AddChildView(MakeButton(
        u"Start fresh", base::BindRepeating(&Sidebar::DismissWelcome,
                                            weak_factory_.GetWeakPtr())));
    welcome_skip_->SetTooltipText(u"Import later from Space options");
#if BUILDFLAG(IS_MAC)
    welcome_assistant_ = welcome_->AddChildView(
        MakeButton(u"Set up Codex or Claude Code",
                   base::BindRepeating(&Sidebar::RunCommandBarAction,
                                       weak_factory_.GetWeakPtr(),
                                       CommandBarAction::kModelAccess)));
    welcome_assistant_->SetTooltipText(
        u"Open Model access. You choose what to share.");
#endif
  }

  void AddWhatsNew() {
    auto* state = g_browser_process->local_state();
    if (state->GetInteger(kHighlightsSeen) >= kHighlightsRevision) {
      return;
    }
    // A pre-existing Space catalog distinguishes an upgrade from a clean
    // install, even when the first-run experience was suppressed.
    if (state->GetDict(kSpacesPref).empty()) {
      state->SetInteger(kHighlightsSeen, kHighlightsRevision);
      return;
    }
    highlights_ = AddChildView(std::make_unique<views::View>());
    auto* layout =
        highlights_->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal));
    read_highlights_ = highlights_->AddChildView(MakeButton(
        u"What’s new in Beta " + base::NumberToString16(kHighlightsRevision),
        base::BindRepeating(&Sidebar::OpenWhatsNew,
                            weak_factory_.GetWeakPtr())));
    read_highlights_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    read_highlights_->SetImageLabelSpacing(8);
    layout->SetFlexForView(read_highlights_, 1);
    dismiss_highlights_ = highlights_->AddChildView(
        MakeButton(u"", base::BindRepeating(&Sidebar::DismissWhatsNew,
                                            weak_factory_.GetWeakPtr())));
    dismiss_highlights_->SetMinSize(gfx::Size(32, 32));
    dismiss_highlights_->SetTooltipText(u"Dismiss What’s new");
    dismiss_highlights_->GetViewAccessibility().SetName(u"Dismiss What’s new");
    // One acknowledgement covers every window and Space on this installation.
    highlights_changes_.Init(state);
    highlights_changes_.Add(kHighlightsSeen,
                            base::BindRepeating(&Sidebar::RefreshWhatsNew,
                                                weak_factory_.GetWeakPtr()));
    RefreshWhatsNew();
  }

  void RefreshWhatsNew() {
    if (!highlights_) {
      return;
    }
    const int seen =
        g_browser_process->local_state()->GetInteger(kHighlightsSeen);
    highlights_->SetVisible(seen < kHighlightsRevision);
    if (!highlights_->GetVisible()) {
      return;
    }
    highlights_->SetBackground(
        views::CreateRoundedRectBackground(palette_.hover, 8));
    read_highlights_->SetEnabledTextColors(palette_.ink);
    read_highlights_->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromVectorIcon(vector_icons::kStarFilledIcon,
                                       palette_.accent, 14));
    dismiss_highlights_->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromVectorIcon(vector_icons::kCloseIcon, palette_.muted,
                                       14));
  }

  static void AcknowledgeWhatsNew() {
    auto* state = g_browser_process->local_state();
    if (state->GetInteger(kHighlightsSeen) < kHighlightsRevision) {
      state->SetInteger(kHighlightsSeen, kHighlightsRevision);
    }
  }

  void DismissWhatsNew() {
    AcknowledgeWhatsNew();
    new_tab_->RequestFocus();
  }

  void OpenWhatsNew() {
    if (OpenStartPage(GURL("chrome://new-tab-page/#whats-new"))) {
      AcknowledgeWhatsNew();
    }
  }

  void OpenTour() { OpenStartPage(GURL("chrome://new-tab-page/#spaces")); }

  bool OpenStartPage(const GURL& url) {
    content::OpenURLParams params(url, content::Referrer(),
                                  WindowOpenDisposition::kNewForegroundTab,
                                  ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
    return browser_->OpenURL(params, {}) != nullptr;
  }

  void DismissWelcome() {
    welcome_->SetVisible(false);
    new_tab_->RequestFocus();
    SetStatus("Import later from Space options (···).");
  }

  void UpdateWelcome() {
    if (!welcome_ || !welcome_->GetVisible())
      return;
    if (WorkspaceController::Get().Spaces().size() > 1) {
      welcome_->SetVisible(false);
      return;
    }
    welcome_title_->SetEnabledColor(palette_.ink);
    welcome_title_->SetBackgroundColor(palette_.surface);
    welcome_detail_->SetEnabledColor(palette_.muted);
    welcome_detail_->SetBackgroundColor(palette_.surface);
    for (auto& button : welcome_sources_) {
      button->SetBackground(
          views::CreateRoundedRectBackground(palette_.selected, 9));
      button->SetEnabledTextColors(palette_.ink);
    }
    welcome_tour_->SetEnabledTextColors(palette_.ink);
    welcome_tour_->SetBackground(
        views::CreateRoundedRectBackground(palette_.selected, 9));
    if (welcome_assistant_)
      welcome_assistant_->SetEnabledTextColors(palette_.muted);
    welcome_skip_->SetEnabledTextColors(palette_.selected);
    welcome_skip_->SetBackground(
        views::CreateRoundedRectBackground(palette_.ink, 9));
  }

  void OpenAllSpaces() { SpaceMenu(all_spaces_, true); }
  void OpenSpaceOptions() { SpaceMenu(space_options_, false); }
  std::unique_ptr<views::LabelButton> MakeButton(
      std::u16string_view title,
      base::RepeatingClosure callback) {
    auto button =
        std::make_unique<views::LabelButton>(std::move(callback), title);
    // These are standalone actions and tiles. Tab rows keep a leading title.
    button->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    if (!title.empty())
      button->SetLabelStyle(views::style::STYLE_BODY_3);
    button->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(6, 8)));
    button->SetEnabledTextColors(palette_.muted);
    button->SetMinSize(gfx::Size(0, 32));
    button->SetFocusRingCornerRadius(7);
    return button;
  }
  void SetStatus(const std::string& text,
                 base::TimeDelta duration = base::Seconds(8)) {
    status_timeout_.Stop();
    if (!text.empty()) {
      status_timeout_.Start(
          FROM_HERE, duration,
          base::BindOnce(&Sidebar::SetStatus, weak_factory_.GetWeakPtr(),
                         std::string(), base::TimeDelta()));
    }
    status_->SetText(base::UTF8ToUTF16(text));
    status_->SetVisible(!text.empty());
  }
  Sidebar* PeerSidebar() const {
    auto* peer = WorkspaceController::Get().MirrorPeer(browser_);
    return peer ? Sidebar::Get(peer->GetUnownedUserDataHost()) : nullptr;
  }
  void RefreshPeer() {
    if (auto* peer = PeerSidebar()) {
      peer->QueueRefresh();
    }
  }
  content::WebContents* RemotePage(const std::string& id) const {
    auto* peer = PeerSidebar();
    if (!peer) {
      return nullptr;
    }
    int index = peer->ResolveTab(id);
    return index < 0
               ? nullptr
               : peer->browser_->GetTabStripModel()->GetWebContentsAt(index);
  }
  std::vector<std::string> RowMembers(const std::string& id, int index) const {
    if (index < 0) {
      if (auto* peer = PeerSidebar()) {
        return SplitTabIds(peer->browser_, peer->ResolveTab(id));
      }
    }
    return SplitTabIds(browser_, index);
  }
  void QueueRefresh() {
    if (queued_)
      return;
    queued_ = true;
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(&Sidebar::Refresh, weak_factory_.GetWeakPtr()));
  }
  int ResolveTab(const std::string& id) const {
    auto* tabs = browser_->GetTabStripModel();
    // Refresh already visits every tab. Reuse that pass for repeated lookups
    // but never treat a cached position as authority to target a tab.
    if (auto hit = tab_indices_.find(id);
        hit != tab_indices_.end() && hit->second < tabs->count() &&
        TabIdentity::ExistingId(tabs->GetWebContentsAt(hit->second)) == id)
      return hit->second;
    // A complete index is authoritative for misses until the next strip
    // mutation clears it. Otherwise every mirrored row would rescan the strip.
    if (tab_indices_.size() == static_cast<size_t>(tabs->count()) &&
        !tab_indices_.contains(id)) {
      return -1;
    }
    for (int i = 0; i < tabs->count(); ++i)
      if (TabIdentity::GetId(tabs->GetWebContentsAt(i)) == id)
        return i;
    return -1;
  }
  std::vector<std::string> SidebarItemIds() const {
    std::vector<std::string> ids;
    std::set<std::string> seen;
    for (const auto& id : pin_ids_) {
      if (ResolveTab(id) >= 0 || RemotePage(id) ||
          (organization_.Find(id) &&
           !organization_.Find(id)->saved_url.empty())) {
        ids.push_back(id);
        seen.insert(id);
      }
    }
    for (const auto& id : visible_ids_) {
      const auto* node = organization_.Find(id);
      if (!node || node->kind != Node::Kind::kTab || seen.contains(id))
        continue;
      const int index = ResolveTab(id);
      if (index < 0 && node->saved_url.empty() && !RemotePage(id)) {
        continue;
      }
      const auto members = RowMembers(id, index);
      if (members.size() == 2 && node_rows_.contains(members[0]) &&
          node_rows_.contains(members[1])) {
        // Number shortcuts address the same divided row the user sees. Pane
        // shortcuts remain independent. Reuse the existing recency owner so
        // selecting the row does not unnecessarily change its focused page.
        auto selected = members.front();
        for (const auto& recent : recent_tabs_->recent_ids()) {
          if (std::ranges::find(members, recent) != members.end()) {
            selected = recent;
            break;
          }
        }
        seen.insert(members.begin(), members.end());
        ids.push_back(selected);
      } else {
        seen.insert(id);
        ids.push_back(id);
      }
    }
    return ids;
  }
  void SelectSidebarItem(size_t index) {
    const auto ids = SidebarItemIds();
    if (index < ids.size())
      Activate(ids[index]);
  }
  std::u16string RecentTitle(const std::string& id) const {
    const auto* node = organization_.Find(id);
    return node ? Title(*node) : std::u16string();
  }
  void HandleRecentTabCommand(bool previous) {
    if (CanHandleAccelerators())
      recent_tabs_->Cycle(previous);
  }
  OrganizationModel BeginOrganizationEdit() {
    CaptureSavedPages(browser_, &organization_);
    return organization_;
  }
  void CommitOrganizationEdit(const OrganizationModel& before) {
    folder_notice_timeout_.Stop();
    Persist();
    if (writable_)
      organization_undo_.Record(before, organization_);
    else
      organization_undo_.Clear();
  }
  void UndoOrganizationEdit() {
    if (!writable_ || drag_hold_ || !editing_node_.empty() ||
        editor_->GetVisible() || space_id_ != SpaceIdentity::GetId(browser_) ||
        !CanHandleAccelerators())
      return;
    OrganizationModel proposed;
    std::string error;
    // Read the owning space again: cached view state is not authority to undo
    // over a later persisted edit.
    if (!ReadOrganization(browser_->GetProfile()->GetPrefs(), space_id_,
                          &proposed, &error)) {
      writable_ = false;
      organization_undo_.Clear();
      SetStatus(error);
      QueueRefresh();
      return;
    }
    if (!organization_undo_.Undo(proposed)) {
      // Refresh from the valid newer state rather than writing our stale cache
      // back over the edit that caused this refusal.
      organization_ = std::move(proposed);
      organization_undo_.Clear();
      SetStatus("Undo is no longer available.");
      QueueRefresh();
      return;
    }
    organization_ = std::move(proposed);
    Persist();
    if (writable_)
      SetStatus("");
    QueueRefresh();
  }
  void Persist() {
    if (!writable_)
      return;
    std::string error;
    CaptureSavedPages(browser_, &organization_);
    if (auto* peer = PeerSidebar()) {
      CaptureSavedPages(peer->browser_, &organization_);
    }
    if (!WriteOrganization(browser_->GetProfile()->GetPrefs(), space_id_,
                           organization_, &error)) {
      writable_ = false;
      SetStatus(error);
      return;
    }
    // Publish the committed order before the next input event. Queue just
    // the visual refresh, so two rapid edits never write stale snapshots.
    auto* peer = PeerSidebar();
    if (peer && peer->space_id_ == space_id_ && peer->writable_ &&
        peer->organization_.snapshot() != organization_.snapshot()) {
      peer->organization_ = organization_;
      peer->organization_undo_.Clear();
      peer->QueueRefresh();
    }
  }
  std::u16string Title(const Node& node) const {
    if (!node.title.empty())
      return base::UTF8ToUTF16(node.title);
    const int index = ResolveTab(node.id);
    if (index >= 0) {
      auto* contents = browser_->GetTabStripModel()->GetWebContentsAt(index);
      if (!node.saved_title.empty() &&
          IsFailedSavedPage(contents, node.saved_url)) {
        return base::UTF8ToUTF16(node.saved_title);
      }
      // Freshly reopened saved pages already have a useful label. Do not
      // replace it with the native Untitled fallback before their first load.
      if (!contents->GetController().IsInitialNavigation() ||
          !contents->GetTitle().empty() || node.saved_url.empty()) {
        auto text = tabs::TabData::FromTabInterface(
                        browser_->GetTabStripModel()->GetTabAtIndex(index))
                        .title;
        if (!text.empty())
          return text;
      }
    }
    if (auto* peer = PeerSidebar();
        index < 0 && peer && peer->ResolveTab(node.id) >= 0) {
      return peer->Title(node);
    }
    if (!node.saved_title.empty())
      return base::UTF8ToUTF16(node.saved_title);
    if (!node.saved_url.empty())
      return base::UTF8ToUTF16(node.saved_url);
    return u"New tab";
  }
  bool CanCopyHere(const std::string& id) const {
    auto* page = RemotePage(id);
    if (!page || page->IsBeingDestroyed() || page->IsCrashed() ||
        IsModelTaskTab(page) ||
        !page->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      return false;
    }
    auto* entry = page->GetController().GetLastCommittedEntry();
    return entry && !entry->GetHasPostData() &&
           !page->GetController().GetPendingEntry();
  }
  void OpenCopyHere(const std::string& id) {
    if (!CanCopyHere(id) || !CanChangeTabLayout(browser_)) {
      SetStatus("That page can’t be copied here.", base::Seconds(3));
      return;
    }
    // Clone the browser navigation entry like Duplicate tab. The original
    // keeps its document, identity and unsaved state in the other window.
    auto copy = RemotePage(id)->Clone();
    auto* tabs = browser_->GetTabStripModel();
    tabs->InsertWebContentsAt(tabs->count(), std::move(copy), ADD_ACTIVE);
  }
  void Activate(const std::string& id) {
    context_id_ = id;
    const auto* node = organization_.Find(id);
    if (!node)
      return;
    if (node->kind == Node::Kind::kFolder) {
      if (!writable_)
        return;
      std::string error;
      organization_.SetCollapsed(id, !node->collapsed, &error);
      Persist();
      QueueRefresh();
    } else if (const int index = ResolveTab(id); index >= 0) {
      browser_->GetTabStripModel()->ActivateTabAt(index);
    } else if (RemotePage(id)) {
      if (!WorkspaceController::Get().SelectMirrorTab(browser_, id)) {
        SetStatus("Finish switching or close the dialog first.",
                  base::Seconds(4));
      }
    } else if (writable_) {
      if (!OpenSavedPage(browser_, organization_, id))
        SetStatus(WorkspaceController::Get().error().empty()
                      ? "This pinned page is unavailable. Try again after "
                        "closing any dialog."
                      : WorkspaceController::Get().error());
    }
  }
  bool CloseLastSavedPage() {
    auto* tabs = browser_->GetTabStripModel();
    if (!writable_ || tabs->count() != 1 || !CanChangeTabLayout(browser_))
      return false;
    const auto id = TabIdentity::ExistingId(tabs->GetActiveWebContents());
    const auto* node = organization_.Find(id);
    if (!node || (!node->saved && !node->favorite) ||
        node->saved_url.empty())
      return false;
    CloseTab(id);
    return true;
  }
  void CloseTab(const std::string& id) {
    const int index = ResolveTab(id);
    if (index < 0) {
      auto* peer = PeerSidebar();
      if (peer && peer->ResolveTab(id) >= 0 &&
          CanChangeTabLayout(peer->browser_)) {
        peer->CloseTab(id);
      }
      return;
    }
    if (index >= 0) {
      const auto* node = organization_.Find(id);
      if (writable_ && node && (node->saved || node->favorite) &&
          !node->saved_url.empty() &&
          browser_->GetTabStripModel()->count() == 1)
        NewTab();
      browser_->GetTabStripModel()->CloseWebContentsAt(
          index, TabCloseTypes::CLOSE_USER_GESTURE |
                     TabCloseTypes::CLOSE_CREATE_HISTORICAL_TAB);
    }
  }
  bool RowKey(std::string id, const ui::KeyEvent& event) {
    if (event.key_code() == ui::VKEY_UP || event.key_code() == ui::VKEY_DOWN) {
      auto at = std::ranges::find(visible_ids_, id);
      if (at != visible_ids_.end()) {
        if (event.key_code() == ui::VKEY_UP && at != visible_ids_.begin())
          --at;
        else if (event.key_code() == ui::VKEY_DOWN &&
                 at + 1 != visible_ids_.end())
          ++at;
        node_rows_.at(*at)->button()->RequestFocus();
      }
      return true;
    }
    const auto* node = organization_.Find(id);
    if (!node)
      return false;
    if (event.key_code() == ui::VKEY_F2) {
      context_id_ = id;
      ExecuteCommand(21, 0);
      return true;
    }
    if ((event.key_code() == ui::VKEY_LEFT ||
         event.key_code() == ui::VKEY_RIGHT) &&
        node->kind == Node::Kind::kFolder) {
      const bool collapsed = event.key_code() == ui::VKEY_LEFT;
      if (node->collapsed != collapsed)
        Activate(id);
      return true;
    }
    return false;
  }
  // Keyboard commands can enter an edit while the entire sidebar is hidden.
  // Lay out before requesting focus, otherwise the field cannot receive input.
  void RevealEditor() {
    auto* shell = BrowserView::GetBrowserViewForBrowser(browser_);
    if (shell && shell->GetProperty(kShellCollapsedKey)) {
      SetShellCollapsed(shell, false);
      shell->DeprecatedLayoutImmediately();
    }
  }
  void BeginNodeRename(const std::string& id) {
    if (!writable_ || drag_hold_ || !editing_node_.empty())
      return;
    const auto* node = organization_.Find(id);
    if (!node)
      return;
    RevealEditor();
    const auto original = Title(*node);
    undo_organization_->SetEnabled(false);
    if (!node_rows_.contains(id)) {
      editing_id_ = id;
      editor_->SetPalette(palette_);
      editor_->Open(SidebarEditor::Purpose::kRenamePinnedTab, original);
      return;
    }
    CloseEditor();
    editing_node_ = id;
    node_rows_.at(id)->StartEditing(original);
  }
  bool CommitNodeRename(const std::string& id, std::u16string text) {
    if (!writable_ || editing_node_ != id)
      return false;
    const auto before = BeginOrganizationEdit();
    std::string error;
    if (!organization_.Rename(id, base::UTF16ToUTF8(text), &error)) {
      SetStatus(error);
      return false;
    }
    CommitOrganizationEdit(before);
    editing_node_.clear();
    SetStatus(error);
    QueueRefresh();
    return true;
  }
  void CancelNodeRename() {
    editing_node_.clear();
    QueueRefresh();
  }
  void ClearDropIndicator() {
    temporary_heading_->parent()->SetBackground(nullptr);
    for (auto& [id, row] : node_rows_)
      row->SetDropIndicator(OrganizationRow::DropIndicator::kNone);
  }
  void FinishDrag() {
    ClearDropIndicator();
    drag_hold_.RunAndReset();
    if (pending_split_) {
      base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
          FROM_HERE, std::move(pending_split_));
    }
    QueueRefresh();
  }
  std::optional<std::string> DragSource(const ui::OSExchangeData& data) const {
    auto pickle = data.GetPickledData(OrganizationDragFormat());
    if (!writable_ || !pickle || pickle->size() > 1024)
      return std::nullopt;
    base::PickleIterator reader(*pickle);
    int version = 0;
    std::string space, source;
    if (!reader.ReadInt(&version) || version != 1 ||
        !reader.ReadString(&space) || space != space_id_ ||
        !reader.ReadString(&source) || !reader.ReachedEnd() ||
        !organization_.Find(source))
      return std::nullopt;
    return source;
  }
  void WriteDragDataForView(views::View* sender,
                            const gfx::Point& press_pt,
                            ui::OSExchangeData* data) override {
    const auto found = context_views_.find(sender);
    if (found == context_views_.end())
      return;
    base::Pickle pickle;
    pickle.WriteInt(1);
    pickle.WriteString(space_id_);
    pickle.WriteString(found->second);
    data->SetPickledData(OrganizationDragFormat(), pickle);
    // AppKit requires a nonempty drag image. This helper writes only an image,
    // never a URL or text flavor that could escape into a different profile.
    auto* button = static_cast<views::LabelButton*>(sender);
    button_drag_utils::SetDragImage(
        GURL(), Title(*organization_.Find(found->second)),
        button->GetImage(views::Button::STATE_NORMAL), &press_pt, data);
  }
  int GetDragOperationsForView(views::View* sender,
                               const gfx::Point&) override {
    return writable_ && editing_node_.empty() && !editor_->GetVisible() &&
                   context_views_.contains(sender)
               ? ui::DragDropTypes::DRAG_MOVE
               : ui::DragDropTypes::DRAG_NONE;
  }
  bool CanStartDragForView(views::View* sender,
                           const gfx::Point& press,
                           const gfx::Point& current) override {
    return GetDragOperationsForView(sender, current) &&
           views::View::ExceededDragThreshold(current - press);
  }
  void OnWillStartDragForView(views::View*) override {
    drag_hold_ = WorkspaceController::Get().PreventSwitchingDuringDrag();
  }
  bool GetDropFormats(int* formats,
                      std::set<ui::ClipboardFormatType>* types) override {
    *formats = 0;
    types->insert(OrganizationDragFormat());
    return true;
  }
  bool AreDropTypesRequired() override { return true; }
  bool CanDrop(const ui::OSExchangeData& data) override {
    return editing_node_.empty() && !editor_->GetVisible() &&
           DragSource(data).has_value();
  }
  std::optional<SidebarDrop> DropAt(const ui::DropTargetEvent& event,
                                    bool indicate) {
    if (indicate)
      ClearDropIndicator();
    auto source = DragSource(event.data());
    if (!source)
      return std::nullopt;
    gfx::Point point = event.location();
    views::View::ConvertPointToTarget(this, scroll_, &point);
    if (!scroll_->GetLocalBounds().Contains(point))
      return std::nullopt;
    for (const auto& id : visible_ids_) {
      auto* row = node_rows_.at(id).get();
      point = event.location();
      views::View::ConvertPointToTarget(this, row, &point);
      if (!row->GetLocalBounds().Contains(point))
        continue;
      const auto* node = organization_.Find(id);
      if (node->kind == Node::Kind::kTab && point.y() >= row->height() / 4 &&
          point.y() < row->height() * 3 / 4) {
        const auto* from = organization_.Find(*source);
        if (from->kind != Node::Kind::kTab ||
            !CanSplitTabs(browser_, *source, id))
          return std::nullopt;
        if (indicate)
          row->SetDropIndicator(OrganizationRow::DropIndicator::kSplit);
        return SplitDrop{*source, id};
      }
      const auto placement =
          node->kind == Node::Kind::kFolder && point.y() >= 8 &&
                  point.y() < row->height() - 8
              ? DropPlacement::kInside
              : (point.y() < row->height() / 2 ? DropPlacement::kBefore
                                               : DropPlacement::kAfter);
      auto move =
          ProposeOrganizationMove(organization_, *source, id, placement);
      if (move && move->parent.empty()) {
        const bool target_saved = node->kind == Node::Kind::kFolder ||
                                  node->saved;
        const auto* source_node = organization_.Find(*source);
        if (source_node->kind == Node::Kind::kFolder && !target_saved)
          return std::nullopt;
        if (source_node->kind == Node::Kind::kTab) {
          auto proposed = organization_;
          std::string error;
          if (!proposed.Move(move->item, move->parent, move->before, &error) ||
              !proposed.SetSaved(move->item, target_saved, &error))
            return std::nullopt;
          move->saved = target_saved;
        }
      }
      if (move && indicate)
        row->SetDropIndicator(placement == DropPlacement::kInside
                                  ? OrganizationRow::DropIndicator::kInside
                              : placement == DropPlacement::kBefore
                                  ? OrganizationRow::DropIndicator::kBefore
                                  : OrganizationRow::DropIndicator::kAfter);
      if (move)
        return *move;
      return std::nullopt;
    }
    // The Temporary heading is a direct destination, including when empty or
    // above existing rows. Dropping here must not require finding a tiny gap.
    auto heading_point = event.location();
    views::View::ConvertPointToTarget(this, temporary_heading_->parent(),
                                      &heading_point);
    const bool temporary_header =
        temporary_heading_->parent()->GetLocalBounds().Contains(heading_point);
    if (!temporary_header && !visible_ids_.empty()) {
      auto* last = node_rows_.at(visible_ids_.back()).get();
      point = event.location();
      views::View::ConvertPointToTarget(this, last, &point);
      if (point.y() < last->height())
        return std::nullopt;
      if (indicate)
        last->SetDropIndicator(OrganizationRow::DropIndicator::kAfter);
    }
    if (temporary_header && indicate)
      temporary_heading_->parent()->SetBackground(
          views::CreateRoundedRectBackground(palette_.selected, 8));
    auto proposed = organization_;
    std::string error;
    if (!proposed.Move(*source, "", "", &error))
      return std::nullopt;
    if (organization_.Find(*source)->kind == Node::Kind::kFolder)
      return std::nullopt;
    if (!proposed.SetSaved(*source, false, &error))
      return std::nullopt;
    return OrganizationMove{*source, "", "", false};
  }
  int OnDragUpdated(const ui::DropTargetEvent& event) override {
    return DropAt(event, true) ? ui::DragDropTypes::DRAG_MOVE
                               : ui::DragDropTypes::DRAG_NONE;
  }
  void OnDragExited() override { ClearDropIndicator(); }
  DropCallback GetDropCallback(const ui::DropTargetEvent& event) override {
    auto drop = DropAt(event, false);
    ClearDropIndicator();
    if (!drop)
      return {};
    if (const auto* split = std::get_if<SplitDrop>(&*drop)) {
      return base::BindOnce(
          [](base::WeakPtr<Sidebar> self, std::string space, SplitDrop split,
             const ui::DropTargetEvent& event,
             ui::mojom::DragOperation& operation,
             std::unique_ptr<ui::LayerTreeOwner>) {
            operation = ui::mojom::DragOperation::kNone;
            if (!self || !self->writable_ || self->space_id_ != space ||
                self->DragSource(event.data()) != split.item ||
                !CanSplitTabs(self->browser_, split.item, split.target))
              return;
            // A task can run before AppKit delivers OnDragDone. Release the
            // drag guard first, then mutate the model outside the callback.
            auto* tabs = self->browser_->GetTabStripModel();
            auto source = tabs->GetWebContentsAt(self->ResolveTab(split.item))
                              ->GetWeakPtr();
            auto target = tabs->GetWebContentsAt(self->ResolveTab(split.target))
                              ->GetWeakPtr();
            auto commit = base::BindOnce(
                [](base::WeakPtr<Sidebar> self, std::string space,
                   base::WeakPtr<content::WebContents> source,
                   base::WeakPtr<content::WebContents> target,
                   SplitDrop split) {
                  if (!self || !self->writable_ || self->space_id_ != space) {
                    return;
                  }
                  auto* tabs = self->browser_->GetTabStripModel();
                  const int from = self->ResolveTab(split.item);
                  const int to = self->ResolveTab(split.target);
                  self->SetStatus(
                      source && target && from >= 0 && to >= 0 &&
                              tabs->GetWebContentsAt(from) == source.get() &&
                              tabs->GetWebContentsAt(to) == target.get() &&
                              SplitTabs(self->browser_, split.item,
                                        split.target)
                          ? ""
                          : "Couldn’t split. Choose two open tabs in this "
                            "space.");
                },
                self, space, source, target, std::move(split));
            if (self->drag_hold_) {
              self->pending_split_ = std::move(commit);
            } else {
              base::SequencedTaskRunner::GetCurrentDefault()
                  ->PostNonNestableTask(FROM_HERE, std::move(commit));
            }
            operation = ui::mojom::DragOperation::kMove;
          },
          weak_factory_.GetWeakPtr(), space_id_, *split);
    }
    auto move = std::get<OrganizationMove>(std::move(*drop));
    return base::BindOnce(
        [](base::WeakPtr<Sidebar> self, std::string space,
           OrganizationMove move, const ui::DropTargetEvent& event,
           ui::mojom::DragOperation& operation,
           std::unique_ptr<ui::LayerTreeOwner>) {
          operation = ui::mojom::DragOperation::kNone;
          if (!self || !self->writable_ || self->space_id_ != space ||
              self->DragSource(event.data()) != move.item)
            return;
          const int index = self->ResolveTab(move.item);
          const auto split =
              index >= 0
                  ? self->browser_->GetTabStripModel()->GetSplitForTab(index)
                  : std::nullopt;
          if (split) {
            base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
                FROM_HERE,
                base::BindOnce(
                    [](base::WeakPtr<Sidebar> self, std::string space,
                       OrganizationMove move, split_tabs::SplitTabId split) {
                      if (!self || !self->writable_ ||
                          self->space_id_ != space ||
                          !CanChangeTabLayout(self->browser_))
                        return;
                      const int index = self->ResolveTab(move.item);
                      auto* tabs = self->browser_->GetTabStripModel();
                      if (index < 0 || tabs->GetSplitForTab(index) != split)
                        return;
                      self->CommitOrganizationMove(move, true);
                    },
                    self, space, std::move(move), *split));
          } else if (index < 0 && move.saved == false) {
            base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
                FROM_HERE, base::BindOnce(
                               [](base::WeakPtr<Sidebar> self,
                                  std::string space, OrganizationMove move) {
                                 if (self && self->writable_ &&
                                     self->space_id_ == space &&
                                     CanChangeTabLayout(self->browser_))
                                   self->CommitOrganizationMove(move, false);
                               },
                               self, space, std::move(move)));
          } else if (!self->CommitOrganizationMove(move, false)) {
            return;
          }
          operation = ui::mojom::DragOperation::kMove;
        },
        weak_factory_.GetWeakPtr(), space_id_, std::move(move));
  }
  bool CommitOrganizationMove(const OrganizationMove& move, bool separate) {
    const auto before = BeginOrganizationEdit();
    const int original_index = ResolveTab(move.item);
    const bool native_favorite =
        original_index >= 0 &&
        browser_->GetTabStripModel()->GetTabAtIndex(original_index)->IsPinned();
    std::string error;
    auto proposed = organization_;
    if (!proposed.Move(move.item, move.parent, move.before, &error) ||
        (proposed.Find(move.item)->favorite &&
         !proposed.SetFavorite(move.item, false, &error)) ||
        (move.saved && !proposed.SetSaved(move.item, *move.saved, &error))) {
      SetStatus(error);
      return false;
    }
    if (!move.parent.empty())
      proposed.SetCollapsed(move.parent, false, &error);
    auto* tabs = browser_->GetTabStripModel();
    if (move.saved == false && ResolveTab(move.item) < 0 &&
        (!OpenSavedPage(browser_, organization_, move.item,
                        SavedPageOpenMode::kCurrentSpaceOnly) ||
         ResolveTab(move.item) < 0)) {
      SetStatus(
          "This page is open in another window. Close it there, then try "
          "again.");
      return false;
    }
    if (const int index = ResolveTab(move.item); index >= 0) {
      if (separate) {
        const auto split = tabs->GetSplitForTab(index);
        if (split)
          tabs->RemoveSplit(*split);
      }
      if (tabs->GetTabAtIndex(index)->IsPinned())
        tabs->SetTabPinned(index, false);
    }
    organization_ = std::move(proposed);
    if (native_favorite) {
      // Native pinning has its own state owner; do not advertise a partial
      // Undo.
      organization_undo_.Clear();
      Persist();
    } else {
      CommitOrganizationEdit(before);
    }
    QueueRefresh();
    return true;
  }
  void ClearMissingFavicons() {
    for (auto it = dormant_favicons_.begin(); it != dormant_favicons_.end();) {
      if (it->second.IsEmpty())
        it = dormant_favicons_.erase(it);
      else
        ++it;
    }
  }
  void OnSiteIconStored(const GURL& page) {
    std::erase_if(dormant_favicons_, [&](const auto& entry) {
      return entry.second.IsEmpty() && GURL(entry.first).host() == page.host();
    });
    QueueRefresh();
  }
  void OnDormantFavicon(const std::string& url,
                        const favicon_base::FaviconRawBitmapResult& result) {
    requested_favicons_.erase(url);
    auto& image = dormant_favicons_[url];
    if (result.is_valid()) {
      image = gfx::Image::CreateFrom1xPNGBytes(result.bitmap_data);
      if (!result.fetched_because_of_page_visit && !image.IsEmpty()) {
        if (auto* service = FaviconServiceFactory::GetForProfile(
                browser_->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS))
          service->TouchOnDemandFavicon(result.icon_url);
      }
    }
    if (!image.IsEmpty() || fetch_site_icons_)
      QueueRefresh();
  }
  ui::ImageModel CachedFavicon(const GURL& url, bool saved = false) {
    if (!url.SchemeIsHTTPOrHTTPS() || !url.is_valid())
      return {};
    const std::string key = url.spec();
    if (const auto it = dormant_favicons_.find(key);
        it != dormant_favicons_.end()) {
      if (saved && fetch_site_icons_ && it->second.IsEmpty())
        RequestMissingSiteIcon(browser_->GetProfile(), space_id_, url);
      return it->second.IsEmpty() ? ui::ImageModel()
                                  : ui::ImageModel::FromImage(it->second);
    }
    if (requested_favicons_.insert(key).second) {
      auto* service = FaviconServiceFactory::GetForProfile(
          browser_->GetProfile(), ServiceAccessType::EXPLICIT_ACCESS);
      if (service) {
        // Chromium searches this profile's local favicon database, first
        // by URL, then by host. Importing pins never visits their sites.
        service->GetRawFaviconForPageURL(
            url, {favicon_base::IconType::kFavicon}, 16,
            /*fallback_to_host=*/true,
            base::BindOnce(&Sidebar::OnDormantFavicon,
                           weak_factory_.GetWeakPtr(), key),
            &favicon_tracker_);
      } else {
        requested_favicons_.erase(key);
      }
    }
    return {};
  }
  ui::ImageModel SiteIcon(const Node& node, int index) {
    if (index < 0) {
      if (auto* peer = PeerSidebar(); peer && peer->ResolveTab(node.id) >= 0) {
        return peer->SiteIcon(node, peer->ResolveTab(node.id));
      }
    }
    if (index < 0)
      return CachedFavicon(GURL(node.saved_url), /*saved=*/true);
    auto* contents = browser_->GetTabStripModel()->GetWebContentsAt(index);
    const auto& url = contents->GetVisibleURL();
    if (url.SchemeIs("chrome") &&
        (url.host() == "newtab" || url.host() == "new-tab-page"))
      return {};
    auto icon = CommittedSiteIcon(contents);
    if (!icon.IsEmpty()) {
      return icon;
    }
    return CachedFavicon(url);
  }
  OrganizationRow* MakeNodeRow(const std::string& id,
                               int depth,
                               views::View* target,
                               bool split_segment) {
    const auto* node = organization_.Find(id);
    const bool folder = node->kind == Node::Kind::kFolder;
    const int index = folder ? -1 : ResolveTab(id);
    auto* remote = folder || index >= 0 ? nullptr : RemotePage(id);
    auto icon = folder
                    ? ui::ImageModel::FromVectorIcon(
                          node->collapsed ? vector_icons::kFolderFlippableIcon
                                          : vector_icons::kFolderOpenIcon,
                          palette_.accent, 16)
                    : SiteIcon(*node, index);
    const bool selected = !folder && id == active_id_ &&
                          (split_segment || !github_->RepresentsTab(index));
    // A display hint only. Keep the original title in tooltips and editors.
    std::u16string label;
    if (smart_names_ && index >= 0 && node->title.empty()) {
      label = smart_names_->LabelFor(
          browser_->GetTabStripModel()->GetWebContentsAt(index));
    }
    auto title = label.empty() ? Title(*node) : label;
    // Only reuse ordinary top-level Temporary rows. Their callbacks resolve
    // the stable ID at click time. Never recycle a view for a different tab.
    OrganizationRow* row = nullptr;
    if (target == temporary_rows_ && !folder && depth == 0 && index >= 0 &&
        !split_segment && label.empty()) {
      const auto old = reusable_rows_.find(id);
      if (old != reusable_rows_.end() &&
          old->second->MatchesTemporaryTab(title, icon, selected, palette_)) {
        row = old->second;
      }
    }
    if (!row) {
      row = target->AddChildView(std::make_unique<OrganizationRow>(
          title, icon, depth, folder, selected, node->collapsed, palette_,
          OrganizationRowActions{
              .activate = base::BindRepeating(&Sidebar::Activate,
                                              weak_factory_.GetWeakPtr(), id),
              .open_copy =
                  remote ? base::BindRepeating(&Sidebar::OpenCopyHere,
                                               weak_factory_.GetWeakPtr(), id)
                         : base::RepeatingClosure(),
              .close = (index >= 0 || remote)
                           ? base::BindRepeating(&Sidebar::CloseTab,
                                                 weak_factory_.GetWeakPtr(), id)
                           : base::RepeatingClosure(),
              .begin_rename = base::BindRepeating(
                  &Sidebar::BeginNodeRename, weak_factory_.GetWeakPtr(), id),
              .commit_rename = base::BindRepeating(
                  [](base::WeakPtr<Sidebar> self, std::string id,
                     std::u16string text) {
                    return self && self->CommitNodeRename(id, std::move(text));
                  },
                  weak_factory_.GetWeakPtr(), id),
              .cancel_rename = base::BindRepeating(&Sidebar::CancelNodeRename,
                                                   weak_factory_.GetWeakPtr()),
              .key = base::BindRepeating(
                  [](base::WeakPtr<Sidebar> self, std::string id,
                     const ui::KeyEvent& event) {
                    return self && self->RowKey(id, event);
                  },
                  weak_factory_.GetWeakPtr(), id),
              .drag_done = base::BindRepeating(&Sidebar::FinishDrag,
                                               weak_factory_.GetWeakPtr()),
              .context = this,
              .drag = this},
          split_segment ? OrganizationRow::Presentation::kSplitSegment
                        : OrganizationRow::Presentation::kNormal));
    }
    if (!folder) {
      const GURL url = remote      ? remote->GetVisibleURL()
                       : index < 0 ? GURL(node->saved_url)
                                   : browser_->GetTabStripModel()
                                         ->GetWebContentsAt(index)
                                         ->GetVisibleURL();
      auto tooltip = title;
      if (url.SchemeIsHTTPOrHTTPS()) {
        tooltip = (label.empty() ? title : Title(*node)) + u"\n" +
                  base::UTF8ToUTF16(url.host());
        if (!label.empty()) {
          tooltip += u"\nSmart name · Right-click to use original title";
        }
      }
      if (remote && remote == PeerSidebar()
                                  ->browser_->GetTabStripModel()
                                  ->GetActiveWebContents()) {
        row->MarkOtherWindow();
        tooltip += CanCopyHere(id) ? u"\nAlso open in the other window · "
                                     u"Option-click for a separate tab"
                                   : u"\nOther window";
      }
      if (row->button()->GetTooltipText() != tooltip) {
        row->button()->SetTooltipText(tooltip);
      }
      if (!label.empty()) {
        row->SetSmartNameHint(Title(*node));
      }
    }
    return row;
  }
  void PlaceTemporaryRow(views::View* row) {
    if (temporary_rows_->children()[temporary_cursor_] != row)
      temporary_rows_->ReorderChildView(row, temporary_cursor_);
    ++temporary_cursor_;
  }
  void AddNodeRow(const std::string& id,
                  int depth,
                  views::View* target,
                  bool split_segment = false) {
    auto* row = MakeNodeRow(id, depth, target, split_segment);
    if (target == temporary_rows_)
      PlaceTemporaryRow(row);
    context_views_[row->button()] = id;
    node_rows_[id] = row;
    visible_ids_.push_back(id);
  }
  void AddChildren(const std::string& parent,
                   int depth,
                   views::View* target,
                   std::optional<bool> root_saved) {
    for (const auto& id : organization_.Children(parent)) {
      const auto* node = organization_.Find(id);
      const bool folder = node->kind == Node::Kind::kFolder;
      const int index = folder ? -1 : ResolveTab(id);
      const bool favorite = node->favorite ||
          (index >= 0 &&
           browser_->GetTabStripModel()->GetTabAtIndex(index)->IsPinned());
      if (parent.empty() && root_saved &&
          (folder || node->saved || favorite) != *root_saved)
        continue;
      if (!folder && index < 0 && (!node->saved || node->saved_url.empty()) &&
          !RemotePage(id)) {
        continue;  // Unsaved closed metadata remains for Chromium restore.
      }
      if (!folder && std::ranges::find(pin_ids_, id) != pin_ids_.end())
        continue;
      if (!folder && node_rows_.contains(id))
        continue;  // Already shown as the other half of a native split pair.
      const auto members =
          folder ? std::vector<std::string>() : RowMembers(id, index);
      if (members.size() == 2 && organization_.Find(members[0]) &&
          organization_.Find(members[1])) {
        // One presentation row, two original tab IDs. Neither saved location,
        // ordering nor collapse state changes when joining/separating panes.
        auto wrapper = std::make_unique<views::View>();
        wrapper->SetLayoutManager(std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::TLBR(0, depth * 18, 0, 0)));
        auto pair = std::make_unique<views::View>();
        pair->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
        pair->GetViewAccessibility().SetName(u"Split tabs");
        pair->SetBackground(
            views::CreateRoundedRectBackground(palette_.selected, 11));
        auto* layout =
            pair->SetLayoutManager(std::make_unique<views::BoxLayout>(
                views::BoxLayout::Orientation::kHorizontal, gfx::Insets(4), 4));
        for (const auto& member : members) {
          AddNodeRow(member, 0, pair.get(), true);
          layout->SetFlexForView(node_rows_.at(member), 1);
        }
        auto* group = wrapper->AddChildView(std::move(pair));
        static_cast<views::BoxLayout*>(wrapper->GetLayoutManager())
            ->SetFlexForView(group, 1);
        auto* added = target->AddChildView(std::move(wrapper));
        if (target == temporary_rows_)
          PlaceTemporaryRow(added);
        continue;
      }
      const bool represented =
          !folder && index >= 0 && github_->RepresentsTab(index);
      // An untouched root tab is already available through the live result.
      // Keep deliberate folder placements, aliases and split pairs available.
      if (represented && parent.empty() && node->title.empty())
        continue;
      AddNodeRow(id, depth, target);
      if (folder && !node->collapsed)
        AddChildren(id, depth + 1, target, std::nullopt);
    }
  }
  void SelectSpace(std::string id) {
    CloseEditor();
    // Defer native menu loops and keep only durable IDs across presentation.
    base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<Sidebar> self, std::string target) {
                         if (!self)
                           return;
                         WorkspaceController::Get().Select(target);
                         if (self)
                           self->QueueRefresh();
                       },
                       weak_factory_.GetWeakPtr(), std::move(id)));
  }
  void RefreshSiteNotice() {
    if (report_bubble_ && !report_bubble_->IsClosed())
      report_bubble_->Close();
    site_notice_->SetVisible(
        notices::Pending(browser_->GetProfile()).has_value());
  }
  void ShowNoticeBubble(views::View* anchor,
                        std::unique_ptr<ui::DialogModel> model) {
    auto bubble = std::make_unique<views::BubbleDialogModelHost>(
        std::move(model), views::BubbleAnchor(anchor),
        views::BubbleBorder::TOP_LEFT);
    auto* widget = views::BubbleDialogDelegate::CreateBubbleDeprecated(
        std::move(bubble), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
    if (anchor == site_notice_)
      report_bubble_ = widget->GetWeakPtr();
    widget->Show();
  }
  void ReportProblem() {
    if (!CanHandleAccelerators())
      return;
    auto model =
        ui::DialogModel::Builder()
            .SetInternalName("DandyReportProblem")
            .SetTitle(u"Report a problem")
            .AddParagraph(ui::DialogModelLabel(
                u"Dandy build " + updates::InstalledBuild() +
                u". GitHub issues are public. Leave out private links, "
                u"account details and screenshots with personal information."))
            .AddParagraph(ui::DialogModelLabel(
                u"For security issues, use the private reporting link on "
                u"GitHub. Dandy attaches no logs or browsing data."))
            .AddOkButton(
                base::BindOnce(&Sidebar::OpenReportPage,
                               weak_factory_.GetWeakPtr()),
                ui::DialogModel::Button::Params().SetLabel(u"Open GitHub"))
            .AddCancelButton(base::DoNothing())
            .Build();
    ShowNoticeBubble(space_options_, std::move(model));
  }
  void OpenReportPage() {
    content::OpenURLParams params(
        GURL("https://github.com/dannykim32/dandy-browser/issues/new/choose"),
        content::Referrer(), WindowOpenDisposition::kNewForegroundTab,
        ui::PAGE_TRANSITION_LINK, false);
    browser_->OpenURL(params, {});
  }
  void ConfigureSiteNotices() {
    if (!CanHandleAccelerators()) {
      return;
    }
    const bool on = notices::Enabled(browser_->GetProfile());
    auto model =
        ui::DialogModel::Builder()
            .SetInternalName("DandySiteNotices")
            .SetTitle(on ? u"Site breach notices are on"
                         : u"Turn on site breach notices?")
            .AddParagraph(ui::DialogModelLabel(
                u"Dandy checks sites visited in this profile’s Spaces over the "
                u"last 90 days. Matching stays on this Mac. This check never reads "
                u"passwords or form entries."))
            .AddParagraph(ui::DialogModelLabel(
                u"At startup and daily, Dandy downloads the public list from "
                u"Have I Been Pwned. The service sees your IP address, not your history."))
            .AddOkButton(base::BindOnce(
                             [](base::WeakPtr<Sidebar> self, bool enable) {
                               if (self) {
                                 notices::SetEnabled(
                                     self->browser_->GetProfile(), enable);
                               }
                             },
                             weak_factory_.GetWeakPtr(), !on),
                         ui::DialogModel::Button::Params().SetLabel(
                             on ? u"Turn off" : u"Turn on"))
            .AddCancelButton(base::DoNothing())
            .Build();
    ShowNoticeBubble(space_options_, std::move(model));
  }
  void ShowSiteNotice() {
    auto report = notices::Pending(browser_->GetProfile());
    if (!report) {
      RefreshSiteNotice();
      return;
    }
    auto model =
        ui::DialogModel::Builder()
            .SetInternalName("DandySiteReport")
            .SetTitle(u"New breach report for " +
                      base::UTF8ToUTF16(report->domain))
            .AddParagraph(
                ui::DialogModelLabel(u"This profile visited the site in the "
                                     u"past 90 days. That alone doesn’t "
                                     u"mean your data was exposed. If you have "
                                     u"an account, check the site’s "
                                     u"official security guidance."))
            .AddParagraph(ui::DialogModelLabel(u"Source: Have I Been Pwned"))
            .AddOkButton(
                base::BindOnce(
                    [](base::WeakPtr<Sidebar> self) {
                      if (!self) {
                        return;
                      }
                      // Fixed destination, no domain, report ID or referrer.
                      content::OpenURLParams params(
                          GURL("https://haveibeenpwned.com/PwnedWebsites"),
                          content::Referrer(),
                          WindowOpenDisposition::kNewForegroundTab,
                          ui::PAGE_TRANSITION_LINK, false);
                      self->browser_->OpenURL(params, {});
                    },
                    weak_factory_.GetWeakPtr()),
                ui::DialogModel::Button::Params().SetLabel(
                    u"View public reports"))
            .AddCancelButton(
                base::BindOnce(
                    [](base::WeakPtr<Sidebar> self, const notices::Report& item) {
                      if (self) {
                        notices::Dismiss(self->browser_->GetProfile(), item);
                      }
                    },
                    weak_factory_.GetWeakPtr(), *report),
                ui::DialogModel::Button::Params().SetLabel(u"Dismiss"))
            .Build();
    ShowNoticeBubble(site_notice_, std::move(model));
  }
  void RefreshUpdate() {
    site_notice_->SetEnabledTextColors(palette_.ink);
    if (updates::Ready())
      restart_->SetText(updates::RestartLabel());
    restart_->SetVisible(updates::Ready());
    restart_->SetEnabledTextColors(palette_.ink);
    restart_->SetBackground(
        views::CreateRoundedRectBackground(palette_.selected, 8));
  }
  void RefreshDock(const Space& current) {
    auto spaces = WorkspaceController::Get().Spaces();
    // The current provisional window is displayed without writing its catalog.
    if (std::ranges::none_of(
            spaces, [&](const Space& s) { return s.id == current.id; }))
      spaces.push_back(current);
    constexpr size_t kSpaceSlots = 5;
    const bool overflow = spaces.size() > kSpaceSlots;
    const size_t shown = overflow ? kSpaceSlots - 1 : spaces.size();
    // At minimum width the dock has 205 points. With six 34-point
    // targets, use their internal padding for spacing and keep the count
    // in the tooltip and accessible name.
    dock_layout_->set_between_child_spacing(
        spaces.size() >= kSpaceSlots ? 0 : 5);
    all_spaces_->SetVisible(overflow);
    if (overflow) {
      auto count = base::NumberToString16(spaces.size());
      all_spaces_->SetTooltipText(u"Show all " + count + u" Spaces");
      all_spaces_->GetViewAccessibility().SetName(u"All " + count + u" Spaces");
      all_spaces_->SetEnabledTextColors(palette_.ink);
      all_spaces_->SetBackground(
          views::CreateRoundedRectBackground(palette_.hover, 8));
    }
    // Reserve the final shortcut for the current Space if it would otherwise
    // be off the end. Keep its real catalog index for the keyboard shortcut.
    const auto active = std::ranges::find(spaces, current.id, &Space::id);
    const size_t current_index = active - spaces.begin();
    std::vector<std::string> ids;
    for (size_t i = 0; i < shown; ++i)
      ids.push_back((i + 1 == shown && current_index >= shown) ? current.id
                                                               : spaces[i].id);
    if (dock_ids_ != ids) {
      while (dock_->children().size() > 2)
        dock_->RemoveChildViewT(dock_->children().front());
      dock_ids_ = std::move(ids);
      for (size_t i = 0; i < shown; ++i) {
        auto shortcut = MakeButton(
            u"", base::BindRepeating(&Sidebar::SelectSpace,
                                     base::Unretained(this), dock_ids_[i]));
        shortcut->SetMinSize(gfx::Size(34, 34));
        shortcut->SetMaxSize(gfx::Size(34, 34));
        dock_->AddChildViewAt(std::move(shortcut), i);
      }
    }
    for (size_t i = 0; i < shown; ++i) {
      const size_t index = dock_ids_[i] == current.id ? current_index : i;
      const auto& space = spaces[index];
      auto* button = static_cast<views::LabelButton*>(dock_->children()[i]);
      button->SetImageModel(
          views::Button::STATE_NORMAL,
          ui::ImageModel::FromVectorIcon(
              SpaceVectorIcon(space), SpaceInk(space, palette_.surface), 18));
      auto tooltip = base::UTF8ToUTF16(space.DisplayName());
      if (index < 9)
        tooltip += u" · " + (kMacShortcuts ? ArcSpaceAccelerator(index)
                                           : SpaceAccelerator(index))
                                .GetShortcutText();
      button->SetTooltipText(tooltip);
      button->GetViewAccessibility().SetName(
          base::UTF8ToUTF16(space.DisplayName()));
      button->GetViewAccessibility().SetIsSelected(space.id == current.id);
      const bool selected = space.id == current.id;
      button->set_context_menu_controller(selected ? this : nullptr);
      button->SetBackground(
          selected ? views::CreateRoundedRectBackground(palette_.selected, 8)
                   : nullptr);
    }
    manage_spaces_->SetEnabledTextColors(palette_.muted);
  }
  void Refresh() {
    queued_ = false;
    tab_update_.Stop();
    if (!editing_node_.empty() || drag_hold_)
      return;
    palette_ =
        Palette(browser_, GetWidget() &&
                              GetNativeTheme()->preferred_color_scheme() ==
                                  ui::NativeTheme::PreferredColorScheme::kDark);
    SetBackground(views::CreateSolidBackground(palette_.surface));
    scroll_->SetBackgroundColor(palette_.surface);
    UpdateWelcome();
    RefreshWhatsNew();
    saved_rows_->SetBackground(views::CreateSolidBackground(palette_.surface));
    temporary_rows_->SetBackground(
        views::CreateSolidBackground(palette_.surface));
    temporary_rule_->SetBackground(
        views::CreateSolidBackground(palette_.hover));
    for (auto* label : {saved_heading_.get(), empty_saved_.get(),
                        temporary_heading_.get()}) {
      label->SetEnabledColor(palette_.muted);
      label->SetBackgroundColor(palette_.surface);
    }
    auto space = WorkspaceController::Get().SpaceForBrowser(browser_);
    heading_->SetText(base::UTF8ToUTF16(space.DisplayName()));
    heading_icon_->SetImage(ui::ImageModel::FromVectorIcon(
        SpaceVectorIcon(space), SpaceInk(space, palette_.surface), 20));
    heading_->SetEnabledColor(palette_.ink);
    heading_->SetBackgroundColor(palette_.surface);
    const auto accounts = WorkspaceController::Get().AccountName(browser_);
    const auto account_note = base::UTF8ToUTF16(
        space.name == accounts ? accounts + " profile"
                               : "Uses " + accounts + " accounts");
    heading_->SetElideBehavior(gfx::ELIDE_MIDDLE);
    heading_->SetTooltipText(std::u16string(heading_->GetText()) + u"\n" +
                             account_note);
    account_label_->SetTooltipText(account_note);
    account_label_->SetElideBehavior(gfx::ELIDE_MIDDLE);
    account_label_->SetText(account_note);
    account_label_->SetVisible(true);
    account_label_->SetEnabledColor(palette_.muted);
    account_label_->SetBackgroundColor(palette_.surface);
    for (auto* button :
         {new_tab_.get(), new_folder_.get(), space_options_.get(),
          clear_temporary_.get(), undo_organization_.get()})
      button->SetEnabledTextColors(palette_.muted);
    downloads_->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromVectorIcon(kDownloadIcon, palette_.muted, 19));
    downloads_->SetEnabled(chrome::IsCommandEnabled(browser_, IDC_SHOW_DOWNLOADS));
    clear_temporary_->SetText(temporary_clear_->can_undo() ? u"Undo" : u"Clear");
    const auto clear_key = ClearTemporaryAccelerator().GetShortcutText();
    clear_temporary_->SetTooltipText(
        temporary_clear_->can_undo()
            ? u"Undo clear of Temporary tabs · " + clear_key
            : u"Clear eligible Temporary tabs · " + clear_key +
                  u" (Undo for 20 seconds)");
    clear_temporary_->GetViewAccessibility().SetName(
        temporary_clear_->can_undo() ? u"Undo clear of Temporary tabs"
                                     : u"Clear Temporary tabs");
    new_folder_->SetImageModel(
        views::Button::STATE_NORMAL,
        ui::ImageModel::FromVectorIcon(kAddIcon, palette_.muted, 16));
    editor_->SetPalette(palette_);
    status_->SetEnabledColor(palette_.ink);
    status_->SetBackgroundColor(palette_.surface);
    const auto id = SpaceIdentity::GetId(browser_);
    if (fetch_site_icons_ && (space_id_ != id || !space.fetch_site_icons))
      CancelSiteIconRequests(browser_->GetProfile(), space_id_);
    fetch_site_icons_ = space.fetch_site_icons;
    if (space_id_ != id) {
      space_id_ = id;
      organization_undo_.Clear();
      std::string error;
      writable_ = ReadOrganization(browser_->GetProfile()->GetPrefs(), id,
                                   &organization_, &error);
      SetStatus(error);
    }
    const bool can_undo =
        writable_ && organization_undo_.CanUndo(organization_);
    const bool recovering = can_undo && folder_notice_timeout_.IsRunning();
    folder_recovery_->SetVisible(recovering && !editor_->GetVisible());
    folder_recovery_->SetEnabledTextColors(palette_.ink);
    folder_recovery_->SetBackground(
        views::CreateRoundedRectBackground(palette_.selected, 8));
    undo_organization_->SetVisible(can_undo && !recovering);
    undo_organization_->SetEnabled(editing_node_.empty() && !drag_hold_ &&
                                   !editor_->GetVisible() &&
                                   CanChangeTabLayout(browser_));
    folder_recovery_->SetEnabled(undo_organization_->GetEnabled());
    github_->SetSpace(id, palette_);
    RefreshDock(space);
    RefreshUpdate();
    if (!writable_)
      return;
    std::string focused;
    for (const auto& [node_id, row] : node_rows_)
      if (row->ContainsFocus())
        focused = node_id;
    const int scroll_y = scroll_->GetVisibleRect().y();
    context_views_.clear();
    temporary_cursor_ = 0;
    for (const auto& [node_id, row] : node_rows_) {
      if (row->parent() == temporary_rows_)
        reusable_rows_.emplace(node_id, row);
    }
    node_rows_.clear();
    visible_ids_.clear();
    pin_ids_.clear();
    saved_rows_->RemoveAllChildViews();
    pins_->RemoveAllChildViews();
    auto* tabs = browser_->GetTabStripModel();
    if (space.smart_tab_names && !browser_->GetProfile()->IsOffTheRecord()) {
      if (!smart_names_)
        smart_names_ = std::make_unique<SmartTabNames>(base::BindRepeating(
            &Sidebar::QueueRefresh, weak_factory_.GetWeakPtr()));
      smart_names_->Track(tabs->GetActiveWebContents());
    } else {
      smart_names_.reset();
    }
    active_id_ = tabs->GetActiveWebContents()
                     ? TabIdentity::GetId(tabs->GetActiveWebContents())
                     : "";
    std::string error;
    tab_indices_.clear();
    tab_indices_.reserve(tabs->count());
    for (int i = 0; i < tabs->count(); ++i) {
      auto* tab = tabs->GetTabAtIndex(i);
      const auto tab_id = TabIdentity::GetId(tabs->GetWebContentsAt(i));
      tab_indices_.emplace(tab_id, i);
      organization_.AdoptTab(tab_id, &error);
      if (tab->IsPinned() && organization_.Find(tab_id) &&
          !organization_.Find(tab_id)->favorite)
        organization_.SetFavorite(tab_id, true, &error);
    }
    for (const auto& node : organization_.snapshot()) {
      if (!node.favorite || pin_ids_.size() >= 4 ||
          (ResolveTab(node.id) < 0 && node.saved_url.empty() &&
           !RemotePage(node.id))) {
        continue;
      }
      pin_ids_.push_back(node.id);
      auto icon = SiteIcon(node, ResolveTab(node.id));
      auto title = Title(node);
      auto pin = std::make_unique<FavoriteTile>(
          base::BindRepeating(&Sidebar::Activate, base::Unretained(this),
                              node.id),
          icon, title);
      pin->SetEnabledTextColors(palette_.ink);
      pin->SetMinSize(gfx::Size(57, 48));
      pin->SetMaxSize(gfx::Size(57, 48));
      pin->SetTooltipText(title);
      pin->GetViewAccessibility().SetName(title);
      pin->GetViewAccessibility().SetIsSelected(node.id == active_id_);
      pin->SetBackground(views::CreateRoundedRectBackground(
          node.id == active_id_ ? palette_.selected : palette_.hover, 12));
      pin->set_context_menu_controller(this);
      context_views_[pin.get()] = node.id;
      pins_->AddChildView(std::move(pin));
    }
    pins_->SetVisible(!pin_ids_.empty());
    AddChildren("", 0, saved_rows_, true);
    AddChildren("", 0, temporary_rows_, false);
    reusable_rows_.clear();
    while (temporary_rows_->children().size() > temporary_cursor_)
      temporary_rows_->RemoveChildViewT(temporary_rows_->children().back().get());
    const auto shortcut_items = SidebarItemIds();
    for (size_t i = 0; i < shortcut_items.size(); ++i) {
      if (i >= 8 && i + 1 != shortcut_items.size())
        continue;
      const auto& tab_id = shortcut_items[i];
      std::u16string suffix;
      if (i < 8)
        suffix += u" · " + SidebarItemAccelerator(i).GetShortcutText();
      if (i + 1 == shortcut_items.size())
        suffix += u" · " + LastSidebarItemAccelerator().GetShortcutText();
      const auto pin = std::ranges::find(pin_ids_, tab_id);
      if (pin != pin_ids_.end()) {
        pins_->children()[pin - pin_ids_.begin()]->SetTooltipText(
            Title(*organization_.Find(tab_id)) + suffix);
      } else {
        auto members = RowMembers(tab_id, ResolveTab(tab_id));
        if (members.empty())
          members.push_back(tab_id);
        for (size_t pane = 0; pane < members.size(); ++pane) {
          if (auto row = node_rows_.find(members[pane]);
              row != node_rows_.end()) {
            auto hint = suffix;
            if (members.size() == 2)
              hint += u" · " + SplitPaneAccelerator(pane).GetShortcutText();
            row->second->button()->SetTooltipText(
                row->second->button()->GetTooltipText() + hint);
          }
        }
      }
    }
    empty_saved_->SetVisible(!github_->GetVisible() &&
                             saved_rows_->children().empty());
    if (!focused.empty() && node_rows_.contains(focused))
      node_rows_.at(focused)->button()->RequestFocus();
    scroll_->ScrollToPosition(scroll_->vertical_scroll_bar(), scroll_y);
    Persist();
    const auto& controller_error = WorkspaceController::Get().error();
    if (!controller_error.empty())
      SetStatus(controller_error);
  }
  void NewTab() {
    content::OpenURLParams params(GURL("chrome://newtab/"), content::Referrer(),
                                  WindowOpenDisposition::kNewForegroundTab,
                                  ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
    browser_->OpenURL(params, {});
  }
  void HandleNativeTabShortcut(TabShortcutAction action) {
    if (!CanHandleAccelerators())
      return;
    switch (action) {
      case TabShortcutAction::kCommandBar:
        ShowCommandBar(CommandBar::Mode::kNewTab);
        return;
      case TabShortcutAction::kFindTabs:
        ShowCommandBar(CommandBar::Mode::kFindTabs);
        return;
      case TabShortcutAction::kEditAddress:
        ShowCommandBar(CommandBar::Mode::kEditAddress);
        return;
      case TabShortcutAction::kToggleSidebar:
        ToggleSidebar();
        return;
      case TabShortcutAction::kAddSplit:
        AddSplitView(browser_);
        return;
    }
  }
  void ShowCommandBar(CommandBar::Mode mode) {
    if (command_bar_ && !command_bar_->GetWidget()->IsClosed()) {
      if (command_bar_->Refocus(mode)) {
        return;
      }
      command_bar_->GetWidget()->Close();
    }
    recent_tabs_->RecordActiveTab();
    command_bar_ = CommandBar::Show(
        browser_,
        base::BindRepeating(&Sidebar::RunCommandBarAction,
                            weak_factory_.GetWeakPtr()),
        recent_tabs_->recent_ids(), mode,
        smart_names_ ? base::BindRepeating(&SmartTabNames::LabelFor,
                                           base::Unretained(smart_names_.get()))
                     : FinderLabel());
  }
  void RunSavedPageCommand(std::string id, SavedPageMenuCommand command) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
        FROM_HERE, base::BindOnce(
                       [](base::WeakPtr<Sidebar> self, std::string id,
                          SavedPageMenuCommand command) {
                         if (!self || !self->writable_)
                           return;
                         if (command == kResetSavedPage)
                           ResetSavedPage(self->browser_, self->organization_,
                                          id);
                         else {
                           const auto before = self->BeginOrganizationEdit();
                           if (ReplaceSavedPage(self->browser_,
                                                &self->organization_, id))
                             self->CommitOrganizationEdit(before);
                         }
                         self->QueueRefresh();
                       },
                       weak_factory_.GetWeakPtr(), std::move(id), command));
  }
  // Reuse the row menu's destinations and validation. Open the native menu
  // after the palette has closed, including when the sidebar is collapsed.
  void ShowCommandMenu(CommandBarAction action,
                       std::string id,
                       gfx::Rect anchor) {
    if (!CanHandleAccelerators() || !CanRunCommandBarAction(browser_, action)) {
      return;
    }
    if (action == CommandBarAction::kSpaceOptions ||
        action == CommandBarAction::kSpaceColor ||
        action == CommandBarAction::kSpaceIcon) {
      BuildSpaceMenu(false, false);
      auto* choices = menu_.get();
      if (action == CommandBarAction::kSpaceColor)
        choices = theme_menu_.get();
      if (action == CommandBarAction::kSpaceIcon)
        choices = icon_menu_.get();
      RunMenu(anchor, ui::mojom::MenuSourceType::kKeyboard, choices);
      return;
    }
    BeginMenu();
    ui::SimpleMenuModel* model = menu_.get();
    if (action == CommandBarAction::kSwitchSpace) {
      AddSpaceChoices();
    } else {
      const auto* node = organization_.Find(id);
      if (!node || !writable_ ||
          ResolveTab(id) != browser_->GetTabStripModel()->active_index()) {
        return;
      }
      context_id_ = id;
      move_menu_ = std::make_unique<SidebarMoveMenu>(
          this, browser_, organization_, *node, CanTransfer(id));
      model = move_menu_->root();
    }
    RunMenu(anchor, ui::mojom::MenuSourceType::kKeyboard, model);
  }

  void RunCommandBarAction(CommandBarAction action) {
    if (!CanHandleAccelerators() || !CanRunCommandBarAction(browser_, action))
      return;
    auto* tabs = browser_->GetTabStripModel();
    auto* active = tabs->GetActiveWebContents();
    switch (action) {
      case CommandBarAction::kSpaceOptions:
      case CommandBarAction::kSpaceColor:
      case CommandBarAction::kSpaceIcon:
      case CommandBarAction::kSwitchSpace:
      case CommandBarAction::kMoveTab: {
        if (!active || !command_bar_ || !command_bar_->GetWidget()) {
          return;
        }
        const auto bounds = command_bar_->GetBoundsInScreen();
        base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
            FROM_HERE,
            base::BindOnce(&Sidebar::ShowCommandMenu,
                           weak_factory_.GetWeakPtr(), action,
                           TabIdentity::ExistingId(active),
                           gfx::Rect(bounds.x() + 12, bounds.y() + 58, 1, 1)));
        return;
      }
      case CommandBarAction::kDuplicateTab:
        chrome::DuplicateTabAt(browser_, tabs->active_index());
        return;
      case CommandBarAction::kRestoreTab:
        chrome::ExecuteCommand(browser_, IDC_RESTORE_TAB);
        return;
      case CommandBarAction::kCopyURL:
        chrome::CopyURL(browser_, active);
        return;
      case CommandBarAction::kFavorite:
        tabs->SetTabPinned(tabs->active_index(), true);
        return;
      case CommandBarAction::kIncognito:
        chrome::ExecuteCommand(browser_, IDC_NEW_INCOGNITO_WINDOW);
        return;
      case CommandBarAction::kMirrorWindow:
        base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
            FROM_HERE, base::BindOnce(&Sidebar::RunWindowCommand,
                                      weak_factory_.GetWeakPtr(), kMirrorWindow,
                                      std::string()));
        return;
      case CommandBarAction::kBlankWindow:
        // Chromium enforces private-window policy. Skip session restore and
        // use the existing standalone role for a second regular window.
        chrome::NewEmptyWindow(browser_->GetProfile(),
                               /*should_trigger_session_restore=*/false);
        return;
      case CommandBarAction::kQuickWindow:
        if (!OpenQuickWindow(browser_))
          SetStatus("Couldn’t open a quick window", base::Seconds(4));
        return;
      case CommandBarAction::kNewTab:
        NewTab();
        return;
      case CommandBarAction::kPinTab:
        PinActiveTab();
        return;
      case CommandBarAction::kUnpinTab:
        PinActiveTab(true);
        return;
      case CommandBarAction::kResetPin:
        RunSavedPageCommand(TabIdentity::ExistingId(active), kResetSavedPage);
        return;
      case CommandBarAction::kNewFolder:
        NewFolder(false);
        return;
      case CommandBarAction::kNewSpace:
        OpenSpaceEditor(true);
        return;
      case CommandBarAction::kDownloads:
        chrome::ExecuteCommand(browser_, IDC_SHOW_DOWNLOADS);
        return;
      case CommandBarAction::kSettings:
        chrome::ShowSettings(browser_);
        return;
      case CommandBarAction::kAppearance:
        chrome::ShowSettingsSubPage(browser_, "appearance");
        return;
      case CommandBarAction::kImport:
        ExecuteCommand(kImportBrowser, 0);
        return;
      case CommandBarAction::kWhatsNew:
        OpenWhatsNew();
        return;
      case CommandBarAction::kTour:
        OpenTour();
        return;
      case CommandBarAction::kReportProblem:
        if (space_options_->IsDrawn()) {
          ExecuteCommand(kReportProblem, 0);
          return;
        }
        // About has the same reporting link when the bubble has no anchor.
        [[fallthrough]];
      case CommandBarAction::kAbout:
        chrome::ShowSettingsSubPage(browser_, "help");
        return;
      case CommandBarAction::kPrivacy:
        chrome::ShowSettingsSubPage(browser_, "privacy");
        return;
      case CommandBarAction::kEfficiency:
        chrome::ShowSettingsSubPage(browser_, "efficiency");
        return;
      case CommandBarAction::kPerformance:
        chrome::ShowSettingsSubPage(browser_, "performance");
        return;
      case CommandBarAction::kPasswords:
        chrome::ShowSettingsSubPage(browser_, "autofill");
        return;
      case CommandBarAction::kExtensions:
        chrome::ShowExtensions(browser_);
        return;
      case CommandBarAction::kHistory:
        chrome::ShowHistory(browser_);
        return;
      case CommandBarAction::kDefaultBrowser:
        chrome::ShowSettingsSubPage(browser_, "defaultBrowser");
        return;
      case CommandBarAction::kDownloadSettings:
        chrome::ShowSettingsSubPage(browser_, "downloads");
        return;
      case CommandBarAction::kSiteSettings:
        chrome::ShowSettingsSubPage(browser_, "content");
        return;
      case CommandBarAction::kSearchEngine:
        chrome::ShowSettingsSubPage(browser_, "search");
        return;
      case CommandBarAction::kModelAccess:
        chrome::ShowSettingsSubPage(browser_, "modelAccess");
        return;
      case CommandBarAction::kAddSplit:
      case CommandBarAction::kRemoveSplit:
        QueueSplitViewChange(browser_, action == CommandBarAction::kAddSplit
                                           ? SplitViewChange::kAddPane
                                           : SplitViewChange::kSeparate);
        return;
    }
  }
  void PinActiveTab(bool toggle = false) {
    if (!writable_ || drag_hold_)
      return;
    auto* tabs = browser_->GetTabStripModel();
    auto* contents = tabs->GetActiveWebContents();
    if (!contents || tabs->active_index() < 0 ||
        tabs->GetActiveTab()->IsPinned())
      return;
    const auto id = TabIdentity::GetId(contents);
    std::string error;
    if (!organization_.AdoptTab(id, &error)) {
      SetStatus(error);
      return;
    }
    const auto before = BeginOrganizationEdit();
    const auto* node = organization_.Find(id);
    if (!node)
      return;
    if (node->saved) {
      if (!toggle)
        return;
      auto proposed = organization_;
      if ((!node->parent.empty() && !proposed.Move(id, "", "", &error)) ||
          !proposed.SetSaved(id, false, &error)) {
        SetStatus(error);
        return;
      }
      organization_ = std::move(proposed);
      CommitOrganizationEdit(before);
      QueueRefresh();
      return;
    }
    if (organization_.SetSaved(id, true, &error)) {
      CommitOrganizationEdit(before);
      QueueRefresh();
    } else {
      SetStatus(error);
    }
  }
  void NewFolder(bool in_context) {
    if (!writable_ || editor_->GetVisible() || !editing_node_.empty() ||
        drag_hold_)
      return;
    std::string parent;
    if (in_context) {
      if (const auto* node = organization_.Find(context_id_))
        parent = node->kind == Node::Kind::kFolder ? node->id : node->parent;
    }
    std::string name = "New folder";
    for (int number = 2;; ++number) {
      bool used = false;
      for (const auto& child_id : organization_.Children(parent)) {
        const auto* sibling = organization_.Find(child_id);
        if (sibling && sibling->kind == Node::Kind::kFolder &&
            sibling->title == name) {
          used = true;
          break;
        }
      }
      if (!used)
        break;
      name = "New folder " + std::to_string(number);
    }
    const auto id = base::Uuid::GenerateRandomV4().AsLowercaseString();
    const auto before = BeginOrganizationEdit();
    std::string error;
    if (!organization_.AddFolder(id, parent, name, &error))
      return;
    if (!parent.empty())
      organization_.SetCollapsed(parent, false, &error);
    CommitOrganizationEdit(before);
    Refresh();
    BeginNodeRename(id);
  }
  void OpenSpaceEditor(bool creating) {
    if (drag_hold_)
      return;
    if (!editing_node_.empty())
      CancelNodeRename();
    RevealEditor();
    undo_organization_->SetEnabled(false);
    editing_id_.clear();
    editor_->SetPalette(palette_);
    editor_->Open(
        creating ? SidebarEditor::Purpose::kNewSpace
                 : SidebarEditor::Purpose::kRenameSpace,
        creating
            ? u""
            : base::UTF8ToUTF16(
                  WorkspaceController::Get().SpaceForBrowser(browser_).name),
        base::UTF8ToUTF16(WorkspaceController::Get().AccountName(browser_)));
  }
  void CloseEditor() {
    editing_id_.clear();
    deletion_snapshot_.reset();
    editor_->SetVisible(false);
    QueueRefresh();
  }
  bool AcceptEditor(SidebarEditor::Purpose purpose,
                    std::u16string text,
                    bool share) {
    auto name = base::UTF16ToUTF8(text);
    base::TrimWhitespaceASCII(name, base::TRIM_ALL, &name);
    if (purpose == SidebarEditor::Purpose::kDeleteSpace) {
      const auto error =
          WorkspaceController::Get().DeleteEmptySpace(browser_, editing_id_);
      if (!error.empty()) {
        editor_->SetError(base::UTF8ToUTF16(error));
        return false;
      }
    } else if (purpose == SidebarEditor::Purpose::kDeleteFolder) {
      if (!writable_ || drag_hold_ ||
          space_id_ != SpaceIdentity::GetId(browser_))
        return false;
      OrganizationModel current;
      if (!deletion_snapshot_ ||
          !ReadOrganization(browser_->GetProfile()->GetPrefs(), space_id_,
                            &current, nullptr) ||
          current.snapshot() != deletion_snapshot_->snapshot() ||
          current.snapshot() != organization_.snapshot()) {
        editor_->SetError(
            u"The sidebar changed. Cancel and review the folder again.");
        return false;
      }
      std::unordered_set<std::string> live;
      for (auto* owner :
           {browser_.get(), WorkspaceController::Get().MirrorPeer(browser_)}) {
        if (owner) {
          for (auto* tab : owner->GetAllTabInterfaces()) {
            live.insert(TabIdentity::ExistingId(tab->GetContents()));
          }
        }
      }
      const auto before = BeginOrganizationEdit();
      std::string error;
      if (!organization_.DeleteFolder(editing_id_, live, &error)) {
        editor_->SetError(base::UTF8ToUTF16(error));
        return false;
      }
      CommitOrganizationEdit(before);
      if (writable_)
        folder_notice_timeout_.Start(
            FROM_HERE, base::Seconds(8),
            base::BindOnce(&Sidebar::QueueRefresh, weak_factory_.GetWeakPtr()));
    } else if (purpose == SidebarEditor::Purpose::kRenamePinnedTab) {
      if (!writable_)
        return false;
      const auto before = BeginOrganizationEdit();
      std::string error;
      if (!organization_.Rename(editing_id_, name, &error)) {
        editor_->SetError(base::UTF8ToUTF16(error));
        return false;
      }
      CommitOrganizationEdit(before);
    } else {
      if (!IsValidSpaceName(name)) {
        editor_->SetError(u"Enter a short space name without line breaks.");
        return false;
      }
      if (purpose == SidebarEditor::Purpose::kNewSpace) {
        base::SequencedTaskRunner::GetCurrentDefault()->PostNonNestableTask(
            FROM_HERE,
            base::BindOnce(
                [](base::WeakPtr<Sidebar> self, std::string name, bool share) {
                  if (!self)
                    return;
                  WorkspaceController::Get().Create(self->browser_,
                                                    std::move(name), !share);
                  if (self)
                    self->QueueRefresh();
                },
                weak_factory_.GetWeakPtr(), name, share));
      } else {
        WorkspaceController::Get().Rename(browser_, name);
      }
    }
    CloseEditor();
    return true;
  }
  void RunWindowCommand(int command, std::string target) {
    auto& workspace = WorkspaceController::Get();
    if (!CanHandleAccelerators() || browser_ != workspace.presented_browser()) {
      return;
    }
    if (command == kQuickLookup || command == kBlankWindow) {
      RunCommandBarAction(command == kQuickLookup
                              ? CommandBarAction::kQuickWindow
                              : CommandBarAction::kBlankWindow);
    } else if (command == kMirrorWindow || command == kMirrorTab) {
      if (!workspace.OpenMirror(browser_, target)) {
        SetStatus(
            "Couldn’t open a second window. Check for a dialog or a tab that "
            "moved.",
            base::Seconds(4));
      }
    } else if (command == kOneWindow) {
      if (!workspace.ReturnToOneWindow(browser_)) {
        SetStatus("Finish switching or close the dialog first.",
                  base::Seconds(4));
      }
    } else {
      workspace.OpenAlongside(browser_, target);
    }
  }
  void AddWindowMenu(const Space& current) {
    auto& workspace = WorkspaceController::Get();
    windows_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
    windows_menu_->AddItem(kQuickLookup, u"Quick lookup");
    windows_menu_->AddItem(kBlankWindow, u"Blank window");
    menu_spaces_ = workspace.Spaces();
    if (workspace.other_window()) {
      windows_menu_->AddSeparator(ui::NORMAL_SEPARATOR);
      windows_menu_->AddItem(kOneWindow, u"Return to one window");
    } else {
      windows_menu_->AddSeparator(ui::NORMAL_SEPARATOR);
      windows_menu_->AddItem(kMirrorWindow, u"Open this Space in a new window");
      for (size_t i = 0;
           i < menu_spaces_.size() && i < kOtherWindowEnd - kOtherWindowFirst;
           ++i) {
        if (menu_spaces_[i].id != current.id) {
          windows_menu_->AddItem(
              kOtherWindowFirst + i,
              u"Open " + base::UTF8ToUTF16(menu_spaces_[i].DisplayName()) +
                  u" in new window");
        }
      }
    }
    menu_->AddSubMenu(kWindowsMenu, u"Windows", windows_menu_.get());
  }
  void AddSpaceChoices() {
    const auto current = WorkspaceController::Get().SpaceForBrowser(browser_);
    menu_spaces_ = WorkspaceController::Get().Spaces();
    for (size_t i = 0; i < menu_spaces_.size() && i < 1000; ++i) {
      menu_->AddItem(1000 + i,
                     (menu_spaces_[i].id == current.id ? u"✓ " : u"") +
                         base::UTF8ToUTF16(menu_spaces_[i].DisplayName()));
    }
  }
  void SpaceMenu(views::View* anchor, bool include_catalog) {
    BuildSpaceMenu(include_catalog, anchor == all_spaces_);
    RunMenu(anchor->GetBoundsInScreen(), ui::mojom::MenuSourceType::kMouse);
  }

 public:
  ui::MenuModel* BuildSpaceMenu(bool include_catalog, bool catalog_only) {
    const auto current = WorkspaceController::Get().SpaceForBrowser(browser_);
    BeginMenu();
    if (include_catalog) {
      AddSpaceChoices();
      if (catalog_only) {
        return menu_.get();
      }
      menu_->AddSeparator(ui::NORMAL_SEPARATOR);
    }
    menu_->AddItem(10, u"New space…");
    AddWindowMenu(current);
    menu_->AddItem(12, u"Rename this space");
    theme_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
    for (size_t i = 0; i < std::size(kThemeKeys); ++i)
      theme_menu_->AddItem(
          3000 + static_cast<int>(i),
          (current.theme == kThemeKeys.at(i) ? u"✓ " : u"") +
              std::u16string(kThemeNames.at(i)));
    menu_->AddSubMenu(15, u"Space color", theme_menu_.get());
    icon_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
    for (size_t i = 0; i < std::size(kIconKeys); ++i)
      icon_menu_->AddItem(
          3100 + static_cast<int>(i),
          (current.icon == kIconKeys.at(i) ? u"✓ " : u"") +
              std::u16string(kIconNames.at(i)));
    menu_->AddSubMenu(16, u"Space icon", icon_menu_.get());
    menu_->AddItem(kFetchSiteIcons, current.fetch_site_icons
                                        ? u"Stop fetching icons from sites"
                                        : u"Fetch missing icons from sites");
    menu_->AddItem(kSmartTabNames, current.smart_tab_names
                                      ? u"Turn off smart tab names"
                                      : u"Turn on smart tab names");
    menu_->AddItem(kDeleteSpace, u"Delete this space…");
    if (auto* folder = GitHubFolder::ForProfile(browser_->GetProfile()))
      menu_->AddItem(14, folder->Enabled(SpaceIdentity::GetId(browser_))
                            ? u"Hide GitHub PR folder"
                            : u"Add GitHub PR folder…");
    menu_->AddSeparator(ui::NORMAL_SEPARATOR);
#if BUILDFLAG(IS_MAC)
    access_menu_ = std::make_unique<ui::SimpleMenuModel>(this);
    access_menu_->AddItem(kAssistantSettings, u"Set up Codex or Claude Code…");
    access_menu_->AddItem(kOneTimeConnection, u"One-time connection…");
    menu_->AddSubMenu(kAccessMenu, u"Model access", access_menu_.get());
#endif
    if (browser_->GetProfile()->IsRegularProfile() &&
        !browser_->GetProfile()->IsOffTheRecord()) {
      menu_->AddItem(kSiteNotices, u"Site breach notices…");
    }
    menu_->AddItem(kImportBrowser, u"Import from Chrome or Arc…");
    menu_->AddItem(13, u"Toggle sidebar");
    menu_->AddSeparator(ui::NORMAL_SEPARATOR);
    menu_->AddItem(kOpenSettings, u"Settings…");
    menu_->AddItem(kReportProblem, u"Report a problem…");
    if (updates::Available()) {
      menu_->AddItem(kCheckUpdates, updates::Ready() ? updates::RestartLabel()
                                                    : u"Check for updates…");
      menu_->AddItem(kAutomaticUpdates, updates::Automatic()
                                            ? u"Turn off automatic updates"
                                            : u"Turn on automatic updates");
    }
    return menu_.get();
  }

 private:
  void ShowContextMenuForViewImpl(views::View* view,
                                  const gfx::Point& point,
                                  ui::mojom::MenuSourceType source) override {
    if (view->parent() == dock_) {
      SpaceMenu(view, true);
      return;
    }
    auto found = context_views_.find(view);
    if (found == context_views_.end())
      return;
    if (BuildRowMenu(found->second))
      RunMenu(gfx::Rect(point, gfx::Size()), source);
  }

 public:
  views::View* RowForTesting(const std::string& id) {
    auto row = node_rows_.find(id);
    return row == node_rows_.end() ? nullptr : row->second.get();
  }
  ui::MenuModel* BuildRowMenu(const std::string& id) {
    context_id_ = id;
    const auto* node = organization_.Find(context_id_);
    if (!node)
      return nullptr;
    BeginMenu();
    menu_->AddItem(20, u"New folder");
    menu_->AddItem(21, u"Rename");
    if (smart_names_ && node->kind != Node::Kind::kFolder &&
        node->title.empty()) {
      const int index = ResolveTab(context_id_);
      if (index >= 0) {
        auto* tab = browser_->GetTabStripModel()->GetWebContentsAt(index);
        if (smart_names_->UsingOriginal(tab))
          menu_->AddItem(kUseSmartName, u"Use smart name");
        else if (!smart_names_->LabelFor(tab).empty())
          menu_->AddItem(kUseOriginalTitle, u"Use original title");
      }
    }
    move_menu_ = std::make_unique<SidebarMoveMenu>(
        this, browser_, organization_, *node, CanTransfer(id));
    if (move_menu_->root()->GetItemCount())
      menu_->AddSubMenu(kMoveTo, u"Move to", move_menu_->root());
    if (node->kind == Node::Kind::kFolder) {
      if (auto* folder = GitHubFolder::ForProfile(browser_->GetProfile());
          folder && !folder->Enabled(space_id_) &&
          migration::CanOfferLivePRs(organization_, context_id_)) {
        menu_->AddItem(kUseLivePRs,
                       u"Use live GitHub PRs and keep saved links");
      }
      menu_->AddItem(22, u"Ungroup and keep contents");
      menu_->AddItem(kDeleteFolder, u"Delete folder and pins…");
    } else {
      const int index = ResolveTab(context_id_);
      const bool live = index >= 0 || RemotePage(id);
      if (node->parent.empty() && live) {
        menu_->AddItem(31, node->saved ? u"Move to Temporary" : u"Pin tab");
      }
      if (node->saved) {
        menu_->AddItem(kRemoveSavedPage, u"Remove pin");
        if (!node->saved_url.empty())
          menu_->AddItem(kResetSavedPage, u"Reset to pinned URL");
        if (index >= 0) {
          menu_->AddItem(kReplaceSavedPage,
                         u"Replace pinned URL with current page");
        }
      }
      if (index >= 0 && index != browser_->GetTabStripModel()->active_index() &&
          !WorkspaceController::Get().other_window() &&
          !browser_->GetTabStripModel()->GetSplitForTab(index) &&
          !browser_->GetTabStripModel()->GetTabGroupForTab(index) &&
          !IsModelTaskTab(
              browser_->GetTabStripModel()->GetWebContentsAt(index))) {
        menu_->AddItem(kMirrorTab, u"Open in second window");
      }
      if (index < 0 && CanCopyHere(id)) {
        menu_->AddItem(kCopyHere, u"Open copy in this window");
      }
      if (index >= 0 && chrome::CanDuplicateTabAt(browser_, index))
        menu_->AddItem(kDuplicateTab, u"Duplicate tab");
      if (live || node->favorite) {
        menu_->AddItem(
            24, node->favorite || (index >= 0 && browser_->GetTabStripModel()
                                                     ->GetTabAtIndex(index)
                                                     ->IsPinned())
                    ? u"Remove from Favorites"
                    : u"Add to Favorites");
      }
      if (CanRunSplitAction(browser_, context_id_, SplitAction::kSeparate)) {
        menu_->AddItem(30, u"Show tabs separately");
      } else if (index >= 0 &&
                 index == browser_->GetTabStripModel()->active_index()) {
        menu_->AddItem(kSplitWithNewTab, u"Split with new tab");
      } else if (index >= 0) {
        menu_->AddItem(28, u"Open beside current tab");
        menu_->AddItem(29, u"Stack with current tab");
      }
      if (live) {
        menu_->AddItem(23, u"Close tab");
      }
    }
    return menu_.get();
  }

 private:
  bool CanTransfer(const std::string& id) const {
    auto* tabs = browser_->GetTabStripModel();
    const int index = ResolveTab(id);
    const auto* node = organization_.Find(id);
    return writable_ && !drag_hold_ && editing_node_.empty() &&
           !editor_->GetVisible() && !browser_->IsDeleteScheduled() &&
           !tabs->closing_all() && node && !node->favorite && index >= 0 &&
           !tabs->IsTabPinned(index) && !tabs->IsTabBlocked(index) &&
           !tabs->GetTabGroupForTab(index) && !tabs->GetSplitForTab(index) &&
           !IsModelTaskTab(tabs->GetWebContentsAt(index));
  }

  void StartTransfer(std::string source,
                     std::string id,
                     MoveDestination target) {
    if (!CanTransfer(id) || source != SpaceIdentity::GetId(browser_) ||
        !CanChangeTabLayout(browser_))
      return;
    const auto spaces = WorkspaceController::Get().Spaces();
    const auto at = std::ranges::find(spaces, target.space, &Space::id);
    if (at == spaces.end() ||
        at->profile_directory !=
            browser_->GetProfile()->GetPath().BaseName().AsUTF8Unsafe())
      return;
    WorkspaceController::Get().SelectForMove(
        at->id, base::BindOnce(&Sidebar::FinishTransfer,
                               weak_factory_.GetWeakPtr(), source, id, target));
  }

  void FinishTransfer(std::string source,
                      std::string id,
                      MoveDestination target,
                      bool shown) {
    auto* window = WorkspaceController::Get().presented_browser();
    if (!shown || !window || window == browser_ ||
        window->GetProfile() != browser_->GetProfile() ||
        SpaceIdentity::GetId(window) != target.space ||
        !CanChangeTabLayout(window)) {
      SetStatus("Couldn't switch Spaces. Your tab stayed here.");
      return;
    }
    auto* dest = Sidebar::Get(window->GetUnownedUserDataHost());
    if (!dest)
      return;
    auto fail = [dest] {
      dest->SetStatus(
          "Couldn't move this tab. It stayed in its original Space.",
          base::Seconds(5));
    };
    if (source != space_id_ || source != SpaceIdentity::GetId(browser_) ||
        !CanTransfer(id) || target.space != dest->space_id_ ||
        !dest->writable_ || dest->editor_->GetVisible() ||
        !dest->editing_node_.empty() || dest->drag_hold_ ||
        window->GetTabStripModel()->closing_all() ||
        dest->organization_.Find(id))
      return fail();

    auto* from = browser_->GetTabStripModel();
    auto* to = window->GetTabStripModel();
    const int index = ResolveTab(id);
    auto* page = from->GetWebContentsAt(index);
    // Never discard one live document to merge it with another.
    if (ActivateMatchingWebTab(window, page->GetLastCommittedURL())) {
      dest->SetStatus("Already open here. The original tab stayed in place.",
                      base::Seconds(5));
      return;
    }
    if (from->count() == 1) {
      // Closing a strip's final tab would close the source Space window.
      content::OpenURLParams blank(GURL("chrome://newtab/"),
                                   content::Referrer(),
                                   WindowOpenDisposition::kNewBackgroundTab,
                                   ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
      if (!browser_->OpenURL(blank, {}) || from->count() < 2 ||
          ResolveTab(id) != index || !CanTransfer(id))
        return fail();
    }
    OrganizationModel left = organization_;
    auto nodes = dest->organization_.snapshot();
    Node moved = *left.Find(id);
    moved.parent = target.folder;
    moved.saved |= !target.folder.empty();
    nodes.push_back(std::move(moved));
    OrganizationModel right;
    if (!left.ForgetTab(id, nullptr) ||
        !right.Restore(4, std::move(nodes), nullptr) ||
        !WriteTabTransfer(browser_->GetProfile()->GetPrefs(), source,
                          organization_, left, target.space,
                          dest->organization_, right))
      return fail();
    // Both models have been validated. Keep the WebContents, identity,
    // navigation history and unsaved page state across the native move.
    organization_ = std::move(left);
    dest->organization_ = std::move(right);
    organization_undo_.Clear();
    dest->organization_undo_.Clear();
    to->InsertDetachedTabAt(to->count(), from->DetachTabAtForInsertion(index),
                            ADD_ACTIVE);
  }

  void BeginMenu() {
    // Cocoa keeps a non-owning model reference after closing. Order matters.
    menu_runner_.reset();
    menu_.reset();
    move_menu_.reset();
    theme_menu_.reset();
    icon_menu_.reset();
    access_menu_.reset();
    windows_menu_.reset();
    menu_ = std::make_unique<ui::SimpleMenuModel>(this);
  }
  void RunMenu(const gfx::Rect& anchor,
               ui::mojom::MenuSourceType source,
               ui::SimpleMenuModel* model = nullptr) {
    menu_runner_ = std::make_unique<views::MenuRunner>(
        model ? model : menu_.get(), views::MenuRunner::CONTEXT_MENU);
    menu_runner_->RunMenuAt(GetWidget(), nullptr, anchor,
                            views::MenuAnchorPosition::kTopLeft, source);
  }
  const raw_ptr<BrowserWindowInterface> browser_;
  ui::ScopedUnownedUserData<Sidebar> scoped_data_;
  std::unique_ptr<SmartTabNames> smart_names_;
  std::unique_ptr<TabShortcutDispatch> recent_tab_dispatch_;
  std::unique_ptr<RecentTabNavigation> recent_tabs_;
  std::unique_ptr<TemporaryTabClear> temporary_clear_;
  base::WeakPtr<CommandBar> command_bar_;
  raw_ptr<views::ImageView> heading_icon_ = nullptr;
  raw_ptr<views::Label> heading_ = nullptr;
  raw_ptr<views::Label> account_label_ = nullptr;
  raw_ptr<views::LabelButton> space_options_ = nullptr;
  raw_ptr<SidebarEditor> editor_ = nullptr;
  raw_ptr<GitHubFolderView> github_ = nullptr;
  raw_ptr<views::LabelButton> site_notice_ = nullptr;
  base::WeakPtr<views::Widget> report_bubble_;
  base::CallbackListSubscription notice_subscription_;
  raw_ptr<views::LabelButton> restart_ = nullptr;
  raw_ptr<views::View> highlights_ = nullptr;
  raw_ptr<views::LabelButton> read_highlights_ = nullptr;
  raw_ptr<views::LabelButton> dismiss_highlights_ = nullptr;
  PrefChangeRegistrar highlights_changes_;
  raw_ptr<views::LabelButton> new_tab_ = nullptr;
  raw_ptr<views::LabelButton> downloads_ = nullptr;
  raw_ptr<views::LabelButton> new_folder_ = nullptr;
  base::OneShotTimer tab_update_;
  base::OneShotTimer folder_notice_timeout_;
  raw_ptr<views::LabelButton> folder_recovery_ = nullptr;
  raw_ptr<views::LabelButton> undo_organization_ = nullptr;
  std::vector<std::string> dock_ids_;
  raw_ptr<views::LabelButton> all_spaces_ = nullptr;
  raw_ptr<views::LabelButton> manage_spaces_ = nullptr;
  raw_ptr<views::View> pins_ = nullptr;
  raw_ptr<views::View> dock_ = nullptr;
  raw_ptr<views::BoxLayout> dock_layout_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  raw_ptr<views::View> welcome_ = nullptr;
  raw_ptr<views::Label> welcome_title_ = nullptr;
  raw_ptr<views::Label> welcome_detail_ = nullptr;
  std::vector<raw_ptr<views::LabelButton>> welcome_sources_;
  raw_ptr<views::LabelButton> welcome_tour_ = nullptr;
  raw_ptr<views::LabelButton> welcome_assistant_ = nullptr;
  raw_ptr<views::LabelButton> welcome_skip_ = nullptr;
  raw_ptr<views::Label> saved_heading_ = nullptr;
  raw_ptr<views::Label> empty_saved_ = nullptr;
  raw_ptr<views::Label> temporary_heading_ = nullptr;
  raw_ptr<views::LabelButton> clear_temporary_ = nullptr;
  raw_ptr<views::View> temporary_rule_ = nullptr;
  raw_ptr<views::View> saved_rows_ = nullptr;
  raw_ptr<views::View> temporary_rows_ = nullptr;
  raw_ptr<views::Label> status_ = nullptr;
  base::OneShotTimer status_timeout_;
  ShellPalette palette_{};
  OrganizationModel organization_;
  OrganizationUndo organization_undo_;
  std::map<std::string, raw_ptr<OrganizationRow>> node_rows_;
  std::unordered_map<std::string, raw_ptr<OrganizationRow>> reusable_rows_;
  size_t temporary_cursor_ = 0;
  // Profile-owned history remains the source of truth; this is only a
  // window-local image cache for dormant saved pages and Favorites.
  std::map<std::string, gfx::Image> dormant_favicons_;
  std::set<std::string> requested_favicons_;
  base::CancelableTaskTracker favicon_tracker_;
  std::map<raw_ptr<views::View>, std::string> context_views_;
  std::unordered_map<std::string, int> tab_indices_;
  std::vector<std::string> visible_ids_;
  std::vector<std::string> pin_ids_;
  std::optional<OrganizationModel> deletion_snapshot_;
  std::string space_id_, active_id_, context_id_, editing_id_, editing_node_;
  base::ScopedClosureRunner drag_hold_;
  base::OnceClosure pending_split_;
  bool writable_ = false, queued_ = false;
  base::CallbackListSubscription update_changed_;
  bool fetch_site_icons_ = false;
  base::CallbackListSubscription icons_changed_;
  base::CallbackListSubscription workspace_changed_;
  base::CallbackListSubscription deletion_changed_;
  base::CallbackListSubscription github_changed_;
  std::vector<Space> menu_spaces_;
  std::unique_ptr<SidebarMoveMenu> move_menu_;
  std::unique_ptr<ui::SimpleMenuModel> menu_;
  std::unique_ptr<ui::SimpleMenuModel> theme_menu_;
  std::unique_ptr<ui::SimpleMenuModel> icon_menu_;
  std::unique_ptr<ui::SimpleMenuModel> access_menu_;
  std::unique_ptr<ui::SimpleMenuModel> windows_menu_;
  std::unique_ptr<views::MenuRunner> menu_runner_;
  base::WeakPtrFactory<Sidebar> weak_factory_{this};
};
DEFINE_USER_DATA(Sidebar);
}  // namespace
ui::MenuModel* SpaceOptionsForTesting(BrowserWindowInterface* browser) {
  auto* sidebar = Sidebar::Get(browser->GetUnownedUserDataHost());
  return sidebar ? sidebar->BuildSpaceMenu(false, false) : nullptr;
}
ui::MenuModel* SidebarMenuForTesting(BrowserWindowInterface* browser,
                                     const std::string& id) {
  auto* sidebar = Sidebar::Get(browser->GetUnownedUserDataHost());
  return sidebar ? sidebar->BuildRowMenu(id) : nullptr;
}
views::View* SidebarRowForTesting(BrowserWindowInterface* browser,
                                  const std::string& id) {
  auto* sidebar = Sidebar::Get(browser->GetUnownedUserDataHost());
  return sidebar ? sidebar->RowForTesting(id) : nullptr;
}
std::unique_ptr<views::View> CreateSidebar(BrowserWindowInterface* browser) {
  return std::make_unique<Sidebar>(browser);
}
}  // namespace personal
