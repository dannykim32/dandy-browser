// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_UPDATES_H_
#define PERSONAL_UPDATES_H_

#include <string>

#include "base/callback_list.h"

namespace personal::updates {
// A single process-wide updater serves every Space. Only release packaging
// supplies the signed framework and the public key.
// Runs `callback` when Ready() or Automatic() may have changed. The first call
// starts the updater, and Available() is false until then.
base::CallbackListSubscription Observe(base::RepeatingClosure callback);
bool Available();
bool Ready();
std::u16string RestartLabel();
std::u16string InstalledBuild();
bool Automatic();
void SetAutomatic(bool enabled);
// False when Sparkle cannot start another interactive check.
bool Check();
void Restart();
}  // namespace personal::updates
#endif
