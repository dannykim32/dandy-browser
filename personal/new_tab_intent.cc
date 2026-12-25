// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/new_tab_intent.h"

#include <memory>

#include "base/supports_user_data.h"
#include "content/public/browser/web_contents.h"

namespace personal {
namespace {
constexpr char kNewLink[] = "dandy.new_link";
}
void MarkNewLink(content::WebContents* page) {
  page->SetUserData(kNewLink, std::make_unique<base::SupportsUserData::Data>());
}
bool TakeNewLink(content::WebContents* page) {
  if (!page->GetUserData(kNewLink))
    return false;
  page->RemoveUserData(kNewLink);
  return true;
}
}  // namespace personal
