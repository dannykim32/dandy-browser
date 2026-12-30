// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_SETTINGS_H_
#define PERSONAL_SITE_PROTECTION_SETTINGS_H_

#include "base/callback_list.h"
#include "base/timer/wall_clock_timer.h"
#include "base/values.h"
#include "content/public/browser/web_ui_message_handler.h"

namespace personal {
// Status and the automatic update choice for Settings → Privacy and resources.
// While the row is on the page, sends the new answer whenever it changes.
class SiteProtectionSettings final : public content::WebUIMessageHandler {
 public:
  SiteProtectionSettings();
  ~SiteProtectionSettings() override;

 private:
  void RegisterMessages() override;
  void OnJavascriptDisallowed() override;
  void Watch(const base::ListValue& args);
  void Unwatch(const base::ListValue& args);
  void SetGoogleChecks(const base::ListValue& args);
  void SetAutomatic(const base::ListValue& args);
  void Stop();
  void Schedule();
  void Send();

  base::CallbackListSubscription changed_;
  base::CallbackListSubscription automatic_changed_;
  // Recalculates after the Mac wakes, unlike an ordinary timer.
  base::WallClockTimer timer_;
};
}  // namespace personal
#endif  // PERSONAL_SITE_PROTECTION_SETTINGS_H_
