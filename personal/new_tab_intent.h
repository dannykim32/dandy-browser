// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_NEW_TAB_INTENT_H_
#define PERSONAL_NEW_TAB_INTENT_H_
#include "content/common/content_export.h"
namespace content {
class WebContents;
}
namespace personal {
// AddNewContents does not receive the form or opener metadata. Carry a
// one-use marker on the new, still-unattached page. No URL or profile data.
CONTENT_EXPORT void MarkNewLink(content::WebContents* page);
CONTENT_EXPORT bool TakeNewLink(content::WebContents* page);
}  // namespace personal
#endif
