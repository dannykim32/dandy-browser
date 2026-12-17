// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_BRIDGE_H_
#define PERSONAL_MODEL_BRIDGE_H_
#include "base/memory/weak_ptr.h"
class BrowserWindowInterface;
namespace views {
class View;
}
namespace personal {
// Closing this advanced one-time consent panel disconnects its client.
base::WeakPtr<views::View> ShowOneTimeModelBridge(
    BrowserWindowInterface* browser);
}  // namespace personal
#endif  // PERSONAL_MODEL_BRIDGE_H_
