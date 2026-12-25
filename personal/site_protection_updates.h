// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_PROTECTION_UPDATES_H_
#define PERSONAL_SITE_PROTECTION_UPDATES_H_

#include <optional>
#include <string>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/time/time.h"
#include "personal/site_protection_policy.h"
#include "personal/site_protection_updater.h"

// Automatic list updates for the whole installation: the choice people make in
// Settings, the app-update preference, and the one Updater. UI thread only.
// The two preferences here are in Local State, registered by patch 0064.
namespace personal::protection {

struct AutomaticStatus {
  Automatic state = Automatic::kUnavailable;
  std::string host;
  base::Time checked;  // Last successful check. Null if there was none.
  bool tried = false;  // Whether any check finished, successful or not.
};
AutomaticStatus GetAutomaticStatus();

// Records or withdraws agreement to contact the current host. Turning updates
// off stops requests, including one in progress. A list that was already saved
// stays in use until it expires.
void SetAutomatic(bool on);

// Runs `changed` when GetAutomaticStatus() may have a new answer.
base::CallbackListSubscription ObserveAutomatic(base::RepeatingClosure changed);

// Returns true if this call started reading the saved list. `loaded` then runs
// later, after any saved list was installed. Does nothing without a channel.
bool StartUpdatesOnce(base::RepeatingCallback<void(Update)> install,
                      base::OnceClosure loaded);

// Replaces the channel and starts over. Empty removes it. `app_updates_off`
// stands in for Sparkle, which tests never load.
void SetChannelForTesting(std::optional<Updater::Config> config,
                          base::RepeatingCallback<bool()> app_updates_off);
Updater* GetUpdaterForTesting();

}  // namespace personal::protection
#endif  // PERSONAL_SITE_PROTECTION_UPDATES_H_
