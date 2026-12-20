// GPL-3.0. Native settings for the live service and standalone --settings.
#import "Preferences.h"

#import "Engine.h"
#import "Installer.h"
#import "Keyboard.h"

#include "shuangpin.h"

@interface SZBForm : NSView
@end

@implementation SZBForm
- (BOOL)isFlipped {
  return YES;
}
- (void)drawRect:(NSRect)dirty {
  [NSColor.windowBackgroundColor setFill];
  NSRectFill(self.bounds);
}
@end

namespace {
// A partially malformed config may be the reason the user opens settings.
BOOL Flag(id value, BOOL fallback = NO) {
  return [value respondsToSelector:@selector(boolValue)] ? [value boolValue] : fallback;
}

NSTextField* Caption(NSView* view, NSString* text, NSRect frame, BOOL note = NO) {
  auto field = [NSTextField wrappingLabelWithString:text];
  field.frame = frame;
  field.font = [NSFont systemFontOfSize:note ? 12 : 13];
  field.textColor = note ? NSColor.secondaryLabelColor : NSColor.labelColor;
  [view addSubview:field];
  return field;
}

NSButton* Check(NSView* view, NSString* text, CGFloat y) {
  auto button = [NSButton checkboxWithTitle:text target:nil action:nil];
  button.frame = NSMakeRect(132, y, 410, 24);
  [view addSubview:button];
  return button;
}

NSButton* Button(NSView* view, NSString* text, id target, SEL action, NSRect frame) {
  auto button = [NSButton buttonWithTitle:text target:target action:action];
  button.frame = frame;
  [view addSubview:button];
  return button;
}

NSPopUpButton* Choice(NSView* view, NSString* title, CGFloat y, CGFloat width = 262) {
  Caption(view, title, NSMakeRect(12, y + 5, 112, 22));
  auto popup = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(130, y, width, 29) pullsDown:NO];
  [view addSubview:popup];
  return popup;
}

void Item(NSPopUpButton* popup, NSString* title, id value) {
  [popup addItemWithTitle:title];
  popup.lastItem.representedObject = value;
}

void Select(NSPopUpButton* popup, id value) {
  NSInteger i = [popup indexOfItemWithRepresentedObject:value];
  [popup selectItemAtIndex:i == -1 ? 0 : i];
}

NSTextView* Output(NSView* parent, NSRect frame) {
  auto scroll = [NSTextView scrollableTextView];
  scroll.frame = frame;
  scroll.borderType = NSBezelBorder;
  NSTextView* text = (NSTextView*)scroll.documentView;
  text.editable = NO;
  text.richText = NO;
  text.font = [NSFont monospacedSystemFontOfSize:12 weight:NSFontWeightRegular];
  text.textContainerInset = NSMakeSize(8, 8);
  [parent addSubview:scroll];
  return text;
}
}  // namespace

@implementation SZBPreferences {
  SZBLEngine* _engine;
  NSDictionary* _original;
  NSArray<NSView*>* _pages;
  NSSegmentedControl* _tabs;
  NSPopUpButton *_scheme, *_layout, *_scope, *_shortcut, *_columns;
  NSButton *_english, *_lm, *_comma, *_numbers, *_expand, *_export, *_apply;
  NSTextField *_limit, *_message, *_query, *_layoutInfo;
  NSTextView* _result;
}

- (instancetype)initWithEngine:(SZBLEngine*)engine {
  auto window =
      [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 600, 470)
                                  styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable
                                    backing:NSBackingStoreBuffered
                                      defer:NO];
  if ((self = [super initWithWindow:window])) {
    _engine = engine;
    window.title = @"手自笔录设置";
    window.releasedWhenClosed = NO;
    window.collectionBehavior = NSWindowCollectionBehaviorMoveToActiveSpace |
                                NSWindowCollectionBehaviorFullScreenAuxiliary;
    [window center];
    SZBForm* root = [[SZBForm alloc] initWithFrame:window.contentView.bounds];
    window.contentView = root;
    _tabs = [NSSegmentedControl segmentedControlWithLabels:@[@"输入", @"Vim 编辑", @"工具", @"帮助"]
                                              trackingMode:NSSegmentSwitchTrackingSelectOne
                                                    target:self
                                                    action:@selector(changePage:)];
    _tabs.frame = NSMakeRect(96, 16, 408, 32);
    for (NSInteger i = 0; i < 4; ++i) [_tabs setWidth:98 forSegment:i];
    _tabs.selectedSegment = 0;
    [root addSubview:_tabs];
    NSMutableArray* pages = [NSMutableArray array];
    for (NSInteger i = 0; i < _tabs.segmentCount; ++i) {
      auto page = [[SZBForm alloc] initWithFrame:NSMakeRect(24, 65, 552, 335)];
      [root addSubview:page];
      [pages addObject:page];
    }
    _pages = pages;
    [self inputPage:_pages[0]];
    [self vimPage:_pages[1]];
    [self toolsPage:_pages[2]];
    [self helpPage:_pages[3]];
    [self changePage:nil];

    NSBox* line = [[NSBox alloc] initWithFrame:NSMakeRect(24, 404, 552, 1)];
    line.boxType = NSBoxSeparator;
    [root addSubview:line];
    _message = Caption(root, @"", NSMakeRect(32, 420, 364, 43), YES);
    _message.maximumNumberOfLines = 2;
    Button(root, @"关闭", self, @selector(close), NSMakeRect(393, 420, 76, 32));
    _apply = Button(root, @"应用设置", self, @selector(apply:), NSMakeRect(475, 420, 105, 32));
    _apply.bezelColor = NSColor.controlAccentColor;
    [self loadSettings];
  }
  return self;
}

- (void)inputPage:(NSView*)page {
  _scheme = Choice(page, @"拼音方案", 0);
  Item(_scheme, @"全拼", @"full");
  for (const auto& profile : naive_pinyin::ShuangpinSchemes()) {
    // NSString's %s uses the system encoding. Engine labels are always UTF-8.
    NSString* label = [NSString stringWithUTF8String:profile.label.c_str()];
    NSString* name = [NSString stringWithUTF8String:profile.name.c_str()];
    Item(_scheme, [NSString stringWithFormat:@"%@   ·   %@", label, name], name);
  }
  _layout = Choice(page, @"键盘布局", 49, 230);
  _layout.target = self;
  _layout.action = @selector(layoutChanged:);
  Button(page, @"载入…", self, @selector(importLayout:), NSMakeRect(365, 48, 79, 32));
  _export = Button(page, @"导出…", self, @selector(exportLayout:), NSMakeRect(451, 48, 79, 32));
  _layoutInfo = Caption(page, @"", NSMakeRect(136, 83, 405, 38), YES);
  Caption(page, @"候选数量上限", NSMakeRect(12, 133, 112, 22));
  _limit = [NSTextField textFieldWithString:@"200"];
  _limit.frame = NSMakeRect(134, 130, 78, 25);
  [page addSubview:_limit];
  Caption(page, @"每行候选", NSMakeRect(247, 133, 72, 22));
  _columns = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(315, 128, 92, 29) pullsDown:NO];
  for (NSInteger n = 1; n <= 10; ++n)
    Item(_columns, [NSString stringWithFormat:@"%ld 个", (long)n], @(n));
  [_columns setAccessibilityLabel:@"每行候选"];
  _columns.toolTip = @"常规输入用数字键选择对应的列，0 选第 10 列。Vim 浮窗每页 9 个。";
  [page addSubview:_columns];
  Caption(page, @"Vim 每页 9 个", NSMakeRect(417, 134, 120, 24), YES);
  _english = Check(page, @"启动时使用英文", 178);
  _lm = Check(page, @"使用二元语言模型优化整句候选", 213);
  _comma = Check(page, @"用逗号触发动态词", 248);
  Caption(page, @"例如输入 ,check 后按空格插入 ✅。可在配置目录修改 mappings.json。",
          NSMakeRect(151, 279, 375, 42), YES);
}

- (void)vimPage:(NSView*)page {
  _shortcut = Choice(page, @"打开浮窗", 0);
  for (NSString* label in SZBKeyboard.vimShortcuts) Item(_shortcut, label, label);
  Caption(page, @"也可以从输入法菜单选择「用 Vim 编辑…」。", NSMakeRect(135, 33, 402, 29), YES);
  _scope = Choice(page, @"初始编辑范围", 77);
  Item(_scope, @"自动", @"auto");
  Item(_scope, @"当前行", @"line");
  Item(_scope, @"全文或附近多行", @"document");
  Caption(
      page,
      @"自动时优先使用选区。短的纯文本显示全文，富文本或长文从当前行开始。普通模式按 ⌃N 或 ⌃P 切换。",
      NSMakeRect(135, 111, 398, 60), YES);
  _numbers = Check(page, @"显示行号", 176);
  _expand = Check(page, @"将 Tab 展开为空格（每 4 列对齐）", 210);
  Caption(page, @"写回原处", NSMakeRect(12, 267, 112, 22));
  Caption(
      page,
      @"按 ⌃↩ 或输入 :wq 保存，:q! 放弃。只能读取选区时会整体替换选区。无法核对输入位置时可以复制草稿。",
      NSMakeRect(135, 267, 398, 64), YES);
}

- (void)toolsPage:(NSView*)page {
  Caption(page, @"查询候选", NSMakeRect(12, 5, 100, 22));
  _query = [NSTextField textFieldWithString:@""];
  _query.frame = NSMakeRect(106, 2, 320, 26);
  _query.placeholderString = @"用已应用的方案输入拼音编码";
  _query.target = self;
  _query.action = @selector(query:);
  [page addSubview:_query];
  Button(page, @"查询", self, @selector(query:), NSMakeRect(439, 0, 92, 32));
  _result = Output(page, NSMakeRect(12, 42, 518, 136));
  Caption(page, @"管理输入源", NSMakeRect(12, 205, 100, 22));
  NSArray* titles = @[@"注册", @"启用", @"选中", @"停用", @"退出服务"];
  for (NSUInteger i = 0; i < titles.count; ++i) {
    auto b = Button(page, titles[i], self, @selector(manage:),
                    NSMakeRect(105 + 81 * i, 199, i == 4 ? 102 : 77, 32));
    b.tag = i;
  }
  Caption(
      page,
      @"注册前请将应用放入 ~/Library/Input Methods。若系统拒绝选中，请在系统设置的「键盘 → 输入法」中添加并切换。",
      NSMakeRect(112, 237, 416, 55), YES);
  Button(page, @"打开配置目录", self, @selector(openSupport:), NSMakeRect(104, 290, 135, 32));
}

- (void)helpPage:(NSView*)page {
  NSTextView* help = Output(page, NSMakeRect(8, 0, 536, 327));
  help.string = [@"常规输入\n"
                  "小写字母组码，↑↓ 移行，←→ 改组词位置。\n"
                  "空格或 1 选首列，2–9 选对应列，0 选第 10 列。每行数量可在「输入」里设置。\n"
                  "单按 Shift 切换中英文，回车输入编码原文，Esc 清除组字。\n\n"
                  "Vim 编辑\n"
                  "i 插入，Esc 返回普通模式，hjkl 移动，v 选择，u 撤销。\n"
                  "插入和搜索时单按 Shift、Control 或 F2 切换中英文。\n"
                  "普通模式按 ⌃N / ⌃P 切换范围，保留草稿并重置撤销历史。\n"
                  "用 :w、:wq、:x 或 ⌃↩ 保存并退出。:q! 放弃。\n\n"
                  "设置与 szvim 选项\n"
                  "拼音方案   --shuangpin NAME、--full、--ziranma\n"
                  "键盘布局   --keyboard-layout NAME 或 JSON 文件、--export-layout\n"
                  "启动英文   --english      关闭语言模型   --no-lm\n\n"
      stringByAppendingString:SZBInstaller.help];
}

- (void)changePage:(id)sender {
  for (NSInteger i = 0; i < _tabs.segmentCount; ++i) _pages[i].hidden = i != _tabs.selectedSegment;
}

- (void)showWindow:(id)sender {
  if (!self.window.visible) [self loadSettings];
  [super showWindow:sender];
  [self.window makeKeyAndOrderFront:nil];
  // This is an explicit menu or --settings request. A shell cannot yield
  // Terminal's activation to NSApp.activate, leaving keystrokes in the shell
  // even when the settings window is already on top.
  [NSApp activateIgnoringOtherApps:YES];
  // macOS can decline activation for a process started from a shell. The
  // window should still appear above the calling terminal in that case.
  if (!NSApp.active) [self.window orderFrontRegardless];
}

- (void)message:(NSString*)value error:(BOOL)error {
  _message.textColor = error ? NSColor.systemRedColor : NSColor.secondaryLabelColor;
  _message.stringValue = value;
  _message.toolTip = value;
}

- (void)loadSettings {
  NSError* error = nil;
  _original = [_engine readConfiguration:&error];
  _apply.enabled = _original != nil;
  [self message:error ? error.localizedDescription : @"设置同时用于常规输入和 Vim 浮窗。"
          error:error != nil];
  NSDictionary* config = _original ? _original : _engine.configuration;
  if (_scheme.numberOfItems > (NSInteger)naive_pinyin::ShuangpinSchemes().size() + 1)
    [_scheme removeItemAtIndex:_scheme.numberOfItems - 1];
  id scheme = config[@"shuangpin"];
  if (scheme && [_scheme indexOfItemWithRepresentedObject:scheme] == -1)
    Item(_scheme, @"沿用 config.json 的双拼配置", scheme);
  Select(_scheme, scheme);
  [self setLayout:config[@"keyboard_layout"]];
  id limit = config[@"max_candidates"];
  _limit.integerValue = [limit isKindOfClass:NSNumber.class] ? [limit integerValue] : 200;
  Select(_columns, @([SZBLEngine candidateColumnsForConfiguration:config]));
  _english.state = Flag(config[@"english"]);
  _comma.state = Flag(config[@"dynamic_comma"]);
  _lm.state = [SZBLEngine usesLanguageModel:config];
  _numbers.state = Flag(config[@"line_numbers"], YES);
  _expand.state = Flag(config[@"expand_tab"], YES);
  Select(_shortcut, [SZBKeyboard shortcutForSettings:config]);
  Select(_scope, config[@"vim_scope"]);
}

- (void)setLayout:(NSString*)name {
  [_layout removeAllItems];
  Item(_layout, @"跟随系统", @"system");
  Item(_layout, @"QWERTY", @"qwerty");
  Item(_layout, @"Dvorak", @"dvorak");
  Item(_layout, @"Dvorak (Mod)", @"dvorak-mod");
  Item(_layout, @"Colemak", @"colemak");
  if ([name isKindOfClass:NSString.class] && [_layout indexOfItemWithRepresentedObject:name] == -1)
    Item(_layout, [@"自定义 · " stringByAppendingString:name.lastPathComponent], name);
  Select(_layout, name);
  [self layoutChanged:nil];
}

- (void)layoutChanged:(id)sender {
  NSString* layout = _layout.selectedItem.representedObject;
  _export.enabled = [SZBKeyboard exportLayout:layout error:nil] != nil;
  _layoutInfo.stringValue =
      [layout isEqual:@"system"]
          ? @"保留系统产生的字符。选择内置布局后按物理键位映射。"
          : (_export.enabled ? @"作用于拼音、英文和 Vim 命令。粘贴时保留原文。" : layout);
  _layoutInfo.toolTip = _layoutInfo.stringValue;
}

- (void)importLayout:(id)sender {
  auto panel = NSOpenPanel.openPanel;
  panel.allowsMultipleSelection = NO;
  panel.canChooseDirectories = NO;
  [panel beginSheetModalForWindow:self.window
                completionHandler:^(NSModalResponse response) {
                  if (response != NSModalResponseOK) return;
                  NSError* error = nil;
                  if (![[SZBKeyboard alloc] initWithName:panel.URL.path error:&error]) {
                    [self message:error.localizedDescription error:YES];
                    return;
                  }
                  [self setLayout:panel.URL.path];
                  [self message:@"应用后将从此路径读取键位表，请保留文件。" error:NO];
                }];
}

- (void)exportLayout:(id)sender {
  NSString* layout = _layout.selectedItem.representedObject;
  auto panel = NSSavePanel.savePanel;
  panel.nameFieldStringValue = [layout stringByAppendingPathExtension:@"json"];
  [panel beginSheetModalForWindow:self.window
                completionHandler:^(NSModalResponse response) {
                  if (response != NSModalResponseOK) return;
                  NSError* error = nil;
                  NSData* data = [SZBKeyboard exportLayout:layout error:&error];
                  BOOL ok = [data writeToURL:panel.URL options:NSDataWritingAtomic error:&error];
                  [self message:ok ? @"已导出键位表。" : error.localizedDescription error:!ok];
                }];
}

- (void)apply:(id)sender {
  if (!_original) return;
  NSInteger limit = 0;
  auto scanner = [NSScanner scannerWithString:_limit.stringValue];
  if (![scanner scanInteger:&limit] || !scanner.isAtEnd || limit < 1 || limit > INT_MAX) {
    [self message:@"候选数量上限必须是正整数。" error:YES];
    return;
  }
  NSMutableDictionary* config = [_original mutableCopy];
  config[@"shuangpin"] = _scheme.selectedItem.representedObject;
  config[@"keyboard_layout"] = _layout.selectedItem.representedObject;
  config[@"max_candidates"] = @(limit);
  config[@"candidate_columns"] = _columns.selectedItem.representedObject;
  config[@"english"] = @(_english.state == NSControlStateValueOn);
  config[@"no_lm"] = @(_lm.state != NSControlStateValueOn);
  if (_lm.state == NSControlStateValueOn && ![SZBLEngine usesLanguageModel:config]) {
    // Older hand-written configurations can disable decoding via lattice.
    if ([config[@"lattice"] isKindOfClass:NSDictionary.class]) {
      NSMutableDictionary* lattice = [config[@"lattice"] mutableCopy];
      lattice[@"enabled"] = @YES;
      config[@"lattice"] = lattice;
    } else {
      config[@"lattice"] = @YES;
    }
  }
  config[@"dynamic_comma"] = @(_comma.state == NSControlStateValueOn);
  config[@"vim_shortcut"] = _shortcut.selectedItem.representedObject;
  config[@"vim_scope"] = _scope.selectedItem.representedObject;
  config[@"line_numbers"] = @(_numbers.state == NSControlStateValueOn);
  config[@"expand_tab"] = @(_expand.state == NSControlStateValueOn);
  NSError* error = nil;
  if (![_engine applyConfiguration:config replacing:_original error:&error]) {
    [self message:error.localizedDescription error:YES];
    return;
  }
  _original = [config copy];
  _result.string = @"";
  if (self.didApply) self.didApply();
  [self message:@"已应用。下次打开浮窗时使用新的编辑选项。" error:NO];
}

- (void)query:(id)sender {
  NSArray* items = [_engine candidatesForInput:_query.stringValue];
  NSData* json = [NSJSONSerialization dataWithJSONObject:items
                                                 options:NSJSONWritingPrettyPrinted
                                                   error:nil];
  _result.string = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
  [_result scrollRangeToVisible:NSMakeRange(0, 0)];
}

- (void)openSupport:(id)sender {
  [NSWorkspace.sharedWorkspace selectFile:nil inFileViewerRootedAtPath:_engine.supportDir.path];
}

- (void)manage:(NSButton*)sender {
  NSArray* actions = @[
    @"--install", @"--enable-input-source", @"--select-input-source", @"--disable-input-source",
    @"--quit"
  ];
  NSString* action = actions[sender.tag];
  if (sender.tag >= 3) {
    auto alert = [[NSAlert alloc] init];
    alert.messageText = [NSString stringWithFormat:@"确定要%@「手自笔录」吗？", sender.title];
    alert.informativeText = @"未保存的浮窗草稿可能会丢失。";
    [alert addButtonWithTitle:@"取消"];
    [alert addButtonWithTitle:sender.title];
    if (alert.runModal != NSAlertSecondButtonReturn) return;
  }
  if ([action isEqual:@"--quit"]) {
    [SZBInstaller quitOtherInstances];
    [NSApp terminate:nil];
    return;
  }
  NSError* error = [SZBInstaller performAction:action];
  [self message:error ? error.localizedDescription
                      : [NSString stringWithFormat:@"输入源操作已完成（%@）。", sender.title]
          error:error != nil];
}
@end
