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
@property(nonatomic, copy) NSString* host;
@property(nonatomic) CGFloat actionWidth;
@property(nonatomic, strong) NSColor* leadingColor;
@property(nonatomic, strong) NSColor* trailingColor;
@property(nonatomic, strong) NSColor* inkColor;
@end

@implementation PersonalLinkTitlebarView
@synthesize spaceName = _spaceName;
@synthesize icon = _icon;
@synthesize host = _host;
@synthesize actionWidth = _actionWidth;
@synthesize leadingColor = _leadingColor;
@synthesize trailingColor = _trailingColor;
@synthesize inkColor = _inkColor;

- (void)drawRect:(NSRect)dirtyRect {
  NSRect bounds = self.bounds;
  NSGradient* gradient =
      [[NSGradient alloc] initWithStartingColor:self.leadingColor
                                    endingColor:self.trailingColor];
  [gradient drawInRect:bounds angle:0];

  NSMutableParagraphStyle* chipStyle = [[NSMutableParagraphStyle alloc] init];
  chipStyle.lineBreakMode = NSLineBreakByTruncatingTail;
  NSDictionary* chipText = @{
    NSFontAttributeName : [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold],
    NSForegroundColorAttributeName : self.inkColor,
    NSParagraphStyleAttributeName : chipStyle
  };
  CGFloat chipWidth =
      MIN(170, [self.spaceName sizeWithAttributes:chipText].width + 44);
  NSRect chip = NSMakeRect(80, (NSHeight(bounds) - 24) / 2, chipWidth, 24);
  [[[NSColor whiteColor] colorWithAlphaComponent:0.45] setFill];
  [[NSBezierPath bezierPathWithRoundedRect:chip xRadius:12 yRadius:12] fill];
  [self.icon drawInRect:NSMakeRect(NSMinX(chip) + 9, NSMidY(chip) - 8, 16, 16)];
  const CGFloat chipHeight = [self.spaceName sizeWithAttributes:chipText].height;
  [self.spaceName drawInRect:NSMakeRect(NSMinX(chip) + 32,
                                        NSMidY(chip) - chipHeight / 2,
                                        NSWidth(chip) - 40, chipHeight)
               withAttributes:chipText];

  // Preserve the window center while keeping long names out of the host.
  const CGFloat inset = MAX(NSMaxX(chip), self.actionWidth) + 12;
  const CGFloat hostWidth = MIN(270, NSWidth(bounds) - 2 * inset);
  if (hostWidth >= 100) {
    NSMutableParagraphStyle* centered = [[NSMutableParagraphStyle alloc] init];
    centered.alignment = NSTextAlignmentCenter;
    centered.lineBreakMode = NSLineBreakByTruncatingMiddle;
    NSDictionary* hostText = @{
      NSFontAttributeName : [NSFont systemFontOfSize:13 weight:NSFontWeightMedium],
      NSForegroundColorAttributeName : self.inkColor,
      NSParagraphStyleAttributeName : centered
    };
    const CGFloat hostHeight = [self.host sizeWithAttributes:hostText].height;
    [self.host drawInRect:NSMakeRect(NSMidX(bounds) - hostWidth / 2,
                                     NSMidY(bounds) - hostHeight / 2,
                                     hostWidth, hostHeight)
          withAttributes:hostText];
  }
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
- (void)setActionEnabled:(BOOL)enabled;
- (void)setMenuExpanded:(BOOL)expanded;
- (void)installShortcutForWindow:(NSWindow*)window;
@end

@implementation PersonalLinkActionView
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

- (void)installShortcutForWindow:(NSWindow*)window {
  NSInteger windowNumber = window.windowNumber;
  __weak PersonalLinkActionView* weakAction = self;
  _shortcutMonitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                  handler:^NSEvent*(NSEvent* event) {
                                    if (event.windowNumber != windowNumber)
                                      return event;
                                    NSUInteger modifiers = event.modifierFlags &
                                        (NSEventModifierFlagCommand |
                                         NSEventModifierFlagControl |
                                         NSEventModifierFlagOption |
                                         NSEventModifierFlagShift);
                                    if (modifiers != NSEventModifierFlagCommand ||
                                        ![[event.charactersIgnoringModifiers
                                            lowercaseString] isEqualToString:@"o"])
                                      return event;
                                    PersonalLinkActionView* action = weakAction;
                                    if (!action || !action->_openButton.enabled)
                                      return event;
                                    [action openLink:nil];
                                    return nil;
                                  }];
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
void StyleExternalLinkPreviewWindow(BrowserWindowInterface* preview,
                                    const Space& space,
                                    const ShellPalette& palette,
                                    std::string_view host,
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
  titlebar.icon = gfx::NSImageFromImageSkia(
      gfx::CreateVectorIcon(SpaceVectorIcon(space), 16, palette.ink));
  titlebar.host = String(host);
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
  [action installShortcutForWindow:window];
}

void UpdateExternalLinkPreviewHost(BrowserWindowInterface* preview,
                                   std::string_view host) {
  NSWindow* window =
      preview->GetWindow()->GetNativeWindow().GetNativeNSWindow();
  for (NSView* view in window.contentView.superview.subviews) {
    if (![view isKindOfClass:[PersonalLinkTitlebarView class]])
      continue;
    auto* titlebar = static_cast<PersonalLinkTitlebarView*>(view);
    titlebar.host = String(host);
    titlebar.needsDisplay = YES;
    return;
  }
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
