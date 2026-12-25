// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_access_settings.h"

#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "personal/identity.h"
#include "personal/model_controls.h"
#include "personal/model_pairing.h"
#include "personal/workspace.h"

namespace personal {
ModelAccessSettings::ModelAccessSettings() = default;
ModelAccessSettings::~ModelAccessSettings() = default;

void ModelAccessSettings::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "personalModelSettings",
      base::BindRepeating(&ModelAccessSettings::GetState,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "personalChangeModelAccess",
      base::BindRepeating(&ModelAccessSettings::Change,
                          base::Unretained(this)));
}

void ModelAccessSettings::OnJavascriptDisallowed() {
  weak_.InvalidateWeakPtrs();
}

BrowserWindowInterface* ModelAccessSettings::Owner() {
  auto* contents = web_ui()->GetWebContents();
  auto* tab = tabs::TabInterface::MaybeGetFromContents(contents);
  auto* owner = tab ? tab->GetBrowserWindowInterface() : nullptr;
  if (!owner || owner->IsDeleteScheduled() ||
      owner->GetType() != BrowserWindowInterface::TYPE_NORMAL ||
      !owner->GetProfile()->IsRegularProfile() ||
      SpaceIdentity::GetId(owner).empty()) {
    return nullptr;
  }
  return owner;
}

void ModelAccessSettings::GetState(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1u);
  AllowJavascript();
  auto* owner = Owner();
  ResolveJavascriptCallback(
      args[0], owner ? ModelPairingSettings(owner) : base::DictValue());
}

void ModelAccessSettings::Change(const base::ListValue& args) {
  CHECK_EQ(args.size(), 5u);
  AllowJavascript();
  auto* owner = Owner();
  auto* contents = web_ui()->GetWebContents();
  const GURL& url = contents->GetLastCommittedURL();
  const auto& host = args[2].GetString();
  if (!owner || owner != WorkspaceController::Get().presented_browser() ||
      owner->GetTabStripModel()->GetActiveWebContents() != contents ||
      (!url.SchemeIs("chrome") || url.host() != "settings") ||
      !contents->GetPrimaryMainFrame()->HasTransientUserActivation() ||
      args[1].GetString() != SpaceIdentity::GetId(owner) ||
      (host != "codex" && host != "claude")) {
    ResolveJavascriptCallback(
        args[0], "Open Model access in the intended space and try again.");
    return;
  }
  if (args[3].GetString() == "manage") {
    ResolveJavascriptCallback(
        args[0], UpdateModelManagement(owner, host, args[4].GetString()));
    return;
  }
  if (args[3].GetString() == "undo") {
    ResolveJavascriptCallback(
        args[0], UndoModelChangeFromSettings(owner, host, args[4].GetString()));
    return;
  }
  if (args[3].GetString() == "update") {
    ResolveJavascriptCallback(
        args[0], UpdateModelPairing(owner, host, args[4].GetString()));
    return;
  }
  if (args[3].GetString() == "revoke") {
    RevokeModelPairing(owner, host);
    ResolveJavascriptCallback(args[0], "");
    return;
  }
  if (args[3].GetString() != "connect" || HasModelPairing(owner, host)) {
    ResolveJavascriptCallback(args[0],
                              "The connection changed. Refresh Settings.");
    return;
  }
  InstallModelPairing(owner, host, args[4].GetString(),
                      base::BindOnce(
                          [](base::WeakPtr<ModelAccessSettings> self,
                             std::string id, std::string error) {
                            if (self) {
                              self->ResolveJavascriptCallback(id, error);
                            }
                          },
                          weak_.GetWeakPtr(), args[0].GetString()));
}
}  // namespace personal
