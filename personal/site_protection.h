// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_H_
#define PERSONAL_SITE_PROTECTION_H_

#include <optional>

#include "base/callback_list.h"
#include "base/time/time.h"
#include "personal/site_protection_list.h"

namespace base {
class Clock;
}
namespace content {
class NavigationThrottleRegistry;
}

// Local phishing checks. Call everything here on the UI thread.
namespace personal {
void AddSiteProtection(content::NavigationThrottleRegistry& registry);

// The list a navigation would use right now. Settings shows this same answer.
protection::Selection SiteProtectionStatus();

// When that answer could next change on its own, if ever. Zero means now.
std::optional<base::TimeDelta> TimeUntilSiteProtectionChange();
// Runs `changed` when a different list is installed.
base::CallbackListSubscription ObserveSiteProtection(
    base::RepeatingClosure changed);

// Offers an already authenticated list. The bundled list stays available, and
// SiteProtectionStatus() decides between them each time.
void InstallSiteProtectionUpdate(protection::Update update);

// Holds main-frame web pages that would otherwise open, because a saved list is
// still being read. Held pages are checked again when the read finishes, or
// after `limit`, so a stuck disk cannot stop browsing. The limit covers the
// whole read. It does not restart for each page or redirect.
void HoldPagesForSavedSiteProtection(base::TimeDelta limit);
void SavedSiteProtectionRead();
bool IsHoldingPageForTesting();

// Null restores the system clock. Pass an empty update to drop the current one.
void SetSiteProtectionForTesting(const base::Clock* clock,
                                 std::optional<protection::Update> update);
int64_t BundledListDateForTesting();
}  // namespace personal
#endif
