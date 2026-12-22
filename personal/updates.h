// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_UPDATES_H_
#define PERSONAL_UPDATES_H_

#include "base/callback_list.h"

namespace personal::updates {
// A single process-wide updater serves every Space. Only release packaging
// supplies the signed framework and the public key.
base::CallbackListSubscription Observe(base::RepeatingClosure callback);
bool Available();
bool Ready();
bool Automatic();
void SetAutomatic(bool enabled);
void Check();
void Restart();
}  // namespace personal::updates
#endif
