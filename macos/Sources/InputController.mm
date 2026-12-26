// ShouzibiluInputController - IMKInputController 子类
//
// 按键 -> 拼音缓冲 -> np_query -> 自绘候选窗（IMKCandidates 在 macOS 26
// 不渲染候选文字，弃用）-> 上屏 + np_commit。
//
// 交互（与 web 版 ime-editor.js 语义对齐）：
//   字母/'      追加输入
//   空格/Tab/1  上屏高亮行第 1 列；2–9 选择对应列，0 选第 10 列
//   ↑↓ / , .    高亮行 ±1（整行蓝底，跨窗口自动滚动）
//   ← / →       组词光标按音节边界左/右移（查询只取光标前缀，
//               供逐字/逐词确认造词）；Home/End 到首/末边界
//   PgUp PgDn / [ ]   高亮行 ±4（符号键由 paging_keys 配置）
//   未绑定的 -   保留整个英文单词，空格或回车原文上屏
//   回车        原文上屏；Esc 清除；退格删码（并中止学习会话）
//   Shift 单击  切换中/英文；Shift+字母 先原文上屏再透出
//   标点        顶上屏高亮行首列后插对应中文标点
//   空缓冲 ,    上屏「，」（config.json 开 dynamic_comma 才进动态词模式）
//   连续分次上屏拼出的 2-8 字串自动学习为新词（np_learn_word）
//
// Distributed under the GPL-3.0; see LICENSE.
#import "InputSession.h"

#import "AppDelegate.h"
#import "CandidatePanel.h"
#import "Engine.h"
#import "Keyboard.h"

#include "input_keys.h"
#include "punctuation.h"

// 虚拟键码 kVK_* 来自 HIToolbox/Events.h（已由 InputMethodKit 头引入）。

static const NSInteger kVisibleRows = 4;  // 候选窗可见行数

// Keep letters, digits and whitespace on the host's normal path. Every other
// printable US-keyboard symbol is handled by the shared mapping table.
static NSString* MapPunct(unichar ch, NSString* style, BOOL* singleOpen, BOOL* doubleOpen) {
  if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
      (ch >= '0' && ch <= '9') || ch == ' ') return nil;
  if (!((ch >= '!' && ch <= '/') || (ch >= ':' && ch <= '@') ||
        (ch >= '[' && ch <= '`') || (ch >= '{' && ch <= '~')))
    return nil;
  bool single = *singleOpen;
  bool doubleQuote = *doubleOpen;
  const char* styleUtf8 = style ? style.UTF8String : "zh";
  std::string value = szvim::Encode(
      szvim::PunctuationFor(ch, styleUtf8, single, doubleQuote));
  *singleOpen = single;
  *doubleOpen = doubleQuote;
  return [NSString stringWithUTF8String:value.c_str()];
}

@implementation SZBInputSession {
  SZBAppDelegate* _app;
  SZBCandidatePanel* _panel;       // 懒创建的自绘候选窗
  NSMutableString* _buffer;        // 拼音、带连字符的英文或以 , 开头的动态词
  NSArray<NSDictionary*>* _candidateData;
  NSInteger _columns;              // 当前候选窗的列数，按屏上所示选词
  NSInteger _selectedRow;          // 高亮行（全局行号）
  NSInteger _rowStart;             // 候选窗首行（全局行号）
  NSInteger _caret;                // 组词光标（buffer 内下标，查询只取前缀）
  NSArray<NSNumber*>* _boundaries; // 音节边界（caret 左右移动的站位）
  BOOL _dynamicMode;               // buffer 以 , 开头：动态词模式
  BOOL _literalMode;               // 连字符英文整词，不查候选、不学习
  BOOL _shiftAlone;                // shift 按下后未组合其它键
  BOOL _singleOpen;
  BOOL _doubleOpen;
  // 学习会话（同 web 版 sessionAccum/finishSession）：连续分次上屏
  // 拼出的 2-8 字串，在组字清空时整体学习为新词。
  NSMutableArray<NSString*>* _sessionKeys;
  NSMutableString* _sessionText;
  NSInteger _sessionCommits;
  // A composition revisits the same prefixes when the user backspaces or
  // moves the syllable caret. Keep the hot path in memory for this session.
  NSCache<NSString*, NSArray<NSDictionary*>*>* _candidateCache;
  NSCache<NSString*, NSArray<NSNumber*>*>* _boundaryCache;
  NSUInteger _cacheGeneration;
}

- (instancetype)initWithApp:(SZBAppDelegate*)app {
  if ((self = [super init])) {
    _app = app;
    _singleOpen = YES;
    _doubleOpen = YES;
    _buffer = [NSMutableString string];
    _candidateData = @[];
    _candidateCache = [[NSCache alloc] init];
    _candidateCache.countLimit = 64;
    _boundaryCache = [[NSCache alloc] init];
    _boundaryCache.countLimit = 32;
  }
  return self;
}

- (SZBLEngine*)engine {
  return _app.engine;
}

- (NSArray<NSDictionary*>*)cachedCandidatesForInput:(NSString*)input {
  if (input.length == 0) return @[];
  if (_cacheGeneration != self.engine.queryGeneration) {
    [_candidateCache removeAllObjects];
    [_boundaryCache removeAllObjects];
    _cacheGeneration = self.engine.queryGeneration;
  }
  NSArray<NSDictionary*>* cached = [_candidateCache objectForKey:input];
  if (cached) return cached;
  NSArray<NSDictionary*>* result = [self.engine candidatesForInput:input];
  [_candidateCache setObject:result forKey:input];
  return result;
}

- (NSArray<NSNumber*>*)cachedBoundariesForInput:(NSString*)input {
  if (input.length == 0) return @[];
  if (_cacheGeneration != self.engine.queryGeneration) {
    [_candidateCache removeAllObjects];
    [_boundaryCache removeAllObjects];
    _cacheGeneration = self.engine.queryGeneration;
  }
  NSArray<NSNumber*>* cached = [_boundaryCache objectForKey:input];
  if (cached) return cached;
  NSArray<NSNumber*>* result = [self.engine segmentBoundariesForInput:input];
  [_boundaryCache setObject:result forKey:input];
  return result;
}

#pragma mark - 事件入口

- (BOOL)handleEvent:(NSEvent*)event client:(id)sender {
  @try {
    return [self handleEventImpl:event client:sender];
  } @catch (NSException* e) {
    NSLog(@"Shouzibilu: EXCEPTION in handleEvent: %@ — %@\n%@", e.name,
          e.reason, [e.callStackSymbols componentsJoinedByString:@"\n"]);
    return NO;
  }
}

- (BOOL)handleEventImpl:(NSEvent*)event client:(id)sender {
  id<IMKTextInput, NSObject> client = sender;

  if (event.type == NSEventTypeFlagsChanged) {
    [self handleFlagsChanged:event client:client];
    return NO;  // 修饰键事件本身不吞
  }
  if (event.type != NSEventTypeKeyDown) return NO;

  _shiftAlone = NO;  // shift 与其它键组合，不算单击

  NSEventModifierFlags mods =
      event.modifierFlags &
      (NSEventModifierFlagCommand | NSEventModifierFlagControl |
       NSEventModifierFlagOption);
  if (mods != 0) {
    if (_buffer.length) [self commitLiteral:client];
    return NO;
  }
  unsigned short keyCode = event.keyCode;
  NSString* chars = [self.engine.keyboard characterForEvent:event];
  unichar ch = chars.length == 1 ? [chars characterAtIndex:0] : 0;
  // 未重映射的英文和快捷键仍交给应用，保留宿主的默认行为。
  auto passThrough = [&]() -> BOOL {
    if (!chars || [chars isEqual:event.characters]) return NO;
    [client insertText:chars replacementRange:NSMakeRange(NSNotFound, 0)];
    return YES;
  };
  if (_app.asciiMode) return passThrough();

  if (_candidateData.count && ch) {
    int delta = szvim::PagingDelta(self.engine.pagingKeys.UTF8String, ch, kVisibleRows);
    if (delta) {
      [self moveRowBy:delta client:client];
      return YES;
    }
  }

  // 微软、搜狗、紫光等方案中的分号只有在合法的第二键位置才参与组码。
  if ((ch >= 'a' && ch <= 'z') ||
      (!_dynamicMode && _buffer.length && szvim::ExtendsLiteralWord(ch, _literalMode)) ||
      (ch == ';' && !_dynamicMode && !_literalMode &&
       [self.engine canTypeSemicolon:_buffer caret:_caret])) {
    [_buffer insertString:[NSString stringWithFormat:@"%c", ch]
                  atIndex:_caret];
    _caret++;
    [self updateComposition:client];
    return YES;
  }
  // 大写字母（shift/caps）：原文上屏已有输入，字母透给应用
  if (ch >= 'A' && ch <= 'Z') {
    if (_buffer.length) [self commitLiteral:client];
    return passThrough();
  }
  // 音节分隔符（动态词模式不用）
  if (ch == '\'' && !_dynamicMode && _caret > 0 &&
      [_buffer characterAtIndex:_caret - 1] != '\'') {
    [_buffer insertString:@"'" atIndex:_caret];
    _caret++;
    [self updateComposition:client];
    return YES;
  }
  // 空缓冲：逗号（开了 dynamic_comma 才进动态词模式），可映射标点直接上屏
  if (_buffer.length == 0) {
    if (ch == ',' && [[self engine] dynamicCommaEnabled]) {
      [_buffer appendString:@","];
      _caret = 1;
      [self updateComposition:client];
      return YES;
    }
    NSString* punct = MapPunct(ch, self.engine.configuration[@"punct"], &_singleOpen,
                               &_doubleOpen);
    if (punct) {
      [client insertText:punct replacementRange:NSMakeRange(NSNotFound, 0)];
      return YES;
    }
    return passThrough();
  }

  if (ch == ' ') keyCode = kVK_Space;
  else if (keyCode == kVK_Space) keyCode = 0;
  switch (keyCode) {
    case kVK_Delete:
      if (_caret > 0) {
        [self abortSession];  // 与 web 版一致：退格中止学习会话
        [_buffer deleteCharactersInRange:NSMakeRange(_caret - 1, 1)];
        _caret--;
      }
      if (_buffer.length) {
        [self updateComposition:client];
      } else {
        [self clearComposition:client];
      }
      return YES;
    case kVK_Escape:
      [self clearComposition:client];
      return YES;
    case kVK_Return:
    case kVK_ANSI_KeypadEnter:
      [self commitLiteral:client];
      return YES;
    case kVK_Space:
    case kVK_Tab:
      if (_dynamicMode && _candidateData.count == 0) {
        [self commitDynamicFallback:client];
      } else if (_candidateData.count == 0) {
        [self commitLiteral:client];
      } else {
        [self commitColumn:0 client:client];
      }
      return YES;
    case kVK_UpArrow:
      [self moveRowBy:-1 client:client];
      return YES;
    case kVK_DownArrow:
      [self moveRowBy:1 client:client];
      return YES;
    case kVK_LeftArrow:
      [self moveCaretBy:-1 client:client];
      return YES;
    case kVK_RightArrow:
      [self moveCaretBy:1 client:client];
      return YES;
    case kVK_PageUp:
      [self moveRowBy:-kVisibleRows client:client];
      return YES;
    case kVK_PageDown:
      [self moveRowBy:kVisibleRows client:client];
      return YES;
    case kVK_Home:
    case kVK_End:
      [self moveCaretToEdge:(keyCode == kVK_End) client:client];
      return YES;
  }

  // 数字键只选当前行，越界不能选中下一行的词。
  if (ch >= '0' && ch <= '9') {
    NSInteger column = ch == '0' ? 9 : ch - '1';
    if (column >= _columns) return YES;
    if (_candidateData.count == 0) {
      [self commitLiteral:client];
      return passThrough();  // 无候选：原文上屏，数字透给应用
    }
    [self commitColumn:column client:client];
    return YES;
  }
  // 可映射标点：顶上屏高亮行首列/原文，再插中文标点
  NSString* punct = MapPunct(ch, self.engine.configuration[@"punct"], &_singleOpen,
                             &_doubleOpen);
  if (punct) {
    if (_dynamicMode) {
      [self commitDynamicFallback:client];
    } else if (_candidateData.count) {
      [self commitCandidateAtIndex:_selectedRow * _columns client:client];
    } else {
      [self commitLiteral:client];
    }
    [client insertText:punct replacementRange:NSMakeRange(NSNotFound, 0)];
    return YES;
  }
  // 其余字符：顶上屏首选/原文，字符透给应用
  if (_candidateData.count && !_dynamicMode) {
    [self commitCandidateAtIndex:_selectedRow * _columns client:client];
  } else {
    [self commitLiteral:client];
  }
  return passThrough();
}

- (void)handleFlagsChanged:(NSEvent*)event
                    client:(id<IMKTextInput, NSObject>)client {
  unsigned short keyCode = event.keyCode;
  if ((keyCode != kVK_Shift && keyCode != kVK_RightShift) ||
      (event.modifierFlags &
       (NSEventModifierFlagControl | NSEventModifierFlagCommand | NSEventModifierFlagOption))) {
    _shiftAlone = NO;
    return;
  }
  if (event.modifierFlags & NSEventModifierFlagShift) {
    _shiftAlone = YES;  // 按下；是否"单击"看后续有无 keyDown
  } else if (_shiftAlone) {
    _shiftAlone = NO;
    if (_buffer.length) [self commitLiteral:client];
    _app.asciiMode = !_app.asciiMode;
  }
}

#pragma mark - 组字与候选

- (void)updateComposition:(id<IMKTextInput, NSObject>)client {
  [self showMarkedText:client];
  _columns = [SZBLEngine candidateColumnsForConfiguration:self.engine.configuration];

  _dynamicMode = [_buffer hasPrefix:@","];
  _literalMode = szvim::IsLiteralWord(_buffer.UTF8String);
  if (_dynamicMode) {
    _candidateData = [self dynamicCandidates];
  } else if (_literalMode) {
    _boundaries = nil;
    _candidateData = @[];
  } else {
    _boundaries = [self cachedBoundariesForInput:_buffer];
    NSString* prefix = [_buffer substringToIndex:_caret];
    _candidateData = [self cachedCandidatesForInput:prefix];
  }
  _selectedRow = 0;
  _rowStart = 0;
  [self updateCandidatesDisplay:client];
}

// 光标移动后：只重查前缀（音节边界不动），重置高亮行。
- (void)caretChanged:(id<IMKTextInput, NSObject>)client {
  [self showMarkedText:client];
  if (_literalMode) return;
  NSString* prefix = [_buffer substringToIndex:_caret];
  _candidateData = [self cachedCandidatesForInput:prefix];
  _selectedRow = 0;
  _rowStart = 0;
  [self updateCandidatesDisplay:client];
}

// 组词光标按音节边界左/右移（web 版 ArrowLeft/ArrowRight 同款）。
- (void)moveCaretBy:(NSInteger)delta
             client:(id<IMKTextInput, NSObject>)client {
  if (_dynamicMode) return;
  NSInteger target = _caret;
  if (_literalMode) {
    target = MIN(MAX(_caret + delta, 0), (NSInteger)_buffer.length);
  } else if (delta < 0) {
    for (NSInteger i = (NSInteger)_boundaries.count - 1; i >= 0; i--) {
      NSInteger b = _boundaries[i].integerValue;
      if (b < _caret) {
        target = b;
        break;
      }
    }
  } else {
    for (NSNumber* n in _boundaries) {
      if (n.integerValue > _caret) {
        target = n.integerValue;
        break;
      }
    }
  }
  if (target == _caret) return;
  _caret = target;
  [self caretChanged:client];
}

// Home/End：光标到首/末音节边界。
- (void)moveCaretToEdge:(BOOL)end
                 client:(id<IMKTextInput, NSObject>)client {
  if (_dynamicMode) return;
  NSInteger target = end ? (NSInteger)_buffer.length : 0;
  if (target == _caret) return;
  _caret = target;
  [self caretChanged:client];
}

// 动态词候选：精确匹配优先，其余按 key 字典序（同 web 版）。
- (NSArray<NSDictionary*>*)dynamicCandidates {
  if (_buffer.length < 2) return @[];  // 裸逗号不进菜单
  NSDictionary<NSString*, NSString*>* mappings = [[self engine] mappings];
  NSMutableArray<NSDictionary*>* exact = [NSMutableArray array];
  NSMutableArray<NSDictionary*>* prefix = [NSMutableArray array];
  for (NSString* key in mappings) {
    if ([key isEqualToString:_buffer]) {
      [exact addObject:@{@"text" : mappings[key]}];
    } else if ([key hasPrefix:_buffer]) {
      [prefix addObject:@{@"text" : mappings[key], @"key" : key}];
    }
  }
  [prefix sortUsingComparator:^NSComparisonResult(NSDictionary* a,
                                                  NSDictionary* b) {
    return [a[@"key"] compare:b[@"key"]];
  }];
  NSMutableArray<NSDictionary*>* all =
      [NSMutableArray arrayWithArray:exact];
  [all addObjectsFromArray:prefix];
  if (all.count > 50) [all removeObjectsInRange:NSMakeRange(50, all.count - 50)];
  return all;
}

// 把可见窗口（_rowStart 起最多 kVisibleRows 行）喂给自绘候选窗。
- (void)updateCandidatesDisplay:(id<IMKTextInput, NSObject>)client {
  NSInteger total = (NSInteger)_candidateData.count;
  if (total == 0) {
    [_panel hide];
    return;
  }
  NSInteger totalRows = (total + _columns - 1) / _columns;
  _selectedRow = MIN(MAX(_selectedRow, 0), totalRows - 1);
  // 滚动窗口保持高亮行可见
  if (_selectedRow < _rowStart) _rowStart = _selectedRow;
  if (_selectedRow >= _rowStart + kVisibleRows)
    _rowStart = _selectedRow - kVisibleRows + 1;
  _rowStart = MIN(MAX(_rowStart, 0), MAX(totalRows - kVisibleRows, 0));

  NSInteger rowsShown = MIN(kVisibleRows, totalRows - _rowStart);
  NSMutableArray<NSArray<NSString*>*>* rows =
      [NSMutableArray arrayWithCapacity:rowsShown];
  for (NSInteger r = 0; r < rowsShown; r++) {
    NSInteger base = (_rowStart + r) * _columns;
    NSInteger n = MIN(_columns, total - base);
    NSMutableArray<NSString*>* row = [NSMutableArray arrayWithCapacity:n];
    for (NSInteger c = 0; c < n; c++) {
      [row addObject:_candidateData[base + c][@"text"]];
    }
    [rows addObject:row];
  }

  if (!_panel) _panel = [[SZBCandidatePanel alloc] init];
  [_panel updateWithRows:rows highlightRow:_selectedRow - _rowStart];
  [_panel showAtCaretRect:[self caretRect:client]];
}

- (NSRect)caretRect:(id<IMKTextInput, NSObject>)client {
  NSRect rect = NSZeroRect;
  // 用组字文本内下标的行矩形（Squirrel 同款）；
  // firstRectForCharacterRange: 要的是文档范围，组字时拿到的是
  // 垃圾值，表现为"候选窗离光标很远"。
  if ([client respondsToSelector:@selector(attributesForCharacterIndex:
                                           lineHeightRectangle:)]) {
    [client attributesForCharacterIndex:0 lineHeightRectangle:&rect];
  }
  if (NSIsEmptyRect(rect)) {  // 客户端不支持时退到鼠标位置
    NSPoint mouse = [NSEvent mouseLocation];
    rect = NSMakeRect(mouse.x, mouse.y, 1, 20);
  }
  return rect;
}

- (void)showMarkedText:(id<IMKTextInput, NSObject>)client {
  NSDictionary* attrs =
      @{NSUnderlineStyleAttributeName : @(NSUnderlineStyleSingle)};
  NSAttributedString* marked =
      [[NSAttributedString alloc] initWithString:_buffer attributes:attrs];
  [client setMarkedText:marked
        selectionRange:NSMakeRange(_caret, 0)
      replacementRange:NSMakeRange(NSNotFound, 0)];
}

- (void)resetState {
  [_buffer setString:@""];
  _candidateData = @[];
  _selectedRow = 0;
  _rowStart = 0;
  _caret = 0;
  _boundaries = @[];
  _dynamicMode = NO;
  _literalMode = NO;
  [_candidateCache removeAllObjects];
  [_boundaryCache removeAllObjects];
  [_panel hide];
}

- (void)clearComposition:(id<IMKTextInput, NSObject>)client {
  [self abortSession];
  [self resetState];
  [client setMarkedText:@""
        selectionRange:NSMakeRange(0, 0)
      replacementRange:NSMakeRange(NSNotFound, 0)];
}

// 原始输入原文上屏（回车/Esc 之外的"放弃组字"路径）。
- (void)commitLiteral:(id<IMKTextInput, NSObject>)client {
  if (_buffer.length == 0) return;
  NSString* text = [_buffer copy];
  [self abortSession];
  [self resetState];
  [client insertText:text replacementRange:NSMakeRange(NSNotFound, 0)];
}

// 动态词模式空格回退（同 web 版 commitDynamicBest）：
// 有候选上屏首选；无候选输出「，」+ 已输字母。
- (void)commitDynamicFallback:(id<IMKTextInput, NSObject>)client {
  if (_candidateData.count) {
    [self commitCandidateAtIndex:0 client:client];
    return;
  }
  NSString* rest = [_buffer substringFromIndex:1];
  [self abortSession];
  [self resetState];
  [client insertText:[NSString stringWithFormat:@"，%@", rest]
    replacementRange:NSMakeRange(NSNotFound, 0)];
}

// 上屏高亮行第 col 列（列越界则吞掉）。
- (void)commitColumn:(NSInteger)col
              client:(id<IMKTextInput, NSObject>)client {
  NSInteger index = _selectedRow * _columns + col;
  if (index >= (NSInteger)_candidateData.count) return;
  [self commitCandidateAtIndex:index client:client];
}

- (void)commitCandidateAtIndex:(NSInteger)index
                        client:(id<IMKTextInput, NSObject>)client {
  if (index < 0 || index >= (NSInteger)_candidateData.count) {
    [self commitLiteral:client];
    return;
  }
  NSDictionary* cand = _candidateData[index];
  NSString* text = cand[@"text"];

  if (_dynamicMode) {
    [self abortSession];  // 动态词不参与学习
    [self resetState];
    [client insertText:text replacementRange:NSMakeRange(NSNotFound, 0)];
    return;
  }

  NSUInteger consumed = [cand[@"consumed"] unsignedIntegerValue];
  if (consumed > _buffer.length) consumed = _buffer.length;
  // 候选可能只消费输入前缀，余码继续组字（与 web 版行为一致）。
  NSString* rest = [_buffer substringFromIndex:consumed];
  while ([rest hasPrefix:@"'"]) rest = [rest substringFromIndex:1];

  [self sessionAccumText:text segments:cand[@"segments"]];
  [[self engine] commitSegments:cand[@"segments"]];
  [_buffer setString:rest];
  _caret = _buffer.length;  // 上屏后光标回末尾（同 web 版）
  [client insertText:text replacementRange:NSMakeRange(NSNotFound, 0)];

  if (_buffer.length) {
    [self updateComposition:client];
  } else {
    [self finishSessionIfComplete];
    [self resetState];
  }
}

#pragma mark - 学习会话（同 web 版 ime-editor.js）

- (void)sessionAccumText:(NSString*)text
                segments:(NSArray<NSDictionary*>*)segments {
  if (!_sessionKeys) {
    _sessionKeys = [NSMutableArray array];
    _sessionText = [NSMutableString string];
    _sessionCommits = 0;
  }
  for (NSDictionary* seg in segments) {
    NSString* key = seg[@"key"];
    if (key) [_sessionKeys addObject:key];
  }
  [_sessionText appendString:text];
  _sessionCommits++;
}

- (void)finishSessionIfComplete {
  if (_sessionCommits >= 2 && _sessionText.length >= 2 &&
      _sessionText.length <= 8) {
    [[self engine] learnWord:_sessionText
                         key:[_sessionKeys componentsJoinedByString:@" "]];
  }
  [self abortSession];
}

- (void)abortSession {
  _sessionKeys = nil;
  _sessionText = nil;
  _sessionCommits = 0;
}

#pragma mark - 候选窗导航

// 高亮行移动 delta 行（±1 逐行，±kVisibleRows 翻页）。
- (void)moveRowBy:(NSInteger)delta client:(id<IMKTextInput, NSObject>)client {
  if (_candidateData.count == 0) return;
  NSInteger totalRows = ((NSInteger)_candidateData.count + _columns - 1) / _columns;
  _selectedRow = MIN(MAX(_selectedRow + delta, 0), totalRows - 1);
  [self updateCandidatesDisplay:client];
}

- (void)deactivate:(id)client {
  _shiftAlone = NO;
  [self commitLiteral:client];
}

- (void)close {
  [_panel hide];
}

@end

// IMK constructs one controller per client proxy and delivers menu actions
// to that same controller. Keep the routing independent of the remote proxy.
@interface ShouzibiluInputController : IMKInputController
@end

@implementation ShouzibiluInputController {
  SZBInputSession* _input;
}

- (SZBInputSession*)input {
  if (!_input) _input = [[SZBInputSession alloc] initWithApp:(SZBAppDelegate*)NSApp.delegate];
  return _input;
}

- (SZBLEngine*)engine {
  return ((SZBAppDelegate*)NSApp.delegate).engine;
}

- (NSUInteger)recognizedEvents:(id)sender {
  return NSEventMaskKeyDown | NSEventMaskFlagsChanged;
}

// 注意：IMK 的事件分发选择器是 handleEvent:client:（IMKServerInput
// 协议方法，Apple 文档中的 handle(_:client:) 是它的 Swift 名）。
// 若只实现 handle:client:，控制器等于没实现任何输入入口，IMK 会退回
// keybinding 通道（NSKeyBindingManager interpretKeyEvents:）：字母经
// 默认 insertText: 原样进应用（表现为"只能打字母"），FlagsChanged
// 事件则被断言拒收抛异常 —— 2026-07 在 macOS 26 实测排障结论，
// 与 Squirrel 二进制的实现方式核对过。
- (BOOL)handleEvent:(NSEvent*)event client:(id)sender {
  return [self.input handleEvent:event client:sender];
}

- (void)commitComposition:(id)sender {
  [_input commitLiteral:sender];
}

- (void)deactivateServer:(id)sender {
  [(SZBAppDelegate*)NSApp.delegate inputSourceWillDeactivate];
  [_input deactivate:sender];
  [super deactivateServer:sender];
}

- (void)activateServer:(id)sender {
  [(SZBAppDelegate*)NSApp.delegate inputSourceDidActivate];
  [super activateServer:sender];
}

- (void)inputControllerWillClose {
  [_input close];
  [super inputControllerWillClose];
}

#pragma mark - 输入法菜单

- (NSMenu*)menu {
  SZBAppDelegate* delegate = (SZBAppDelegate*)NSApp.delegate;
  NSMenu* menu = [[NSMenu alloc] initWithTitle:@"手自笔录"];

  NSMenuItem* toggle = [[NSMenuItem alloc]
      initWithTitle:delegate.asciiMode ? @"切换为中文" : @"切换为英文"
             action:@selector(toggleASCIIModeAction:)
      keyEquivalent:@""];
  toggle.target = self;
  [menu addItem:toggle];
  [menu addItem:[NSMenuItem separatorItem]];

  NSMenuItem* settings = [menu addItemWithTitle:@"手自笔录设置…"
                                         action:@selector(settingsAction:)
                                  keyEquivalent:@""];
  settings.target = self;

  NSMenuItem* dictionaries = [[NSMenuItem alloc] initWithTitle:@"码表"
                                                         action:nil
                                                  keyEquivalent:@""];
  NSMenu* dictionaryMenu = [[NSMenu alloc] initWithTitle:@"码表"];
  NSString* selectedProfile = [delegate.engine dictionaryProfile];
  for (NSString* profile in [delegate.engine dictionaryProfiles]) {
    NSString* title = [profile isEqualToString:@"default"] ? @"默认（内置）" : profile;
    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:title
                                                  action:@selector(selectDictionaryAction:)
                                           keyEquivalent:@""];
    item.target = self;
    item.representedObject = profile;
    item.state = [profile isEqualToString:selectedProfile] ? NSControlStateValueOn
                                                            : NSControlStateValueOff;
    [dictionaryMenu addItem:item];
  }
  dictionaries.submenu = dictionaryMenu;
  [menu addItem:dictionaries];

  NSMenuItem* reload =
      [[NSMenuItem alloc] initWithTitle:@"重新加载词库与配置"
                                 action:@selector(reloadEngineAction:)
                          keyEquivalent:@""];
  reload.target = self;
  [menu addItem:reload];

  NSMenuItem* openDir =
      [[NSMenuItem alloc] initWithTitle:@"打开配置目录（config/mappings/词表）"
                                 action:@selector(openSupportDirAction:)
                          keyEquivalent:@""];
  openDir.target = self;
  [menu addItem:openDir];
  [menu addItem:[NSMenuItem separatorItem]];

  NSMenuItem* exportFreq =
      [[NSMenuItem alloc] initWithTitle:@"导出用户词频统计…"
                                 action:@selector(exportUserFreqAction:)
                          keyEquivalent:@""];
  exportFreq.target = self;
  [menu addItem:exportFreq];
  return menu;
}

- (void)toggleASCIIModeAction:(id)sender {
  SZBAppDelegate* delegate = (SZBAppDelegate*)NSApp.delegate;
  delegate.asciiMode = !delegate.asciiMode;
}

- (void)settingsAction:(id)sender {
  [(SZBAppDelegate*)NSApp.delegate showSettings];
}

- (void)selectDictionaryAction:(NSMenuItem*)sender {
  NSError* error = nil;
  if (![[self engine] selectDictionaryProfile:sender.representedObject error:&error]) {
    [[NSAlert alertWithError:error] runModal];
  }
}

- (void)reloadEngineAction:(id)sender {
  NSError* error = nil;
  if (![self.engine reload:&error]) {
    [[NSAlert alertWithError:error] runModal];
  } else {
    ((SZBAppDelegate*)NSApp.delegate).asciiMode = [self.engine.configuration[@"english"] boolValue];
  }
}

- (void)openSupportDirAction:(id)sender {
  // openURL: 在输入法菜单路径下常无效，selectFile: 走 Finder 可靠。
  [[NSWorkspace sharedWorkspace]
       selectFile:nil
      inFileViewerRootedAtPath:[[self engine].supportDir path]];
}

- (void)exportUserFreqAction:(id)sender {
  NSURL* file = [[self engine] exportUserFreq];
  if (file) {
    [[NSWorkspace sharedWorkspace] selectFile:file.path
                     inFileViewerRootedAtPath:file.URLByDeletingLastPathComponent
                                                  .path];
  } else {
    NSLog(@"Shouzibilu: export user freq failed");
  }
}

@end
