// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_PAGE_READ_SCOPE_H_
#define PERSONAL_PAGE_READ_SCOPE_H_
#include "content/public/browser/web_contents_observer.h"
namespace personal {
// A read belongs to the currently shown document, not a history-entry ID.
// Once a different primary page is shown, returning through Back/BFCache or a
// same-URL reload cannot revive this scope. This never owns browsing objects.
class PageReadScope final : private content::WebContentsObserver {
 public:
  explicit PageReadScope(content::WebContents* contents);
  ~PageReadScope() override;
  PageReadScope(const PageReadScope&) = delete;
  PageReadScope& operator=(const PageReadScope&) = delete;
  bool unchanged() const;
  bool Matches(content::WebContents* contents) const;

 private:
  void PrimaryPageChanged(content::Page& page) override;
  void WebContentsDestroyed() override;
  bool unchanged_ = true;
};
}  // namespace personal
#endif  // PERSONAL_PAGE_READ_SCOPE_H_
