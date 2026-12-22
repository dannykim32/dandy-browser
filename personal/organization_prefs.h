// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_ORGANIZATION_PREFS_H_
#define PERSONAL_ORGANIZATION_PREFS_H_

#include "personal/organization_model.h"

class PrefService;

namespace personal {
inline constexpr char kOrganizationPref[] = "personal.organization";

// The schema is a durable contract. Invalid/future data must survive failure.
bool ReadOrganization(PrefService* prefs,
                      const std::string& space,
                      OrganizationModel* model,
                      std::string* error);
bool WriteOrganization(PrefService* prefs,
                       const std::string& space,
                       const OrganizationModel& model,
                       std::string* error = nullptr);
}  // namespace personal
#endif
