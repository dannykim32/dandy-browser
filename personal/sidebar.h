// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SIDEBAR_H_
#define PERSONAL_SIDEBAR_H_

#include <memory>
#include "ui/views/view.h"

class BrowserWindowInterface;
namespace personal {
std::unique_ptr<views::View> CreateSidebar(BrowserWindowInterface* browser);
}  // namespace personal
#endif
