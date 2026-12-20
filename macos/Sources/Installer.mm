// SZBInstaller - TIS registration adapted from Squirrel's InputSource.swift.
//
// Distributed under the GPL-3.0; see LICENSE.
#import "Installer.h"

#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>

namespace {
bool Enabled(TISInputSourceRef source, CFStringRef property) {
  auto value = (CFBooleanRef)TISGetInputSourceProperty(source, property);
  return value && CFBooleanGetValue(value);
}

NSError* Result(OSStatus status) {
  if (status == noErr) return nil;
  NSString* message =
      [NSString stringWithFormat:@"系统拒绝了该操作（%d）。请在系统设置的「键盘 → 输入法」中操作。",
                                 (int)status];
  return [NSError errorWithDomain:NSOSStatusErrorDomain
                             code:status
                         userInfo:@{NSLocalizedDescriptionKey: message}];
}
}  // namespace

@implementation SZBInstaller

+ (NSString*)help {
  return @"Shouzibilu 手自笔录 - a naive pinyin input method for macOS\n"
          "Usage: Shouzibilu [action]\n"
          "  --settings                          open preferences\n"
          "  --install, --register-input-source   register input source\n"
          "  --enable-input-source                enable input mode\n"
          "  --select-input-source                select input method\n"
          "  --disable-input-source               disable input mode\n"
          "  --quit                               quit all running instances\n"
          "  --query <input>                      query engine candidates (debug)\n"
          "  --help                               print this message";
}

+ (void)quitOtherInstances {
  NSArray* running = [NSRunningApplication
      runningApplicationsWithBundleIdentifier:NSBundle.mainBundle.bundleIdentifier];
  for (NSRunningApplication* app in running) {
    if (app.processIdentifier != getpid()) [app terminate];
  }
}

+ (NSError*)performAction:(NSString*)action {
  BOOL install = [action isEqual:@"--install"] || [action isEqual:@"--register-input-source"];
  NSArray* sources = CFBridgingRelease(TISCreateInputSourceList(NULL, true));
  for (id obj in sources) {
    // The list keeps the source alive for the duration of this operation.
    TISInputSourceRef source = (__bridge TISInputSourceRef)obj;
    NSString* sid =
        (__bridge NSString*)TISGetInputSourceProperty(source, kTISPropertyInputSourceID);
    if (![sid isEqual:@"shouzibilu"]) continue;
    bool enabled = Enabled(source, kTISPropertyInputSourceIsEnabled);
    if (install) {
      if (enabled) return nil;
      break;
    }
    if ([action isEqual:@"--disable-input-source"])
      return enabled ? Result(TISDisableInputSource(source)) : nil;
    if (![action isEqual:@"--enable-input-source"] && ![action isEqual:@"--select-input-source"])
      return Result(paramErr);
    if (!enabled) {
      OSStatus status = TISEnableInputSource(source);
      if (status != noErr) return Result(status);
    }
    if ([action isEqual:@"--enable-input-source"] ||
        Enabled(source, kTISPropertyInputSourceIsSelected))
      return nil;
    if (!Enabled(source, kTISPropertyInputSourceIsSelectCapable)) return Result(paramErr);
    return Result(TISSelectInputSource(source));
  }
  if (install)
    return Result(TISRegisterInputSource((__bridge CFURLRef)NSBundle.mainBundle.bundleURL));
  return [NSError
      errorWithDomain:@"Shouzibilu.Installer"
                 code:1
             userInfo:@{NSLocalizedDescriptionKey: @"找不到「手自笔录」。请先注册输入源。"}];
}
@end
