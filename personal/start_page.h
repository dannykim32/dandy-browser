// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_START_PAGE_H_
#define PERSONAL_START_PAGE_H_

class Profile;
namespace content {
class WebUIDataSource;
}
namespace personal {
// A static regular-mode start page inside Chromium's existing NTP owner.
// Extension NTP overrides and non-regular profiles keep Chromium's routing.
void ConfigureStartPage(Profile* profile, content::WebUIDataSource* source);
}  // namespace personal
#endif
