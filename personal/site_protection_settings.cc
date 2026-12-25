// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_settings.h"

#include "base/functional/bind.h"
#include "base/values.h"
#include "content/public/browser/web_ui.h"
#include "personal/site_protection.h"

namespace personal {
SiteProtectionSettings::SiteProtectionSettings() = default;
SiteProtectionSettings::~SiteProtectionSettings() = default;

void SiteProtectionSettings::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "dandySiteProtectionStatus",
      base::BindRepeating(&SiteProtectionSettings::GetStatus,
                          base::Unretained(this)));
}

void SiteProtectionSettings::GetStatus(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1u);
  AllowJavascript();
  const auto status = SiteProtectionStatus();
  base::DictValue result;
  switch (status.health) {
    case protection::Health::kActive:
      result.Set("health", "active");
      break;
    case protection::Health::kOutdated:
      result.Set("health", "outdated");
      break;
    case protection::Health::kUnavailable:
      result.Set("health", "unavailable");
      break;
  }
  if (status.health != protection::Health::kUnavailable) {
    // Milliseconds, for JavaScript's Date.
    result.Set("collected", static_cast<double>(status.collected) * 1000);
  }
  ResolveJavascriptCallback(args[0], result);
}
}  // namespace personal
