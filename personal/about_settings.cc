// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/about_settings.h"

#include "base/functional/bind.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/version.h"
#include "base/version_info/version_info.h"
#include "content/public/browser/web_ui.h"
#include "personal/updates.h"

namespace personal {
void AboutSettings::RegisterMessages() {
  web_ui()->RegisterMessageCallback(
      "dandyWatchAppUpdates",
      base::BindRepeating(&AboutSettings::Watch, base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "dandyCheckAppUpdatesRequiringGesture",
      base::BindRepeating(&AboutSettings::CheckForUpdates,
                          base::Unretained(this)));
  web_ui()->RegisterMessageCallback(
      "dandySetAppUpdatesRequiringGesture",
      base::BindRepeating(&AboutSettings::SetAutomatic, base::Unretained(this)));
}

void AboutSettings::OnJavascriptDisallowed() {
  changed_ = {};
}

void AboutSettings::Watch(const base::ListValue& args) {
  AllowJavascript();
  changed_ = updates::Observe(
      base::BindRepeating(&AboutSettings::Send, base::Unretained(this)));
  Send();
}

void AboutSettings::CheckForUpdates(const base::ListValue& args) {
  if (!IsJavascriptAllowed() || !updates::Available())
    return;
  // Never reinterpret a click on Check as consent to restart.
  if (updates::Ready()) {
    Send();
  } else if (!updates::Check()) {
    FireWebUIListener("dandy-check-busy", true);
  }
}

void AboutSettings::SetAutomatic(const base::ListValue& args) {
  if (IsJavascriptAllowed() && updates::Available() && args.size() == 1 &&
      args[0].is_bool()) {
    updates::SetAutomatic(args[0].GetBool());
  }
}

void AboutSettings::Send() {
  base::DictValue status;
  const auto build = updates::InstalledBuild();
  const base::Version version(base::UTF16ToUTF8(build));
  std::u16string label = u"Dandy";
  if (version.IsValid() && version.components().size() == 3) {
    label += u" Beta " + base::NumberToString16(version.components().back());
  }
  if (!build.empty())
    label += u" · Build " + build;
  status.Set("label", label);
  status.Set("chromium", version_info::GetVersionNumber());
  status.Set("available", updates::Available());
  status.Set("automatic", updates::Automatic());
  status.Set("ready", updates::Ready());
  FireWebUIListener("dandy-app-updates", status);
}
}  // namespace personal
