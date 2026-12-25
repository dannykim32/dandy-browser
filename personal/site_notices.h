// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SITE_NOTICES_H_
#define PERSONAL_SITE_NOTICES_H_

#include <optional>
#include <string>
#include <vector>

#include "base/callback_list.h"
#include "base/time/time.h"

class Profile;

namespace personal::notices {
struct Report {
  std::string domain;
  base::Time added;
};

// Report metadata only. No HTML, account identifiers or feed-provided links.
std::vector<Report> ParseReports(std::string body, base::Time now);
bool Enabled(Profile* profile);
void SetEnabled(Profile* profile, bool enabled);
std::optional<Report> Pending(Profile* profile);
void Dismiss(Profile* profile, const Report& report);
base::CallbackListSubscription Observe(Profile* profile,
                                       base::RepeatingClosure changed);
}  // namespace personal::notices
#endif
