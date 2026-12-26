// GPL-3.0. Native settings for the live service and standalone --settings.
#import "Preferences.h"

#import "Engine.h"
#import "Installer.h"
#import "Keyboard.h"

#include "input_keys.h"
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

NSArray<NSArray<NSString*>*>* FuzzyPresets() {
  return @[
    @[@"z", @"zh"], @[@"c", @"ch"], @[@"s", @"sh"],
    @[@"n", @"l"], @[@"f", @"h"], @[@"r", @"l"],
    @[@"an", @"ang"], @[@"en", @"eng"], @[@"in", @"ing"],
    @[@"ian", @"iang"], @[@"uan", @"uang"], @[@"u", @"v"],
  ];
}

BOOL IsAsciiLower(NSString* value) {
  for (NSUInteger i = 0; i < value.length; ++i) {
    unichar ch = [value characterAtIndex:i];
    if (ch < 'a' || ch > 'z') return NO;
  }
  return value.length != 0;
}

BOOL ParseFuzzyToken(NSString* token, NSString** from, NSString** to) {
  NSCharacterSet* separators =
      [NSCharacterSet characterSetWithCharactersInString:@"/=:|"];
  NSRange range = [token rangeOfCharacterFromSet:separators];
  if (range.location == NSNotFound || range.location == 0 ||
      range.location + 1 >= token.length ||
      [[token substringFromIndex:range.location + 1]
              rangeOfCharacterFromSet:separators]
          .location != NSNotFound)
    return NO;
  NSString* lhs = [token substringToIndex:range.location];
  NSString* rhs = [token substringFromIndex:range.location + 1];
  if (!IsAsciiLower(lhs) || !IsAsciiLower(rhs) || [lhs isEqualToString:rhs])
    return NO;
  if (from) *from = lhs;
  if (to) *to = rhs;
  return YES;
}

BOOL FuzzyPairMatches(NSArray<NSString*>* pair, NSString* from, NSString* to) {
  return ([pair[0] isEqualToString:from] && [pair[1] isEqualToString:to]) ||
         ([pair[0] isEqualToString:to] && [pair[1] isEqualToString:from]);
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
  NSPopUpButton *_scheme, *_layout, *_columns, *_activationMode, *_dictionary, *_punct, *_paging;
  NSButton *_english, *_lm, *_comma, *_export, *_apply, *_dictImport;
  NSTextField *_limit, *_message, *_query, *_layoutInfo, *_fuzzyExtra;
  NSTextField *_pagingCustom, *_pagingNote;
  NSArray<NSButton*>* _fuzzyChecks;
  NSTextView* _result;
}

- (instancetype)initWithEngine:(SZBLEngine*)engine {
  auto window =
      [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 600, 700)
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
    _tabs = [NSSegmentedControl segmentedControlWithLabels:@[@"输入", @"工具", @"帮助"]
                                              trackingMode:NSSegmentSwitchTrackingSelectOne
                                                    target:self
                                                    action:@selector(changePage:)];
    _tabs.frame = NSMakeRect(145, 16, 310, 32);
    for (NSInteger i = 0; i < 3; ++i) [_tabs setWidth:98 forSegment:i];
    _tabs.selectedSegment = 0;
    [root addSubview:_tabs];
    NSMutableArray* pages = [NSMutableArray array];
    for (NSInteger i = 0; i < _tabs.segmentCount; ++i) {
      auto page = [[SZBForm alloc] initWithFrame:NSMakeRect(24, 65, 552, 555)];
      [root addSubview:page];
      [pages addObject:page];
    }
    _pages = pages;
    [self inputPage:_pages[0]];
    [self toolsPage:_pages[1]];
    [self helpPage:_pages[2]];
    [self changePage:nil];

    NSBox* line = [[NSBox alloc] initWithFrame:NSMakeRect(24, 624, 552, 1)];
    line.boxType = NSBoxSeparator;
    [root addSubview:line];
    _message = Caption(root, @"", NSMakeRect(32, 640, 364, 43), YES);
    _message.maximumNumberOfLines = 2;
    Button(root, @"关闭", self, @selector(close), NSMakeRect(393, 640, 76, 32));
    _apply = Button(root, @"应用设置", self, @selector(apply:), NSMakeRect(475, 640, 105, 32));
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
  _layout = Choice(page, @"键盘布局", 38, 230);
  _layout.target = self;
  _layout.action = @selector(layoutChanged:);
  Button(page, @"载入…", self, @selector(importLayout:), NSMakeRect(365, 37, 79, 32));
  _export = Button(page, @"导出…", self, @selector(exportLayout:), NSMakeRect(451, 37, 79, 32));
  _layoutInfo = Caption(page, @"", NSMakeRect(136, 70, 405, 31), YES);
  Caption(page, @"候选数量上限", NSMakeRect(12, 107, 112, 22));
  _limit = [NSTextField textFieldWithString:@"200"];
  _limit.frame = NSMakeRect(134, 104, 78, 25);
  [page addSubview:_limit];
  Caption(page, @"每行候选", NSMakeRect(247, 107, 72, 22));
  _columns = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(315, 102, 92, 29) pullsDown:NO];
  for (NSInteger n = 1; n <= 10; ++n)
    Item(_columns, [NSString stringWithFormat:@"%ld 个", (long)n], @(n));
  [_columns setAccessibilityLabel:@"每行候选"];
  _columns.toolTip = @"常规输入用数字键选择对应的列，0 选第 10 列。";
  [page addSubview:_columns];
  _activationMode = Choice(page, @"切换到输入法时", 140);
  Item(_activationMode, @"强制中文", @"chinese");
  Item(_activationMode, @"强制英文", @"english");
  Item(_activationMode, @"恢复之前状态", @"previous");
  Caption(page, @"标点", NSMakeRect(405, 145, 38, 22));
  _punct = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(444, 140, 86, 29)
                                      pullsDown:NO];
  [page addSubview:_punct];
  Item(_punct, @"简体中文", @"zh");
  Item(_punct, @"繁体中文", @"tw");
  Item(_punct, @"英文", @"en");
  _paging = Choice(page, @"候选翻页键", 178, 246);
  [_paging setAccessibilityLabel:@"候选翻页键"];
  Item(_paging, @", . 逐行，[ ] 翻页（默认）", @(szvim::kDefaultPagingKeys));
  Item(_paging, @"[ ] 翻页", @"[]");
  Item(_paging, @", . 逐行", @",.");
  Item(_paging, @"- = 翻页", @"-=");
  Item(_paging, @", . 逐行，[ ] 和 - = 翻页", @",.[]-=");
  Item(_paging, @"仅 PgUp / PgDn", @"none");
  Item(_paging, @"自定义（每两键一组）", @"");
  _paging.target = self;
  _paging.action = @selector(pagingChanged:);
  _paging.toolTip = @"不绑定 - 时，输入 time-to-go 后按回车或空格可原样上屏。";
  _pagingNote = Caption(page, @"PgUp / PgDn 始终可用", NSMakeRect(387, 184, 155, 22), YES);
  _pagingCustom = [NSTextField textFieldWithString:@""];
  _pagingCustom.frame = NSMakeRect(387, 180, 143, 25);
  _pagingCustom.placeholderString = @"例如 <> 或 []-=";
  _pagingCustom.toolTip = @"每对英文符号依次对应上一页和下一页，不能重复。逗号和句点配成一组时逐行移动。";
  [_pagingCustom setAccessibilityLabel:@"自定义翻页键"];
  [page addSubview:_pagingCustom];
  _english = Check(page, @"启动时使用英文", 213);
  _lm = Check(page, @"使用二元语言模型优化整句候选", 248);
  _comma = Check(page, @"用逗号触发动态词", 283);
  Caption(page, @"例如输入 ,check 后按空格插入 ✅。可在配置目录修改 mappings.json。",
          NSMakeRect(151, 314, 375, 42), YES);
  Caption(page, @"模糊音（逐项选择）", NSMakeRect(12, 354, 120, 22));
  NSMutableArray* checks = [NSMutableArray array];
  NSArray* presets = FuzzyPresets();
  for (NSUInteger i = 0; i < presets.count; ++i) {
    NSArray* pair = presets[i];
    NSUInteger column = i / 6;
    NSUInteger row = i % 6;
    NSButton* check = [NSButton checkboxWithTitle:
        [NSString stringWithFormat:@"%@ / %@", pair[0], pair[1]]
                                      target:nil
                                      action:nil];
    check.frame = NSMakeRect(132 + 205 * column, 369 + 26 * row, 195, 24);
    [page addSubview:check];
    [checks addObject:check];
  }
  _fuzzyChecks = [checks copy];
  Caption(page, @"其他（逗号分隔，如 ian/iang）", NSMakeRect(12, 528, 185, 22), YES);
  _fuzzyExtra = [NSTextField textFieldWithString:@""];
  _fuzzyExtra.frame = NSMakeRect(200, 525, 330, 25);
  _fuzzyExtra.placeholderString = @"例如 in/ing, an/ang";
  [page addSubview:_fuzzyExtra];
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
  _dictionary = Choice(page, @"码表", 335, 262);
  _dictImport = Button(page, @"导入…", self, @selector(importDictionary:),
                       NSMakeRect(410, 334, 79, 32));
}

- (void)helpPage:(NSView*)page {
  NSTextView* help = Output(page, NSMakeRect(8, 0, 536, 505));
  help.string = [@"常规输入\n"
                  "小写字母组码，↑↓ 移行，←→ 改组词位置。\n"
                  "默认用 , . 逐行、[ ] 翻页，PgUp / PgDn 始终可用。\n"
                  "未绑定 - 时，输入 time-to-go 后按空格或回车即可原样上屏。\n"
                  "空格或 1 选首列，2–9 选对应列，0 选第 10 列。每行数量可在「输入」里设置。\n"
                  "单按 Shift 切换中英文，回车输入编码原文，Esc 清除组字。\n\n"
                  "设置与 szvim 选项\n"
                  "拼音方案   --shuangpin NAME、--full、--ziranma\n"
                  "键盘布局   --keyboard-layout NAME 或 JSON 文件、--export-layout\n"
                  "切换到输入法时   强制中文、强制英文或恢复之前状态\n"
                  "标点符号     简体中文、繁体中文或英文\n"
                  "候选翻页键   --paging-keys '[]' 或 --paging-keys none\n"
                  "启动英文   --english      关闭语言模型   --no-lm\n"
                  "模糊音     --fuzzy in/ing,an/ang；环境变量 SHOUZIBILU_FUZZY\n\n"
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
  [self message:error ? error.localizedDescription : @"设置用于常规中文输入。"
          error:error != nil];
  NSDictionary* config = _original ? _original : _engine.configuration;
  if (_scheme.numberOfItems > (NSInteger)naive_pinyin::ShuangpinSchemes().size() + 1)
    [_scheme removeItemAtIndex:_scheme.numberOfItems - 1];
  id scheme = config[@"shuangpin"];
  if (scheme && [_scheme indexOfItemWithRepresentedObject:scheme] == -1)
    Item(_scheme, @"沿用 config.json 的双拼配置", scheme);
  Select(_scheme, scheme);
  id activationMode = config[@"activation_mode"];
  Select(_activationMode, activationMode ? activationMode : @"chinese");
  Select(_punct, [config[@"punct"] isKindOfClass:NSString.class] ? config[@"punct"] : @"zh");
  NSString* paging = config[@"paging_keys"];
  if (![paging isKindOfClass:NSString.class]) paging = @(szvim::kDefaultPagingKeys);
  if ([paging isEqual:@"pg"]) paging = @"none";
  BOOL custom = [_paging indexOfItemWithRepresentedObject:paging] == -1;
  Select(_paging, custom ? @"" : paging);
  _pagingCustom.stringValue = custom ? paging : @"";
  [self pagingChanged:nil];
  [self setLayout:config[@"keyboard_layout"]];
  id limit = config[@"max_candidates"];
  _limit.integerValue = [limit isKindOfClass:NSNumber.class] ? [limit integerValue] : 200;
  Select(_columns, @([SZBLEngine candidateColumnsForConfiguration:config]));
  _english.state = Flag(config[@"english"]);
  _comma.state = Flag(config[@"dynamic_comma"]);
  _lm.state = [SZBLEngine usesLanguageModel:config];
  [_dictionary removeAllItems];
  for (NSString* profile in [_engine dictionaryProfiles]) {
    NSString* title = [profile isEqualToString:@"default"] ? @"默认（内置）" : profile;
    Item(_dictionary, title, profile);
  }
  Select(_dictionary, [config[@"dictionary"] isKindOfClass:NSString.class]
                           ? config[@"dictionary"]
                           : @"default");

  NSMutableArray* remaining = [NSMutableArray array];
  NSArray* fuzzy = [config[@"fuzzy"] isKindOfClass:NSArray.class]
                        ? config[@"fuzzy"]
                        : @[];
  for (NSButton* check in _fuzzyChecks) check.state = NSControlStateValueOff;
  for (id value in fuzzy) {
    if (![value isKindOfClass:NSArray.class] || [value count] != 2 ||
        ![value[0] isKindOfClass:NSString.class] ||
        ![value[1] isKindOfClass:NSString.class])
      continue;
    NSString* from = value[0];
    NSString* to = value[1];
    BOOL preset = NO;
    NSArray* presets = FuzzyPresets();
    for (NSUInteger i = 0; i < presets.count; ++i) {
      if (FuzzyPairMatches(presets[i], from, to)) {
        _fuzzyChecks[i].state = NSControlStateValueOn;
        preset = YES;
        break;
      }
    }
    if (!preset) [remaining addObject:[NSString stringWithFormat:@"%@/%@", from, to]];
  }
  _fuzzyExtra.stringValue = [remaining componentsJoinedByString:@", "];
}

- (void)pagingChanged:(id)sender {
  BOOL custom = [_paging.selectedItem.representedObject isEqual:@""];
  _pagingCustom.hidden = !custom;
  _pagingNote.hidden = custom;
  if (sender && custom) [self.window makeFirstResponder:_pagingCustom];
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
          : (_export.enabled ? @"作用于拼音和英文输入。粘贴时保留原文。" : layout);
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
  config[@"activation_mode"] = _activationMode.selectedItem.representedObject;
  id selectedPunct = _punct.selectedItem.representedObject;
  config[@"punct"] = selectedPunct ? selectedPunct : @"zh";
  NSString* paging = _paging.selectedItem.representedObject;
  config[@"paging_keys"] = paging.length ? paging : _pagingCustom.stringValue;
  config[@"english"] = @(_english.state == NSControlStateValueOn);
  config[@"no_lm"] = @(_lm.state != NSControlStateValueOn);
  NSMutableArray* fuzzy = [NSMutableArray array];
  NSArray* presets = FuzzyPresets();
  for (NSUInteger i = 0; i < presets.count; ++i) {
    if (_fuzzyChecks[i].state == NSControlStateValueOn)
      [fuzzy addObject:presets[i]];
  }
  for (NSString* raw in [_fuzzyExtra.stringValue componentsSeparatedByString:@","]) {
    NSString* token = [raw stringByTrimmingCharactersInSet:
                                 NSCharacterSet.whitespaceAndNewlineCharacterSet];
    if (!token.length) continue;
    NSString* from = nil;
    NSString* to = nil;
    if (!ParseFuzzyToken(token, &from, &to)) {
      [self message:[NSString stringWithFormat:@"模糊音格式有误：%@（例如 in/ing）", token]
              error:YES];
      return;
    }
    BOOL duplicate = NO;
    for (NSArray* pair in fuzzy) {
      if (FuzzyPairMatches(pair, from, to)) {
        duplicate = YES;
        break;
      }
    }
    if (!duplicate) [fuzzy addObject:@[from, to]];
  }
  config[@"fuzzy"] = fuzzy;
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
  id selectedDictionary = _dictionary.selectedItem.representedObject;
  config[@"dictionary"] = selectedDictionary ? selectedDictionary : @"default";
  NSError* error = nil;
  if (![_engine applyConfiguration:config replacing:_original error:&error]) {
    [self message:error.localizedDescription error:YES];
    return;
  }
  _original = [config copy];
  _result.string = @"";
  if (self.didApply) self.didApply();
  [self message:@"已应用。" error:NO];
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

- (void)importDictionary:(id)sender {
  NSOpenPanel* panel = NSOpenPanel.openPanel;
  panel.allowsMultipleSelection = NO;
  panel.canChooseDirectories = NO;
  [panel beginSheetModalForWindow:self.window
                completionHandler:^(NSModalResponse response) {
    if (response != NSModalResponseOK) return;
    NSError* error = nil;
    NSString* profile = [_engine importDictionaryAtURL:panel.URL error:&error];
    if (!profile) {
      NSString* message = error.localizedDescription;
      [self message:message ? message : @"导入码表失败。" error:YES];
      return;
    }
    [_dictionary removeAllItems];
    for (NSString* name in [_engine dictionaryProfiles])
      Item(_dictionary, [name isEqualToString:@"default"] ? @"默认（内置）" : name, name);
    Select(_dictionary, profile);
    [self message:[NSString stringWithFormat:@"已导入码表 %@，点击“应用设置”后启用。", profile]
            error:NO];
  }];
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
    alert.informativeText = @"输入法服务将退出并重新加载。";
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
