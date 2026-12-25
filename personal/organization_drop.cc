// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/organization_drop.h"

#include <algorithm>

namespace personal {
std::optional<OrganizationMove> ProposeOrganizationMove(
    const OrganizationModel& model,
    const std::string& source,
    const std::string& target,
    DropPlacement placement) {
  const auto* destination = model.Find(target);
  if (source == target || !model.Find(source) || !destination)
    return std::nullopt;
  OrganizationMove move{source, destination->parent, target, std::nullopt};
  if (placement == DropPlacement::kInside) {
    if (destination->kind != Node::Kind::kFolder)
      return std::nullopt;
    move.parent = target;
    move.before.clear();
  } else if (placement == DropPlacement::kAfter) {
    auto siblings = model.Children(destination->parent);
    auto at = std::ranges::find(siblings, target);
    move.before = at + 1 == siblings.end() ? "" : *(at + 1);
    if (move.before == source) {
      ++at;
      move.before = at + 1 == siblings.end() ? "" : *(at + 1);
    }
  }
  auto proposed = model;
  std::string error;
  if (!proposed.Move(move.item, move.parent, move.before, &error))
    return std::nullopt;
  return move;
}
}  // namespace personal
