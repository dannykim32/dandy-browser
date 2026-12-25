// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SPACE_ICON_H_
#define PERSONAL_SPACE_ICON_H_

#include "third_party/skia/include/core/SkColor.h"

namespace gfx {
struct VectorIcon;
}
namespace personal {
struct Space;

// Shared presentation for the main space dock and external-link preview.
SkColor SpaceInk(const Space& space, SkColor surface);
const gfx::VectorIcon& SpaceVectorIcon(const Space& space);

}  // namespace personal
#endif  // PERSONAL_SPACE_ICON_H_
