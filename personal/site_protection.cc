// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "base/callback_list.h"
#include "base/functional/bind.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/memory/raw_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/escape.h"
#include "base/strings/strcat.h"
#include "base/strings/string_number_conversions.h"
#include "base/time/default_clock.h"
#include "base/time/time.h"
#include "base/timer/elapsed_timer.h"
#include "base/timer/timer.h"
#include "content/public/browser/browser_thread.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "crypto/hash.h"
#include "net/base/net_errors.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"

#if defined(DANDY_SITE_PROTECTION_DEV_UPDATES)
// GN cannot see the matching conditional dependency in BUILD.gn.
#include "personal/site_protection_updater.h"  // nogncheck
#endif

namespace personal {
namespace {
#include "personal/reported_hosts.inc"

using protection::Source;

// A reserved address that shows the warning on demand. It works even when no
// list is usable, so it says nothing about whether real checks are active.
constexpr std::string_view kTestHost = "site-warning.dandy.test";

#if defined(DANDY_SITE_PROTECTION_DEV_UPDATES)
// Provisional. Replace it with a value based on the measurements that
// docs/BETA_15.md asks for before any production use.
constexpr auto kHoldLimit = base::Seconds(2);
#endif

struct State {
  raw_ptr<const base::Clock> clock = base::DefaultClock::GetInstance();
  std::optional<protection::Update> update;
  base::RepeatingClosureList changed;

  // Set while a saved list is being read. `held` has one entry per held page.
  bool holding = false;
  base::OnceClosureList held;
  base::OneShotTimer hold_limit;
  base::ElapsedTimer hold_time;

  std::optional<protection::Stamp> stamp() const {
    return update ? std::optional(update->stamp()) : std::nullopt;
  }
  int64_t now() const { return clock->Now().ToTimeT(); }
};
State& GetState() {
  DCHECK_CURRENTLY_ON(content::BrowserThread::UI);
  static base::NoDestructor<State> state;
  return *state;
}

// No script, remote resources, reflected URL, or link to the reported site.
constexpr char kWarning[] = R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<meta name="referrer" content="no-referrer">
<title>Possible phishing site</title>
<style>
:root{color-scheme:light dark;font:16px/1.55 system-ui}
main{max-width:32rem;margin:14vh auto;padding:1.5rem}
strong{color:light-dark(#176354,#8adebe)}h1{font-size:1.7rem;line-height:1.25}
details{font-size:.85rem;margin-top:2rem}summary{cursor:pointer}pre{white-space:pre-wrap}
</style>
<main><strong>Dandy</strong><h1>Possible phishing site</h1>
<p>Dandy stopped this page before it loaded. This site could be trying to steal your sign-in details.</p>
<p>Go back or close this tab. If you need the service, use a trusted bookmark.</p>
<details><summary>Why was this blocked?</summary>
<p>)HTML";
constexpr char kReportedReason[] =
    "The exact hostname appeared on both PhishDestroy and Phishing.Database "
    "when Dandy’s list was collected. Lists can be wrong. Report a mistake "
    "through Dandy’s GitHub repository without including personal information.";
constexpr char kTestReason[] =
    "This is Dandy’s test address, not a reported site. This warning appears "
    "even if the phishing list is out of date. Check the list under Settings → "
    "Privacy and resources.";

enum class Match { kNone, kReported, kTest };

bool CanBeReported(const GURL& url) {
  return url.SchemeIsHTTPOrHTTPS() && !url.HostIsIPAddress();
}

Match Find(const GURL& url) {
  if (!CanBeReported(url)) {
    return Match::kNone;
  }
  std::string_view host = url.host();
  if (host.ends_with('.')) {
    host.remove_suffix(1);
  }
  const bool is_test = host == kTestHost;
  const Source source =
      is_test ? Source::kBundled : SiteProtectionStatus().source;
  if (source == Source::kNone) {
    return Match::kNone;
  }
  auto hash = crypto::hash::Sha256(host);
  auto key = base::HexEncodeLower(base::span(hash).first<16>());
  if (source == Source::kUpdate
          ? !GetState().update->Contains(key)
          : !std::binary_search(std::begin(kHosts), std::end(kHosts), key)) {
    return Match::kNone;
  }
  if (is_test) {
    return Match::kTest;
  }
  // A provider must never be able to block a public suffix or shared root.
  using namespace net::registry_controlled_domains;
  return HostHasRegistryControlledDomain(host, EXCLUDE_UNKNOWN_REGISTRIES,
                                         INCLUDE_PRIVATE_REGISTRIES)
             ? Match::kReported
             : Match::kNone;
}

std::string WarningPage(Match match) {
  std::string notices = kNotices;  // Escaped by the generator.
  if (match == Match::kReported &&
      SiteProtectionStatus().source == Source::kUpdate) {
    notices = base::EscapeForHTML(GetState().update->notices());
  }
  return base::StrCat(
      {kWarning, match == Match::kTest ? kTestReason : kReportedReason,
       "</p><pre>", notices, "</pre></details></main></html>"});
}

class SiteProtection final : public content::NavigationThrottle {
 public:
  explicit SiteProtection(content::NavigationThrottleRegistry& registry)
      : NavigationThrottle(registry) {}
  ~SiteProtection() override = default;
  const char* GetNameForLogging() override { return "DandySiteProtection"; }
  ThrottleCheckResult WillStartRequest() override { return Check(); }
  ThrottleCheckResult WillRedirectRequest() override { return Check(); }

 private:
  ThrottleCheckResult Check() {
    ThrottleCheckResult result = Answer();
    State& state = GetState();
    if (result.action() != PROCEED || !state.holding ||
        !CanBeReported(navigation_handle()->GetURL())) {
      return result;
    }
    // Nothing has been requested from the site yet. Closing the tab destroys
    // this object and with it the subscription.
    held_ = state.held.Add(
        base::BindOnce(&SiteProtection::Continue, base::Unretained(this)));
    return DEFER;
  }

  void Continue() {
    ThrottleCheckResult result = Answer();
    // Either call may delete this object.
    if (result.action() == PROCEED) {
      Resume();
    } else {
      CancelDeferredNavigation(result);
    }
  }

  ThrottleCheckResult Answer() {
    const Match match = Find(navigation_handle()->GetURL());
    if (match == Match::kNone) {
      return PROCEED;
    }
    return {BLOCK_REQUEST, net::ERR_BLOCKED_BY_CLIENT, WarningPage(match)};
  }

  base::CallbackListSubscription held_;
};
}  // namespace

void AddSiteProtection(content::NavigationThrottleRegistry& registry) {
#if defined(DANDY_SITE_PROTECTION_DEV_UPDATES)
  if (protection::StartDevelopmentUpdatesOnce(
          base::BindRepeating(&InstallSiteProtectionUpdate),
          base::BindOnce(&SavedSiteProtectionRead))) {
    HoldPagesForSavedSiteProtection(kHoldLimit);
  }
#endif
  if (registry.GetNavigationHandle().IsInMainFrame()) {
    registry.AddThrottle(std::make_unique<SiteProtection>(registry));
  }
}

protection::Selection SiteProtectionStatus() {
  const State& state = GetState();
  return protection::Select(kCollected, state.stamp(), state.now());
}

std::optional<base::TimeDelta> TimeUntilSiteProtectionChange() {
  const State& state = GetState();
  const int64_t now = state.now();
  const auto next = protection::NextChange(kCollected, state.stamp(), now);
  return next ? std::optional(base::Seconds(*next - now)) : std::nullopt;
}

base::CallbackListSubscription ObserveSiteProtection(
    base::RepeatingClosure changed) {
  return GetState().changed.Add(std::move(changed));
}

void InstallSiteProtectionUpdate(protection::Update update) {
  State& state = GetState();
  if (protection::Replaces(update.stamp(), state.stamp(), state.now())) {
    state.update = std::move(update);
    state.changed.Notify();
  }
}

void HoldPagesForSavedSiteProtection(base::TimeDelta limit) {
  State& state = GetState();
  state.holding = true;
  state.hold_time = base::ElapsedTimer();
  state.hold_limit.Start(FROM_HERE, limit,
                         base::BindOnce(&SavedSiteProtectionRead));
}

void SavedSiteProtectionRead() {
  State& state = GetState();
  if (!state.holding) {
    return;  // The limit passed first.
  }
  VLOG(1) << "Dandy stopped holding pages after "
          << state.hold_time.Elapsed().InMilliseconds() << " ms, "
          << (state.hold_limit.IsRunning() ? "saved list read" : "limit reached");
  // Clear this first. Continuing a page can start another one.
  state.holding = false;
  state.hold_limit.Stop();
  state.held.Notify();
}

bool IsHoldingPageForTesting() {
  return !GetState().held.empty();
}

void SetSiteProtectionForTesting(const base::Clock* clock,
                                 std::optional<protection::Update> update) {
  State& state = GetState();
  state.clock = clock ? clock : base::DefaultClock::GetInstance();
  state.update = std::move(update);
  state.changed.Notify();
}

int64_t BundledListDateForTesting() {
  return kCollected;
}
}  // namespace personal
