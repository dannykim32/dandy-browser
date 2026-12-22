// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_ORGANIZATION_UNDO_H_
#define PERSONAL_ORGANIZATION_UNDO_H_
#include <optional>
#include "personal/organization_model.h"
namespace personal {
// One reversible sidebar edit, scoped to the owning window/space. This stores
// organization intent only, never live contents, session history or
// credentials. Unrelated new records and automatic presentation updates survive
// Undo. Stale structural edits refuse transactionally. The caller owns
// persistence.
class OrganizationUndo {
 public:
  OrganizationUndo();
  ~OrganizationUndo();
  void Record(const OrganizationModel& before, const OrganizationModel& after);
  bool CanUndo(const OrganizationModel& current) const;
  bool Undo(OrganizationModel& current);
  void Clear();

 private:
  std::optional<OrganizationModel> Prepare(
      const OrganizationModel& current) const;
  std::optional<OrganizationModel> before_;
  std::optional<OrganizationModel> after_;
};
}  // namespace personal
#endif  // PERSONAL_ORGANIZATION_UNDO_H_
