// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/command_bar_navigation.h"

#include <string>

#include "chrome/browser/autocomplete/autocomplete_classifier_factory.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "components/omnibox/browser/autocomplete_classifier.h"
#include "components/omnibox/browser/autocomplete_match.h"
#include "content/public/browser/page_navigator.h"
#include "personal/workspace.h"
#include "third_party/metrics_proto/omnibox_event.pb.h"
#include "ui/base/window_open_disposition.h"

namespace personal {

bool OpenCommandBarQuery(BrowserWindowInterface* browser,
                         std::u16string_view query,
                         WindowOpenDisposition disposition) {
  if (!browser || query.empty())
    return false;
  auto* classifier = AutocompleteClassifierFactory::GetForProfile(
      browser->GetProfile());
  if (!classifier)
    return false;
  AutocompleteMatch match;
  classifier->Classify(std::u16string(query), /*in_keyword_mode=*/false,
                       /*allow_exact_keyword_match=*/false,
                       metrics::OmniboxEventProto::BLANK, &match, nullptr);
  // This is a plain text editor, without the native omnibox paste guard.
  if (!match.destination_url.is_valid() ||
      match.destination_url.SchemeIs("javascript") ||
      (browser->GetType() == BrowserWindowInterface::TYPE_POPUP &&
       !match.destination_url.SchemeIsHTTPOrHTTPS()))
    return false;
  if (disposition == WindowOpenDisposition::kNewForegroundTab &&
      ActivateMatchingWebTab(browser, match.destination_url))
    return true;
  content::OpenURLParams params(match.destination_url, content::Referrer(),
                                disposition,
                                match.transition, false);
  browser->OpenURL(params, {});
  return true;
}

}  // namespace personal
