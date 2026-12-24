// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/space_icon.h"

#include "chrome/app/vector_icons/vector_icons.h"
#include "components/vector_icons/vector_icons.h"
#include "personal/workspace.h"
#include "ui/gfx/color_utils.h"

namespace personal {

SkColor SpaceInk(const Space& space, SkColor surface) {
  // The same restrained accent appears in the dock and heading, including
  // when several Spaces share the same account and background.
  const auto& icon = space.icon.empty() ? space.automatic_icon : space.icon;
  const bool dark = color_utils::IsDark(surface);
  if (icon == "home") {
    return dark ? 0xffffb8bc : 0xff914052;
  }
  if (icon == "work") {
    return dark ? 0xfff5cd89 : 0xff825219;
  }
  if (icon == "code") {
    return dark ? 0xffc7beff : 0xff544794;
  }
  if (icon == "book") {
    return dark ? 0xffabd9ff : 0xff275f89;
  }
  return dark ? 0xff92e4c4 : 0xff17644f;
}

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
