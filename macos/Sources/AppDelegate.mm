// SZBAppDelegate 实现
//
// Distributed under the GPL-3.0; see LICENSE.
#import "AppDelegate.h"

#import "Engine.h"
#import "Preferences.h"

static NSString* const kSettingsChanged = @"im.cubao.inputmethod.Shouzibilu.settingsChanged";

// The standalone process has no main nib. Give its text fields and window
// the standard menu shortcuts, without modifying the IMK service's menus.
static void InstallSettingsMenu() {
  NSMenu* bar = [[NSMenu alloc] init];
  NSMenu* app = [[NSMenu alloc] initWithTitle:@"手自笔录"];
  [bar addItemWithTitle:app.title action:nil keyEquivalent:@""].submenu = app;
  [app addItemWithTitle:@"隐藏手自笔录" action:@selector(hide:) keyEquivalent:@"h"];
  [app addItemWithTitle:@"关闭设置" action:@selector(performClose:) keyEquivalent:@"w"];
  [app addItemWithTitle:@"退出设置" action:@selector(terminate:) keyEquivalent:@"q"];
  NSMenu* edit = [[NSMenu alloc] initWithTitle:@"编辑"];
  [bar addItemWithTitle:edit.title action:nil keyEquivalent:@""].submenu = edit;
  [edit addItemWithTitle:@"剪切" action:@selector(cut:) keyEquivalent:@"x"];
  [edit addItemWithTitle:@"复制" action:@selector(copy:) keyEquivalent:@"c"];
  [edit addItemWithTitle:@"粘贴" action:@selector(paste:) keyEquivalent:@"v"];
  [edit addItemWithTitle:@"全选" action:@selector(selectAll:) keyEquivalent:@"a"];
  NSApp.mainMenu = bar;
}

@implementation SZBAppDelegate {
  SZBPreferences* _preferences;
  NSStatusItem* _statusItem;
}

- (void)updateStatusIcon {
  if (!_statusItem.button) return;
  // A title is deliberately used instead of a freshly rasterized template
  // image. AppKit may retain the old template image for an IMK service's
  // status item even after button.image is replaced.
  _statusItem.button.image = nil;
  _statusItem.button.title = _asciiMode ? @"英" : @"中";
  _statusItem.button.font = [NSFont systemFontOfSize:13 weight:NSFontWeightSemibold];
  _statusItem.button.imagePosition = NSNoImage;
  _statusItem.button.needsDisplay = YES;
  _statusItem.button.toolTip = _asciiMode ? @"手自笔录：英文输入"
                                         : @"手自笔录：中文输入";
  _statusItem.button.accessibilityLabel = _statusItem.button.toolTip;
}

- (void)setAsciiMode:(BOOL)asciiMode {
  _asciiMode = asciiMode;
  [self updateStatusIcon];
}

- (void)toggleStatusMode:(id)sender {
  self.asciiMode = !self.asciiMode;
}

- (void)inputSourceDidActivate {
  NSString* mode = self.engine.configuration[@"activation_mode"];
  if (![mode isKindOfClass:NSString.class] || mode.length == 0)
    mode = @"chinese";
  if ([mode isEqualToString:@"english"])
    self.asciiMode = YES;
  else if ([mode isEqualToString:@"chinese"])
    self.asciiMode = NO;
  // "previous" intentionally leaves asciiMode untouched. The IMK service
  // stays alive while input sources are switched, so this is the prior mode.
}

- (void)inputSourceWillDeactivate {
  // Keep the current mode in the live service for the "previous" policy.
}

- (void)showSettingsFromStatusItem:(id)sender {
  [self showSettings];
}

- (void)quitFromStatusItem:(id)sender {
  [NSApp terminate:nil];
}

- (void)installStatusItem {
  _statusItem = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"手自笔录"];
  NSMenuItem* toggle = [[NSMenuItem alloc]
      initWithTitle:@"切换中英文"
             action:@selector(toggleStatusMode:)
      keyEquivalent:@""];
  toggle.target = self;
  [menu addItem:toggle];
  [menu addItem:[NSMenuItem separatorItem]];
  NSMenuItem* settings = [[NSMenuItem alloc]
      initWithTitle:@"手自笔录设置…"
             action:@selector(showSettingsFromStatusItem:)
      keyEquivalent:@""];
  settings.target = self;
  [menu addItem:settings];
  [menu addItem:[NSMenuItem separatorItem]];
  NSMenuItem* quit = [[NSMenuItem alloc]
      initWithTitle:@"退出输入法服务"
             action:@selector(quitFromStatusItem:)
      keyEquivalent:@""];
  quit.target = self;
  [menu addItem:quit];
  _statusItem.menu = menu;
  [self updateStatusIcon];
}

+ (NSURL*)supportDir {
  NSURL* appSupport = [[NSFileManager defaultManager]
          URLForDirectory:NSApplicationSupportDirectory
                 inDomain:NSUserDomainMask
        appropriateForURL:nil
                   create:YES
                    error:nil];
  return [appSupport URLByAppendingPathComponent:@"Shouzibilu"
                                     isDirectory:YES];
}

- (void)applicationDidFinishLaunching:(NSNotification*)notification {
  NSURL* supportDir = [SZBAppDelegate supportDir];
  _engine = [[SZBLEngine alloc] initWithSupportDir:supportDir];
  if (!_engine) {
    NSLog(@"Shouzibilu: could not load the bundled dictionary");
    [NSApp terminate:nil];
    return;
  }
  self.asciiMode = [_engine.configuration[@"english"] boolValue];
  if (_settingsOnly) {
    InstallSettingsMenu();
    // Let AppKit finish the switch from LSUIElement before ordering windows.
    dispatch_async(dispatch_get_main_queue(), ^{
      [self showSettings];
    });
    return;
  }
  [self installStatusItem];
  [NSDistributedNotificationCenter.defaultCenter addObserver:self
                                                    selector:@selector(settingsChanged:)
                                                        name:kSettingsChanged
                                                      object:nil];

  // 定期回写用户调频叠加层（commit 只打脏标记）。
  __weak SZBLEngine* engine = _engine;
  [NSTimer scheduledTimerWithTimeInterval:15
                                 repeats:YES
                                   block:^(NSTimer*) {
                                     [engine saveUserIfNeeded];
                                   }];
  NSLog(@"Shouzibilu: ready, support dir %@", supportDir.path);
}

- (void)showSettings {
  if (!_preferences) {
    _preferences = [[SZBPreferences alloc] initWithEngine:_engine];
    __weak SZBAppDelegate* weak = self;
    _preferences.didApply = ^{
      SZBAppDelegate* app = weak;
      app.asciiMode = [app.engine.configuration[@"english"] boolValue];
      if (app.settingsOnly)
        [NSDistributedNotificationCenter.defaultCenter postNotificationName:kSettingsChanged
                                                                     object:nil
                                                                   userInfo:nil
                                                         deliverImmediately:YES];
    };
  }
  [_preferences showWindow:nil];
}

- (void)settingsChanged:(NSNotification*)note {
  // Accept no configuration over IPC. Re-read and validate our own file.
  NSDictionary* disk = [_engine readConfiguration:nil];
  if (disk && ![disk isEqual:_engine.configuration] && [_engine reload:nil])
    self.asciiMode = [_engine.configuration[@"english"] boolValue];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication*)app {
  return _settingsOnly;
}

- (void)applicationWillTerminate:(NSNotification*)notification {
  [_engine saveUserIfNeeded];
}

@end
