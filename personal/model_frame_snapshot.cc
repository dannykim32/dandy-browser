// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/model_frame_snapshot.h"

#include "base/functional/bind.h"
#include "base/supports_user_data.h"
#include "base/time/time.h"
#include "content/browser/renderer_host/render_frame_host_impl.h"
#include "content/public/browser/web_contents.h"
#include "mojo/public/cpp/bindings/callback_helpers.h"
#include "personal/model_draft_mode.h"
#include "third_party/blink/public/mojom/frame/frame.mojom.h"
#include "ui/accessibility/ax_mode.h"
#include "ui/accessibility/ax_tree_update.h"

namespace personal {
namespace {
constexpr char kModelTaskTab[] = "personal.model.task_tab";
}
void SetModelTaskTab(content::WebContents* tab, bool enabled) {
  if (enabled) {
    tab->SetUserData(kModelTaskTab,
                     std::make_unique<base::SupportsUserData::Data>());
  } else {
    tab->RemoveUserData(kModelTaskTab);
  }
}
bool IsModelTaskTab(content::WebContents* tab) {
  return tab->GetUserData(kModelTaskTab) != nullptr;
}

void CaptureModelFrame(content::RenderFrameHost& frame,
                       base::OnceCallback<void(ui::AXTreeUpdate)> callback) {
  auto params = blink::mojom::SnapshotAccessibilityTreeParams::New();
  params->ax_mode = ui::AXMode::kWebContents | ui::AXMode::kExtendedProperties |
                    ui::AXMode::kScreenReader;
  if (auto* tab = content::WebContents::FromRenderFrameHost(&frame);
      tab && IsModelTaskTab(tab)) {
    params->ax_mode |= kModelDraftRestrictions;
  }
  params->max_nodes = kModelPageNodeLimit;
  params->timeout = base::Seconds(2);
  static_cast<content::RenderFrameHostImpl&>(frame).RequestAXTreeSnapshot(
      base::BindOnce(
          [](base::OnceCallback<void(ui::AXTreeUpdate)> done,
             ui::AXTreeUpdate& update) {
            std::move(done).Run(std::move(update));
          },
          mojo::WrapCallbackWithDefaultInvokeIfNotRun(std::move(callback),
                                                      ui::AXTreeUpdate())),
      std::move(params));
}
}  // namespace personal
