// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_COMMAND_BAR_NAVIGATION_H_
#define PERSONAL_COMMAND_BAR_NAVIGATION_H_

#include <string_view>

#include "ui/base/window_open_disposition.h"

class BrowserWindowInterface;

namespace personal {

// Classifies a command-bar query using Chromium's profile-owned omnibox
// classifier, then navigates in the owning browser window.
bool OpenCommandBarQuery(BrowserWindowInterface* browser,
                         std::u16string_view query,
                         WindowOpenDisposition disposition =
                             WindowOpenDisposition::kNewForegroundTab);

}  // namespace personal
#endif  // PERSONAL_COMMAND_BAR_NAVIGATION_H_
