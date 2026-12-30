// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/sidebar_move_menu.h"

#include <utility>

#include "base/strings/utf_string_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "personal/identity.h"
#include "personal/organization_prefs.h"
#include "personal/workspace.h"

namespace personal {
SidebarMoveMenu::SidebarMoveMenu(ui::SimpleMenuModel::Delegate* delegate,
                                 BrowserWindowInterface* browser,
                                 const OrganizationModel& model,
                                 const Node& source,
                                 bool allow_transfer)
    : delegate_(delegate) {
  menus_.push_back(std::make_unique<ui::SimpleMenuModel>(delegate));
  const auto here = SpaceIdentity::GetId(browser);
  auto* profile = browser->GetProfile();
  for (const auto& space : WorkspaceController::Get().Spaces()) {
    const bool local = space.id == here;
    if (!local &&
        (!allow_transfer || space.profile_directory !=
                                profile->GetPath().BaseName().AsUTF8Unsafe()))
      continue;
    OrganizationModel other;
    if (!local &&
        !ReadOrganization(profile->GetPrefs(), space.id, &other, nullptr))
      continue;
    Folders folders;
    for (const auto& node : (local ? model : other).snapshot()) {
      // Omitting the source also excludes its complete subtree.
      if (node.kind == Node::Kind::kFolder && node.id != source.id)
        folders[node.parent].push_back(&node);
    }
    const auto name = base::UTF8ToUTF16(space.DisplayName());
    auto* sub = Child(root(), name);
    if (local) {
      sub->AddItem(kUp, u"Move up");
      sub->AddItem(kDown, u"Move down");
      if (!source.parent.empty() || folders.contains(""))
        sub->AddSeparator(ui::NORMAL_SEPARATOR);
    }
    if (!local || !source.parent.empty())
      Add(sub,
          source.kind == Node::Kind::kFolder ? u"Top level"
          : source.saved                     ? u"Pinned"
                                             : u"Temporary",
          {space.id, {}});
    AddFolders(sub, folders, space.id, {}, local ? source.parent : "");
  }
}

SidebarMoveMenu::~SidebarMoveMenu() = default;

ui::SimpleMenuModel* SidebarMoveMenu::Child(ui::SimpleMenuModel* parent,
                                            const std::u16string& title) {
  menus_.push_back(std::make_unique<ui::SimpleMenuModel>(delegate_));
  auto* child = menus_.back().get();
  parent->AddSubMenu(next_++, title, child);
  return child;
}

void SidebarMoveMenu::Add(ui::SimpleMenuModel* parent,
                          const std::u16string& title,
                          MoveDestination target) {
  targets_.emplace(next_, std::move(target));
  parent->AddItem(next_++, title);
}

void SidebarMoveMenu::AddFolders(ui::SimpleMenuModel* parent,
                                 const Folders& folders,
                                 const std::string& space,
                                 const std::string& folder,
                                 const std::string& current) {
  auto it = folders.find(folder);
  if (it == folders.end())
    return;
  for (const auto* node : it->second) {
    const auto title = base::UTF8ToUTF16(node->title);
    if (folders.contains(node->id)) {
      auto* sub = Child(parent, title);
      if (node->id != current) {
        Add(sub, u"Move here", {space, node->id});
        sub->AddSeparator(ui::NORMAL_SEPARATOR);
      }
      AddFolders(sub, folders, space, node->id, current);
    } else if (node->id != current) {
      Add(parent, title, {space, node->id});
    }
  }
}

const MoveDestination* SidebarMoveMenu::Lookup(int command) const {
  auto found = targets_.find(command);
  return found == targets_.end() ? nullptr : &found->second;
}
}  // namespace personal
