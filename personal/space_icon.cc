// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/space_icon.h"

#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "personal/workspace.h"

namespace personal {

const gfx::VectorIcon& SpaceVectorIcon(const Space& space) {
  const auto& icon = space.icon.empty() ? space.automatic_icon : space.icon;
  return icon == "work"             ? vector_icons::kWorkIcon
         : icon == "globe"          ? vector_icons::kGlobeIcon
         : icon == "book"           ? kMenuBookIcon
         : icon == "home"           ? vector_icons::kHomeIcon
         : icon == "code"           ? vector_icons::kCodeIcon
         : space.name == "Work"     ? vector_icons::kWorkIcon
         : space.name == "Personal" ? vector_icons::kGlobeIcon
                                    : kMenuBookIcon;
}

}  // namespace personal
