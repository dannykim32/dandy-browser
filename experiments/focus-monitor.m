// SPDX-License-Identifier: MPL-2.0
// Observe app activation without collecting window titles or application names.
#import <AppKit/AppKit.h>

int main(int argc, const char **argv) {
  @autoreleasepool {
    NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
    if (argc == 1) {
      printf("%d\n", workspace.frontmostApplication.processIdentifier);
      return 0;
    }
    if (argc != 4)
      return 1;
    pid_t original = atoi(argv[1]);
    pid_t browser = atoi(argv[2]);
    NSString *done = [NSString stringWithUTF8String:argv[3]];
    NSRunningApplication *app =
        [NSRunningApplication runningApplicationWithProcessIdentifier:original];
    if (original <= 0 || browser <= 0 || browser == original || !app ||
        ![app activateWithOptions:0])
      return 2;
    NSDate *until = [NSDate dateWithTimeIntervalSinceNow:4];
    while (workspace.frontmostApplication.processIdentifier != original &&
           until.timeIntervalSinceNow > 0) {
      [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
    if (workspace.frontmostApplication.processIdentifier != original)
      return 3;

    __block int changes = 0, activations = 0;
    [workspace.notificationCenter
        addObserverForName:NSWorkspaceDidActivateApplicationNotification
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *note) {
                  NSRunningApplication *next = note.userInfo[NSWorkspaceApplicationKey];
                  if (next.processIdentifier == browser)
                    ++activations;
                  if (next.processIdentifier != original)
                    ++changes;
                }];
    puts("ready");
    fflush(stdout);
    NSDate *end = [NSDate dateWithTimeIntervalSinceNow:25];
    while (![NSFileManager.defaultManager fileExistsAtPath:done] &&
           end.timeIntervalSinceNow > 0) {
      [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];
    }
    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.4]];
    BOOL restored = workspace.frontmostApplication.processIdentifier == original;
    printf("App switches %d, Dandy activations %d, original app frontmost %d\n",
           changes, activations, restored);
    return changes || activations || !restored || end.timeIntervalSinceNow <= 0;
  }
}
