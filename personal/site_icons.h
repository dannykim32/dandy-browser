// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_ICONS_H_
#define PERSONAL_SITE_ICONS_H_

#include <string>
#include <vector>
#include "base/callback_list.h"
#include "url/gurl.h"

class Profile;
namespace personal {
struct ImportedSiteIcon {
  GURL page;
  std::vector<uint8_t> bytes;
};

// Decoding and writes are serialized per regular profile. Only the second
// entry point can contact a site, and only for an opted-in Space.
void ImportSiteIcons(Profile* profile, std::vector<ImportedSiteIcon> icons);
void RequestMissingSiteIcon(Profile* profile,
                            const std::string& space,
                            const GURL& saved_page);
void CancelSiteIconRequests(Profile* profile, const std::string& space);
base::CallbackListSubscription ObserveSiteIcons(
    Profile* profile,
    base::RepeatingCallback<void(const GURL&)> changed);
}  // namespace personal
#endif
