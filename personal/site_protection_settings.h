// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_SETTINGS_H_
#define PERSONAL_SITE_PROTECTION_SETTINGS_H_

#include "content/public/browser/web_ui_message_handler.h"

namespace personal {
// Read-only status for Settings → Privacy and resources.
class SiteProtectionSettings final : public content::WebUIMessageHandler {
 public:
  SiteProtectionSettings();
  ~SiteProtectionSettings() override;

 private:
  void RegisterMessages() override;
  void GetStatus(const base::ListValue& args);
};
}  // namespace personal
#endif  // PERSONAL_SITE_PROTECTION_SETTINGS_H_
