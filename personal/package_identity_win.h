// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_PACKAGE_IDENTITY_WIN_H_
#define PERSONAL_PACKAGE_IDENTITY_WIN_H_

#include <windows.h>

#include <appmodel.h>

#include <string>

namespace personal {

// Only the OS knows the installed package family. Never offer the portable
// build as a registered browser or bake a lab or Store publisher into it.
inline std::wstring PackageAppId() {
  UINT32 length = 0;
  if (::GetCurrentApplicationUserModelId(&length, nullptr) !=
          ERROR_INSUFFICIENT_BUFFER ||
      length < 2) {
    return {};
  }
  std::wstring id(length, wchar_t{});
  if (::GetCurrentApplicationUserModelId(&length, id.data()) != ERROR_SUCCESS ||
      length < 2) {
    return {};
  }
  id.resize(length - 1);
  return id;
}

}  // namespace personal

#endif  // PERSONAL_PACKAGE_IDENTITY_WIN_H_
