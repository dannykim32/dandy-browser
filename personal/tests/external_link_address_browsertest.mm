// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#import <AppKit/AppKit.h>

#include "base/strings/sys_string_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/browser_window/public/global_browser_collection.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "personal/command_bar.h"
#include "personal/external_link_preview.h"
#include "personal/identity.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/clipboard/test/test_clipboard.h"
#include "ui/base/ime/text_edit_commands.h"
#include "ui/gfx/render_text.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/controls/textfield/textfield_test_api.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace personal {
namespace {
views::Textfield* FindEditor(views::View* root) {
  if (auto* field = views::AsViewClass<views::Textfield>(root);
      field && field->GetViewAccessibility().GetCachedName() == u"Edit address") {
    return field;
  }
  for (auto child : root->children()) {
    if (auto* result = FindEditor(child)) {
      return result;
    }
  }
  return nullptr;
}

NSButton* PreviewButton(NSView* frame, NSString* label) {
  for (NSView* child in frame.subviews) {
    if ([child isKindOfClass:[NSButton class]] &&
        [child.accessibilityLabel isEqualToString:label]) {
      return static_cast<NSButton*>(child);
    }
  }
  return nil;
}

// Dispatch locally in this test process, without typing on the desktop.
void SendCommand(NSWindow* window, NSString* key, unsigned short code) {
  [NSApp sendEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown
                                    location:NSZeroPoint
                               modifierFlags:NSEventModifierFlagCommand
                                   timestamp:0
                                windowNumber:window.windowNumber
                                     context:nil
                                  characters:key
                 charactersIgnoringModifiers:key
                                   isARepeat:NO
                                     keyCode:code]];
}

class ExternalLinkAddressBrowserTest : public InProcessBrowserTest {
 public:
  ExternalLinkAddressBrowserTest() { UseSoftwareCompositing(); }

  views::Textfield* Editor(BrowserWindowInterface* preview) {
    auto* view = BrowserView::GetBrowserViewForBrowser(preview);
    for (auto widget : views::Widget::GetAllOwnedWidgets(
             view->GetWidget()->GetNativeView())) {
      if (!widget->IsClosed() && widget->IsVisible()) {
        if (auto* field = FindEditor(widget->GetContentsView())) {
          return field;
        }
      }
    }
    return nullptr;
  }
};

IN_PROC_BROWSER_TEST_F(ExternalLinkAddressBrowserTest,
                       BlankWindowShortcutLeavesSpaceIntact) {
  auto& workspace = WorkspaceController::Get();
  const auto count = workspace.Spaces().size();
  auto* original = browser()->GetTabStripModel()->GetActiveWebContents();
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_N, ui::EF_PLATFORM_ACCELERATOR |
                                      ui::EF_CONTROL_DOWN)));
  BrowserWindowInterface* blank = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate != browser() &&
            candidate->GetType() == BrowserWindowInterface::TYPE_NORMAL)
          blank = candidate;
        return true;
      });
  ASSERT_TRUE(blank);
  EXPECT_EQ(browser()->GetProfile(), blank->GetProfile());
  EXPECT_TRUE(SpaceIdentity::IsStandalone(blank));
  EXPECT_FALSE(UseShell(blank));
  EXPECT_EQ(1, blank->GetTabStripModel()->count());
  EXPECT_EQ(count, workspace.Spaces().size());
  EXPECT_EQ(browser(), workspace.presented_browser());
  EXPECT_EQ(original, browser()->GetTabStripModel()->GetActiveWebContents());
  CloseBrowserSynchronously(blank);
  EXPECT_EQ(count, workspace.Spaces().size());
}

IN_PROC_BROWSER_TEST_F(ExternalLinkAddressBrowserTest, MacOptionNOpensLookup) {
  auto* view = BrowserView::GetBrowserViewForBrowser(browser());
  NSWindow* window = view->GetWidget()->GetNativeWindow().GetNativeNSWindow();
  [window makeKeyAndOrderFront:nil];
  ASSERT_TRUE(base::test::RunUntil([&] { return window.isKeyWindow; }));
  // A literal backtick must not match. On a US keyboard Option-N produces
  // a dead tilde. Send the AppKit event, not an already-normalized VKEY_N.
  EXPECT_FALSE(view->GetFocusManager()->ProcessAccelerator(ui::Accelerator(
      ui::VKEY_OEM_3, ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN)));
  NSEvent* event =
      [NSEvent keyEventWithType:NSEventTypeKeyDown
                             location:NSZeroPoint
                        modifierFlags:NSEventModifierFlagCommand |
                                      NSEventModifierFlagOption
                            timestamp:NSProcessInfo.processInfo.systemUptime
                         windowNumber:window.windowNumber
                              context:nil
                           characters:@"~"
          charactersIgnoringModifiers:@"n"
                            isARepeat:NO
                              keyCode:45];
  [NSApp postEvent:event atStart:NO];
  BrowserWindowInterface* preview = nullptr;
  ASSERT_TRUE(base::test::RunUntil([&] {
    GlobalBrowserCollection::GetInstance()->ForEach(
        [&](BrowserWindowInterface* candidate) {
          if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP &&
              Editor(candidate)) {
            preview = candidate;
            return false;
          }
          return true;
        });
    return preview != nullptr;
  }));
  EXPECT_EQ(browser()->GetProfile(), preview->GetProfile());
  EXPECT_TRUE(Editor(preview)->GetText().empty());
  // Only a native window resizes its AppKit frame. A headless widget
  // retains its synthetic screen geometry.
  NSWindow* popup =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  NSView* frame = popup.contentView.superview;
  NSButton* address = PreviewButton(frame, @"Edit address");
  NSButton* link = PreviewButton(frame, @"Copy link");
  ASSERT_TRUE(address);
  ASSERT_TRUE(link);
  const NSRect original = popup.frame;
  NSRect narrow = original;
  narrow.size.width = 335;
  [popup setFrame:narrow display:YES];
  const GURL long_host("https://very-long-label-for-an-external-link-test."
                       "another-long-subdomain.example.com/very/long/path");
  UpdateExternalLinkPreviewURL(preview, long_host);
  ASSERT_TRUE(base::test::RunUntil([&] {
    return NSWidth(popup.frame) < NSWidth(original) && !address.hidden &&
           !link.hidden && NSWidth(address.frame) >= 150;
  }));
  EXPECT_EQ(address.lineBreakMode, NSLineBreakByTruncatingHead);
  EXPECT_TRUE([address.title hasSuffix:@"example.com/"]);
  EXPECT_TRUE([address.accessibilityValue
      isEqual:base::SysUTF8ToNSString(long_host.spec())]);
  auto* clipboard = ui::TestClipboard::CreateForCurrentThread();
  [link performClick:nil];
  base::test::TestFuture<std::u16string> copied;
  clipboard->ReadText(ui::ClipboardBuffer::kCopyPaste, std::nullopt,
                      copied.GetCallback());
  EXPECT_EQ(copied.Get(), base::UTF8ToUTF16(long_host.spec()));
  [popup setFrame:original display:YES];
  UpdateExternalLinkPreviewURL(preview, GURL("https://example.com/path"));
  EXPECT_EQ(address.lineBreakMode, NSLineBreakByTruncatingTail);
  CloseBrowserSynchronously(preview);
}

IN_PROC_BROWSER_TEST_F(ExternalLinkAddressBrowserTest,
                       QuickWindowShortcutEditsThenPromotes) {
  ASSERT_TRUE(embedded_test_server()->Start());
  const auto url = embedded_test_server()->GetURL("/title2.html?q=quick");
  auto& workspace = WorkspaceController::Get();
  const auto original = SpaceIdentity::GetId(browser());
  workspace.Create(browser(), "Lookup", false);
  ASSERT_TRUE(base::test::RunUntil([&] {
    auto* active = workspace.presented_browser();
    return active && active != browser() && active->GetWindow()->IsVisible();
  }));
  auto* active = workspace.presented_browser();
  ASSERT_EQ(browser()->GetProfile(), active->GetProfile());
  // Use the source Space even when the profile's previous choice is stale.
  active->GetProfile()->GetPrefs()->SetString("personal.last_active_space",
                                              original);
  const auto count = workspace.Spaces().size();
  auto* tabs = active->GetTabStripModel();
  const int before = tabs->count();
  auto* view = BrowserView::GetBrowserViewForBrowser(active);
  ASSERT_TRUE(view->GetFocusManager()->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_N, ui::EF_PLATFORM_ACCELERATOR | ui::EF_ALT_DOWN)));
  BrowserWindowInterface* preview = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP)
          preview = candidate;
        return true;
      });
  ASSERT_TRUE(preview);
  auto weak = preview->GetWeakPtr();
  EXPECT_EQ(preview->GetProfile(), browser()->GetProfile());
  ASSERT_TRUE(base::test::RunUntil([&] { return Editor(preview); }));
  auto* field = Editor(preview);
  EXPECT_TRUE(field->GetText().empty());
  auto* contents = preview->GetTabStripModel()->GetActiveWebContents();
  EXPECT_TRUE(contents->GetVisibleURL().IsAboutBlank());
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  NSWindow* editor = field->GetWidget()->GetNativeWindow().GetNativeNSWindow();
  ASSERT_NE(editor, window);
  SendCommand(editor, @"o", 31);
  EXPECT_EQ(nil, editor.attachedSheet);
  SendCommand(window, @"o", 31);
  ASSERT_TRUE(weak);
  EXPECT_EQ(tabs->count(), before);
  EXPECT_EQ(nil, window.attachedSheet);
  ASSERT_EQ(field, Editor(preview));
  field->InsertOrReplaceText(base::UTF8ToUTF16(url.spec()));
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return contents->GetLastCommittedURL() == url; }));
  EXPECT_EQ(tabs->count(), before);
  EXPECT_EQ(count, workspace.Spaces().size());
  SendCommand(window, @"o", 31);
  ASSERT_TRUE(base::test::RunUntil([&] { return !weak; }));
  ASSERT_EQ(tabs->count(), before + 1);
  ASSERT_TRUE(content::WaitForLoadStop(tabs->GetActiveWebContents()));
  EXPECT_EQ(tabs->GetActiveWebContents()->GetLastCommittedURL(), url);
  EXPECT_EQ(count, workspace.Spaces().size());
}

IN_PROC_BROWSER_TEST_F(ExternalLinkAddressBrowserTest,
                       CopyCancelAndEditWithoutLeavingPreview) {
  auto* clipboard = ui::TestClipboard::CreateForCurrentThread();
  ASSERT_TRUE(embedded_test_server()->Start());
  const GURL start = embedded_test_server()->GetURL("/title1.html");
  const GURL current = embedded_test_server()->GetURL(
      "/title2.html?escaped=a%2Fb&q=" + std::string(160, 'a') + "#section");
  const GURL next = embedded_test_server()->GetURL("/title1.html?edit=1#new");
  const int before = browser()->GetTabStripModel()->count();
  StartupTabs tabs;
  tabs.emplace_back(start, /*is_untrusted_launch=*/false);
  ASSERT_TRUE(MaybeOpenExternalLinkPreview(tabs, browser()->GetProfile()));
  BrowserWindowInterface* preview = nullptr;
  GlobalBrowserCollection::GetInstance()->ForEach(
      [&](BrowserWindowInterface* candidate) {
        if (candidate->GetType() == BrowserWindowInterface::TYPE_POPUP) {
          preview = candidate;
        }
        return true;
      });
  ASSERT_TRUE(preview);
  EXPECT_FALSE(CommandBar::Show(preview, {}));
  auto* contents = preview->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::NavigateToURL(contents, current));
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  NSView* frame = window.contentView.superview;
  [frame layoutSubtreeIfNeeded];
  NSButton* address = PreviewButton(frame, @"Edit address");
  NSButton* link = PreviewButton(frame, @"Copy link");
  ASSERT_TRUE(address);
  ASSERT_TRUE(link);
  ASSERT_FALSE(link.hidden);
  EXPECT_EQ(address.alignment, NSTextAlignmentLeft);
  EXPECT_EQ(NSMidY(address.frame), NSMidY(link.frame));
  EXPECT_LE(NSMaxX(address.frame), NSMinX(link.frame));
  EXPECT_GT(NSWidth(address.frame), 270);
  NSPoint center = NSMakePoint(NSMidX(link.frame), NSMidY(link.frame));
  EXPECT_EQ([frame hitTest:[frame convertPoint:center toView:frame.superview]],
            link);
  // Drive the native toolbar with a synthetic address, without navigating
  // or sending any login data. The clipboard is isolated by TestClipboard.
  UpdateExternalLinkPreviewURL(preview, GURL("https://a:b@example.com/p#q"));
  [link performClick:nil];
  base::test::TestFuture<std::u16string> direct;
  clipboard->ReadText(ui::ClipboardBuffer::kCopyPaste, std::nullopt,
                      direct.GetCallback());
  EXPECT_EQ(direct.Get(), u"https://example.com/p#q");
  EXPECT_TRUE([address.title isEqualToString:@"https://example.com/p#q"]);
  EXPECT_FALSE(Editor(preview));
  UpdateExternalLinkPreviewURL(preview, GURL("about:blank"));
  EXPECT_FALSE(link.enabled);
  UpdateExternalLinkPreviewURL(preview, current);
  [frame layoutSubtreeIfNeeded];
  EXPECT_EQ(address.lineBreakMode, NSLineBreakByTruncatingTail);
  EXPECT_TRUE(link.enabled);
  [link performClick:nil];
  base::test::TestFuture<std::u16string> exact;
  clipboard->ReadText(ui::ClipboardBuffer::kCopyPaste, std::nullopt,
                      exact.GetCallback());
  EXPECT_EQ(exact.Get(), base::UTF8ToUTF16(current.spec()));
  ASSERT_FALSE(address.hidden);
  EXPECT_GT(NSWidth(address.frame), 40);
  NSPoint point = NSMakePoint(NSMidX(address.frame), NSMidY(address.frame));
  ASSERT_EQ([frame hitTest:[frame convertPoint:point toView:frame.superview]],
            address);
  [address performClick:nil];
  ASSERT_TRUE(Editor(preview));
  auto* field = Editor(preview);
  EXPECT_EQ(field->GetSelectedText(), base::UTF8ToUTF16(current.spec()));
  EXPECT_FALSE(views::TextfieldTestApi(field).GetRenderText()->multiline());
  views::TextfieldTestApi(field).ExecuteTextEditCommand(
      ui::TextEditCommand::COPY);
  base::test::TestFuture<std::u16string> copied;
  clipboard->ReadText(ui::ClipboardBuffer::kCopyPaste, std::nullopt,
                      copied.GetCallback());
  EXPECT_EQ(copied.Get(), base::UTF8ToUTF16(current.spec()));
  field->InsertOrReplaceText(u"discard me");
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_ESCAPE, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil([&] { return !Editor(preview); }));
  EXPECT_EQ(current, contents->GetLastCommittedURL());

  SendCommand(window, @"l", 37);
  ASSERT_TRUE(Editor(preview));
  field = Editor(preview);
  EXPECT_EQ(field->GetSelectedText(), base::UTF8ToUTF16(current.spec()));
  field->InsertOrReplaceText(base::UTF8ToUTF16(next.spec()));
  static_cast<views::View*>(field)->OnKeyPressed(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return contents->GetLastCommittedURL() == next; }));
  EXPECT_EQ(base::SysNSStringToUTF8(address.title),
            next.spec());
  EXPECT_EQ(contents, preview->GetTabStripModel()->GetActiveWebContents());
  EXPECT_EQ(1, preview->GetTabStripModel()->count());
  EXPECT_EQ(before, browser()->GetTabStripModel()->count());
  ASSERT_TRUE(content::WaitForLoadStop(contents));
  auto weak = preview->GetWeakPtr();
  SendCommand(window, @"o", 31);
  ASSERT_TRUE(base::test::RunUntil([&] { return !weak; }));
  ASSERT_EQ(before + 1, browser()->GetTabStripModel()->count());
  auto* opened = browser()->GetTabStripModel()->GetActiveWebContents();
  ASSERT_TRUE(content::WaitForLoadStop(opened));
  EXPECT_EQ(next, opened->GetLastCommittedURL());
}
}  // namespace
}  // namespace personal
