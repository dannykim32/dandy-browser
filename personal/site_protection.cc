// SPDX-License-Identifier: MPL-2.0
#include "personal/site_protection.h"

#include <algorithm>
#include <memory>
#include <string>
#include <string_view>

#include "base/strings/string_number_conversions.h"
#include "base/time/time.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "crypto/hash.h"
#include "net/base/net_errors.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"

namespace personal {
namespace {
#include "personal/reported_hosts.inc"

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
<p>The exact hostname appeared on both PhishDestroy and Phishing.Database when this version was built. Lists can be wrong. Report a mistake through Dandy’s GitHub repository without including personal information.</p>
<pre>)HTML";

bool Listed(const GURL& url) {
  if (!url.SchemeIsHTTPOrHTTPS() || url.HostIsIPAddress()) {
    return false;
  }
  std::string_view host = url.host();
  if (host.ends_with('.')) {
    host.remove_suffix(1);
  }
  const auto age = base::Time::Now() - base::Time::FromTimeT(kCollected);
  // Don't keep blocking reassigned hosts from an old release indefinitely.
  if (host != "site-warning.dandy.test" &&
      (age < -base::Days(1) || age >= base::Days(30))) {
    return false;
  }
  auto hash = crypto::hash::Sha256(host);
  auto key = base::HexEncodeLower(base::span(hash).first<16>());
  if (!std::binary_search(std::begin(kHosts), std::end(kHosts), key)) {
    return false;
  }
  // A provider must never be able to block a public suffix or shared root.
  using namespace net::registry_controlled_domains;
  return host == "site-warning.dandy.test" ||
         HostHasRegistryControlledDomain(host, EXCLUDE_UNKNOWN_REGISTRIES,
                                         INCLUDE_PRIVATE_REGISTRIES);
}

class SiteProtection final : public content::NavigationThrottle {
 public:
  explicit SiteProtection(content::NavigationThrottleRegistry& registry)
      : NavigationThrottle(registry) {}
  const char* GetNameForLogging() override { return "DandySiteProtection"; }
  ThrottleCheckResult WillStartRequest() override { return Check(); }
  ThrottleCheckResult WillRedirectRequest() override { return Check(); }

 private:
  ThrottleCheckResult Check() {
    if (!Listed(navigation_handle()->GetURL())) {
      return PROCEED;
    }
    return {
        BLOCK_REQUEST, net::ERR_BLOCKED_BY_CLIENT,
        std::string(kWarning) + kNotices + "</pre></details></main></html>"};
  }
};
}  // namespace

void AddSiteProtection(content::NavigationThrottleRegistry& registry) {
  if (registry.GetNavigationHandle().IsInMainFrame()) {
    registry.AddThrottle(std::make_unique<SiteProtection>(registry));
  }
}
}  // namespace personal
