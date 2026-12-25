// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_SIDEBAR_H_
#define PERSONAL_SIDEBAR_H_

#include <memory>
#include <string>
#include "ui/views/view.h"

class BrowserWindowInterface;
namespace ui {
class MenuModel;
}
namespace personal {
std::unique_ptr<views::View> CreateSidebar(BrowserWindowInterface* browser);
// Return the real menus without starting a native event loop.
ui::MenuModel* SpaceOptionsForTesting(BrowserWindowInterface* browser);
ui::MenuModel* SidebarMenuForTesting(BrowserWindowInterface* browser,
                                     const std::string& id);
views::View* SidebarRowForTesting(BrowserWindowInterface* browser,
                                  const std::string& id);
}  // namespace personal
#endif
