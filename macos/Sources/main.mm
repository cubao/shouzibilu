// Shouzibilu 入口
//
// 无参数：作为输入法服务进程运行（由 TextInputServices 拉起）。
// 带参数：执行一次性管理动作（参考 Squirrel 的 Main.swift）：
//   --install / --register-input-source   注册输入法
//   --enable-input-source                 启用输入模式
//   --select-input-source                 选中输入法
//   --disable-input-source                停用输入模式
//   --quit                                退出所有运行中的实例
//   --settings                            单独打开设置窗口
//   --help                                打印帮助
//
// Distributed under the GPL-3.0; see LICENSE.
#import <Cocoa/Cocoa.h>
#import <InputMethodKit/InputMethodKit.h>

#import "AppDelegate.h"
#import "Engine.h"
#import "Installer.h"

int main(int /*argc*/, const char* /*argv*/[]) {
  @autoreleasepool {
    NSArray<NSString*>* args = [NSProcessInfo processInfo].arguments;
    NSString* action = args.count > 1 ? args[1] : nil;
    BOOL settings = [action isEqual:@"--settings"];
    if (action && !settings) {
      if ([action isEqual:@"--quit"]) {
        [SZBInstaller quitOtherInstances];
        return 0;
      }
      if ([@[
            @"--install", @"--register-input-source", @"--enable-input-source",
            @"--select-input-source", @"--disable-input-source"
          ] containsObject:action]) {
        NSError* error = [SZBInstaller performAction:action];
        if (error) NSLog(@"Shouzibilu: %@ %@", action, error.localizedDescription);
        return error ? 1 : 0;
      }
      if ([action isEqual:@"--help"]) {
        puts(SZBInstaller.help.UTF8String);
        return 0;
      }
      if ([action isEqualToString:@"--query"]) {
        // 调试/冒烟：不经 IMK 直接走核心查询，打印候选 JSON。
        if (args.count < 3) {
          fprintf(stderr, "usage: Shouzibilu --query <input>\n");
          return 1;
        }
        SZBLEngine* engine =
            [[SZBLEngine alloc] initWithSupportDir:[SZBAppDelegate supportDir]];
        if (!engine) {
          fprintf(stderr, "Cannot load the input method dictionary.\n");
          return 1;
        }
        NSArray* candidates = [engine candidatesForInput:args[2]];
        NSData* json = [NSJSONSerialization dataWithJSONObject:candidates
                                                       options:0
                                                         error:nil];
        puts([[NSString alloc] initWithData:json
                                   encoding:NSUTF8StringEncoding]
                 .UTF8String);
        return 0;
      }
      fprintf(stderr, "Unknown action: %s\n\n", action.UTF8String);
      puts(SZBInstaller.help.UTF8String);
      return 1;
    }

    // 输入法服务主循环。
    NSBundle* mainBundle = [NSBundle mainBundle];
    NSString* connectionName =
        [mainBundle objectForInfoDictionaryKey:@"InputMethodConnectionName"];
    __attribute__((objc_precise_lifetime)) IMKServer* server = nil;
    if (!settings) {
      server = [[IMKServer alloc] initWithName:connectionName
                              bundleIdentifier:mainBundle.bundleIdentifier];
    }
    (void)server;

    NSApplication* app = [NSApplication sharedApplication];
    __attribute__((objc_precise_lifetime)) SZBAppDelegate* delegate = [[SZBAppDelegate alloc] init];
    delegate.settingsOnly = settings;
    app.delegate = delegate;
    // LSUIElement keeps the IMK service out of the Dock. The explicit
    // --settings command is a foreground app with a normal window.
    [app setActivationPolicy:settings ? NSApplicationActivationPolicyRegular
                                     : NSApplicationActivationPolicyAccessory];
    if (!settings) NSLog(@"Shouzibilu reporting!");
    [app run];
  }
  return 0;
}
