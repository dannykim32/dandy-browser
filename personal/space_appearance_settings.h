// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SPACE_APPEARANCE_SETTINGS_H_
#define PERSONAL_SPACE_APPEARANCE_SETTINGS_H_

#include "base/callback_list.h"
#include "base/values.h"
#include "components/prefs/pref_change_registrar.h"
#include "content/public/browser/web_ui_message_handler.h"

class BrowserWindowInterface;

namespace personal {
class SpaceAppearanceSettings final : public content::WebUIMessageHandler {
 private:
  void RegisterMessages() override;
  void OnJavascriptDisallowed() override;
  BrowserWindowInterface* Owner();
  BrowserWindowInterface* ActiveOwner(const base::Value& id);
  void ImportBrowser(const base::ListValue& args);
  void Watch(const base::ListValue& args);
  void Change(const base::ListValue& args);
  void Send();

  base::CallbackListSubscription changed_;
  PrefChangeRegistrar tips_changes_;
};
}  // namespace personal
#endif  // PERSONAL_SPACE_APPEARANCE_SETTINGS_H_
