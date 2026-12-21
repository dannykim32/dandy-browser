// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_bridge.h"

#include <memory>
#include <optional>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/memory/ptr_util.h"
#include "base/memory/raw_ptr.h"
#include "base/scoped_observation.h"
#include "base/strings/string_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/values.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/model_bridge_transport.h"
#include "personal/model_query_grant.h"
#include "personal/page_read_scope.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/base/class_property.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/bubble/bubble_dialog_delegate_view.h"
#include "ui/views/controls/button/checkbox.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/widget/widget.h"
#include "ui/views/widget/widget_observer.h"

namespace personal {
namespace {
using Reply = ModelBridgeTransport::Reply;
base::DictValue Failure(std::string error) {
  return base::DictValue().Set("ok", false).Set("error", std::move(error));
}
base::DictValue Success(base::Value data) {
  return base::DictValue().Set("ok", true).Set("data", std::move(data));
}
base::DictValue SpaceValue(const BrowserSpaceSnapshot& snapshot) {
  return base::DictValue()
      .Set("id", snapshot.space_id)
      .Set("name", snapshot.space_name)
      .Set("account", snapshot.account_name);
}

class ModelAccessView final : public views::View, public views::WidgetObserver {
  METADATA_HEADER(ModelAccessView, views::View)
 public:
  explicit ModelAccessView(BrowserWindowInterface* browser)
      : browser_(browser->GetWeakPtr()) {
    auto space = WorkspaceController::Get().SpaceForBrowser(browser);
    space_name_ = base::UTF8ToUTF16(space.name);
    space_id_ = SpaceIdentity::GetId(browser);
    auto* browser_view = BrowserView::GetBrowserViewForBrowser(browser);
    const ShellPalette palette = Palette(
        browser, browser_view->GetNativeTheme()->preferred_color_scheme() ==
                     ui::NativeTheme::PreferredColorScheme::kDark);
    SetLayoutManager(std::make_unique<views::BoxLayout>(
        views::BoxLayout::Orientation::kVertical, gfx::Insets(18), 12));
    auto label = [&](std::u16string text, bool muted) {
      auto* view = AddChildView(std::make_unique<views::Label>(text));
      view->SetHorizontalAlignment(gfx::ALIGN_LEFT);
      view->SetMultiLine(true);
      view->SetEnabledColor(muted ? palette.muted : palette.ink);
      return view;
    };

    status_ = label(u"Waiting for a local client…", false);
    label(
        u"Approve only the access you need. Closing this panel disconnects "
        u"the client.",
        true);
    endpoint_ = AddChildView(std::make_unique<views::Textfield>());
    endpoint_->SetReadOnly(true);
    endpoint_->GetViewAccessibility().SetName(u"Local connection path");
    copy_ = AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(&ModelAccessView::CopyEndpoint,
                            weak_factory_.GetWeakPtr()),
        u"Copy connection path"));
    copy_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    copy_->SetEnabled(false);
    label(
        u"A client label is supplied by its process; it does not verify "
        u"which application is connecting.",
        true);
    metadata_ = AddChildView(std::make_unique<views::Checkbox>(
        u"Tabs and folders in " + space_name_));
    metadata_->SetChecked(true);
    metadata_->SetMultiLine(true);
    switch_tabs_ = AddChildView(std::make_unique<views::Checkbox>(
        u"List and switch between open tabs in this space"));
    switch_tabs_->SetMultiLine(true);
    bookmarks_ = AddChildView(
        std::make_unique<views::Checkbox>(u"Search this account’s bookmarks"));
    page_ = AddChildView(
        std::make_unique<views::Checkbox>(u"Read the selected web page"));
    interact_ = AddChildView(std::make_unique<views::Checkbox>(
        u"Read pages and activate links and buttons on this site in this tab"));
    interact_->SetMultiLine(true);
    auto* contents = browser->GetTabStripModel()->GetActiveWebContents();
    if (contents && contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS()) {
      page_id_ = TabIdentity::ExistingId(contents);
      page_url_ = contents->GetLastCommittedURL().spec();
      page_scope_ = std::make_unique<PageReadScope>(contents);
      label(
          u"Selected page: " + base::UTF8ToUTF16(contents->GetPrimaryMainFrame()
                                                     ->GetLastCommittedOrigin()
                                                     .Serialize()),
          true);
    }
    page_->SetEnabled(page_scope_ && !page_id_.empty());
    interact_->SetEnabled(page_->GetEnabled());
    allow_ = AddChildView(std::make_unique<views::LabelButton>(
        base::BindRepeating(&ModelAccessView::Allow,
                            weak_factory_.GetWeakPtr()),
        u"Allow selected access"));
    allow_->SetHorizontalAlignment(gfx::ALIGN_CENTER);
    allow_->SetEnabled(false);
    owner_closed_ = browser->RegisterBrowserDidClose(base::BindRepeating(
        [](base::WeakPtr<ModelAccessView> view, BrowserWindowInterface*) {
          if (view) {
            view->Disconnect();
            if (view->GetWidget()) {
              view->GetWidget()->Close();
            }
          }
        },
        weak_factory_.GetWeakPtr()));
  }
  ~ModelAccessView() override { Disconnect(); }

  base::WeakPtr<ModelAccessView> GetWeakView() {
    return weak_factory_.GetWeakPtr();
  }
  bool disconnected() const { return disconnected_; }
  void Start() {
    widget_observation_.Observe(GetWidget());
    transport_ = std::make_unique<ModelBridgeTransport>(
        base::BindRepeating(&ModelAccessView::Request,
                            weak_factory_.GetWeakPtr()),
        base::BindOnce(&ModelAccessView::Closed, weak_factory_.GetWeakPtr()),
        base::BindOnce(&ModelAccessView::Ready, weak_factory_.GetWeakPtr()));
  }
  void OnWidgetClosing(views::Widget*) override { Disconnect(); }

 private:
  void Ready(base::FilePath endpoint, std::string error) {
    if (disconnected_) {
      return;
    }
    endpoint_->SetText(endpoint.AsUTF16Unsafe());
    copy_->SetEnabled(!endpoint.empty());
    if (!error.empty()) {
      Closed(std::move(error));
    }
  }
  void CopyEndpoint() {
    {
      ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
      writer.WriteText(endpoint_->GetText());
    }
    endpoint_->RequestFocus();
    endpoint_->SelectAll(false);
    copy_->SetText(u"Copied — copy again");
  }
  void Request(base::DictValue request, Reply reply) {
    const std::string* method = request.FindString("method");
    const base::DictValue* params = request.FindDict("params");
    if (disconnected_ || !browser_ || browser_->IsDeleteScheduled() ||
        !method) {
      std::move(reply).Run(Failure("The browser connection is unavailable."));
      return;
    }
    if ((request.Find("params") && !params) ||
        (*method != "hello" && *method != "search_bookmarks" &&
         *method != "activate_tab" && !ModelPageTools::Supports(*method) &&
         params && !params->empty())) {
      std::move(reply).Run(
          Failure("Invalid arguments for this fixed-scope query."));
      return;
    }
    if (*method == "hello") {
      const auto* name = params ? params->FindString("client_name") : nullptr;
      if (grant_ || pending_ || !params || params->FindInt("protocol") != 1 ||
          !name || !IsValidModelClientName(*name)) {
        std::move(reply).Run(
            Failure("Invalid or repeated local client hello."));
        return;
      }
      client_name_ = *name;
      pending_ = std::move(reply);
      status_->SetText(u"Local client: " + base::UTF8ToUTF16(client_name_));
      allow_->SetEnabled(true);
      return;
    }
    if (!grant_) {
      std::move(reply).Run(Failure("Browser approval is required."));
      return;
    }
    if (ModelPageTools::Supports(*method)) {
      grant_->RunPageTool(
          browser_.get(), *method, params ? params->Clone() : base::DictValue(),
          base::BindOnce(
              [](Reply reply, std::optional<base::DictValue> data,
                 std::string error) {
                std::move(reply).Run(
                    data ? Success(base::Value(std::move(*data)))
                         : Failure(std::move(error)));
              },
              std::move(reply)));
      return;
    }
    if (*method == "get_selected_page") {
      grant_->ReadSelectedPage(
          browser_.get(),
          base::BindOnce(
              [](Reply reply, PageTextResult result) {
                if (!result.page) {
                  std::move(reply).Run(Failure(std::move(result.error)));
                  return;
                }
                auto& p = *result.page;
                std::move(reply).Run(
                    Success(base::Value(base::DictValue()
                                            .Set("tab_id", p.tab_id)
                                            .Set("title", p.title)
                                            .Set("url", p.url)
                                            .Set("text", p.text)
                                            .Set("truncated", p.truncated))));
              },
              std::move(reply)));
      return;
    }
    std::string error;
    if (*method == "search_bookmarks") {
      const auto* query = params ? params->FindString("query") : nullptr;
      if (params) {
        for (const auto item : *params) {
          if (item.first != "query" && item.first != "max_count") {
            std::move(reply).Run(Failure("Unknown bookmark-search argument."));
            return;
          }
        }
      }
      const auto count_value =
          params ? params->FindInt("max_count") : std::nullopt;
      const int count = count_value.value_or(10);
      std::u16string clean_query;
      if (query) {
        base::TrimWhitespace(base::UTF8ToUTF16(*query), base::TRIM_ALL,
                             &clean_query);
      }
      std::vector<SnapshotBookmark> bookmarks;
      if (!query || clean_query.empty() || clean_query.size() > 256 ||
          (params && params->Find("max_count") && !count_value) || count < 1 ||
          count > 50 ||
          !grant_->SearchBookmarks(browser_.get(), clean_query, count,
                                   &bookmarks, &error)) {
        std::move(reply).Run(
            Failure(error.empty() ? "Invalid bookmark query." : error));
        return;
      }
      base::ListValue values;
      for (const auto& b : bookmarks) {
        values.Append(base::DictValue()
                          .Set("id", b.id)
                          .Set("title", b.title)
                          .Set("url", b.url));
      }
      std::move(reply).Run(Success(base::Value(std::move(values))));
      return;
    }
    if (*method == "list_tabs") {
      auto tabs = grant_->ListTabs(browser_.get(), &error);
      std::move(reply).Run(tabs ? Success(base::Value(std::move(*tabs)))
                                : Failure(std::move(error)));
      return;
    }
    if (*method == "activate_tab") {
      const auto* ref = params ? params->FindString("ref") : nullptr;
      if (!ref || ref->size() != 36 || params->size() != 1) {
        std::move(reply).Run(Failure("Use a tab reference from list_tabs."));
      } else if (grant_->ActivateTab(browser_.get(), *ref, &error)) {
        std::move(reply).Run(
            Success(base::Value(base::DictValue().Set("status", "selected"))));
      } else {
        std::move(reply).Run(Failure(std::move(error)));
      }
      return;
    }
    if (*method != "get_space" && *method != "list_folders") {
      std::move(reply).Run(Failure("Unknown browser tool."));
      return;
    }
    BrowserSpaceSnapshot snapshot;
    if (!grant_->ReadSpace(browser_.get(), &snapshot, &error)) {
      std::move(reply).Run(Failure(std::move(error)));
      return;
    }
    if (*method == "get_space") {
      std::move(reply).Run(Success(base::Value(SpaceValue(snapshot))));
      return;
    }
    base::ListValue values;
    for (const auto& f : snapshot.folders) {
      values.Append(base::DictValue()
                        .Set("id", f.id)
                        .Set("parent_id", f.parent_id)
                        .Set("name", f.name)
                        .Set("collapsed", f.collapsed));
    }
    std::move(reply).Run(Success(base::Value(std::move(values))));
  }
  void Allow() {
    if (!pending_ || disconnected_ || !browser_ ||
        browser_->IsDeleteScheduled()) {
      return;
    }
    if (page_->GetChecked() || interact_->GetChecked()) {
      auto* current = browser_->GetTabStripModel()->GetActiveWebContents();
      if (!current || !page_scope_ || !page_scope_->Matches(current) ||
          TabIdentity::ExistingId(current) != page_id_ ||
          current->GetLastCommittedURL().spec() != page_url_) {
        status_->SetText(
            u"The selected page changed. Uncheck page access or "
            u"reopen this panel.");
        return;
      }
    }
    ModelQueryAccess access{metadata_->GetChecked(), bookmarks_->GetChecked(),
                            page_->GetChecked(), interact_->GetChecked(),
                            switch_tabs_->GetChecked()};
    std::string error;
    grant_ =
        ModelQueryGrant::Create(browser_.get(), client_name_, access, &error);
    if (!grant_) {
      status_->SetText(u"Choose at least one available access option.");
      return;
    }
    base::DictValue capabilities;
    capabilities.Set("space_metadata", access.space_metadata);
    capabilities.Set("bookmarks", access.bookmarks);
    capabilities.Set("selected_page", access.selected_page);
    capabilities.Set("switch_tabs", access.switch_tabs);
    capabilities.Set("interact_site", access.interact_site);
    std::move(pending_).Run(Success(
        base::Value(base::DictValue()
                        .Set("protocol", 1)
                        .Set("capabilities", std::move(capabilities)))));
    status_->SetText(u"Connected: " + base::UTF8ToUTF16(client_name_) + u" · " +
                     space_name_);
    copy_->SetEnabled(false);
    metadata_->SetEnabled(false);
    switch_tabs_->SetEnabled(false);
    bookmarks_->SetEnabled(false);
    page_->SetEnabled(false);
    interact_->SetEnabled(false);
    allow_->SetEnabled(false);
  }
  void Disconnect() {
    disconnected_ = true;
    if (grant_) {
      grant_->Revoke();
    }
    pending_.Reset();
    transport_.reset();
  }
  void Closed(std::string reason) {
    if (disconnected_) {
      return;
    }
    disconnected_ = true;
    if (grant_) {
      grant_->Revoke();
    }
    pending_.Reset();
    status_->SetText(base::UTF8ToUTF16(reason) +
                     u" Open One-time model connection again for a new path.");
    allow_->SetEnabled(false);
    copy_->SetEnabled(false);
    endpoint_->SetText({});
  }

  base::WeakPtr<BrowserWindowInterface> browser_;
  std::u16string space_name_;
  std::string space_id_;
  std::string client_name_;
  std::string page_id_;
  std::string page_url_;
  bool disconnected_ = false;
  raw_ptr<views::Label> status_ = nullptr;
  raw_ptr<views::Textfield> endpoint_ = nullptr;
  raw_ptr<views::LabelButton> copy_ = nullptr;
  raw_ptr<views::Checkbox> metadata_ = nullptr;
  raw_ptr<views::Checkbox> bookmarks_ = nullptr;
  raw_ptr<views::Checkbox> switch_tabs_ = nullptr;
  raw_ptr<views::Checkbox> interact_ = nullptr;
  raw_ptr<views::Checkbox> page_ = nullptr;
  raw_ptr<views::LabelButton> allow_ = nullptr;
  std::unique_ptr<PageReadScope> page_scope_;
  std::unique_ptr<ModelQueryGrant> grant_;
  std::unique_ptr<ModelBridgeTransport> transport_;
  Reply pending_;
  base::CallbackListSubscription owner_closed_;
  base::ScopedObservation<views::Widget, views::WidgetObserver>
      widget_observation_{this};
  base::WeakPtrFactory<ModelAccessView> weak_factory_{this};
};
BEGIN_METADATA(ModelAccessView)
END_METADATA
using ModelAccessWeak = base::WeakPtr<ModelAccessView>;
DEFINE_OWNED_UI_CLASS_PROPERTY_KEY(ModelAccessWeak, kModelAccessPanel)
}  // namespace
}  // namespace personal

DEFINE_UI_CLASS_PROPERTY_TYPE(personal::ModelAccessWeak*)

namespace personal {
base::WeakPtr<views::View> ShowOneTimeModelBridge(
    BrowserWindowInterface* browser) {
  if (!UseShell(browser) || !CanChangeTabLayout(browser) ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !browser->GetProfile()->IsRegularProfile() ||
      browser->IsDeleteScheduled()) {
    return {};
  }
  auto* owner = BrowserView::GetBrowserViewForBrowser(browser);
  if (!owner || !owner->GetWidget()) {
    return {};
  }
  if (const auto* existing = owner->GetProperty(kModelAccessPanel);
      existing && *existing) {
    if (!(*existing)->disconnected()) {
      (*existing)->GetWidget()->Show();
      (*existing)->GetWidget()->Activate();
      return *existing;
    }
    (*existing)->GetWidget()->Close();
  }
  auto* view = new ModelAccessView(browser);
  auto weak = view->GetWeakView();
  owner->SetProperty(kModelAccessPanel,
                     std::make_unique<ModelAccessWeak>(weak));
  auto* bubble =
      new views::BubbleDialogDelegate(owner, views::BubbleBorder::TOP_LEFT);
  bubble->SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  bubble->SetShowCloseButton(true);
  bubble->SetTitle(u"One-time model connection");
  bubble->SetAccessibleTitle(u"One-time model connection");
  bubble->set_fixed_width(420);
  bubble->set_corner_radius(14);
  bubble->set_margins(gfx::Insets());
  bubble->SetBackgroundColor(
      Palette(browser, owner->GetNativeTheme()->preferred_color_scheme() ==
                           ui::NativeTheme::PreferredColorScheme::kDark)
          .surface);
  bubble->set_close_on_deactivate(false);
  bubble->SetContentsView(base::WrapUnique(view));
  auto* widget = views::BubbleDialogDelegate::CreateBubbleDeprecated(
      bubble, views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
  widget->Show();
  view->Start();
  return weak;
}
}  // namespace personal
