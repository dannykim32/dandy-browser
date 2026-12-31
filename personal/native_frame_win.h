// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_NATIVE_FRAME_WIN_H_
#define PERSONAL_NATIVE_FRAME_WIN_H_

#include "base/win/windows_version.h"
#include "personal/shell_style.h"

namespace personal {

// The sidebar has no tabs in the caption. Keep Chromium's frame for other
// window kinds, including installed web apps, popups and private windows.
inline bool UseSystemCaption(BrowserWindowInterface* browser) {
  return base::win::GetVersion() >= base::win::Version::WIN11 &&
         UseShell(browser);
}

}  // namespace personal

#endif  // PERSONAL_NATIVE_FRAME_WIN_H_
