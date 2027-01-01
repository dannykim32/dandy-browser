// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/space_appearance_settings.h"

#include "base/functional/bind.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "personal/browser_import.h"
#include "personal/identity.h"
#include "personal/space_choices.h"
#include "personal/workspace.h"

namespace personal {
namespace {
template <size_t N>
base::ListValue Choices(const std::array<std::string_view, N>& keys,
                        const std::array<std::u16string_view, N>& labels) {
  base::ListValue list;
  for (size_t i = 0; i < N; ++i) {
    list.Append(base::DictValue().Set("key", keys.at(i)).Set("name", labels.at(i)));
  }
  return list;
}
}  // namespace

void SpaceAppearanceSettings::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "dandyImportBrowserRequiringGesture",
      base::BindRepeating(&SpaceAppearanceSettings::ImportBrowser,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "dandyWatchAppearance",
      base::BindRepeating(&SpaceAppearanceSettings::Watch, base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "dandyChangeAppearance",
      base::BindRepeating(&SpaceAppearanceSettings::Change, base::Unretained(this)));
}

void SpaceAppearanceSettings::OnJavascriptDisallowed() {
  changed_ = {};
  tips_changes_.Reset();
}

BrowserWindowInterface* SpaceAppearanceSettings::Owner() {
  auto* tab = tabs::TabInterface::MaybeGetFromContents(web_ui()->GetWebContents());
  auto* owner = tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!owner || owner->IsDeleteScheduled() ||
      owner->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !owner->GetProfile()->IsRegularProfile() ||
      SpaceIdentity::IsStandalone(owner) || SpaceIdentity::GetId(owner).empty())
    return nullptr;
  return owner;
}

void SpaceAppearanceSettings::Watch(const base::ListValue& args) {
  AllowJavascript();
  auto send = base::BindRepeating(&SpaceAppearanceSettings::Send,
                                  base::Unretained(this));
  changed_ = WorkspaceController::Get().Observe(send);
  if (tips_changes_.IsEmpty()) {
    tips_changes_.Init(g_browser_process->local_state());
    tips_changes_.Add(kShowTipsPref, send);
  }
  Send();
}

void SpaceAppearanceSettings::Send() {
  base::DictValue state;
  if (auto* owner = Owner()) {
    const auto space = WorkspaceController::Get().SpaceForBrowser(owner);
    state.Set("id", space.id);
    state.Set("name", space.DisplayName());
    state.Set("color", space.theme);
    state.Set("icon", space.icon);
    state.Set("smart", space.smart_tab_names);
    state.Set("tips", g_browser_process->local_state()->GetBoolean(kShowTipsPref));
    state.Set("colors", Choices(kThemeKeys, kThemeNames));
    state.Set("icons", Choices(kIconKeys, kIconNames));
  }
  FireWebUIListener("dandy-appearance", state);
}

// Never apply a stale control to another Space after a switch or tab move.
BrowserWindowInterface* SpaceAppearanceSettings::ActiveOwner(
    const base::Value& id) {
  auto* owner = Owner();
  auto* page = web_ui()->GetWebContents();
  if (!owner || !id.is_string() || id.GetString() != SpaceIdentity::GetId(owner) ||
      owner->GetTabStripModel()->GetActiveWebContents() != page ||
      !page->GetPrimaryMainFrame()->HasTransientUserActivation()) {
    return nullptr;
  }
  return owner;
}

void SpaceAppearanceSettings::ImportBrowser(const base::ListValue& args) {
  if (!IsJavascriptAllowed() || args.size() != 1u)
    return;
  if (auto* owner = ActiveOwner(args[0]))
    migration::ShowImport(owner);
}

void SpaceAppearanceSettings::Change(const base::ListValue& args) {
  if (!IsJavascriptAllowed())
    return;
  auto* owner = args.size() == 3u ? ActiveOwner(args[0]) : nullptr;
  auto& workspace = WorkspaceController::Get();
  if (owner && args[1].is_string()) {
    const auto& key = args[1].GetString();
    const auto& value = args[2];
    if (key == "color" && value.is_string())
      workspace.SetTheme(owner, value.GetString());
    else if (key == "icon" && value.is_string())
      workspace.SetIcon(owner, value.GetString());
    else if (key == "smart" && value.is_bool())
      workspace.SetSmartTabNames(owner, value.GetBool());
    else if (key == "tips" && value.is_bool())
      g_browser_process->local_state()->SetBoolean(kShowTipsPref, value.GetBool());
  }
  // Also restore the actual value if validation refused a change.
  Send();
}
}  // namespace personal
