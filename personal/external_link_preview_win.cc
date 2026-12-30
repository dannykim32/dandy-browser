// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/external_link_preview.h"

#include <utility>

#include "base/command_line.h"
#include "chrome/browser/prefs/incognito_mode_prefs.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/create_browser_window.h"
#include "chrome/browser/ui/location_bar/location_bar.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "content/public/browser/page_navigator.h"
#include "personal/identity.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"
#include "url/gurl.h"
#include "url/url_constants.h"

namespace personal {

// Keep Chromium's editable address bar and site controls. The macOS preview
// hides that toolbar because its AppKit titlebar supplies a replacement.
bool OpenQuickWindow(BrowserWindowInterface* source) {
  if (!CanChangeTabLayout(source) ||
      source != WorkspaceController::Get().presented_browser())
    return false;
  auto* profile = source->GetProfile();
  if (!profile->IsRegularProfile() || profile->ShutdownStarted() ||
      IncognitoModePrefs::ShouldOpenSubsequentBrowsersInIncognito(
          *base::CommandLine::ForCurrentProcess(), profile) ||
      GetBrowserWindowCreationStatusForProfile(*profile) !=
          BrowserWindowInterface::CreationStatus::kOk)
    return false;
  auto role = SpaceIdentity::ForNewWindow(profile);
  if (role.empty())
    return false;
  BrowserWindowCreateParams params(BrowserWindowInterface::TYPE_NORMAL, profile,
                                   true);
  params.personal_space_id = std::move(role);
  params.omit_from_session_restore = true;
  params.initial_bounds = source->GetWindow()->GetBounds();
  params.initial_bounds.ClampToCenteredSize(gfx::Size(900, 660));
  auto* window = CreateBrowserWindow(std::move(params));
  if (!window)
    return false;
  content::OpenURLParams blank(GURL(url::kAboutBlankURL), content::Referrer(),
                               WindowOpenDisposition::kNewForegroundTab,
                               ui::PAGE_TRANSITION_AUTO_TOPLEVEL, false);
  if (!window->OpenURL(blank, {})) {
    window->GetWindow()->Close();
    return false;
  }
  window->GetWindow()->Show();
  if (auto* view = BrowserView::GetBrowserViewForBrowser(window)) {
    if (auto* bar = view->GetLocationBar())
      bar->FocusLocation(true, false);
  }
  return true;
}
}  // namespace personal
