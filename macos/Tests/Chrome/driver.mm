// GPL-3.0. Send real macOS events only to the isolated test Chrome process.
// Built separately from the input method and from the offscreen test suite.
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#import <Cocoa/Cocoa.h>

#include <unistd.h>

namespace {
void Check(bool ok, const char* reason) {
  if (!ok) {
    fprintf(stderr, "%s\n", reason);
    exit(1);
  }
}

void CheckFocus(pid_t pid) {
  auto app = NSWorkspace.sharedWorkspace.frontmostApplication;
  Check(app.processIdentifier == pid && [app.bundleIdentifier isEqual:@"com.google.Chrome"],
        "Test Chrome lost focus");
}

NSRunningApplication* PanelOwner() {
  auto apps = [NSRunningApplication
      runningApplicationsWithBundleIdentifier:@"im.cubao.inputmethod.Shouzibilu"];
  NSArray* windows = CFBridgingRelease(
      CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID));
  for (NSDictionary* info in windows) {
    NSDictionary* bounds = info[@"kCGWindowBounds"];
    if ([info[@"kCGWindowLayer"] integerValue] != NSStatusWindowLevel ||
        [bounds[@"Width"] integerValue] < 650 || [bounds[@"Height"] integerValue] < 150)
      continue;
    for (NSRunningApplication* app in apps)
      if (app.processIdentifier == [info[@"kCGWindowOwnerPID"] intValue]) return app;
  }
  return nil;
}

// Only the optional menu test uses Accessibility. Query the input menu
// and the input method's own buttons, never the user's browser windows.
id Attribute(id item, CFStringRef name) {
  CFTypeRef result = nullptr;
  if (!item || AXUIElementCopyAttributeValue((__bridge AXUIElementRef)item, name, &result) !=
                   kAXErrorSuccess)
    return nil;
  return CFBridgingRelease(result);
}

void Press(id item, pid_t pid) {
  CheckFocus(pid);
  // While a menu is tracking the press can time out even when it worked.
  // Check the resulting window or menu instead of retrying the press.
  AXUIElementPerformAction((__bridge AXUIElementRef)item, kAXPressAction);
}

void Menu(pid_t pid) {
  Check(AXIsProcessTrusted(), "Menu test needs Accessibility access");
  auto apps = [NSRunningApplication
      runningApplicationsWithBundleIdentifier:@"com.apple.TextInputMenuAgent"];
  Check(apps.count == 1 && !PanelOwner(), "Expected the input menu and no existing Vim panel");
  id agent = CFBridgingRelease(AXUIElementCreateApplication(apps.firstObject.processIdentifier));
  id bar = Attribute(agent, CFSTR("AXExtrasMenuBar"));
  NSArray* items = Attribute(bar, kAXChildrenAttribute);
  Check(items.count == 1, "Cannot identify the input source menu");
  id item = items.firstObject;
  Press(item, pid);
  for (int attempt = 0; attempt < 20; ++attempt) {
    usleep(50000);
    for (id menu in Attribute(item, kAXChildrenAttribute)) {
      for (id entry in Attribute(menu, kAXChildrenAttribute)) {
        if ([Attribute(entry, kAXTitleAttribute) hasPrefix:@"用 Vim 编辑"]) {
          Press(entry, pid);
          return;
        }
      }
    }
  }
  for (id menu in Attribute(item, kAXChildrenAttribute))
    AXUIElementPerformAction((__bridge AXUIElementRef)menu, kAXCancelAction);
  Check(false, "No Vim action in the input source menu");
}

void SaveButton(pid_t pid) {
  auto app = PanelOwner();
  Check(app && AXIsProcessTrusted(), "Cannot access the open Vim panel");
  id ime = CFBridgingRelease(AXUIElementCreateApplication(app.processIdentifier));
  for (id window in Attribute(ime, kAXWindowsAttribute)) {
    for (id button in Attribute(window, kAXChildrenAttribute)) {
      if ([Attribute(button, kAXRoleAttribute) isEqual:(__bridge NSString*)kAXButtonRole] &&
          [Attribute(button, kAXTitleAttribute) isEqual:@"保存  ⌃↩"]) {
        Press(button, pid);
        return;
      }
    }
  }
  Check(false, "No save button on the Vim panel");
}

void Post(pid_t pid, CGKeyCode code, CGEventFlags mods, bool down) {
  CheckFocus(pid);
  CGEventRef event = CGEventCreateKeyboardEvent(nullptr, code, down);
  CGEventSetFlags(event, mods);
  CGEventPostToPid(pid, event);
  CFRelease(event);
  usleep(18000);
}

// Use the active layout for both commands and Ctrl+Shift+V. For example,
// the same letter is on different physical keys in QWERTY and Dvorak.
CGKeyCode Lookup(unichar key, CGEventFlags& mods) {
  id layout = CFBridgingRelease(TISCopyCurrentKeyboardLayoutInputSource());
  auto data = (CFDataRef)TISGetInputSourceProperty((__bridge TISInputSourceRef)layout,
                                                   kTISPropertyUnicodeKeyLayoutData);
  Check(data, "No Unicode keyboard layout");
  auto table = (const UCKeyboardLayout*)CFDataGetBytePtr(data);
  for (int shifted = 0; shifted < 2; ++shifted) {
    for (CGKeyCode code = 0; code <= kVK_ANSI_Grave; ++code) {
      UniChar chars[8];
      UniCharCount n = 0;
      UInt32 state = 0;
      if (UCKeyTranslate(table, code, kUCKeyActionDisplay, shifted ? shiftKey >> 8 : 0,
                         LMGetKbdType(), kUCKeyTranslateNoDeadKeysMask, &state, 8, &n,
                         chars) == noErr &&
          n == 1 && chars[0] == key) {
        if (shifted) mods |= kCGEventFlagMaskShift;
        return code;
      }
    }
  }
  Check(false, "Key missing from current layout");
  return 0;
}

void Key(pid_t pid, NSString* key) {
  constexpr auto shift = kCGEventFlagMaskShift, ctrl = kCGEventFlagMaskControl;
  if ([key isEqual:@"Shift"] || [key isEqual:@"Control"]) {
    bool upper = [key isEqual:@"Shift"];
    auto code = upper ? kVK_Shift : kVK_Control;
    Post(pid, code, upper ? shift : ctrl, true);
    usleep(70000);
    Post(pid, code, 0, false);
    return;
  }
  CGEventFlags mods = 0;
  if ([key hasPrefix:@"C-"]) {
    mods = ctrl;
    key = [key substringFromIndex:2];
  }
  NSDictionary* special = @{
    @"Left" : @(kVK_LeftArrow),
    @"Right" : @(kVK_RightArrow),
    @"Select" : @(kVK_RightArrow),
    @"Esc" : @(kVK_Escape),
    @"Enter" : @(kVK_Return)
  };
  if ([key isEqual:@"Select"]) mods |= shift;
  Check(special[key] || key.length == 1, "Unknown test key");
  CGKeyCode code =
      special[key] ? [special[key] unsignedShortValue] : Lookup([key characterAtIndex:0], mods);
  if (mods & ctrl) Post(pid, kVK_Control, ctrl, true);
  if (mods & shift) Post(pid, kVK_Shift, mods, true);
  Post(pid, code, mods, true);
  Post(pid, code, mods, false);
  if (mods & shift) Post(pid, kVK_Shift, mods & ~shift, false);
  if (mods & ctrl) Post(pid, kVK_Control, 0, false);
}
}  // namespace

int main(int argc, const char* argv[]) {
  @autoreleasepool {
    Check(argc >= 3, "Expected test PID and key");
    pid_t pid = atoi(argv[1]);
    CheckFocus(pid);
    id source = CFBridgingRelease(TISCopyCurrentKeyboardInputSource());
    auto name = (__bridge NSString*)TISGetInputSourceProperty((__bridge TISInputSourceRef)source,
                                                              kTISPropertyInputSourceID);
    Check([name isEqual:@"shouzibilu"], "Select the installed Shouzibilu input method first");
    if (!strcmp(argv[2], "panel")) {
      puts(PanelOwner() ? "open" : "closed");
      return 0;
    }
    if (!strcmp(argv[2], "menu") || !strcmp(argv[2], "saveButton")) {
      if (!strcmp(argv[2], "menu"))
        Menu(pid);
      else
        SaveButton(pid);
      return 0;
    }
    Check(CGPreflightPostEventAccess(), "The test driver needs permission to post keyboard events");
    for (int i = 2; i < argc; ++i) {
      Key(pid, @(argv[i]));
      usleep(50000);
    }
  }
}
