// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_QUERY_GRANT_H_
#define PERSONAL_MODEL_QUERY_GRANT_H_

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/files/file_path.h"
#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "personal/browser_snapshot.h"
#include "personal/model_page_tools.h"

class BrowserWindowInterface;
namespace content {
class WebContents;
}

namespace personal {
class PageReadScope;

// A client label is display text, never proof of application identity.
bool IsValidModelClientName(std::string_view name);

// Capabilities selected for one client in the owning browser's consent panel.
struct ModelQueryAccess {
  bool space_metadata = false;
  bool bookmarks = false;
  bool selected_page = false;
  bool interact_site = false;
  bool switch_tabs = false;
};

class ModelQueryGrant {
 public:
  static std::unique_ptr<ModelQueryGrant> Create(
      BrowserWindowInterface* browser,
      std::string client_name,
      ModelQueryAccess access,
      std::string* error,
      content::WebContents* task_tab = nullptr);
  ModelQueryGrant(const ModelQueryGrant&) = delete;
  ModelQueryGrant& operator=(const ModelQueryGrant&) = delete;
  ~ModelQueryGrant();

  const std::string& client_name() const { return client_name_; }
  bool active() const { return active_; }
  void Revoke();
  void SetPairingGuard(base::RepeatingCallback<bool()> guard);

  bool ReadSpace(BrowserWindowInterface* browser,
                 BrowserSpaceSnapshot* result,
                 std::string* error) const;
  std::optional<base::ListValue> ListTabs(BrowserWindowInterface* browser,
                                          std::string* error);
  bool ActivateTab(BrowserWindowInterface* browser,
                   const std::string& ref,
                   std::string* error);
  bool SearchBookmarks(BrowserWindowInterface* browser,
                       std::u16string_view query,
                       size_t max_count,
                       std::vector<SnapshotBookmark>* result,
                       std::string* error) const;
  void ReadSelectedPage(BrowserWindowInterface* browser,
                        PageTextCallback callback);
  using PageToolReply =
      base::OnceCallback<void(std::optional<base::DictValue>, std::string)>;
  void RunPageTool(BrowserWindowInterface* browser,
                   std::string method,
                   base::DictValue args,
                   PageToolReply callback);
  bool CanReadSelectedPage(BrowserWindowInterface* browser) const;

 private:
  ModelQueryGrant(std::string client_name,
                  ModelQueryAccess access,
                  base::FilePath profile_path,
                  std::string space_id,
                  std::string page_tab_id,
                  std::string page_url,
                  content::WebContents* selected_contents,
                  bool uses_task_tab);
  content::WebContents* PageTarget(BrowserWindowInterface* browser) const;
  bool AllowsPageTools(BrowserWindowInterface* browser) const;
  bool Allows(BrowserWindowInterface* browser) const;

  const std::string client_name_;
  const ModelQueryAccess access_;
  const base::FilePath profile_path_;
  const std::string space_id_;
  const std::string page_tab_id_;
  const std::string page_url_;
  // An expired task target must never fall back to the user's active tab.
  const std::optional<base::WeakPtr<content::WebContents>> task_tab_;
  std::unique_ptr<PageReadScope> page_scope_;
  std::map<std::string, base::WeakPtr<content::WebContents>> tab_refs_;
  base::RepeatingCallback<bool()> pairing_guard_;
  bool active_ = true;
  std::unique_ptr<ModelPageTools> page_tools_;
  base::WeakPtrFactory<ModelQueryGrant> weak_factory_{this};
};

}  // namespace personal
#endif  // PERSONAL_MODEL_QUERY_GRANT_H_
