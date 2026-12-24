// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SMART_TAB_NAMES_H_
#define PERSONAL_SMART_TAB_NAMES_H_

#include <string>

#include "base/functional/callback.h"
#include "base/memory/weak_ptr.h"
#include "base/timer/timer.h"
#include "content/public/browser/web_contents_observer.h"

namespace personal {

// Owned by one sidebar. Only the active page is sampled. Labels belong to
// documents, never to bookmarks, session records, or the site's actual title.
class SmartTabNames final : public content::WebContentsObserver {
 public:
  explicit SmartTabNames(base::RepeatingClosure changed);
  ~SmartTabNames() override;
  void Track(content::WebContents* active);
  // Retain a reversible override only for the current document and URL.
  bool UsingOriginal(content::WebContents* contents) const;
  void SetUseOriginal(content::WebContents* contents, bool original);
  std::u16string LabelFor(content::WebContents* contents) const;

 private:
  void DidFinishNavigation(content::NavigationHandle* navigation) override;
  void DocumentOnLoadCompletedInPrimaryMainFrame() override;
  void TitleWasSet(content::NavigationEntry* entry) override;
  void WebContentsDestroyed() override;
  void Schedule();
  void Sample();

  base::RepeatingClosure changed_;
  base::OneShotTimer timer_;
  base::WeakPtrFactory<SmartTabNames> weak_factory_{this};
};
}  // namespace personal
#endif
