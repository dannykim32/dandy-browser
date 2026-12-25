// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SIDEBAR_MOVE_MENU_H_
#define PERSONAL_SIDEBAR_MOVE_MENU_H_

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "base/memory/raw_ptr.h"
#include "ui/menus/simple_menu_model.h"

class BrowserWindowInterface;

namespace personal {
class OrganizationModel;
struct Node;

// Stable IDs only. The native menu may outlive a reorder or a window switch.
struct MoveDestination {
  std::string space;
  std::string folder;
};

class SidebarMoveMenu {
 public:
  static constexpr int kFirstCommand = 4000;
  static constexpr int kUp = 26;
  static constexpr int kDown = 27;
  SidebarMoveMenu(ui::SimpleMenuModel::Delegate* delegate,
                  BrowserWindowInterface* browser,
                  const OrganizationModel& model,
                  const Node& source,
                  bool allow_transfer);
  ~SidebarMoveMenu();
  ui::SimpleMenuModel* root() { return menus_.front().get(); }
  const MoveDestination* Lookup(int command) const;

 private:
  using Folders = std::map<std::string, std::vector<const Node*>>;
  void AddFolders(ui::SimpleMenuModel* parent,
                  const Folders& folders,
                  const std::string& space,
                  const std::string& folder,
                  const std::string& current);
  ui::SimpleMenuModel* Child(ui::SimpleMenuModel* parent,
                             const std::u16string& title);
  void Add(ui::SimpleMenuModel* parent,
           const std::u16string& title,
           MoveDestination target);
  raw_ptr<ui::SimpleMenuModel::Delegate> delegate_;
  std::vector<std::unique_ptr<ui::SimpleMenuModel>> menus_;
  std::map<int, MoveDestination> targets_;
  int next_ = kFirstCommand;
};
}  // namespace personal
#endif
