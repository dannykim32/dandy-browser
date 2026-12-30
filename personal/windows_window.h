// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_WINDOWS_WINDOW_H_
#define PERSONAL_WINDOWS_WINDOW_H_

#include <windows.h>

namespace personal::win {

// Native modal dialogs disable their owner. Do not park it behind a new
// Space or exchange its contents during an interactive drag/resize.
inline bool Busy(HWND window) {
  if (!window || !::IsWindowEnabled(window)) {
    return true;
  }
  const DWORD thread = ::GetWindowThreadProcessId(window, nullptr);
  GUITHREADINFO info = {};
  info.cbSize = sizeof(info);
  return !thread || !::GetGUIThreadInfo(thread, &info) ||
         (info.flags & GUI_INMOVESIZE);
}
}  // namespace personal::win
#endif  // PERSONAL_WINDOWS_WINDOW_H_
