// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/page_read_scope.h"
namespace personal {
PageReadScope::PageReadScope(content::WebContents* contents)
    : content::WebContentsObserver(contents) {}
PageReadScope::~PageReadScope() = default;
bool PageReadScope::unchanged() const {
  return unchanged_ && web_contents();
}
bool PageReadScope::Matches(content::WebContents* contents) const {
  return contents && contents == web_contents() && unchanged();
}
void PageReadScope::PrimaryPageChanged(content::Page& page) {
  unchanged_ = false;
}
void PageReadScope::WebContentsDestroyed() {
  unchanged_ = false;
  Observe(nullptr);
}
}  // namespace personal
