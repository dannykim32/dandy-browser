// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_ORGANIZATION_MODEL_H_
#define PERSONAL_ORGANIZATION_MODEL_H_

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace personal {

// Organization and saved-page intent. Chromium owns live navigation sessions.
// IDs are caller-generated UUIDs; the empty parent identifies the space root.
struct Node {
  enum class Kind { kFolder, kTab };
  std::string id;
  std::string parent;
  std::string title;  // Folder name or optional tab alias, never a URL.
  Kind kind = Kind::kTab;
  bool collapsed = false;
  bool saved = false;  // Root tabs above Today; folder children are saved.
  // Original retained URL and fallback title for Pinned pages or Favorites;
  // empty on legacy/unrestorable pages.
  // This is a reopen destination, never a serialized navigation session.
  std::string saved_url = {};
  std::string saved_title = {};
  bool favorite = false;  // Retained Favorite tile; Chromium owns live pinning.
  bool operator==(const Node&) const = default;
};

class OrganizationModel {
 public:
  OrganizationModel();
  OrganizationModel(const OrganizationModel&);
  OrganizationModel& operator=(const OrganizationModel&);
  OrganizationModel(OrganizationModel&&);
  OrganizationModel& operator=(OrganizationModel&&);
  ~OrganizationModel();
  const std::vector<Node>& snapshot() const { return nodes_; }
  const Node* Find(const std::string& id) const;
  std::vector<std::string> Children(const std::string& parent) const;

  // Invalid or future data is rejected transactionally, preserving old state.
  bool Restore(int version, std::vector<Node> nodes, std::string* error);
  bool AddFolder(std::string id,
                 std::string parent,
                 std::string name,
                 std::string* error);
  bool AdoptTab(std::string id, std::string* error);
  bool Move(const std::string& id,
            std::string parent,
            const std::string& before,
            std::string* error);
  bool Rename(const std::string& id, std::string name, std::string* error);
  bool SetSaved(const std::string& id, bool saved, std::string* error);
  bool SetFavorite(const std::string& id, bool favorite, std::string* error);
  bool SetSavedPage(const std::string& id,
                    std::string url,
                    std::string title,
                    std::string* error);
  bool ForgetTab(const std::string& id, std::string* error);
  bool SetCollapsed(const std::string& id, bool collapsed, std::string* error);
  // Remove a subtree without closing open tabs or deleting Favorites.
  bool DeleteFolder(const std::string& id,
                    const std::unordered_set<std::string>& live,
                    std::string* error);
  // Remove this folder, lifting its children without closing any tabs.
  bool DissolveFolder(const std::string& id, std::string* error);

 private:
  std::vector<Node> nodes_;
  // Positions stay valid across value copies. Restore replaces both together.
  std::unordered_map<std::string, size_t> positions_;
};
}  // namespace personal
#endif  // PERSONAL_ORGANIZATION_MODEL_H_
