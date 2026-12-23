// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/organization_undo.h"
#include <algorithm>
#include <unordered_map>
#include <unordered_set>
#include <utility>
namespace personal {
namespace {
constexpr size_t kMaximumNodes = 512;
constexpr size_t kMaximumBytes = 1024 * 1024;
bool Bounded(const OrganizationModel& model) {
  if (model.snapshot().size() > kMaximumNodes)
    return false;
  size_t bytes = 0;
  for (const auto& node : model.snapshot()) {
    bytes += node.id.size() + node.parent.size() + node.title.size() +
             node.saved_url.size() + node.saved_title.size();
    if (bytes > kMaximumBytes)
      return false;
  }
  return true;
}
bool SameIntent(const Node& left, const Node& right) {
  auto comparable = left;
  // Collapse is presentation, and saved titles can refresh after navigation.
  // Neither should invalidate or become a standalone organization Undo edit.
  comparable.collapsed = right.collapsed;
  comparable.saved_title = right.saved_title;
  return comparable == right;
}
}  // namespace
OrganizationUndo::OrganizationUndo() = default;
OrganizationUndo::~OrganizationUndo() = default;

void OrganizationUndo::Record(const OrganizationModel& before,
                              const OrganizationModel& after) {
  if (!Bounded(before) || !Bounded(after)) {
    Clear();
    return;
  }
  if (std::ranges::equal(before.snapshot(), after.snapshot(), SameIntent))
    return;
  before_ = before;
  after_ = after;
}
std::optional<OrganizationModel> OrganizationUndo::Prepare(
    const OrganizationModel& current) const {
  if (!before_ || !after_ || !Bounded(current))
    return std::nullopt;
  std::unordered_map<std::string, const Node*> expected;
  std::unordered_map<std::string, const Node*> present;
  std::unordered_set<std::string> original;
  for (const auto& node : after_->snapshot())
    expected.emplace(node.id, &node);
  for (const auto& node : before_->snapshot())
    original.insert(node.id);
  size_t ordered = 0;
  bool added_started = false;
  std::vector<Node> added;
  for (const auto& node : current.snapshot()) {
    present.emplace(node.id, &node);
    if (auto found = expected.find(node.id); found != expected.end()) {
      if (added_started || !SameIntent(node, *found->second) ||
          after_->snapshot()[ordered].id != node.id)
        return std::nullopt;
      ++ordered;
    } else {
      // A removed ID reappearing is a conflicting edit, not an unrelated tab.
      if (original.contains(node.id))
        return std::nullopt;
      added_started = true;
      added.push_back(node);
    }
  }
  if (ordered != after_->snapshot().size())
    return std::nullopt;
  auto restored = before_->snapshot();
  for (auto& node : restored) {
    if (auto found = present.find(node.id); found != present.end()) {
      node.collapsed = found->second->collapsed;
      if (node.saved_url == found->second->saved_url)
        node.saved_title = found->second->saved_title;
    }
  }
  restored.insert(restored.end(), added.begin(), added.end());
  OrganizationModel result;
  // Refuse Undo that would strand new children instead of deleting/moving them
  // to make an old snapshot fit.
  if (!result.Restore(4, std::move(restored), nullptr) || !Bounded(result))
    return std::nullopt;
  return result;
}
bool OrganizationUndo::CanUndo(const OrganizationModel& current) const {
  return Prepare(current).has_value();
}
bool OrganizationUndo::Undo(OrganizationModel& current) {
  auto proposed = Prepare(current);
  if (!proposed)
    return false;
  current = std::move(*proposed);
  Clear();
  return true;
}
void OrganizationUndo::Clear() {
  before_.reset();
  after_.reset();
}
}  // namespace personal
