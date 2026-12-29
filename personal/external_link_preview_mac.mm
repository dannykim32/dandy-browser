// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/external_link_preview.h"

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <QuartzCore/QuartzCore.h>

#include <cmath>
#include <utility>

#include "base/apple/scoped_cftyperef.h"
#include "base/strings/sys_string_conversions.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "personal/shell_style.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"
#include "ui/base/clipboard/scoped_clipboard_writer.h"
#include "ui/gfx/mac/coordinate_conversion.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace {
NSColor* Color(SkColor color) {
  return [NSColor colorWithSRGBRed:SkColorGetR(color) / 255.0
                            green:SkColorGetG(color) / 255.0
                             blue:SkColorGetB(color) / 255.0
                            alpha:1.0];
}
NSString* String(std::string_view value) {
  return [[NSString alloc] initWithBytes:value.data()
                                  length:value.size()
                                encoding:NSUTF8StringEncoding] ?: @"";
}

constexpr CGFloat kTrafficLights = 90;
constexpr CGFloat kPickerGap = 12;
constexpr CGFloat kMinimumAddressWidth = 212;
constexpr CGFloat kActionHeight = 34;
constexpr CGFloat kActionHorizontalPadding = 10;
constexpr CGFloat kShortcutGap = 10;
constexpr CGFloat kChevronWidth = 32;
constexpr CGFloat kMaxActionTitleWidth = 170;
}  // namespace

@interface PersonalLinkTitlebarView : NSView
@property(nonatomic, copy) NSString* fullAddress;
@property(nonatomic, copy) NSString* originLabel;
@property(nonatomic, strong) NSButton* addressButton;
@property(nonatomic, strong) NSButton* linkButton;
@property(nonatomic, strong) NSColor* surface;
@property(nonatomic, strong) NSColor* fieldColor;
@property(nonatomic) base::RepeatingClosure editCallback;
@property(nonatomic) CGFloat actionWidth;
- (void)editAddress:(id)sender;
- (void)copyAddress:(id)sender;
- (void)setPreviewURL:(const GURL&)url;
@end

@implementation PersonalLinkTitlebarView
@synthesize fullAddress = _fullAddress;
@synthesize originLabel = _originLabel;
@synthesize addressButton = _addressButton;
@synthesize linkButton = _linkButton;
@synthesize surface = _surface;
@synthesize fieldColor = _fieldColor;
@synthesize editCallback = _editCallback;
@synthesize actionWidth = _actionWidth;

- (NSRect)addressFrame {
  // Reserve the traffic lights and a draggable gap before the Space picker.
  const CGFloat left = kTrafficLights;
  const CGFloat right = NSWidth(self.bounds) - self.actionWidth - kPickerGap;
  return NSMakeRect(left, NSMidY(self.bounds) - kActionHeight / 2,
                    MAX(0, right - left), kActionHeight);
}

- (void)drawRect:(NSRect)dirtyRect {
  [self.surface setFill];
  NSRectFill(self.bounds);
  NSRect field = [self addressFrame];
  if (NSWidth(field) >= 60) {
    [self.fieldColor setFill];
    [[NSBezierPath bezierPathWithRoundedRect:field xRadius:9 yRadius:9] fill];
  }
}

- (void)editAddress:(id)sender {
  if (!_editCallback.is_null())
    _editCallback.Run();
}

- (void)setPreviewURL:(const GURL&)url {
  NSString* label = url.IsAboutBlank() ? @"Quick lookup" : @"Page";
  const bool web = url.is_valid() && url.SchemeIsHTTPOrHTTPS();
  if (web) {
    // Keep escaped paths, queries and fragments intact. Never display or
    // copy embedded credentials into the system clipboard.
    GURL::Replacements strip;
    strip.ClearUsername();
    strip.ClearPassword();
    const GURL clean = url.ReplaceComponents(strip);
    label = String(clean.spec());
    self.originLabel = String(clean.GetWithEmptyPath().spec());
  } else {
    self.originLabel = nil;
  }
  self.fullAddress = label;
  self.addressButton.title = label;
  self.addressButton.accessibilityValue = label;
  self.linkButton.enabled = web;
  self.linkButton.image = [NSImage imageWithSystemSymbolName:@"doc.on.doc"
                                    accessibilityDescription:nil];
  self.needsLayout = YES;
  if (self.superview)
    [self layoutSubtreeIfNeeded];
}

- (CGFloat)minimumPreviewWidth {
  return kTrafficLights + kMinimumAddressWidth + kPickerGap + self.actionWidth;
}

- (void)enforceMinimumWidth {
  NSWindow* window = self.window;
  if (!window || (window.styleMask & NSWindowStyleMaskFullScreen))
    return;
  NSSize minimum = window.minSize;
  minimum.width = MAX(minimum.width, [self minimumPreviewWidth]);
  if (window.minSize.width < minimum.width)
    window.minSize = minimum;
  NSRect frame = window.frame;
  if (NSWidth(frame) < minimum.width) {
    frame.size.width = minimum.width;
    [window setFrame:frame display:YES];
  }
}

- (void)previewResized:(NSNotification*)notification {
  // Views can reset AppKit's constraints, and accessibility clients can set
  // a smaller frame directly. Don't re-enter the resize notification.
  if (NSWidth(self.window.frame) < [self minimumPreviewWidth]) {
    __weak PersonalLinkTitlebarView* weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
      [weakSelf enforceMinimumWidth];
    });
  }
}

- (void)copyAddress:(id)sender {
  if (!self.linkButton.enabled)
    return;
  ui::ScopedClipboardWriter writer(ui::ClipboardBuffer::kCopyPaste);
  writer.WriteText(base::SysNSStringToUTF16(self.fullAddress));
  self.linkButton.image = [NSImage imageWithSystemSymbolName:@"checkmark"
                                    accessibilityDescription:nil];
  NSAccessibilityPostNotificationWithUserInfo(
      self.linkButton, NSAccessibilityAnnouncementRequestedNotification,
      @{NSAccessibilityAnnouncementKey : @"Link copied",
        NSAccessibilityPriorityKey : @(NSAccessibilityPriorityMedium)});
  __weak NSButton* button = self.linkButton;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC),
                 dispatch_get_main_queue(), ^{
    button.image = [NSImage imageWithSystemSymbolName:@"doc.on.doc"
                            accessibilityDescription:nil];
  });
}

- (void)layout {
  [super layout];
  // Keep the controls above the native titlebar, like the original edit
  // button. The remaining surface belongs to AppKit for window dragging.
  NSRect field = [self addressFrame];
  self.addressButton.hidden = NSWidth(field) < 60;
  self.linkButton.hidden = NSWidth(field) < 110 || !self.linkButton.enabled;
  const CGFloat iconWidth = self.linkButton.hidden ? 0 : 32;
  self.addressButton.frame = [self convertRect:NSMakeRect(
      NSMinX(field) + 10, NSMinY(field),
      MAX(0, NSWidth(field) - 18 - iconWidth), kActionHeight)
                                        toView:self.superview];
  // Elide the path first. If even the origin cannot fit, show its end
  // rather than leaving only a misleading prefix of a long hostname.
  const CGFloat originWidth = [self.originLabel sizeWithAttributes:@{
    NSFontAttributeName : self.addressButton.font
  }].width;
  const bool compact = originWidth + 20 > NSWidth(self.addressButton.frame);
  self.addressButton.lineBreakMode = compact ? NSLineBreakByTruncatingHead
                                             : NSLineBreakByTruncatingTail;
  NSString* title = compact && self.originLabel ? self.originLabel
                                                : self.fullAddress;
  if (![self.addressButton.title isEqualToString:title])
    self.addressButton.title = title;
  self.linkButton.frame = [self convertRect:NSMakeRect(
      NSMaxX(field) - iconWidth, NSMinY(field), iconWidth, kActionHeight)
                                     toView:self.superview];
}
@end

@interface PersonalLinkActionView : NSView {
 @private
  base::RepeatingClosure _openCallback;
  base::RepeatingClosure _menuCallback;
  NSString* _spaceName;
  NSColor* _inkColor;
  NSColor* _mutedColor;
  NSColor* _backgroundColor;
  NSButton* _openButton;
  NSButton* _menuButton;
  base::apple::ScopedCFTypeRef<CTLineRef> _titleLine;
  base::apple::ScopedCFTypeRef<CTLineRef> _shortcutLine;
  CGFloat _titleWidth;
  CGFloat _dividerX;
  id _shortcutMonitor;
  BOOL _expanded;
}
- (instancetype)initWithSpaceName:(NSString*)spaceName
                          inkColor:(NSColor*)inkColor
                        mutedColor:(NSColor*)mutedColor
                   backgroundColor:(NSColor*)backgroundColor
                      openCallback:(base::RepeatingClosure)openCallback
                      menuCallback:(base::RepeatingClosure)menuCallback;
@property(nonatomic, weak) NSWindow* addressEditor;
- (void)setActionEnabled:(BOOL)enabled;
- (void)setMenuExpanded:(BOOL)expanded;
- (void)installShortcutsForWindow:(NSWindow*)window
                        titlebar:(PersonalLinkTitlebarView*)titlebar;
@end

@implementation PersonalLinkActionView
@synthesize addressEditor = _addressEditor;
- (instancetype)initWithSpaceName:(NSString*)spaceName
                          inkColor:(NSColor*)inkColor
                        mutedColor:(NSColor*)mutedColor
                   backgroundColor:(NSColor*)backgroundColor
                      openCallback:(base::RepeatingClosure)openCallback
                      menuCallback:(base::RepeatingClosure)menuCallback {
  if ((self = [super initWithFrame:NSMakeRect(0, 0, 236, 30)])) {
    _openCallback = std::move(openCallback);
    _menuCallback = std::move(menuCallback);
    _spaceName = [spaceName copy];
    _inkColor = inkColor;
    _mutedColor = mutedColor;
    _backgroundColor = backgroundColor;
    NSDictionary* prefixStyle = @{
      NSFontAttributeName : [NSFont systemFontOfSize:13],
      NSForegroundColorAttributeName : _mutedColor
    };
    auto* title = [[NSMutableAttributedString alloc]
        initWithString:@"Open in " attributes:prefixStyle];
    [title appendAttributedString:[[NSAttributedString alloc]
        initWithString:_spaceName
            attributes:@{
              NSFontAttributeName : [NSFont systemFontOfSize:13
                                                 weight:NSFontWeightSemibold],
              NSForegroundColorAttributeName : _inkColor
            }]];
    _titleLine.reset(CTLineCreateWithAttributedString(
        (__bridge CFAttributedStringRef)title));
    if (CTLineGetTypographicBounds(_titleLine.get(), nullptr, nullptr, nullptr) >
        kMaxActionTitleWidth) {
      auto* ellipsis = [[NSAttributedString alloc]
          initWithString:@"…" attributes:prefixStyle];
      base::apple::ScopedCFTypeRef<CTLineRef> token(
          CTLineCreateWithAttributedString(
              (__bridge CFAttributedStringRef)ellipsis));
      _titleLine.reset(CTLineCreateTruncatedLine(
          _titleLine.get(), kMaxActionTitleWidth, kCTLineTruncationEnd,
          token.get()));
    }
    _titleWidth = std::ceil(CTLineGetTypographicBounds(
        _titleLine.get(), nullptr, nullptr, nullptr));
    auto* shortcut = [[NSAttributedString alloc]
        initWithString:@"⌘O" attributes:prefixStyle];
    _shortcutLine.reset(CTLineCreateWithAttributedString(
        (__bridge CFAttributedStringRef)shortcut));
    const CGFloat shortcutWidth = std::ceil(CTLineGetTypographicBounds(
        _shortcutLine.get(), nullptr, nullptr, nullptr));
    _dividerX = kActionHorizontalPadding + _titleWidth + kShortcutGap +
                shortcutWidth + kActionHorizontalPadding;
    self.frame = NSMakeRect(0, 0, _dividerX + kChevronWidth, kActionHeight);
    _openButton = [[NSButton alloc]
        initWithFrame:NSMakeRect(0, 0, _dividerX, kActionHeight)];
    _openButton.title = @"";
    _openButton.bordered = NO;
    _openButton.target = self;
    _openButton.action = @selector(openLink:);
    _openButton.keyEquivalent = @"o";
    _openButton.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    _openButton.accessibilityLabel =
        [@"Open in " stringByAppendingString:_spaceName];
    [self addSubview:_openButton];
    _menuButton = [[NSButton alloc]
        initWithFrame:NSMakeRect(_dividerX, 0, kChevronWidth, kActionHeight)];
    _menuButton.title = @"";
    _menuButton.bordered = NO;
    _menuButton.target = self;
    _menuButton.action = @selector(toggleMenu:);
    _menuButton.accessibilityLabel = @"Choose destination space";
    [self addSubview:_menuButton];
  }
  return self;
}

- (void)drawRect:(NSRect)dirtyRect {
  NSRect bounds = self.bounds;
  NSBezierPath* outline =
      [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(bounds, 0.5, 0.5)
                                    xRadius:8
                                    yRadius:8];
  [_backgroundColor setFill];
  [outline fill];
  [[[NSColor blackColor] colorWithAlphaComponent:0.13] setStroke];
  outline.lineWidth = 1;
  [outline stroke];
  if (_expanded) {
    // The popup starts immediately below this view. Remove the action's
    // rounded lower corners and lower stroke while keeping its top shape.
    [_backgroundColor setFill];
    NSRectFill(NSMakeRect(0.5, 0, NSWidth(bounds) - 1, 8));
    NSBezierPath* lowerSides = [NSBezierPath bezierPath];
    [lowerSides moveToPoint:NSMakePoint(0.5, 0)];
    [lowerSides lineToPoint:NSMakePoint(0.5, 8)];
    [lowerSides moveToPoint:NSMakePoint(NSWidth(bounds) - 0.5, 0)];
    [lowerSides lineToPoint:NSMakePoint(NSWidth(bounds) - 0.5, 8)];
    [[[NSColor blackColor] colorWithAlphaComponent:0.13] setStroke];
    lowerSides.lineWidth = 1;
    [lowerSides stroke];
  }

  // Center the actual glyph outlines, with one baseline for title and shortcut.
  // Font line boxes and text chevrons have different optical centers.
  const CGRect titleInk = CTLineGetBoundsWithOptions(
      _titleLine.get(), kCTLineBoundsUseGlyphPathBounds);
  const CGRect shortcutInk = CTLineGetBoundsWithOptions(
      _shortcutLine.get(), kCTLineBoundsUseGlyphPathBounds);
  const CGFloat baseline = NSMidY(bounds) -
      CGRectGetMidY(CGRectUnion(titleInk, shortcutInk));
  CGContextRef context = NSGraphicsContext.currentContext.CGContext;
  CGContextSaveGState(context);
  CGContextSetTextMatrix(context, CGAffineTransformIdentity);
  CGContextSetTextPosition(context, kActionHorizontalPadding, baseline);
  CTLineDraw(_titleLine.get(), context);
  CGContextSetTextPosition(context,
      kActionHorizontalPadding + _titleWidth + kShortcutGap, baseline);
  CTLineDraw(_shortcutLine.get(), context);
  CGContextRestoreGState(context);
  NSBezierPath* divider = [NSBezierPath bezierPath];
  [divider moveToPoint:NSMakePoint(_dividerX, NSMidY(bounds) - 9)];
  [divider lineToPoint:NSMakePoint(_dividerX, NSMidY(bounds) + 9)];
  [_mutedColor setStroke];
  divider.lineWidth = 0.5;
  [divider stroke];
  const CGFloat chevronX = NSMidX(_menuButton.frame);
  const CGFloat chevronY = NSMidY(_menuButton.frame);
  const CGFloat direction = _expanded ? -1 : 1;
  NSBezierPath* chevron = [NSBezierPath bezierPath];
  [chevron moveToPoint:NSMakePoint(chevronX - 3, chevronY + direction * 1.5)];
  [chevron lineToPoint:NSMakePoint(chevronX, chevronY - direction * 1.5)];
  [chevron lineToPoint:NSMakePoint(chevronX + 3, chevronY + direction * 1.5)];
  chevron.lineWidth = 1.4;
  chevron.lineCapStyle = NSLineCapStyleRound;
  chevron.lineJoinStyle = NSLineJoinStyleRound;
  [_inkColor setStroke];
  [chevron stroke];
}

- (void)openLink:(id)sender {
  if (!_openCallback.is_null())
    _openCallback.Run();
}

- (void)toggleMenu:(id)sender {
  if (!_menuCallback.is_null())
    _menuCallback.Run();
}

- (void)setActionEnabled:(BOOL)enabled {
  _openButton.enabled = enabled;
  _menuButton.enabled = enabled;
  self.alphaValue = enabled ? 1 : 0.55;
}

- (void)setMenuExpanded:(BOOL)expanded {
  _expanded = expanded;
  [self setNeedsDisplay:YES];
}

- (void)installShortcutsForWindow:(NSWindow*)window
                        titlebar:(PersonalLinkTitlebarView*)titlebar {
  NSInteger windowNumber = window.windowNumber;
  __weak PersonalLinkActionView* weakAction = self;
  __weak PersonalLinkTitlebarView* weakTitlebar = titlebar;
  NSEvent* (^handleKey)(NSEvent*) = ^NSEvent*(NSEvent* event) {
    PersonalLinkActionView* action = weakAction;
    NSWindow* editor = action.addressEditor;
    const bool editing = editor && event.windowNumber == editor.windowNumber;
    if (!action || (!editing && event.windowNumber != windowNumber))
      return event;
    NSUInteger modifiers = event.modifierFlags &
        (NSEventModifierFlagCommand | NSEventModifierFlagControl |
         NSEventModifierFlagOption | NSEventModifierFlagShift);
    NSString* key = event.charactersIgnoringModifiers.lowercaseString;
    if ([key isEqualToString:@"l"] &&
        (modifiers == NSEventModifierFlagCommand ||
         modifiers == NSEventModifierFlagControl)) {
      [weakTitlebar editAddress:nil];
      return nil;
    }
    if ([key isEqualToString:@"o"] && modifiers == NSEventModifierFlagCommand) {
      // A blank lookup has no destination. Keep the shortcut from falling
      // through to Chromium's Open File command while the button is disabled.
      if (!editing && action->_openButton.enabled)
        [action openLink:nil];
      return nil;
    }
    return event;
  };
  _shortcutMonitor =
      [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                           handler:handleKey];
}

- (void)dealloc {
  if (_shortcutMonitor)
    [NSEvent removeMonitor:_shortcutMonitor];
}
@end

PersonalLinkActionView* ActionView(NSWindow* window) {
  if (!window)
    return nil;
  for (NSTitlebarAccessoryViewController* controller in
       window.titlebarAccessoryViewControllers) {
    for (NSView* child in controller.view.subviews) {
      if ([child isKindOfClass:[PersonalLinkActionView class]])
        return static_cast<PersonalLinkActionView*>(child);
    }
  }
  return nil;
}

namespace personal {
bool IsQuickLookupDeadKey(BrowserWindowInterface* source) {
  NSEvent* event = NSApp.currentEvent;
  if (event.type != NSEventTypeKeyDown ||
      event.window !=
          source->GetWindow()->GetNativeWindow().GetNativeNSWindow()) {
    return false;
  }
  return
      [event.charactersIgnoringModifiers.lowercaseString isEqualToString:@"n"];
}

void StyleExternalLinkPreviewWindow(BrowserWindowInterface* preview,
                                    const Space& space,
                                    const ShellPalette& palette,
                                    const GURL& url,
                                    base::RepeatingClosure edit_callback,
                                    base::RepeatingClosure open_callback,
                                    base::RepeatingClosure menu_callback) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  if (!window)
    return;
  auto* toolbar = [[NSToolbar alloc] initWithIdentifier:@"PersonalLinkPreview"];
  toolbar.allowsUserCustomization = NO;
  toolbar.showsBaselineSeparator = NO;
  window.toolbarStyle = NSWindowToolbarStyleUnified;
  window.toolbar = toolbar;
  NSView* frame = window.contentView.superview;
  const CGFloat height =
      NSHeight(frame.bounds) - NSHeight(window.contentView.bounds);
  if (height <= 0)
    return;
  auto* titlebar = [[PersonalLinkTitlebarView alloc]
      initWithFrame:NSMakeRect(0, NSMaxY(frame.bounds) - height,
                               NSWidth(frame.bounds), height)];
  titlebar.autoresizingMask = NSViewWidthSizable | NSViewMinYMargin;
  titlebar.surface = Color(palette.surface);
  titlebar.fieldColor = Color(palette.selected);
  titlebar.editCallback = std::move(edit_callback);
  auto* address = [NSButton buttonWithTitle:@""
                                    target:titlebar
                                    action:@selector(editAddress:)];
  address.autoresizingMask = NSViewMinYMargin;
  address.bordered = NO;
  address.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
  address.alignment = NSTextAlignmentLeft;
  address.baseWritingDirection = NSWritingDirectionLeftToRight;
  address.lineBreakMode = NSLineBreakByTruncatingTail;
  address.contentTintColor = Color(palette.ink);
  address.toolTip = @"Edit or copy address (⌘L)";
  address.accessibilityLabel = @"Edit address";
  titlebar.addressButton = address;
  auto* link = [NSButton buttonWithTitle:@""
                                  target:titlebar
                                  action:@selector(copyAddress:)];
  link.bordered = NO;
  link.imagePosition = NSImageOnly;
  link.contentTintColor = Color(palette.muted);
  link.toolTip = @"Copy link";
  link.accessibilityLabel = @"Copy link";
  link.autoresizingMask = NSViewMinYMargin;
  titlebar.linkButton = link;
  [titlebar setPreviewURL:url];
  [frame addSubview:titlebar positioned:NSWindowBelow relativeTo:nil];
  window.titleVisibility = NSWindowTitleHidden;
  auto* accessory = [[NSTitlebarAccessoryViewController alloc] init];
  auto* action = [[PersonalLinkActionView alloc]
      initWithSpaceName:String(space.DisplayName())
               inkColor:NSColor.whiteColor
             mutedColor:Color(0xffd3eee6)
        backgroundColor:Color(0xff115846)
           openCallback:std::move(open_callback)
           menuCallback:std::move(menu_callback)];
  // Center the action and address in the same unified toolbar.
  auto* wrapper = [[NSView alloc]
      initWithFrame:NSMakeRect(0, 0, NSWidth(action.frame) + 11, height)];
  [action setFrameOrigin:NSMakePoint(0, (height - kActionHeight) / 2)];
  titlebar.actionWidth = NSWidth(wrapper.frame);
  [wrapper addSubview:action];
  accessory.view = wrapper;
  accessory.layoutAttribute = NSLayoutAttributeRight;
  [window addTitlebarAccessoryViewController:accessory];
  [frame addSubview:address positioned:NSWindowAbove relativeTo:nil];
  [frame addSubview:link positioned:NSWindowAbove relativeTo:nil];
  [titlebar enforceMinimumWidth];
  [NSNotificationCenter.defaultCenter addObserver:titlebar
                                         selector:@selector(previewResized:)
                                             name:NSWindowDidResizeNotification
                                           object:window];
  titlebar.needsLayout = YES;
  [titlebar layoutSubtreeIfNeeded];
  [action installShortcutsForWindow:window titlebar:titlebar];
}

void UpdateExternalLinkPreviewURL(BrowserWindowInterface* preview,
                                   const GURL& url) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  for (NSView* view in window.contentView.superview.subviews) {
    if (![view isKindOfClass:[PersonalLinkTitlebarView class]])
      continue;
    auto* titlebar = static_cast<PersonalLinkTitlebarView*>(view);
    [titlebar setPreviewURL:url];
    return;
  }
}

void SetExternalLinkPreviewEditor(BrowserWindowInterface* preview,
                                  views::Widget* editor) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  ActionView(window).addressEditor = editor->GetNativeWindow().GetNativeNSWindow();
}

void SetExternalLinkPreviewActionEnabled(BrowserWindowInterface* preview,
                                         bool enabled) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  [ActionView(window) setActionEnabled:enabled];
}

void SetExternalLinkPreviewMenuExpanded(BrowserWindowInterface* preview,
                                        bool expanded) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  [ActionView(window) setMenuExpanded:expanded];
}

void StyleExternalLinkPreviewMenu(views::Widget* menu) {
  NSWindow* window = menu->GetNativeWindow().GetNativeNSWindow();
  window.hasShadow = NO;
  window.contentView.wantsLayer = YES;
  window.contentView.layer.cornerRadius = 8;
  window.contentView.layer.maskedCorners =
      kCALayerMinXMinYCorner | kCALayerMaxXMinYCorner;
  window.contentView.layer.masksToBounds = YES;
}

gfx::Rect ExternalLinkPreviewActionBounds(BrowserWindowInterface* preview) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  PersonalLinkActionView* action = ActionView(window);
  if (!action)
    return {};
  NSRect inWindow = [action convertRect:action.bounds toView:nil];
  NSRect onScreen = [window convertRectToScreen:inWindow];
  return gfx::ScreenRectFromNSRect(onScreen);
}
}  // namespace personal
