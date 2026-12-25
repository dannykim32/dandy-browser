// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_settings.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/location.h"
#include "base/time/time.h"
#include "content/public/browser/web_ui.h"
#include "personal/site_protection.h"

namespace personal {
namespace {
// Also notices, within an hour, that someone changed the computer's clock.
constexpr auto kLongestWait = base::Hours(1);

base::DictValue Status() {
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
  return result;
}
}  // namespace

SiteProtectionSettings::SiteProtectionSettings() = default;
SiteProtectionSettings::~SiteProtectionSettings() = default;

void SiteProtectionSettings::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "dandyWatchSiteProtection",
      base::BindRepeating(&SiteProtectionSettings::Watch,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "dandyUnwatchSiteProtection",
      base::BindRepeating(&SiteProtectionSettings::Unwatch,
                          base::Unretained(this)));
}

void SiteProtectionSettings::OnJavascriptDisallowed() {
  Stop();
}

void SiteProtectionSettings::Watch(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1u);
  AllowJavascript();
  changed_ = ObserveSiteProtection(base::BindRepeating(
      &SiteProtectionSettings::Send, base::Unretained(this)));
  Schedule();
  ResolveJavascriptCallback(args[0], Status());
}

void SiteProtectionSettings::Unwatch(const base::ListValue& args) {
  Stop();
}

void SiteProtectionSettings::Stop() {
  changed_ = {};
  timer_.Stop();
}

void SiteProtectionSettings::Schedule() {
  const auto change = TimeUntilSiteProtectionChange();
  timer_.Start(FROM_HERE,
               base::Time::Now() +
                   std::min(change.value_or(kLongestWait), kLongestWait),
               this, &SiteProtectionSettings::Send);
}

void SiteProtectionSettings::Send() {
  Schedule();
  FireWebUIListener("dandy-site-protection-changed", Status());
}
}  // namespace personal
