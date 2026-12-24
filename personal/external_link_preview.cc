// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/external_link_preview.h"

#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#include "base/command_line.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "chrome/browser/prefs/incognito_mode_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/vector_icons/vector_icons.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/web_contents_observer.h"
#include "personal/command_bar.h"
#include "personal/identity.h"
#include "personal/shell_style.h"
#include "personal/space_icon.h"
#include "personal/workspace.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/base/models/image_model.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_controller.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "url/url_constants.h"

namespace personal {
namespace {

class SpaceOptionButton final : public views::Button {
  METADATA_HEADER(SpaceOptionButton, views::Button)

 public:
  SpaceOptionButton(PressedCallback callback,
                    const Space& space,
                    bool selected,
                    ShellPalette palette)
      : Button(std::move(callback)), selected_(selected), palette_(palette) {
    SetPreferredSize(gfx::Size(216, 40));
    SetFocusBehavior(FocusBehavior::ALWAYS);
    auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kHorizontal, gfx::Insets::VH(4, 8), 8));
    auto* icon = AddChildView(
        std::make_unique<views::ImageView>(ui::ImageModel::FromVectorIcon(
            SpaceVectorIcon(space), SpaceInk(space, palette_.surface), 17)));
    layout->set_cross_axis_alignment(views::BoxLayout::CrossAxisAlignment::kCenter);
    icon->SetPreferredSize(gfx::Size(26, 26));
    icon->SetBackground(views::CreateRoundedRectBackground(
        selected ? palette_.selected : palette_.surface, 6));
    auto* name = AddChildView(
        std::make_unique<views::Label>(base::UTF8ToUTF16(space.DisplayName())));
    name->SetFontList(gfx::FontList().DeriveWithSizeDelta(1));
    name->SetEnabledColor(palette_.ink);
    name->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    name->SetElideBehavior(gfx::ELIDE_MIDDLE);
    SetTooltipText(base::UTF8ToUTF16(space.DisplayName()));
    GetViewAccessibility().SetIsSelected(selected);
    layout->SetFlexForView(name, 1);
    GetViewAccessibility().SetName(u"Open in " +
                                   base::UTF8ToUTF16(space.DisplayName()));
    UpdateSurface();
  }

  void OnFocus() override {
    Button::OnFocus();
    UpdateSurface();
  }
  void OnBlur() override {
    Button::OnBlur();
    UpdateSurface();
  }

 protected:
  void StateChanged(ButtonState old_state) override {
    Button::StateChanged(old_state);
    UpdateSurface();
  }

 private:
  void UpdateSurface() {
    const bool hovered = GetState() == STATE_HOVERED ||
                         GetState() == STATE_PRESSED || HasFocus();
    SetBackground(selected_ || hovered
                      ? views::CreateRoundedRectBackground(
                            hovered ? palette_.hover : palette_.surface, 8)
                      : nullptr);
  }

  const bool selected_;
  const ShellPalette palette_;
};
BEGIN_METADATA(SpaceOptionButton)
END_METADATA

std::string_view PreviewLabel(const GURL& url) {
  if (url.IsAboutBlank())
    return "Quick lookup";
  return url.SchemeIsHTTPOrHTTPS() ? url.host() : "Page";
}

class ExternalLinkPicker final : public views::View,
                                 public content::WebContentsObserver,
                                 public views::TextfieldController {
 public:
  static bool Show(BrowserWindowInterface* preview,
                   const GURL& url,
                   std::vector<Space> spaces,
                   size_t selected) {
    auto* browser_view = BrowserView::GetBrowserViewForBrowser(preview);
    if (!browser_view || !browser_view->GetWidget())
      return false;
    const bool dark = browser_view->GetNativeTheme()->preferred_color_scheme() ==
                      ui::NativeTheme::PreferredColorScheme::kDark;
    const ShellPalette palette = Palette(preview, dark);
    auto* picker = new ExternalLinkPicker(preview, url, std::move(spaces),
                                          selected, palette);
    StyleExternalLinkPreviewWindow(
        preview, picker->spaces_[selected], palette, PreviewLabel(url),
        base::BindRepeating(&ExternalLinkPicker::EditAddress,
                            picker->weak_factory_.GetWeakPtr()),
        base::BindRepeating(&ExternalLinkPicker::OpenSelected,
                            picker->weak_factory_.GetWeakPtr()),
        base::BindRepeating(&ExternalLinkPicker::ToggleMenu,
                            picker->weak_factory_.GetWeakPtr()));
    const gfx::Rect action_bounds = ExternalLinkPreviewActionBounds(preview);
    auto* bubble = new views::BubbleDialogDelegate(
        /*anchor_view=*/nullptr, views::BubbleBorder::NONE);
    bubble->SetAnchorRect(gfx::Rect(
        action_bounds.CenterPoint().x(), action_bounds.bottom(), 1, 1));
    bubble->set_parent_window(browser_view->GetWidget()->GetNativeView());
    bubble->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
    bubble->SetShowCloseButton(false);
    bubble->SetAccessibleTitle(u"Open link in space");
    bubble->SetShowTitle(false);
    bubble->set_margins(gfx::Insets());
    // The menu begins at the action's lower edge. AppKit clips only the
    // menu's lower corners, so the two surfaces read as one control.
    bubble->set_corner_radius(0);
    bubble->SetBackgroundColor(palette.selected);
    bubble->set_fixed_width(action_bounds.width());
    bubble->set_close_on_deactivate(false);
    bubble->SetCancelCallbackWithClose(base::BindRepeating(
        &ExternalLinkPicker::DismissMenu, base::Unretained(picker)));
    picker->bubble_ = bubble;
    bubble->SetContentsView(base::WrapUnique(picker));
    auto* widget = views::BubbleDialogDelegate::CreateBubbleDeprecated(
        bubble, views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
    picker->widget_ = widget;
    StyleExternalLinkPreviewMenu(widget);
    if (url.IsAboutBlank()) {
      SetExternalLinkPreviewActionEnabled(preview, false);
      picker->EditAddress();
    }
    return true;
  }

 private:
  ExternalLinkPicker(BrowserWindowInterface* preview,
                     const GURL& url,
                     std::vector<Space> spaces,
                     size_t selected,
                     ShellPalette palette)
      : content::WebContentsObserver(
            preview->GetTabStripModel()->GetActiveWebContents()),
        preview_(preview->GetWeakPtr()),
        url_(url),
        spaces_(std::move(spaces)),
        palette_(palette) {
    selected_ = selected;
    AddAccelerator(
        ui::Accelerator(ui::VKEY_O, ui::EF_PLATFORM_ACCELERATOR));
    AddAccelerator(
        ui::Accelerator(ui::VKEY_L, ui::EF_PLATFORM_ACCELERATOR));
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical,
        gfx::Insets::TLBR(8, 10, 8, 10), 4));
    auto* search_box = AddChildView(
        std::make_unique<views::View>());
    auto* search_layout = search_box->SetLayoutManager(
        std::make_unique<views::BoxLayout>(
            views::BoxLayout::Orientation::kHorizontal,
            gfx::Insets::VH(0, 9), 7));
    search_box->SetPreferredSize(gfx::Size(216, 34));
    search_box->SetBackground(
        views::CreateRoundedRectBackground(palette_.selected, 8));
    search_box->SetBorder(views::CreateRoundedRectBorder(
        1, 8, palette_.hover));
    search_box->AddChildView(std::make_unique<views::ImageView>(
        ui::ImageModel::FromVectorIcon(vector_icons::kSearchIcon,
                                       palette_.muted, 16)));
    search_ = search_box->AddChildView(
        std::make_unique<views::Textfield>());
    search_layout->SetFlexForView(search_, 1);
    search_->SetController(this);
    search_->SetPlaceholderText(u"Search Spaces…");
    search_->GetViewAccessibility().SetName(u"Search spaces");
    search_->SetPreferredSize(gfx::Size(172, 30));
    search_->SetBorder(views::CreateEmptyBorder(gfx::Insets()));
    search_->SetBackgroundEnabled(false);
    for (size_t i = 0; i < spaces_.size(); ++i) {
      const auto& space = spaces_[i];
      auto* row = AddChildView(std::make_unique<SpaceOptionButton>(
          base::BindRepeating(&ExternalLinkPicker::OpenAt,
                              base::Unretained(this), i),
          space, i == selected_, palette_));
      rows_.push_back(row);
    }
    no_results_ = AddChildView(
        std::make_unique<views::Label>(u"No spaces found"));
    no_results_->SetEnabledColor(palette_.muted);
    no_results_->SetVisible(false);
    error_ = AddChildView(std::make_unique<views::Label>());
    error_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    error_->SetEnabledColor(palette_.muted);
    error_->SetVisible(false);
  }

  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (accelerator.key_code() == ui::VKEY_L) {
      EditAddress();
      return true;
    }
    if (!opening_) {
      OpenSelected();
      return true;
    }
    return false;
  }

  void DidFinishNavigation(content::NavigationHandle* navigation) override {
    if (preview_ && navigation->IsInPrimaryMainFrame() &&
        navigation->HasCommitted()) {
      url_ = navigation->GetURL();
      UpdateExternalLinkPreviewHost(preview_.get(), PreviewLabel(url_));
      if (!opening_)
        SetExternalLinkPreviewActionEnabled(preview_.get(),
                                            url_.SchemeIsHTTPOrHTTPS());
    }
  }

  void EditAddress() {
    if (!preview_ || opening_)
      return;
    if (widget_ && widget_->IsVisible())
      DismissMenu();
    if (editor_ && !editor_->GetWidget()->IsClosed()) {
      editor_->FocusQuery();
      return;
    }
    editor_ = CommandBar::Show(preview_.get(), {}, {},
                               CommandBar::Mode::kEditAddress);
    if (editor_)
      SetExternalLinkPreviewEditor(preview_.get(), editor_->GetWidget());
  }

  void ToggleMenu() {
    if (!widget_ || !preview_ || opening_)
      return;
    if (widget_->IsVisible()) {
      DismissMenu();
      return;
    }
    const gfx::Rect action_bounds = ExternalLinkPreviewActionBounds(preview_.get());
    if (!action_bounds.IsEmpty()) {
      bubble_->set_fixed_width(action_bounds.width());
      bubble_->SetAnchorRect(gfx::Rect(
          action_bounds.CenterPoint().x(), action_bounds.bottom(), 1, 1));
    }
    bubble_->SizeToContents();
    widget_->Show();
    SetExternalLinkPreviewMenuExpanded(preview_.get(), true);
    search_->RequestFocus();
  }

  bool DismissMenu() {
    if (widget_)
      widget_->Hide();
    if (preview_)
      SetExternalLinkPreviewMenuExpanded(preview_.get(), false);
    return false;
  }

  void ContentsChanged(views::Textfield* sender,
                       const std::u16string& text) override {
    const std::u16string filter = base::ToLowerASCII(text);
    bool any = false;
    for (size_t i = 0; i < spaces_.size(); ++i) {
      const bool matches =
          base::ToLowerASCII(base::UTF8ToUTF16(spaces_[i].name))
              .find(filter) != std::u16string::npos;
      rows_[i]->SetVisible(matches);
      any |= matches;
    }
    no_results_->SetVisible(!any);
    bubble_->SizeToContents();
  }

  void OpenSelected() { OpenAt(selected_); }

  void OpenAt(size_t index) {
    if (!preview_ || index >= spaces_.size() || opening_ ||
        !url_.SchemeIsHTTPOrHTTPS())
      return;
    opening_ = true;
    SetExternalLinkPreviewActionEnabled(preview_.get(), false);
    for (auto& row : rows_)
      row->SetEnabled(false);
    error_->SetVisible(false);
    WorkspaceController::Get().OpenExternalURLInSpace(
        preview_.get(), spaces_[index].id, url_,
        base::BindOnce(&ExternalLinkPicker::OnOpened,
                       weak_factory_.GetWeakPtr()));
  }

  void OnOpened(bool success) {
    if (success) {
      // Closing the parent destroys this view. Defer it until the button
      // callback and any synchronous space routing have returned.
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(
                         [](base::WeakPtr<BrowserWindowInterface> preview) {
                           if (preview && preview->GetWindow())
                             preview->GetWindow()->Close();
                         },
                         preview_));
      return;
    }
    opening_ = false;
    SetExternalLinkPreviewActionEnabled(preview_.get(),
                                        url_.SchemeIsHTTPOrHTTPS());
    for (auto& row : rows_)
      row->SetEnabled(true);
    error_->SetText(u"Could not open this link in that space.");
    error_->SetVisible(true);
    if (bubble_) {
      bubble_->SizeToContents();
      widget_->Show();
      SetExternalLinkPreviewMenuExpanded(preview_.get(), true);
    }
  }

  base::WeakPtr<BrowserWindowInterface> preview_;
  base::WeakPtr<CommandBar> editor_;
  GURL url_;
  const std::vector<Space> spaces_;
  const ShellPalette palette_;
  size_t selected_ = 0;
  raw_ptr<views::BubbleDialogDelegate> bubble_ = nullptr;
  raw_ptr<views::Widget> widget_ = nullptr;
  bool opening_ = false;
  raw_ptr<views::Textfield> search_ = nullptr;
  std::vector<raw_ptr<SpaceOptionButton>> rows_;
  raw_ptr<views::Label> no_results_ = nullptr;
  raw_ptr<views::Label> error_ = nullptr;
  base::WeakPtrFactory<ExternalLinkPicker> weak_factory_{this};
};

bool OpenPreview(Profile* profile,
                 const GURL& url,
                 BrowserWindowInterface* source) {
  if (profile->ShutdownStarted() ||
      GetBrowserWindowCreationStatusForProfile(*profile) !=
          BrowserWindowInterface::CreationStatus::kOk)
    return false;
  auto spaces = WorkspaceController::Get().Spaces();
  if (spaces.empty())
    return false;
  const auto last_id = source ? SpaceIdentity::GetId(source)
                              : profile->GetPrefs()->GetString(
                                    "personal.last_active_space");
  std::optional<size_t> selected;
  for (size_t index = 0; index < spaces.size(); ++index) {
    if (spaces[index].profile_directory !=
        profile->GetPath().BaseName().value())
      continue;
    if (!selected)
      selected = index;
    if (spaces[index].id == last_id) {
      selected = index;
      break;
    }
  }
  // The preview must browse in the selected space's owning profile. If the
  // last-used Chromium profile has no registered space, preserve Chromium's
  // normal external URL behavior rather than showing a mismatched preview.
  if (!selected || (source && spaces[*selected].id != last_id))
    return false;
  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_POPUP, profile,
                                   true);
  params.personal_space_id = spaces[*selected].id;
  params.omit_from_session_restore = true;
  if (source) {
    params.initial_bounds = source->GetWindow()->GetBounds();
    params.initial_bounds.ClampToCenteredSize(gfx::Size(900, 660));
  }
  auto* preview = CreateBrowserWindow(std::move(params));
  if (!preview)
    return false;
  auto* preview_view = BrowserView::GetBrowserViewForBrowser(preview);
  if (!preview_view) {
    preview->GetWindow()->Close();
    return false;
  }
  preview_view->SetProperty(kExternalLinkPreviewKey, true);
  preview_view->InvalidateLayout();
  content::OpenURLParams request(
      url, content::Referrer(),
      WindowOpenDisposition::kNewForegroundTab,
      ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
  if (!preview->OpenURL(request, {})) {
    preview->GetWindow()->Close();
    return false;
  }
  preview->GetWindow()->Show();
  if (!ExternalLinkPicker::Show(preview, url,
                                std::move(spaces), *selected)) {
    preview->GetWindow()->Close();
    return false;
  }
  return true;
}

}  // namespace

bool OpenQuickWindow(BrowserWindowInterface* source) {
  if (!CanChangeTabLayout(source) ||
      source != WorkspaceController::Get().presented_browser())
    return false;
  auto* profile = source->GetProfile();
  if (IncognitoModePrefs::ShouldOpenSubsequentBrowsersInIncognito(
          *base::CommandLine::ForCurrentProcess(), profile))
    return false;
  return OpenPreview(profile, GURL(url::kAboutBlankURL), source);
}

bool MaybeOpenExternalLinkPreview(const StartupTabs& tabs, Profile* profile) {
  if (!profile || !profile->IsRegularProfile() || tabs.size() != 1 ||
      tabs.front().is_untrusted_launch || !tabs.front().url.is_valid() ||
      !tabs.front().url.SchemeIsHTTPOrHTTPS())
    return false;
  return OpenPreview(profile, tabs.front().url, nullptr);
}

}  // namespace personal
