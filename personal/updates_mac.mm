// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/updates.h"

#import <AppKit/AppKit.h>

#include "base/command_line.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/sys_string_conversions.h"
#include "base/version.h"

// Narrow dynamic interface to Sparkle 2.11.0. Avoid linking an updater into
// Chromium helpers, local test binaries, or builds without the release kit.
@protocol DandyUpdateItem
@property(nonatomic, readonly) NSString* versionString;
@end

@protocol DandySparkleUpdater
- (void)checkForUpdatesInBackground;
@property(nonatomic) BOOL automaticallyChecksForUpdates;
@property(nonatomic) BOOL automaticallyDownloadsUpdates;
@property(nonatomic, readonly) BOOL canCheckForUpdates;
@end

@protocol DandySparkleController
- (instancetype)initWithStartingUpdater:(BOOL)start
                        updaterDelegate:(id)delegate
                     userDriverDelegate:(id)driver;
- (void)checkForUpdates:(id)sender;
@property(nonatomic, readonly) id<DandySparkleUpdater> updater;
@end

@interface DandyUpdateDelegate : NSObject
@property(nonatomic, copy) void (^install)(void);
@property(nonatomic, copy) NSString* pendingBuild;
@end

namespace {
NSString* const kLastUpdateBuild = @"DandyLastUpdateBuild";

NSString* Build() {
  return [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"];
}

base::RepeatingClosureList& Listeners() {
  static base::NoDestructor<base::RepeatingClosureList> callbacks;
  return *callbacks;
}
struct UpdateSession {
  DandyUpdateDelegate* delegate = nil;
  id<DandySparkleController> controller = nil;
};
UpdateSession& Session() {
  static base::NoDestructor<UpdateSession> session;
  return *session;
}
void Start() {
  NSBundle* app = NSBundle.mainBundle;
  auto* command = base::CommandLine::ForCurrentProcess();
  if (![app objectForInfoDictionaryKey:@"SUPublicEDKey"] ||
      ![app objectForInfoDictionaryKey:@"SUFeedURL"] ||
      command->HasSwitch("headless") || command->HasSwitch("user-data-dir") ||
      command->HasSwitch("test-type") || command->HasSwitch("enable-automation"))
    return;
  NSURL* path = [app.privateFrameworksURL
      URLByAppendingPathComponent:@"Sparkle.framework"];
  NSBundle* framework = [NSBundle bundleWithURL:path];
  if (![framework load])
    return;
  Class cls = [framework classNamed:@"SPUStandardUpdaterController"];
  if (![cls instancesRespondToSelector:
                @selector(initWithStartingUpdater:updaterDelegate:userDriverDelegate:)])
    return;
  auto& session = Session();
  session.delegate = [[DandyUpdateDelegate alloc] init];
  session.controller =
      [(id<DandySparkleController>)[cls alloc]
          initWithStartingUpdater:YES
                  updaterDelegate:session.delegate
               userDriverDelegate:nil];

  // An older verified update may already be queued for normal quit. Leave
  // that transaction to Sparkle, then check once on the first upgraded
  // launch so a newer release need not wait for the next scheduled check.
  auto updater = session.controller.updater;
  if (!updater || !Build())
    return;
  NSUserDefaults* defaults = NSUserDefaults.standardUserDefaults;
  NSString* previous = [defaults stringForKey:kLastUpdateBuild];
  [defaults setObject:Build() forKey:kLastUpdateBuild];
  if (previous && updater.automaticallyChecksForUpdates &&
      [Build() compare:previous options:NSNumericSearch] == NSOrderedDescending) {
    [updater checkForUpdatesInBackground];
  }
}
}  // namespace

@implementation DandyUpdateDelegate
@synthesize install = _install;
@synthesize pendingBuild = _pendingBuild;
// Sparkle supplies this block only after staging the verified update. It
// still installs on normal quit. A canceled termination may be retried.
- (BOOL)updater:(id)updater
    willInstallUpdateOnQuit:(id<DandyUpdateItem>)item
 immediateInstallationBlock:(void (^)(void))install {
  self.pendingBuild = item.versionString;
  self.install = install;
  Listeners().Notify();
  return YES;
}
- (void)updater:(id)updater didAbortWithError:(NSError*)error {
  self.pendingBuild = nil;
  self.install = nil;
  Listeners().Notify();
}
@end

namespace personal::updates {
base::CallbackListSubscription Observe(base::RepeatingClosure callback) {
  static dispatch_once_t once;
  dispatch_once(&once, ^{ Start(); });
  return Listeners().Add(std::move(callback));
}
bool Available() {
  return Session().controller != nil;
}
bool Ready() {
  return Session().delegate.install != nil;
}
std::u16string InstalledBuild() {
  return Build() ? base::SysNSStringToUTF16(Build()) : std::u16string();
}
std::u16string RestartLabel() {
  NSString* pending = Session().delegate.pendingBuild;
  if (pending) {
    // The third build component is the Dandy beta sequence number.
    base::Version build(base::SysNSStringToUTF8(pending));
    if (build.IsValid() && build.components().size() == 3) {
      return u"Restart for Beta " +
             base::NumberToString16(build.components().back());
    }
  }
  return u"Restart to update";
}
bool Automatic() {
  return Session().controller.updater.automaticallyChecksForUpdates;
}
void SetAutomatic(bool enabled) {
  auto updater = Session().controller.updater;
  updater.automaticallyChecksForUpdates = enabled;
  updater.automaticallyDownloadsUpdates = enabled;
  // Phishing list updates pause while app updates are off.
  Listeners().Notify();
}
bool Check() {
  if (!Session().controller.updater.canCheckForUpdates)
    return false;
  [Session().controller checkForUpdates:nil];
  return true;
}
void Restart() {
  auto install = Session().delegate.install;
  if (install)
    install();
}
}  // namespace personal::updates
