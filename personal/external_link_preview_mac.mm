// Copyright 2026 Personal Chromium Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/external_link_preview.h"

#import <AppKit/AppKit.h>
#import <CoreText/CoreText.h>
#import <QuartzCore/QuartzCore.h>

#include <cmath>
#include <utility>

#include "base/apple/scoped_cftyperef.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "personal/shell_style.h"
#include "personal/space_icon.h"
#include "personal/workspace.h"
#include "ui/base/base_window.h"
#include "ui/gfx/image/image_skia.h"
#include "ui/gfx/image/image_skia_util_mac.h"
#include "ui/gfx/mac/coordinate_conversion.h"
#include "ui/gfx/native_ui_types.h"
#include "ui/gfx/paint_vector_icon.h"
#include "ui/views/widget/widget.h"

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

constexpr CGFloat kActionHeight = 30;
constexpr CGFloat kActionHorizontalPadding = 10;
constexpr CGFloat kShortcutGap = 14;
constexpr CGFloat kChevronWidth = 32;
constexpr CGFloat kMaxActionTitleWidth = 170;
}  // namespace

@interface PersonalLinkTitlebarView : NSView
@property(nonatomic, copy) NSString* spaceName;
@property(nonatomic, strong) NSImage* icon;
@property(nonatomic, strong) NSButton* addressButton;
@property(nonatomic) base::RepeatingClosure editCallback;
@property(nonatomic) CGFloat actionWidth;
@property(nonatomic, strong) NSColor* leadingColor;
@property(nonatomic, strong) NSColor* trailingColor;
@property(nonatomic, strong) NSColor* inkColor;
- (void)editAddress:(id)sender;
@end

@implementation PersonalLinkTitlebarView
@synthesize spaceName = _spaceName;
@synthesize icon = _icon;
@synthesize addressButton = _addressButton;
@synthesize editCallback = _editCallback;
@synthesize actionWidth = _actionWidth;
@synthesize leadingColor = _leadingColor;
@synthesize trailingColor = _trailingColor;
@synthesize inkColor = _inkColor;

- (NSDictionary*)chipText {
  NSMutableParagraphStyle* chipStyle = [[NSMutableParagraphStyle alloc] init];
  chipStyle.lineBreakMode = NSLineBreakByTruncatingTail;
  return @{
    NSFontAttributeName : [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold],
    NSForegroundColorAttributeName : self.inkColor,
    NSParagraphStyleAttributeName : chipStyle
  };
}

- (NSRect)chipFrame {
  const CGFloat width =
      MIN(170, [self.spaceName sizeWithAttributes:[self chipText]].width + 44);
  return NSMakeRect(80, NSMidY(self.bounds) - 12, width, 24);
}

- (void)drawRect:(NSRect)dirtyRect {
  NSRect bounds = self.bounds;
  NSGradient* gradient =
      [[NSGradient alloc] initWithStartingColor:self.leadingColor
                                    endingColor:self.trailingColor];
  [gradient drawInRect:bounds angle:0];

  NSDictionary* chipText = [self chipText];
  NSRect chip = [self chipFrame];
  [[[NSColor whiteColor] colorWithAlphaComponent:0.45] setFill];
  [[NSBezierPath bezierPathWithRoundedRect:chip xRadius:12 yRadius:12] fill];
  [self.icon drawInRect:NSMakeRect(NSMinX(chip) + 9, NSMidY(chip) - 8, 16, 16)];
  const CGFloat chipHeight = [self.spaceName sizeWithAttributes:chipText].height;
  [self.spaceName drawInRect:NSMakeRect(NSMinX(chip) + 32,
                                        NSMidY(chip) - chipHeight / 2,
                                        NSWidth(chip) - 40, chipHeight)
               withAttributes:chipText];
}

- (void)editAddress:(id)sender {
  if (!_editCallback.is_null())
    _editCallback.Run();
}

- (void)layout {
  [super layout];
  // The gradient sits behind the native title bar. Keep only the address
  // button above it, leaving the rest draggable and the window controls live.
  const CGFloat left = NSMaxX([self chipFrame]) + 12;
  const CGFloat right = NSWidth(self.bounds) - self.actionWidth - 12;
  const CGFloat width = MAX(0, MIN(270, right - left));
  const CGFloat x = MAX(left, MIN(NSMidX(self.bounds) - width / 2, right - width));
  self.addressButton.hidden = width < 44;
  self.addressButton.frame = [self convertRect:NSMakeRect(
      x, NSMidY(self.bounds) - kActionHeight / 2, width, kActionHeight)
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
                                    std::string_view host,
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
  window.toolbarStyle = NSWindowToolbarStyleUnifiedCompact;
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
  titlebar.spaceName = String(space.DisplayName());
  titlebar.icon = gfx::NSImageFromImageSkia(gfx::CreateVectorIcon(
      SpaceVectorIcon(space), 16, SpaceInk(space, palette.surface)));
  titlebar.editCallback = std::move(edit_callback);
  auto* address = [NSButton buttonWithTitle:String(host)
                                    target:titlebar
                                    action:@selector(editAddress:)];
  address.autoresizingMask = NSViewMinYMargin;
  address.bordered = NO;
  address.font = [NSFont systemFontOfSize:13 weight:NSFontWeightMedium];
  address.lineBreakMode = NSLineBreakByTruncatingMiddle;
  address.contentTintColor = Color(palette.ink);
  address.toolTip = @"Edit or copy address (⌘L)";
  address.accessibilityLabel = @"Edit address";
  address.accessibilityValue = String(host);
  titlebar.addressButton = address;
  titlebar.leadingColor = Color(palette.surface);
  titlebar.trailingColor = Color(palette.selected);
  titlebar.inkColor = Color(palette.ink);
  [frame addSubview:titlebar positioned:NSWindowBelow relativeTo:nil];
  window.titleVisibility = NSWindowTitleHidden;
  auto* accessory = [[NSTitlebarAccessoryViewController alloc] init];
  auto* action = [[PersonalLinkActionView alloc]
      initWithSpaceName:String(space.DisplayName())
               inkColor:Color(palette.ink)
             mutedColor:Color(palette.muted)
        backgroundColor:Color(palette.selected)
           openCallback:std::move(open_callback)
           menuCallback:std::move(menu_callback)];
  // Match the unified toolbar's full height so the action's center agrees
  // with the traffic lights, space badge and hostname.
  auto* wrapper = [[NSView alloc]
      initWithFrame:NSMakeRect(0, 0, NSWidth(action.frame) + 11, height)];
  [action setFrameOrigin:NSMakePoint(0, (height - kActionHeight) / 2)];
  titlebar.actionWidth = NSWidth(wrapper.frame);
  [wrapper addSubview:action];
  accessory.view = wrapper;
  accessory.layoutAttribute = NSLayoutAttributeRight;
  [window addTitlebarAccessoryViewController:accessory];
  [frame addSubview:address positioned:NSWindowAbove relativeTo:nil];
  titlebar.needsLayout = YES;
  [titlebar layoutSubtreeIfNeeded];
  [action installShortcutsForWindow:window titlebar:titlebar];
}

void UpdateExternalLinkPreviewHost(BrowserWindowInterface* preview,
                                   std::string_view host) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  for (NSView* view in window.contentView.superview.subviews) {
    if (![view isKindOfClass:[PersonalLinkTitlebarView class]])
      continue;
    auto* titlebar = static_cast<PersonalLinkTitlebarView*>(view);
    titlebar.addressButton.title = String(host);
    titlebar.addressButton.accessibilityValue = String(host);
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
