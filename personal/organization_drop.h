// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_ORGANIZATION_DROP_H_
#define PERSONAL_ORGANIZATION_DROP_H_

#include <optional>
#include <string>

#include "personal/organization_model.h"

namespace personal {
enum class DropPlacement { kBefore, kInside, kAfter };
struct OrganizationMove {
  std::string item;
  std::string parent;
  std::string before;
  std::optional<bool> saved;  // Root-section transition, if any.
};

// Produces a validated move without changing the model. No browser objects or
// cross-space transfer are involved. The caller revalidates when committing.
std::optional<OrganizationMove> ProposeOrganizationMove(
    const OrganizationModel& model,
    const std::string& source,
    const std::string& target,
    DropPlacement placement);
}  // namespace personal
#endif
