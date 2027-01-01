// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_DRAFT_MODE_H_
#define PERSONAL_MODEL_DRAFT_MODE_H_

#include <cstdint>

#include "ui/accessibility/ax_mode.h"

namespace personal {

// Only on the uint32 mode of a disposable SnapshotAccessibilityTree request.
// Never enable this on a WebContents or request a dump of HTML attributes.
inline constexpr uint32_t kModelDraftRestrictions = 1u << 30;
static_assert(kModelDraftRestrictions > ui::AXMode::kLastModeFlag);

}  // namespace personal
#endif  // PERSONAL_MODEL_DRAFT_MODE_H_
