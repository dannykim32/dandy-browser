// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SAVED_PAGES_H_
#define PERSONAL_SAVED_PAGES_H_
#include <string>
class BrowserWindowInterface;
namespace content {
class WebContents;
}
namespace personal {
class OrganizationModel;
enum class SavedPageAction { kReset, kReplace };
// The same owner capability check serves menus, command discovery and actual
// execution. In particular, Replace requires a retainable live current URL.
bool CanRunSavedPageAction(BrowserWindowInterface* browser,
                           const OrganizationModel& model,
                           const std::string& id,
                           SavedPageAction action);

enum class SavedPageOpenMode {
  kRevealExisting,
  // Organization moves may commit only with live contents in their destination.
  kCurrentSpaceOnly,
};
// Only original page intent is durable. All live creation/navigation remains
// with Chromium. Fresh contents use the passed browser's unchanged profile
// and space; an explicitly moved live tab is revealed in its same-profile
// owner.
void CaptureSavedPages(BrowserWindowInterface* browser,
                       OrganizationModel* model);
bool IsFailedSavedPage(content::WebContents* contents,
                       const std::string& saved_url);
bool OpenSavedPage(BrowserWindowInterface* browser,
                   const OrganizationModel& model,
                   const std::string& id,
                   SavedPageOpenMode mode = SavedPageOpenMode::kRevealExisting);
bool ResetSavedPage(BrowserWindowInterface* browser,
                    const OrganizationModel& model,
                    const std::string& id);
bool ReplaceSavedPage(BrowserWindowInterface* browser,
                      OrganizationModel* model,
                      const std::string& id);
}  // namespace personal
#endif
