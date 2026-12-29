// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_ABOUT_SETTINGS_H_
#define PERSONAL_ABOUT_SETTINGS_H_

#include "base/callback_list.h"
#include "base/values.h"
#include "content/public/browser/web_ui_message_handler.h"

namespace personal {
// Shares the sidebar's process-wide Sparkle session. Opening About only
// observes the session. It must never start a manual check or install.
class AboutSettings final : public content::WebUIMessageHandler {
 private:
  void RegisterMessages() override;
  void OnJavascriptDisallowed() override;
  void Watch(const base::ListValue& args);
  void CheckForUpdates(const base::ListValue& args);
  void SetAutomatic(const base::ListValue& args);
  void Send();

  base::CallbackListSubscription changed_;
};
}  // namespace personal
#endif  // PERSONAL_ABOUT_SETTINGS_H_
