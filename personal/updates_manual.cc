// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/updates.h"

#include <windows.h>
#include <appmodel.h>

#include <memory>

#include "base/functional/callback.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "components/version_info/version_info.h"

// Windows packages are serviced outside Dandy. Never request the Mac feed.
namespace personal::updates {
base::CallbackListSubscription Observe(base::RepeatingClosure) {
  return {};
}
bool Available() {
  return false;
}
bool Ready() {
  return false;
}
std::u16string RestartLabel() {
  return {};
}
std::u16string InstalledBuild() {
#if defined(COMPONENT_BUILD)
  constexpr char16_t kLabel[] = u" (Windows development)";
#else
  // The same Chromium version can be shipped in several Store releases.
  UINT32 size = 0;
  if (::GetCurrentPackageId(&size, nullptr) == ERROR_INSUFFICIENT_BUFFER &&
      size >= sizeof(PACKAGE_ID)) {
    auto bytes = std::make_unique<BYTE[]>(size);
    if (::GetCurrentPackageId(&size, bytes.get()) == ERROR_SUCCESS) {
      const auto version =
          reinterpret_cast<const PACKAGE_ID*>(bytes.get())->version;
      return base::NumberToString16(version.Major) + u"." +
             base::NumberToString16(version.Minor) + u"." +
             base::NumberToString16(version.Build) + u"." +
             base::NumberToString16(version.Revision) + u" (Windows)";
    }
  }
  constexpr char16_t kLabel[] = u" (Windows portable)";
#endif
  return base::UTF8ToUTF16(version_info::GetVersionNumber()) + kLabel;
}
bool Automatic() {
  return false;
}
void SetAutomatic(bool) {}
bool Check() {
  return false;
}
void Restart() {}
}  // namespace personal::updates
