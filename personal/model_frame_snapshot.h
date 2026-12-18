// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_MODEL_FRAME_SNAPSHOT_H_
#define PERSONAL_MODEL_FRAME_SNAPSHOT_H_

#include "base/functional/callback_forward.h"
#include "content/common/content_export.h"

namespace content {
class RenderFrameHost;
class WebContents;
}  // namespace content
namespace ui {
struct AXTreeUpdate;
}

namespace personal {
// Chromium normally defers accessibility modes for hidden tabs. Only a tab
// created by an opted-in chat needs live AX actions while hidden.
CONTENT_EXPORT void SetModelTaskTab(content::WebContents* tab, bool enabled);
CONTENT_EXPORT bool IsModelTaskTab(content::WebContents* tab);

inline constexpr int kModelPageNodeLimit = 12000;
// Preserve this frame's renderer node IDs. WebContents' multi-frame snapshot
// renumbers nodes, making them unsuitable for a subsequent native AX action.
CONTENT_EXPORT void CaptureModelFrame(
    content::RenderFrameHost& frame,
    base::OnceCallback<void(ui::AXTreeUpdate)> callback);
}  // namespace personal
#endif
