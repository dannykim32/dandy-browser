// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_H_
#define PERSONAL_SITE_PROTECTION_H_

namespace content {
class NavigationThrottleRegistry;
}

namespace personal {
void AddSiteProtection(content::NavigationThrottleRegistry& registry);
}
#endif
