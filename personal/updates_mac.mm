// Copyright 2026 Dandy Browser Authors.
// SPDX-License-Identifier: MPL-2.0
#include "personal/updates.h"

#import <AppKit/AppKit.h>

#include "base/command_line.h"
#include "base/no_destructor.h"

// Narrow dynamic interface to Sparkle 2.11.0. Avoid linking an updater into
// Chromium helpers, local test binaries, or builds without the release kit.
@protocol DandySparkleUpdater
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
@end

namespace {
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
}
}  // namespace

@implementation DandyUpdateDelegate
@synthesize install = _install;
// Sparkle supplies this block only after staging the verified update. It
// still installs on normal quit. A canceled termination may be retried.
- (BOOL)updater:(id)updater
    willInstallUpdateOnQuit:(id)item
 immediateInstallationBlock:(void (^)(void))install {
  self.install = install;
  Listeners().Notify();
  return YES;
}
- (void)updater:(id)updater didAbortWithError:(NSError*)error {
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
void Check() {
  if (Session().controller.updater.canCheckForUpdates)
    [Session().controller checkForUpdates:nil];
}
void Restart() {
  auto install = Session().delegate.install;
  if (install)
    install();
}
}  // namespace personal::updates
