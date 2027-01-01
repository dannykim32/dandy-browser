// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection_settings.h"

#include <algorithm>

#include "base/functional/bind.h"
#include "base/location.h"
#include "build/build_config.h"
#include "base/time/time.h"
#include "chrome/browser/browser_process.h"
#include "chrome/browser/profiles/profile.h"
#include "components/prefs/pref_service.h"
#include "components/safe_browsing/core/common/safe_browsing_prefs.h"
#include "content/public/browser/web_ui.h"
#include "personal/google_site_checks.h"
#include "personal/site_protection.h"
#include "personal/site_protection_updates.h"

namespace personal {
namespace {
// Also notices, within an hour, that someone changed the computer's clock.
constexpr auto kLongestWait = base::Hours(1);

const char* Name(protection::Automatic state) {
  switch (state) {
    case protection::Automatic::kUnavailable:
      return "unavailable";
    case protection::Automatic::kOff:
      return "off";
    case protection::Automatic::kPaused:
      return "paused";
    case protection::Automatic::kOn:
      return "on";
  }
}

#if BUILDFLAG(IS_MAC)
bool GoogleChecksRequested() {
  return google_checks::Agreed(
      g_browser_process->local_state()->GetString(google_checks::kPreference));
}
#endif
base::DictValue Status(content::WebUI* ui) {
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
  const auto automatic = protection::GetAutomaticStatus();
  result.Set("automatic", Name(automatic.state));
  result.Set("host", automatic.host);
  result.Set("tried", automatic.tried);
  if (!automatic.checked.is_null()) {
    result.Set("checked",
               automatic.checked.InMillisecondsFSinceUnixEpoch());
  }
#if BUILDFLAG(IS_MAC)
  if (google_checks::Configured()) {
    result.Set("googleOrigin", google_checks::kOrigin);
    result.Set("googleRequested", GoogleChecksRequested());
    result.Set("googleRunning", google_checks::Running());
    result.Set("googleReady", google_checks::lists_loaded.load());
    result.Set("googleFailed", google_checks::request_failed.load() ||
                                   google_checks::lookup_failed.load());
    result.Set("googleProfile", safe_browsing::IsSafeBrowsingEnabled(
                                    *Profile::FromWebUI(ui)->GetPrefs()));
  }
#endif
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
#if BUILDFLAG(IS_MAC)
  web_ui()->RegisterMessageCallback(
      "dandySetGoogleChecks",
      base::BindRepeating(&SiteProtectionSettings::SetGoogleChecks,
                          base::Unretained(this)));
#endif
  web_ui()->RegisterMessageCallback(
      "dandySetAutomaticSiteProtection",
      base::BindRepeating(&SiteProtectionSettings::SetAutomatic,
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
  automatic_changed_ = protection::ObserveAutomatic(base::BindRepeating(
      &SiteProtectionSettings::Send, base::Unretained(this)));
  Schedule();
  ResolveJavascriptCallback(args[0], Status(web_ui()));
}

void SiteProtectionSettings::Unwatch(const base::ListValue& args) {
  Stop();
}

void SiteProtectionSettings::SetAutomatic(const base::ListValue& args) {
  CHECK_EQ(args.size(), 1u);
  protection::SetAutomatic(args[0].GetBool());
}

#if BUILDFLAG(IS_MAC)
void SiteProtectionSettings::SetGoogleChecks(const base::ListValue& args) {
  if (!IsJavascriptAllowed() || !google_checks::Configured() ||
      args.size() != 1 || !args[0].is_bool()) {
    return;
  }
  const bool on = args[0].GetBool();
  if (!on && google_checks::Running()) {
    google_checks::session = google_checks::Session::kWithdrawn;
  }
  g_browser_process->local_state()->SetString(
      google_checks::kPreference, on ? google_checks::kOrigin : "");
  Send();
}
#endif
void SiteProtectionSettings::Stop() {
  changed_ = {};
  automatic_changed_ = {};
  timer_.Stop();
}

void SiteProtectionSettings::Schedule() {
  const auto change = TimeUntilSiteProtectionChange();
  // Only poll while this Settings page is visible and a relay is pinned.
  base::TimeDelta refresh = kLongestWait;
#if BUILDFLAG(IS_MAC)
  if (google_checks::Configured()) {
    refresh = base::Seconds(5);
  }
#endif
  timer_.Start(FROM_HERE,
               base::Time::Now() +
                   std::min(change.value_or(refresh), refresh),
               this, &SiteProtectionSettings::Send);
}

void SiteProtectionSettings::Send() {
  Schedule();
  FireWebUIListener("dandy-site-protection-changed", Status(web_ui()));
}
}  // namespace personal
