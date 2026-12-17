// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/space_icon.h"

#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "personal/workspace.h"

namespace personal {

const gfx::VectorIcon& SpaceVectorIcon(const Space& space) {
  return space.icon == "work"       ? vector_icons::kWorkIcon
         : space.icon == "globe"    ? vector_icons::kGlobeIcon
         : space.icon == "book"     ? kMenuBookIcon
         : space.icon == "home"     ? vector_icons::kHomeIcon
         : space.icon == "code"     ? vector_icons::kCodeIcon
         : space.name == "Work"     ? vector_icons::kWorkIcon
         : space.name == "Personal" ? vector_icons::kGlobeIcon
                                    : kMenuBookIcon;
}

}  // namespace personal
