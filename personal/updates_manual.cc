// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/updates.h"

#include "base/functional/callback.h"
#include "base/strings/utf_string_conversions.h"
#include "components/version_info/version_info.h"

// Windows development builds have no trusted binary update channel. Hide
// the update controls and never request the Sparkle feed or run an installer.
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
  return base::UTF8ToUTF16(version_info::GetVersionNumber()) +
         u" (Windows development)";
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
