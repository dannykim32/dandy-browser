// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_query_grant.h"

#include <algorithm>
#include <utility>

#include "base/functional/bind.h"
#include "base/strings/string_util.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/weak_document_ptr.h"
#include "content/public/browser/web_contents.h"
#include "personal/identity.h"
#include "personal/model_citation.h"
#include "personal/model_frame_snapshot.h"
#include "personal/page_read_scope.h"
#include "personal/workspace.h"
#include "ui/accessibility/ax_tree_update.h"

namespace personal {
namespace {
bool Deny(std::string* error) {
  if (error) {
    *error = "This model client has no access to that space or query.";
  }
  return false;
}

bool IsRegularSpaceBrowser(BrowserWindowInterface* browser) {
  return browser && browser->GetType() == BrowserWindowInterface::TYPE_NORMAL &&
         browser->GetProfile() && browser->GetProfile()->IsRegularProfile() &&
         !SpaceIdentity::GetId(browser).empty();
}

void FinishPageQuery(base::WeakPtr<ModelQueryGrant> grant,
                     base::WeakPtr<BrowserWindowInterface> browser,
                     std::string expected_tab_id,
                     std::string expected_url,
                     PageTextCallback callback,
                     PageTextResult result) {
  if (!grant || !browser || !grant->CanReadSelectedPage(browser.get()) ||
      (result.page && (result.page->tab_id != expected_tab_id ||
                       result.page->url != expected_url))) {
    std::move(callback).Run(
        {std::nullopt, "Model access was revoked or changed."});
    return;
  }
  std::move(callback).Run(std::move(result));
}
}  // namespace

bool IsValidModelClientName(std::string_view name) {
  return !base::TrimWhitespaceASCII(name, base::TRIM_ALL).empty() &&
         name.size() <= 64 && base::IsStringUTF8(name) &&
         !std::ranges::any_of(
             name, [](unsigned char c) { return c < 32 || c == 127; });
}

std::unique_ptr<ModelQueryGrant> ModelQueryGrant::Create(
    BrowserWindowInterface* browser,
    std::string client_name,
    ModelQueryAccess access,
    std::string* error,
    content::WebContents* task_tab) {
  if (!IsRegularSpaceBrowser(browser) || !IsValidModelClientName(client_name) ||
      !(access.space_metadata || access.bookmarks || access.selected_page ||
        access.interact_site || access.switch_tabs)) {
    Deny(error);
    return nullptr;
  }
  std::string page_tab_id;
  std::string page_url;
  content::WebContents* selected_contents = nullptr;
  if (access.selected_page || access.interact_site) {
    auto* strip = browser->GetTabStripModel();
    if (!strip || (task_tab && strip->GetIndexOfWebContents(task_tab) ==
                                   TabStripModel::kNoTab)) {
      Deny(error);
      return nullptr;
    }
    auto* contents = task_tab ? task_tab : strip->GetActiveWebContents();
    auto* entry =
        contents ? contents->GetController().GetLastCommittedEntry() : nullptr;
    if (!entry || !contents->GetLastCommittedURL().SchemeIsHTTPOrHTTPS() ||
        (page_tab_id = TabIdentity::ExistingId(contents)).empty()) {
      Deny(error);
      return nullptr;
    }
    page_url = contents->GetLastCommittedURL().spec();
    selected_contents = contents;
  }
  if (error) {
    error->clear();
  }
  return std::unique_ptr<ModelQueryGrant>(new ModelQueryGrant(
      std::move(client_name), access, browser->GetProfile()->GetPath(),
      SpaceIdentity::GetId(browser), std::move(page_tab_id),
      std::move(page_url), selected_contents, task_tab != nullptr));
}

ModelQueryGrant::ModelQueryGrant(std::string client_name,
                                 ModelQueryAccess access,
                                 base::FilePath profile_path,
                                 std::string space_id,
                                 std::string page_tab_id,
                                 std::string page_url,
                                 content::WebContents* selected_contents,
                                 bool uses_task_tab)
    : client_name_(std::move(client_name)),
      access_(access),
      profile_path_(std::move(profile_path)),
      space_id_(std::move(space_id)),
      page_tab_id_(std::move(page_tab_id)),
      page_url_(std::move(page_url)),
      task_tab_(uses_task_tab
                    ? std::make_optional(selected_contents->GetWeakPtr())
                    : std::nullopt),
      page_scope_(selected_contents
                      ? std::make_unique<PageReadScope>(selected_contents)
                      : nullptr),
      page_tools_(selected_contents
                      ? std::make_unique<ModelPageTools>(selected_contents,
                                                         access.interact_site,
                                                         uses_task_tab)
                      : nullptr) {}

ModelQueryGrant::~ModelQueryGrant() = default;

void ModelQueryGrant::Revoke() {
  active_ = false;
  tab_refs_.clear();
  page_scope_.reset();
  page_tools_.reset();
}

void ModelQueryGrant::SetPairingGuard(base::RepeatingCallback<bool()> guard) {
  pairing_guard_ = std::move(guard);
}

bool ModelQueryGrant::Allows(BrowserWindowInterface* browser) const {
  return active_ && (!pairing_guard_ || pairing_guard_.Run()) &&
         IsRegularSpaceBrowser(browser) &&
         browser->GetProfile()->GetPath() == profile_path_ &&
         SpaceIdentity::GetId(browser) == space_id_;
}

content::WebContents* ModelQueryGrant::PageTarget(
    BrowserWindowInterface* browser) const {
  auto* strip = browser->GetTabStripModel();
  if (!task_tab_) {
    return strip->GetActiveWebContents();
  }
  auto* tab = task_tab_->get();
  return tab && strip->GetIndexOfWebContents(tab) != TabStripModel::kNoTab
             ? tab
             : nullptr;
}

bool ModelQueryGrant::CanReadSelectedPage(
    BrowserWindowInterface* browser) const {
  if (!Allows(browser) || !access_.selected_page || !page_scope_) {
    return false;
  }
  auto* contents = PageTarget(browser);
  return page_scope_->Matches(contents) &&
         TabIdentity::ExistingId(contents) == page_tab_id_ &&
         contents->GetLastCommittedURL().spec() == page_url_;
}

bool ModelQueryGrant::AllowsPageTools(BrowserWindowInterface* browser) const {
  return page_tools_ && Allows(browser) && !browser->IsDeleteScheduled() &&
         (access_.interact_site || CanReadSelectedPage(browser)) &&
         page_tools_->CanInspect(PageTarget(browser));
}

void ModelQueryGrant::RunPageTool(BrowserWindowInterface* browser,
                                  std::string method,
                                  base::DictValue args,
                                  PageToolReply callback) {
  if (!AllowsPageTools(browser) ||
      (method == "activate_control" && !access_.interact_site) ||
      ((method == "fill_field" || method == "page_preview" ||
        method == "open_page") &&
       (!task_tab_ || !access_.interact_site))) {
    std::move(callback).Run(
        std::nullopt,
        "Page access expired or the requested capability was not approved.");
    return;
  }
  // The browser already owns the committed URL. No renderer snapshot or
  // extra network request is needed after the live page grant check.
  if (method == "get_page_address") {
    if (!args.empty()) {
      std::move(callback).Run(std::nullopt, "Page address takes no arguments.");
      return;
    }
    const auto address =
        CitationAddress(PageTarget(browser)->GetLastCommittedURL());
    base::DictValue result;
    if (address)
      result.Set("url", *address);
    else
      result.Set("withheld", true);
    std::move(callback).Run(std::move(result), std::string());
    return;
  }
  auto* frame = PageTarget(browser)->GetPrimaryMainFrame();
  CaptureModelFrame(
      *frame,
      base::BindOnce(
          [](base::WeakPtr<ModelQueryGrant> grant,
             base::WeakPtr<BrowserWindowInterface> browser,
             content::WeakDocumentPtr document, uint64_t generation,
             std::string method, base::DictValue args, PageToolReply callback,
             ui::AXTreeUpdate snapshot) {
            // A navigation can start after the request passed the pairing
            // check but before the renderer returned its snapshot.
            if (grant && browser && grant->task_tab_ &&
                method == "read_section" && !args.contains("ref") &&
                grant->Allows(browser.get())) {
              auto* task = grant->PageTarget(browser.get());
              if (task && task->GetController().GetPendingEntry()) {
                std::move(callback).Run(std::nullopt,
                                        "Assistant tab is navigating.");
                return;
              }
            }
            if (!grant || !browser || !grant->AllowsPageTools(browser.get())) {
              std::move(callback).Run(std::nullopt, "Page access expired.");
              return;
            }
            auto* tab = grant->PageTarget(browser.get());
            if (generation != grant->page_tools_->navigation_generation() ||
                document.AsRenderFrameHostIfValid() !=
                    tab->GetPrimaryMainFrame()) {
              std::move(callback).Run(std::nullopt,
                                      "Page changed during inspection.");
              return;
            }
            std::string error;
            auto data =
                grant->page_tools_->Run(tab, method, args, snapshot, error);
            std::move(callback).Run(std::move(data), std::move(error));
          },
          weak_factory_.GetWeakPtr(), browser->GetWeakPtr(),
          frame->GetWeakDocumentPtr(), page_tools_->navigation_generation(),
          std::move(method), std::move(args), std::move(callback)));
}

bool ModelQueryGrant::ReadSpace(BrowserWindowInterface* browser,
                                BrowserSpaceSnapshot* result,
                                std::string* error) const {
  if (!access_.space_metadata || !Allows(browser)) {
    return Deny(error);
  }
  return CaptureBrowserSpaceSnapshot(browser, result, error);
}

std::optional<base::ListValue> ModelQueryGrant::ListTabs(
    BrowserWindowInterface* browser,
    std::string* error) {
  tab_refs_.clear();
  BrowserSpaceSnapshot snapshot;
  if (!Allows(browser) || (!access_.space_metadata && !access_.switch_tabs)) {
    Deny(error);
    return std::nullopt;
  }
  if (!CaptureBrowserSpaceSnapshot(browser, &snapshot, error)) {
    return std::nullopt;
  }
  auto* strip = browser->GetTabStripModel();
  std::map<std::string, base::WeakPtr<content::WebContents>> live;
  if (access_.switch_tabs) {
    for (int i = 0; i < strip->count(); ++i) {
      auto* tab = strip->GetWebContentsAt(i);
      live.emplace(TabIdentity::ExistingId(tab), tab->GetWeakPtr());
    }
  }
  base::ListValue result;
  for (const auto& t : snapshot.tabs) {
    if (!access_.space_metadata && !t.open) {
      continue;
    }
    auto row = base::DictValue()
                   .Set("id", t.id)
                   .Set("title", t.title)
                   .Set("url", t.url)
                   .Set("active", t.active)
                   .Set("open", t.open);
    if (access_.space_metadata) {
      row.Set("folder_id", t.folder_id);
      row.Set("favorite", t.favorite);
      row.Set("saved", t.saved);
    }
    auto tab = live.find(t.id);
    if (tab != live.end() && t.open) {
      auto ref = base::Uuid::GenerateRandomV4().AsLowercaseString();
      tab_refs_.emplace(ref, tab->second);
      row.Set("ref", ref);
    }
    result.Append(std::move(row));
  }
  return result;
}

bool ModelQueryGrant::ActivateTab(BrowserWindowInterface* browser,
                                  const std::string& ref,
                                  std::string* error) {
  if (!Allows(browser) || !access_.switch_tabs ||
      !CanChangeTabLayout(browser)) {
    return Deny(error);
  }
  const auto seen = tab_refs_.find(ref);
  auto* strip = browser->GetTabStripModel();
  if (seen != tab_refs_.end() && seen->second) {
    int index = strip->GetIndexOfWebContents(seen->second.get());
    if (index != TabStripModel::kNoTab) {
      strip->ActivateTabAt(index);
      return true;
    }
  }
  *error = "Tab reference expired. List the open tabs again.";
  return false;
}

bool ModelQueryGrant::SearchBookmarks(BrowserWindowInterface* browser,
                                      std::u16string_view query,
                                      size_t max_count,
                                      std::vector<SnapshotBookmark>* result,
                                      std::string* error) const {
  if (!access_.bookmarks || !Allows(browser)) {
    return Deny(error);
  }
  return SearchBrowserBookmarks(browser, query, max_count, result, error);
}

void ModelQueryGrant::ReadSelectedPage(BrowserWindowInterface* browser,
                                       PageTextCallback callback) {
  if (!CanReadSelectedPage(browser)) {
    std::move(callback).Run(
        {std::nullopt, "This model client cannot read the selected page."});
    return;
  }
  CaptureActivePageText(
      browser, base::BindOnce(&FinishPageQuery, weak_factory_.GetWeakPtr(),
                              browser->GetWeakPtr(), page_tab_id_, page_url_,
                              std::move(callback)));
}

}  // namespace personal
