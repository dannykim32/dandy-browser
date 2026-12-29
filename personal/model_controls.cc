// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_controls.h"

#include <utility>

#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/prefs/scoped_user_pref_update.h"
#include "content/public/browser/page_navigator.h"
#include "content/public/browser/web_contents.h"
#include "personal/github_folder.h"
#include "personal/identity.h"
#include "personal/workspace.h"

namespace personal {
namespace {
base::DictValue Error(std::string error) {
  return base::DictValue().Set("ok", false).Set("error", std::move(error));
}
base::DictValue Success(base::DictValue data) {
  return base::DictValue().Set("ok", true).Set("data", std::move(data));
}
std::string Field(const base::DictValue& dict, std::string_view key) {
  const auto* v = dict.FindString(key);
  return v ? *v : "";
}
const base::DictValue* Grant(BrowserWindowInterface* browser,
                             const std::string& host) {
  if (!browser || browser->IsDeleteScheduled() ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !browser->GetProfile()->IsRegularProfile() ||
      (host != "codex" && host != "claude")) {
    return nullptr;
  }
  auto id = SpaceIdentity::GetId(browser);
  auto* grant = browser->GetProfile()
                    ->GetPrefs()
                    ->GetDict(kModelClientsPref)
                    .FindDict(host);
  if (!grant || id.empty() || Field(*grant, "space") != id ||
      grant->FindDouble("expires").value_or(0) <=
          base::Time::Now().InSecondsFSinceUnixEpoch()) {
    return nullptr;
  }
  return grant;
}
// This is deliberately not a proxy to PrefService. Only non-sensitive enum
// values and switches belong in the assistant's response or change journal.
base::DictValue Read(BrowserWindowInterface* browser) {
  auto space = WorkspaceController::Get().SpaceForBrowser(browser);
  auto values =
      base::DictValue()
          .Set("space_color", space.theme.empty() ? "original" : space.theme)
          .Set("space_icon", space.icon.empty() ? "automatic" : space.icon)
          .Set("smart_tab_names", space.smart_tab_names ? "on" : "off");
  auto* prefs = browser->GetProfile()->GetPrefs();
  if (prefs->FindPreference("search.suggest_enabled")) {
    values.Set("search_suggestions",
               prefs->GetBoolean("search.suggest_enabled") ? "on" : "off");
  }
  auto* folder = GitHubFolder::ForProfile(browser->GetProfile());
  if (folder && folder->Enabled(space.id)) {
    auto sort = folder->SortFor(space.id);
    values.Set("pr_sort", sort == GitHubSort::kNewest ? "newest"
                          : sort == GitHubSort::kLongestReview
                              ? "longest_review"
                              : "updated");
    values.Set("pr_grouping",
               folder->GroupByRepository(space.id) ? "on" : "off");
  }
  return values;
}
bool Apply(BrowserWindowInterface* browser,
           const std::string& key,
           const std::string& value) {
  auto& ws = WorkspaceController::Get();
  if (key == "space_color" &&
      (value == "original" || value == "lavender" || value == "mint" ||
       value == "sky" || value == "rose" || value == "sand")) {
    ws.SetTheme(browser, value == "original" ? "" : value);
  } else if (key == "space_icon" &&
             (value == "automatic" || value == "work" || value == "globe" ||
              value == "home" || value == "code" || value == "book")) {
    ws.SetIcon(browser, value == "automatic" ? "" : value);
  } else if (key == "smart_tab_names" && (value == "on" || value == "off")) {
    ws.SetSmartTabNames(browser, value == "on");
  } else {
    auto id = SpaceIdentity::GetId(browser);
    auto* folder = GitHubFolder::ForProfile(browser->GetProfile());
    if (!folder || !folder->Enabled(id)) {
      return false;
    }
    if (key == "pr_sort" && (value == "updated" || value == "newest" ||
                             value == "longest_review")) {
      folder->SetSort(id, value == "updated"  ? GitHubSort::kUpdated
                          : value == "newest" ? GitHubSort::kNewest
                                              : GitHubSort::kLongestReview);
    } else if (key == "pr_grouping" && (value == "on" || value == "off")) {
      if (folder->GroupByRepository(id) != (value == "on")) {
        folder->ToggleGrouping(id);
      }
    } else {
      return false;
    }
  }
  return Field(Read(browser), key) == value;
}
base::DictValue Change(BrowserWindowInterface* browser,
                       const std::string& host,
                       const base::DictValue& grant,
                       const base::DictValue& args,
                       bool undo) {
  std::string key, before, after;
  if (undo) {
    const auto* history = grant.FindList("changes");
    if (args.size() != 1 || !history || history->empty() ||
        !history->back().is_dict()) {
      return Error("No change available.");
    }
    const auto& last = history->back().GetDict();
    if (Field(args, "change_id").empty() ||
        Field(args, "change_id") != Field(last, "change_id")) {
      return Error("Only the latest change by this assistant can be undone.");
    }
    key = Field(last, "key");
    before = Field(last, "value");
    after = Field(last, "previous");
  } else if (args.size() == 3) {
    key = Field(args, "key");
    before = Field(args, "expected");
    after = Field(args, "value");
  }
  if (key.empty() || before.empty() || after.empty() ||
      key == "search_suggestions") {
    return Error(
        "Use an editable Space setting with expected and value. Privacy "
        "changes require Settings.");
  }
  if (Field(Read(browser), key) != before) {
    return Error(
        "Setting changed or unavailable. Call get_settings before editing.");
  }
  if (before == after) {
    return Success(
        base::DictValue().Set("changed", false).Set("value", before));
  }
  const auto space = Field(grant, "space");
  if (!Apply(browser, key, after)) {
    return Error("Unsupported setting or value.");
  }
  auto* current = Grant(browser, host);
  if (!current || Field(*current, "space") != space) {
    return Error("Connection changed. Check Settings.");
  }
  ScopedDictPrefUpdate records(browser->GetProfile()->GetPrefs(),
                               kModelClientsPref);
  auto* history = records->FindDict(host)->EnsureList("changes");
  auto result = base::DictValue()
                    .Set("changed", true)
                    .Set("key", key)
                    .Set("value", after)
                    .Set("previous", before);
  if (undo) {
    history->erase(history->end() - 1);
    result.Set("undone", true);
  } else {
    result.Set("change_id", base::Uuid::GenerateRandomV4().AsLowercaseString());
    result.Set("at", base::Time::Now().InSecondsFSinceUnixEpoch());
    history->Append(result.Clone());
    if (history->size() > 10) {
      history->erase(history->begin());
    }
  }
  return Success(std::move(result));
}
base::DictValue OpenSettings(BrowserWindowInterface* browser,
                             const base::DictValue& args) {
  const auto name = Field(args, "action");
  const char* path = name == "open_settings"      ? ""
                     : name == "open_performance" ? "performance"
                     : name == "open_search"      ? "search"
                     : name == "open_privacy"     ? "privacy"
                     : name == "open_resources"   ? "efficiency"
                     : name == "open_appearance"  ? "appearance"
                     : name == "open_about"       ? "help"
                                                  : nullptr;
  if (!path || args.size() != 1) {
    return Error("Choose a listed Settings action.");
  }
  GURL url(std::string("chrome://settings/") + path);
  auto* tabs = browser->GetTabStripModel();
  for (int i = 0; i < tabs->count(); ++i) {
    if (tabs->GetWebContentsAt(i)->GetVisibleURL() == url) {
      return Success(base::DictValue().Set("already_open", true));
    }
  }
  content::OpenURLParams params(url, content::Referrer(),
                                WindowOpenDisposition::kNewBackgroundTab,
                                ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
  if (!browser->OpenURL(params, {})) {
    return Error("Unable to open Settings.");
  }
  return Success(base::DictValue().Set("opened_in_background", true));
}
}  // namespace

std::optional<base::DictValue> HandleModelControl(
    BrowserWindowInterface* browser,
    const std::string& host,
    const std::string& method,
    const base::DictValue& args) {
  if (method != "get_settings" && method != "update_settings" &&
      method != "undo_change" && method != "run_action") {
    return std::nullopt;
  }
  const auto* grant = Grant(browser, host);
  const auto level = grant ? Field(*grant, "management") : "";
  if (!grant || (level != "read" && level != "manage")) {
    return Error(
        "In Settings > Model access, allow this assistant to read settings in "
        "the paired Space.");
  }
  if (method == "get_settings") {
    if (!args.empty()) {
      return Error("get_settings takes no arguments.");
    }
    auto data =
        base::DictValue().Set("settings", Read(browser)).Set("access", level);
    if (const auto* list = grant->FindList("changes"); list && !list->empty()) {
      data.Set("last_change", list->back().Clone());
    }
    return Success(std::move(data));
  }
  if (level != "manage") {
    return Error(
        "Only read access is enabled. Space edits and actions require Manage "
        "in Model access.");
  }
  if (method == "run_action") {
    return OpenSettings(browser, args);
  }
  return Change(browser, host, *grant, args, method == "undo_change");
}
std::string UndoModelChangeFromSettings(BrowserWindowInterface* browser,
                                        const std::string& host,
                                        const std::string& id) {
  const auto* grant = Grant(browser, host);
  if (!grant) {
    return "Open the connected Space to undo a change.";
  }
  auto result = Change(browser, host, *grant,
                       base::DictValue().Set("change_id", id), true);
  return Field(result, "error");
}
}  // namespace personal
