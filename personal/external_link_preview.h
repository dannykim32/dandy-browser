// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#ifndef PERSONAL_EXTERNAL_LINK_PREVIEW_H_
#define PERSONAL_EXTERNAL_LINK_PREVIEW_H_

#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "chrome/browser/ui/startup/startup_tab.h"
#include "ui/gfx/geometry/rect.h"

class Profile;
class BrowserWindowInterface;
namespace views {
class Widget;
}

namespace personal {
struct ShellPalette;
struct Space;

// Chromium can translate Option-N into a tilde. Verify the original Mac
// keystroke before treating that translated accelerator as a lookup.
bool IsQuickLookupDeadKey(BrowserWindowInterface* source);

// Start with no destination. Only a submitted query navigates the preview.
bool OpenQuickWindow(BrowserWindowInterface* source);

// Intercepts a single ordinary macOS HTTP(S) handoff. Other startup URLs
// continue through Chromium's existing path.
bool MaybeOpenExternalLinkPreview(const StartupTabs& tabs, Profile* profile);
void StyleExternalLinkPreviewWindow(BrowserWindowInterface* preview,
                                    const Space& space,
                                    const ShellPalette& palette,
                                    std::string_view host,
                                    base::RepeatingClosure edit_callback,
                                    base::RepeatingClosure open_callback,
                                    base::RepeatingClosure menu_callback);
void UpdateExternalLinkPreviewHost(BrowserWindowInterface* preview,
                                   std::string_view host);
void SetExternalLinkPreviewEditor(BrowserWindowInterface* preview,
                                  views::Widget* editor);
void SetExternalLinkPreviewActionEnabled(BrowserWindowInterface* preview,
                                         bool enabled);
void SetExternalLinkPreviewMenuExpanded(BrowserWindowInterface* preview,
                                        bool expanded);
void StyleExternalLinkPreviewMenu(views::Widget* menu);
gfx::Rect ExternalLinkPreviewActionBounds(BrowserWindowInterface* preview);

}  // namespace personal
#endif
