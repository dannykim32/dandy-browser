// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_PROFILE_DIRECTORY_H_
#define PERSONAL_PROFILE_DIRECTORY_H_

#include <string_view>

namespace personal {

// A Space stores one UTF-8 directory name relative to Chromium's user data
// directory. Reject path syntax before FilePath can truncate at a NUL or
// Windows can resolve a drive, stream, or trailing-dot alias. The caller must
// also confirm the resulting path belongs to a registered profile.
constexpr bool IsProfileDirectoryComponent(std::string_view name) {
  if (name.empty() || name == "." || name == ".." ||
      name.find('/') != std::string_view::npos ||
      name.find('\0') != std::string_view::npos) {
    return false;
  }
#if defined(_WIN32)
  if (name.find_first_of("\\:") != std::string_view::npos ||
      name.ends_with('.') || name.ends_with(' ')) {
    return false;
  }
#endif
  return true;
}

}  // namespace personal

#endif  // PERSONAL_PROFILE_DIRECTORY_H_
