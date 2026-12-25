// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/organization_model.h"

#include <algorithm>
#include <unordered_map>

namespace personal {
namespace {
bool Fail(std::string* error, const char* message) {
  if (error)
    *error = message;
  return false;
}
bool ValidId(const std::string& id) {
  if (id.size() != 36)
    return false;
  for (size_t i = 0; i < id.size(); ++i) {
    const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
    if (dash ? id[i] != '-'
             : !((id[i] >= '0' && id[i] <= '9') ||
                 (id[i] >= 'a' && id[i] <= 'f')))
      return false;
  }
  return id != "00000000-0000-0000-0000-000000000000";
}
}  // namespace

OrganizationModel::OrganizationModel() = default;
OrganizationModel::~OrganizationModel() = default;
OrganizationModel::OrganizationModel(const OrganizationModel&) = default;
OrganizationModel& OrganizationModel::operator=(const OrganizationModel&) =
    default;
OrganizationModel::OrganizationModel(OrganizationModel&&) = default;
OrganizationModel& OrganizationModel::operator=(OrganizationModel&&) = default;

const Node* OrganizationModel::Find(const std::string& id) const {
  const auto found = positions_.find(id);
  return found == positions_.end() ? nullptr : &nodes_[found->second];
}

std::vector<std::string> OrganizationModel::Children(
    const std::string& parent) const {
  std::vector<std::string> result;
  for (const auto& node : nodes_)
    if (node.parent == parent)
      result.push_back(node.id);
  return result;
}

bool OrganizationModel::Restore(int version,
                                std::vector<Node> nodes,
                                std::string* error) {
  if (version < 1 || version > 4)
    return Fail(error, "Unsupported organization version");
  if (version == 1)
    for (auto& node : nodes)
      node.saved = node.kind == Node::Kind::kTab && !node.parent.empty();
  if (version < 4)
    for (auto& node : nodes)
      node.favorite = false;
  if (nodes.size() > 100000)
    return Fail(error, "Too many organization items");
  std::unordered_map<std::string, size_t> index;
  index.reserve(nodes.size());
  for (const auto& node : nodes) {
    if (!ValidId(node.id) || !index.emplace(node.id, index.size()).second)
      return Fail(error, "Invalid or duplicate item ID");
    if (node.saved_url.size() > 16384 || node.saved_title.size() > 4096 ||
        std::ranges::any_of(
            node.saved_url,
            [](unsigned char c) { return c < 32 || c == 127; }) ||
        std::ranges::any_of(
            node.saved_title,
            [](unsigned char c) { return c < 32 || c == 127; }) ||
        ((node.kind == Node::Kind::kFolder ||
          (!node.saved && !node.favorite)) &&
         (!node.saved_url.empty() || !node.saved_title.empty())))
      return Fail(error, "Invalid saved page");
    if (node.title.size() > 4096 ||
        (node.kind == Node::Kind::kFolder && node.title.empty()) ||
        std::ranges::any_of(node.title,
                            [](unsigned char c) { return c < 32 || c == 127; }))
      return Fail(error, "Invalid item name");
    if (node.kind != Node::Kind::kFolder && node.kind != Node::Kind::kTab)
      return Fail(error, "Unknown item kind");
    if (node.kind == Node::Kind::kTab && node.collapsed)
      return Fail(error, "A tab cannot be collapsed");
    if (node.kind == Node::Kind::kFolder && (node.saved || node.favorite))
      return Fail(error, "A folder cannot carry tab save state");
    if (node.kind == Node::Kind::kTab && !node.parent.empty() && !node.saved)
      return Fail(error, "A tab in a folder must be saved");
  }
  for (const auto& node : nodes) {
    auto parent = node.parent;
    for (size_t depth = 0; !parent.empty(); ++depth) {
      auto found = index.find(parent);
      if (depth >= 64 || parent == node.id || found == index.end() ||
          nodes[found->second].kind != Node::Kind::kFolder)
        return Fail(error, "Invalid folder ancestry");
      parent = nodes[found->second].parent;
    }
  }
  nodes_ = std::move(nodes);
  positions_ = std::move(index);
  if (error)
    error->clear();
  return true;
}

bool OrganizationModel::AddFolder(std::string id,
                                  std::string parent,
                                  std::string name,
                                  std::string* error) {
  auto next = nodes_;
  next.push_back({std::move(id), std::move(parent), std::move(name),
                  Node::Kind::kFolder, false});
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::AdoptTab(std::string id, std::string* error) {
  if (const auto* node = Find(id)) {
    if (node->kind != Node::Kind::kTab)
      return Fail(error, "Tab identity collides with a folder");
    if (error)
      error->clear();
    return true;
  }
  auto next = nodes_;
  next.push_back({std::move(id), "", "", Node::Kind::kTab, false});
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::Move(const std::string& id,
                             std::string parent,
                             const std::string& before,
                             std::string* error) {
  const auto* node = Find(id);
  if (!node)
    return Fail(error, "Item no longer exists");
  if (before == id) {
    if (node->parent != parent)
      return Fail(error, "Invalid move anchor");
    if (error)
      error->clear();
    return true;
  }
  auto next = nodes_;
  Node moved = *node;
  moved.parent = std::move(parent);
  if (moved.kind == Node::Kind::kTab && !moved.parent.empty())
    moved.saved = true;
  std::erase_if(next, [&](const Node& item) { return item.id == id; });
  auto insertion = next.end();
  if (!before.empty()) {
    insertion = std::ranges::find(next, before, &Node::id);
    if (insertion == next.end() || insertion->parent != moved.parent)
      return Fail(error, "Move anchor is not in the destination folder");
  }
  next.insert(insertion, std::move(moved));
  return Restore(4, std::move(next), error);
}
bool OrganizationModel::Rename(const std::string& id,
                               std::string name,
                               std::string* error) {
  auto next = nodes_;
  auto item = std::ranges::find(next, id, &Node::id);
  if (item == next.end())
    return Fail(error, "Item no longer exists");
  item->title = std::move(name);
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::SetSaved(const std::string& id,
                                 bool saved,
                                 std::string* error) {
  auto next = nodes_;
  auto item = std::ranges::find(next, id, &Node::id);
  if (item == next.end() || item->kind != Node::Kind::kTab ||
      !item->parent.empty())
    return Fail(error, "Only a root tab can change pin state");
  item->saved = saved;
  if (!saved && !item->favorite) {
    item->saved_url.clear();
    item->saved_title.clear();
  }
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::SetFavorite(const std::string& id,
                                    bool favorite,
                                    std::string* error) {
  auto next = nodes_;
  auto item = std::ranges::find(next, id, &Node::id);
  if (item == next.end() || item->kind != Node::Kind::kTab)
    return Fail(error, "Only a tab can be a Favorite");
  item->favorite = favorite;
  if (!favorite && !item->saved) {
    item->saved_url.clear();
    item->saved_title.clear();
  }
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::SetSavedPage(const std::string& id,
                                     std::string url,
                                     std::string title,
                                     std::string* error) {
  auto next = nodes_;
  auto item = std::ranges::find(next, id, &Node::id);
  if (item == next.end() || item->kind != Node::Kind::kTab ||
      (!item->saved && !item->favorite))
    return Fail(error, "Only a retained tab has an original page");
  item->saved_url = std::move(url);
  item->saved_title = std::move(title);
  return Restore(4, std::move(next), error);
}
bool OrganizationModel::ForgetTab(const std::string& id, std::string* error) {
  auto next = nodes_;
  auto item = std::ranges::find(next, id, &Node::id);
  if (item == next.end() || item->kind != Node::Kind::kTab)
    return Fail(error, "Tab no longer exists");
  next.erase(item);
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::SetCollapsed(const std::string& id,
                                     bool collapsed,
                                     std::string* error) {
  auto next = nodes_;
  auto item = std::ranges::find(next, id, &Node::id);
  if (item == next.end() || item->kind != Node::Kind::kFolder)
    return Fail(error, "Folder no longer exists");
  item->collapsed = collapsed;
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::DeleteFolder(
    const std::string& id,
    const std::unordered_set<std::string>& live,
    std::string* error) {
  const auto* folder = Find(id);
  if (!folder || folder->kind != Node::Kind::kFolder)
    return Fail(error, "Folder no longer exists");
  // Nodes are ordered for presentation, not necessarily parent before child.
  std::unordered_multimap<std::string, std::string> children;
  for (const auto& node : nodes_)
    children.emplace(node.parent, node.id);
  std::vector<std::string> pending{id};
  std::unordered_set<std::string> removed;
  while (!pending.empty()) {
    auto [first, last] = children.equal_range(pending.back());
    removed.insert(pending.back());
    pending.pop_back();
    for (; first != last; ++first)
      pending.push_back(first->second);
  }
  std::vector<Node> next;
  for (const auto& node : nodes_) {
    if (!removed.contains(node.id)) {
      next.push_back(node);
    } else if (node.kind == Node::Kind::kTab &&
               (live.contains(node.id) || node.favorite)) {
      auto retained = node;
      retained.parent.clear();
      retained.saved = false;
      if (!retained.favorite) {
        retained.saved_url.clear();
        retained.saved_title.clear();
      }
      next.push_back(std::move(retained));
    }
  }
  return Restore(4, std::move(next), error);
}

bool OrganizationModel::DissolveFolder(const std::string& id,
                                       std::string* error) {
  const auto* folder = Find(id);
  if (!folder || folder->kind != Node::Kind::kFolder)
    return Fail(error, "Folder no longer exists");
  std::vector<Node> next;
  next.reserve(nodes_.size() - 1);
  for (const auto& node : nodes_) {
    if (node.parent == id)
      continue;
    if (node.id != id) {
      next.push_back(node);
      continue;
    }
    for (const auto& child : nodes_) {
      if (child.parent != id)
        continue;
      auto lifted = child;
      lifted.parent = folder->parent;
      next.push_back(std::move(lifted));
    }
  }
  return Restore(4, std::move(next), error);
}
}  // namespace personal
