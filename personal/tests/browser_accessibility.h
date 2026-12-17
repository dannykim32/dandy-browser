// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_TESTS_BROWSER_ACCESSIBILITY_H_
#define PERSONAL_TESTS_BROWSER_ACCESSIBILITY_H_

#include "base/test/test_future.h"
#include "base/time/time.h"
#include "content/public/browser/web_contents.h"
#include "ui/accessibility/ax_mode.h"
#include "ui/accessibility/ax_tree_update.h"

namespace personal::test {
// Request serialization directly. Unattended macOS test windows may not
// receive the compositor frame that normally publishes accessibility events.
inline ui::AXTreeUpdate SnapshotPage(content::WebContents* contents) {
  base::test::TestFuture<ui::AXTreeUpdate> result;
  contents->RequestAXTreeSnapshot(
      result.GetCallback<ui::AXTreeUpdate&>(), ui::kAXModeComplete, 1000,
      base::Seconds(5), content::WebContents::AXTreeSnapshotPolicy::kAll);
  if (!result.Wait())
    return {};
  return result.Take();
}
}  // namespace personal::test
#endif
