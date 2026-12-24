// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/browser_import.h"

#import <AppKit/AppKit.h>
#import <dispatch/dispatch.h>

#include <memory>

#include "base/apple/foundation_util.h"
#include "base/functional/bind.h"
#include "base/strings/sys_string_conversions.h"
#include "base/task/thread_pool.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"
#include "ui/gfx/native_ui_types.h"

namespace personal::migration {
namespace {
using Owner = base::WeakPtr<BrowserWindowInterface>;

NSWindow* Window(const Owner& owner) {
  if (!owner || owner->IsDeleteScheduled() || !owner->GetWindow() ||
      !owner->GetProfile()->IsRegularProfile() ||
      !owner->GetWindow()->IsVisible())
    return nil;
  return owner->GetWindow()->GetNativeWindow().GetNativeNSWindow();
}

NSAlert* Sheet(NSString* title, NSString* detail, NSString* button) {
  NSAlert* alert = [[NSAlert alloc] init];
  alert.messageText = title;
  alert.informativeText = detail;
  [alert addButtonWithTitle:button];
  return alert;
}

void Finished(Owner owner, std::string id) {
  NSWindow* window = Window(owner);
  if (!window)
    return;
  if (id.empty()) {
    [Sheet(
        @"Import couldn’t finish",
        @"No imported Spaces were added. Your original browser is unchanged.",
        @"OK") beginSheetModalForWindow:window
                      completionHandler:nil];
    return;
  }
  NSAlert* alert =
      Sheet(@"Your Spaces are ready",
            @"Find them at the bottom of the sidebar. Open saved pages when "
            @"you need them. Sign in again on each site. To bring over saved "
            @"passwords, use Password Manager’s CSV import in the new Space.",
            @"Open first Space");
  [alert addButtonWithTitle:@"Stay here"];
  [alert beginSheetModalForWindow:window
                completionHandler:^(NSModalResponse response) {
                  if (response != NSAlertFirstButtonReturn)
                    return;
                  // AppKit can still report the sheet as attached here. Let it
                  // finish dismissing before the normal Space switch checks.
                  dispatch_async(dispatch_get_main_queue(), ^{
                    if (Window(owner))
                      WorkspaceController::Get().Select(id);
                  });
                }];
}

void Review(Owner owner, Plan plan) {
  NSWindow* window = Window(owner);
  if (!window)
    return;
  if (!plan.error.empty()) {
    [Sheet(@"Couldn’t prepare this import", base::SysUTF8ToNSString(plan.error),
           @"OK") beginSheetModalForWindow:window
                         completionHandler:nil];
    return;
  }
  size_t folders = 0, links = 0, favorites = 0;
  bool has_github = false;
  NSMutableArray<NSString*>* names = [NSMutableArray array];
  for (const auto& space : plan.spaces) {
    has_github |= space.had_github_folder;
    [names addObject:base::SysUTF8ToNSString(space.name)];
    for (const auto& node : space.model.snapshot()) {
      if (node.kind == Node::Kind::kFolder)
        ++folders;
      else if (node.favorite)
        ++favorites;
      else
        ++links;
    }
  }
  NSString* summary = [names componentsJoinedByString:@", "];
  if (names.count > 6 || summary.length > 180)
    summary = [NSString stringWithFormat:@"%lu Spaces", names.count];
  NSMutableString* details = [NSMutableString
      stringWithFormat:
          @"%@\n\n%zu saved links · %zu folders · %zu Favorites\n%zu bookmarks "
          @"· %zu history URLs · %zu preferences\n%zu extension store links "
          @"included · %zu items skipped\n\nOpen tabs become saved links. "
          @"Bookmarks appear in the bookmark manager. Each import creates a "
          @"new profile, even if you’ve imported it before. Spaces from this "
          @"profile share logins.",
          summary, links, folders, favorites, plan.bookmark_count,
          plan.history.size(), plan.settings.size(), plan.extension_count,
          plan.skipped];
  [details
      appendString:@"\n\nSign-ins, passwords, autofill, permissions, custom "
                   @"search, extensions and their data stay behind. Arc live "
                   @"features, exact themes and split layouts don’t transfer."];
  if (has_github) {
    [details
        appendString:@"\n\nArc’s PR links stay in a collapsed saved folder. "
                     @"The optional live folder checks open PRs on GitHub "
                     @"using the new profile’s sign-in."];
  }
  for (const auto& message : plan.warnings)
    [details appendFormat:@"\n\n%@", base::SysUTF8ToNSString(message)];
  NSAlert* alert = Sheet(
      [@"Import " stringByAppendingString:base::SysUTF8ToNSString(plan.name)],
      details, @"Import");
  [alert addButtonWithTitle:@"Cancel"];
  NSButton* live = nil;
  if (has_github) {
    live = [NSButton checkboxWithTitle:@"Use live GitHub PRs in those Spaces"
                                target:nil
                                action:nil];
    live.state = NSControlStateValueOff;
    [live sizeToFit];
    alert.accessoryView = live;
  }
  auto prepared = std::make_shared<Plan>(std::move(plan));
  [alert
      beginSheetModalForWindow:window
             completionHandler:^(NSModalResponse response) {
               if (response == NSAlertFirstButtonReturn && Window(owner)) {
                 prepared->enable_live_github =
                     live && live.state == NSControlStateValueOn;
                 Commit(std::move(*prepared), base::BindOnce(&Finished, owner));
               }
             }];
}

void Choose(Owner owner, std::vector<Candidate> candidates) {
  NSWindow* window = Window(owner);
  // Do not stack a second picker if two clicks raced profile discovery.
  if (!window || window.attachedSheet)
    return;
  if (candidates.empty()) {
    [Sheet(@"No local profiles found",
           @"Open the source browser on this Mac, then quit it and try again. "
           @"Only standard Chrome and Arc profile locations are supported.",
           @"OK") beginSheetModalForWindow:window
                         completionHandler:nil];
    return;
  }
  NSAlert* alert = Sheet(@"Choose a profile",
                         @"Quit the source browser first so its latest changes "
                         @"are saved. Dandy will preview its Spaces, links, "
                         @"bookmarks and compatible preferences locally.",
                         @"Preview");
  [alert addButtonWithTitle:@"Cancel"];
  NSView* panel = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 320, 68)];
  NSPopUpButton* picker =
      [[NSPopUpButton alloc] initWithFrame:NSMakeRect(0, 36, 320, 28)
                                 pullsDown:NO];
  [picker setAccessibilityLabel:@"Browser profile"];
  for (const auto& candidate : candidates) {
    std::string label = candidate.name;
    if (label != candidate.directory)
      label += " (" + candidate.directory + ")";
    if (!candidate.space_names.empty())
      label = candidate.space_names + " — " + label;
    // Adding by title can coalesce identical menu entries. Keep a one-to-one
    // mapping between the selected row and the profile being reviewed.
    [picker.menu addItemWithTitle:base::SysUTF8ToNSString(label)
                           action:NULL
                    keyEquivalent:@""];
  }
  [picker selectItemAtIndex:0];
  NSButton* history =
      [NSButton checkboxWithTitle:@"Include recent history (up to 90 days)"
                           target:nil
                           action:nil];
  [history sizeToFit];
  [panel addSubview:picker];
  [panel addSubview:history];
  alert.accessoryView = panel;
  auto choices =
      std::make_shared<std::vector<Candidate>>(std::move(candidates));
  [alert beginSheetModalForWindow:window
                completionHandler:^(NSModalResponse response) {
                  if (response != NSAlertFirstButtonReturn || !Window(owner))
                    return;
                  size_t index = picker.indexOfSelectedItem;
                  if (index >= choices->size())
                    return;
                  base::ThreadPool::PostTaskAndReplyWithResult(
                      FROM_HERE,
                      {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
                      base::BindOnce(&Prepare, (*choices)[index],
                                     history.state == NSControlStateValueOn),
                      base::BindOnce(&Review, owner));
                }];
}
}  // namespace

void ShowProfilePicker(BrowserWindowInterface* browser, Source source) {
  auto owner = browser->GetWeakPtr();
  NSWindow* window = Window(owner);
  if (!window || browser->GetType() != BrowserWindowInterface::TYPE_NORMAL)
    return;
  base::ThreadPool::PostTaskAndReplyWithResult(
      FROM_HERE, {base::MayBlock(), base::TaskPriority::USER_VISIBLE},
      base::BindOnce(
          [](Source source) {
            auto support =
                base::apple::GetUserLibraryPath().Append("Application Support");
            return Discover(source,
                            source == Source::kArc
                                ? support.Append("Arc")
                                : support.Append("Google").Append("Chrome"));
          },
          source),
      base::BindOnce(&Choose, owner));
}

void ShowImport(BrowserWindowInterface* browser) {
  auto owner = browser->GetWeakPtr();
  NSWindow* window = Window(owner);
  if (!window || window.attachedSheet ||
      browser->GetType() != BrowserWindowInterface::TYPE_NORMAL)
    return;
  NSAlert* alert =
      Sheet(@"Bring your browser into Dandy",
            @"Choose a browser on this Mac. You’ll review one profile at a "
            @"time before importing. Dandy won’t change the original.",
            @"Chrome");
  [alert addButtonWithTitle:@"Arc"];
  [alert addButtonWithTitle:@"Cancel"];
  [alert beginSheetModalForWindow:window
                completionHandler:^(NSModalResponse response) {
                  if (!Window(owner) || (response != NSAlertFirstButtonReturn &&
                                         response != NSAlertSecondButtonReturn))
                    return;
                  auto source = response == NSAlertFirstButtonReturn
                                    ? Source::kChrome
                                    : Source::kArc;
                  ShowProfilePicker(owner.get(), source);
                }];
}
}  // namespace personal::migration
