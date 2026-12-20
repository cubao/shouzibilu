// GPL-3.0.
#import "VimPanel.h"

#import "BufferView.h"
#import "Engine.h"
#import "Keyboard.h"
#import "VimSession.h"

using namespace szvim;
using namespace szvim::mac;

@interface SZBVimContent : NSView
@end
@implementation SZBVimContent
- (BOOL)isFlipped {
  return YES;
}
- (void)drawRect:(NSRect)dirty {
  [NSColor.windowBackgroundColor setFill];
  NSRectFill(self.bounds);
}
@end

namespace {
NSTextField* Label(NSView* parent, NSFont* font) {
  NSTextField* label = [NSTextField labelWithString:@""];
  label.lineBreakMode = NSLineBreakByTruncatingTail;
  label.font = font;
  [parent addSubview:label];
  return label;
}

NSAttributedString* Candidates(const Composition& c) {
  auto line = [[NSMutableAttributedString alloc] init];
  auto append = [&](NSString* value, NSColor* color, CGFloat size, NSFontWeight weight) {
    [line appendAttributedString:[[NSAttributedString alloc]
                                     initWithString:value
                                         attributes:@{
                                           NSForegroundColorAttributeName: color,
                                           NSFontAttributeName: [NSFont systemFontOfSize:size
                                                                                  weight:weight]
                                         }]];
  };
  size_t first = c.page * Composition::page_size;
  for (size_t i = first; i < c.candidates.size() && i < first + Composition::page_size; ++i) {
    append([NSString stringWithFormat:@"%zu ", i - first + 1], NSColor.secondaryLabelColor, 12,
           NSFontWeightMedium);
    append(@(c.candidates[i].text.c_str()),
           i == first ? NSColor.controlAccentColor : NSColor.labelColor, 16,
           i == first ? NSFontWeightSemibold : NSFontWeightRegular);
    append(@"   ", NSColor.labelColor, 14, NSFontWeightRegular);
  }
  if (!line.length)
    append(@"无候选 · 回车输入原文", NSColor.secondaryLabelColor, 13, NSFontWeightRegular);
  return line;
}
}  // namespace

@implementation SZBVimPanel {
  SZBLEngine* _engine;
  SZBBufferView* _buffer;
  NSSegmentedControl* _scopes;
  NSTextField *_mode, *_language, *_status, *_candidates, *_hint, *_position, *_scopeHint;
  NSButton *_copy, *_paste, *_cancel, *_save;
  NSRect _caret;
  NSEventModifierFlags _held;
  NSEventModifierFlags _tap;
}

- (instancetype)initWithSession:(SZBVimSession*)session engine:(SZBLEngine*)engine {
  self =
      [super initWithContentRect:NSMakeRect(0, 0, 700, 260)
                       styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                         backing:NSBackingStoreBuffered
                           defer:NO];
  if (self) {
    _session = session;
    __weak SZBVimPanel* weak = self;
    session.didFinishSaving = ^{
      if (weak.active) [weak refresh];
    };
    _engine = engine;
    self.title = @"手自笔录 · Vim";
    self.level = NSStatusWindowLevel;
    self.opaque = NO;
    self.hasShadow = YES;
    self.hidesOnDeactivate = NO;
    self.becomesKeyOnlyIfNeeded = YES;
    self.collectionBehavior =
        NSWindowCollectionBehaviorMoveToActiveSpace | NSWindowCollectionBehaviorFullScreenAuxiliary;
    self.backgroundColor = NSColor.clearColor;
    SZBVimContent* root = [[SZBVimContent alloc] initWithFrame:self.contentView.bounds];
    root.wantsLayer = YES;
    root.layer.cornerRadius = 13;
    root.layer.masksToBounds = YES;
    self.contentView = root;
    auto small = [NSFont systemFontOfSize:12];
    _mode = Label(root, [NSFont monospacedSystemFontOfSize:13 weight:NSFontWeightBold]);
    _mode.textColor = NSColor.controlAccentColor;
    _language = Label(root, [NSFont systemFontOfSize:13 weight:NSFontWeightMedium]);
    _position = Label(root, [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular]);
    _position.textColor = NSColor.secondaryLabelColor;
    _scopeHint = Label(root, small);
    _scopeHint.textColor = NSColor.secondaryLabelColor;
    _scopeHint.alignment = NSTextAlignmentRight;
    _scopes = [NSSegmentedControl segmentedControlWithLabels:@[@"当前行"]
                                                trackingMode:NSSegmentSwitchTrackingSelectOne
                                                      target:self
                                                      action:@selector(scopeAction:)];
    _scopes.refusesFirstResponder = YES;
    [root addSubview:_scopes];
    _buffer = [[SZBBufferView alloc] initWithFrame:NSZeroRect];
    [root addSubview:_buffer];

    _status = Label(root, [NSFont systemFontOfSize:13]);
    _status.lineBreakMode = NSLineBreakByTruncatingHead;
    _hint = Label(root, small);
    _hint.textColor = NSColor.secondaryLabelColor;
    _candidates = Label(root, small);
    _candidates.maximumNumberOfLines = 3;
    _candidates.lineBreakMode = NSLineBreakByWordWrapping;
    auto button = [&](NSString* title, SEL action) {
      auto b = [NSButton buttonWithTitle:title target:self action:action];
      b.bezelStyle = NSBezelStyleRounded;
      b.refusesFirstResponder = YES;
      [root addSubview:b];
      return b;
    };
    _copy = button(@"复制草稿", @selector(copyAction:));
    _paste = button(@"粘贴", @selector(pasteAction:));
    _cancel = button(@"取消", @selector(cancelAction:));
    _save = button(@"保存  ⌃↩", @selector(saveAction:));
    _save.bezelColor = NSColor.controlAccentColor;
  }
  return self;
}

// No local text client, key window or event tap. IMK continues sending events
// from the original field. Pointer actions must not change its selection.
- (BOOL)canBecomeKeyWindow {
  return NO;
}
- (BOOL)canBecomeMainWindow {
  return NO;
}

- (void)showNear:(NSRect)caret {
  _caret = caret;
  [self refresh];
  if (_session) {
    _active = YES;
    [self orderFront:nil];
  }
}

- (void)suspend {
  if (!_session) return;
  _active = NO;
  _held = _tap = 0;
  [_session.target suspend];
  [self orderOut:nil];
  if (!_session.dirty && _session.editor.composition().raw.empty()) [self discard];
}

- (void)discard {
  _active = NO;
  [_session close];
  [self orderOut:nil];
  _status.stringValue = @"";
  _candidates.stringValue = @"";
  _session = nil;
}

- (void)refresh {
  if (!_session || _session.closed) {
    [self discard];
    return;
  }
  const Editor& editor = _session.editor;
  const auto& ime = editor.composition();
  BOOL composing = !ime.raw.empty();
  NSScreen* screen = NSScreen.mainScreen;
  for (NSScreen* s in NSScreen.screens)
    if (NSPointInRect(_caret.origin, s.frame)) screen = s;
  NSRect visible = NSInsetRect(screen.visibleFrame, 8, 8);
  CGFloat w = MIN(700, NSWidth(visible));
  CGFloat bodyH = [_buffer update:_session];

  NSArray<NSNumber*>* scopes = _session.scopes;
  _scopes.segmentCount = scopes.count;
  for (NSUInteger i = 0; i < scopes.count; ++i) {
    auto scope = (SZBScope)scopes[i].integerValue;
    [_scopes setLabel:[_session titleForScope:scope] forSegment:i];
    [_scopes setWidth:74 forSegment:i];
    if (scope == _session.scope) _scopes.selectedSegment = i;
  }
  _scopes.enabled = scopes.count > 1 && !_session.saving;
  CGFloat controls = 74 * scopes.count + 14;
  _scopes.frame = NSMakeRect(w - controls - 12, 9, controls, 28);
  _scopeHint.frame = NSMakeRect(w - controls - 125, 14, 102, 19);
  _scopeHint.stringValue =
      scopes.count > 1 ? (editor.mode() == Mode::Normal ? @"⌃N / ⌃P 切换" : @"普通模式按 ⌃N")
                       : @"";
  _mode.stringValue = @(editor.ModeName());
  [_mode sizeToFit];
  _mode.frame = NSMakeRect(16, 14, NSWidth(_mode.frame) + 3, 19);
  _language.stringValue = [NSString
      stringWithFormat:@"%@%@", editor.english() ? @"英" : @"中", _session.dirty ? @"  •" : @""];
  _language.frame = NSMakeRect(NSMaxX(_mode.frame) + 12, 13, 42, 20);
  _position.frame = NSMakeRect(NSMaxX(_language.frame), 14, 105, 20);
  _position.stringValue = _buffer.position;
  _buffer.frame = NSMakeRect(0, 46, w, bodyH);
  CGFloat y = 46 + bodyH + 9;

  _status.frame = NSMakeRect(16, y, w - 32, 22);
  _status.textColor = NSColor.secondaryLabelColor;
  NSString* status = _session.notice;
  if (status.length) {
    _status.textColor = NSColor.systemOrangeColor;
  } else if (editor.mode() == Mode::Command) {
    status = [String(editor.command()) stringByAppendingString:@"▏"];
  } else if (editor.mode() == Mode::Search || composing) {
    NSMutableString* line = [NSMutableString string];
    if (editor.mode() == Mode::Search)
      [line appendFormat:@"%@%@", editor.backwards() ? @"?" : @"/", String(editor.search())];
    if (composing) {
      [line appendFormat:@"  %s▏%s    %zu / %zu", ime.raw.substr(0, ime.caret).c_str(),
                         ime.raw.substr(ime.caret).c_str(), ime.page + 1, ime.pages()];
    } else {
      [line appendString:@"▏"];
    }
    status = line;
    _status.textColor = NSColor.labelColor;
  } else if (!editor.message().empty()) {
    status = String(editor.message());
  } else if (!_session.target.writable) {
    status = @"应用未提供可验证的输入位置。可在此编辑并复制草稿。";
  } else if (_session.target.access == SZBAccessSelection) {
    status = @"应用只开放选区。保存会一次替换选区，格式取决于应用。";
  } else if (_session.target.access == SZBAccessInsertion) {
    status = @"应用未提供正文。保存会在原光标处插入。";
  } else if (_session.changesOutsideScope) {
    status = @"其他范围也有修改，保存时一并写回。";
  } else if (editor.mode() == Mode::Insert) {
    status = @"Shift / Control 切换中英文     Esc 回到普通模式";
  } else {
    status = @"i 插入     v 选择     / 搜索     u 撤销     :wq 保存     :q! 放弃";
  }
  _status.stringValue = status;
  y += 23;

  _candidates.hidden = !composing;
  if (composing) {
    _candidates.attributedStringValue = Candidates(ime);
    CGFloat h =
        MIN(70, ceil([_candidates.cell cellSizeForBounds:NSMakeRect(0, 0, w - 32, 100)].height));
    _candidates.frame = NSMakeRect(16, y, w - 32, h);
    y += h + 6;
  }
  _copy.frame = NSMakeRect(10, y, 92, 32);
  _paste.frame = NSMakeRect(104, y, 68, 32);
  _hint.frame = NSMakeRect(188, y + 7, MAX(0, w - 416), 20);
  _hint.stringValue = _session.changesOutsideScope
                          ? @"包含其他范围的修改"
                          : (_session.target.partial ? @"仅载入光标附近的内容" : @"手自笔录 · Vim");
  _cancel.frame = NSMakeRect(w - 204, y, 75, 32);
  _save.frame = NSMakeRect(w - 124, y, 114, 32);
  _save.enabled = _session.target.writable;
  _paste.enabled = _cancel.enabled = !_session.saving;
  _save.title = _session.changesOutsideScope ? @"保存全部  ⌃↩" : @"保存  ⌃↩";

  CGFloat h = y + 43;
  CGFloat x = std::clamp(NSMinX(_caret) - 58, NSMinX(visible), NSMaxX(visible) - w);
  CGFloat below = NSMinY(_caret) - h - 5;
  CGFloat originY = below >= NSMinY(visible) ? below : NSMaxY(_caret) + 5;
  originY = MAX(NSMinY(visible), MIN(originY, NSMaxY(visible) - h));
  [self setFrame:NSMakeRect(x, originY, w, h) display:YES];
}

- (void)scopeAction:(NSSegmentedControl*)sender {
  if (sender.selectedSegment < 0) return;
  [_session switchTo:(SZBScope)_session.scopes[sender.selectedSegment].integerValue];
  [self refresh];
}

- (void)saveAction:(id)sender {
  [_session save];
  [self refresh];
}

- (void)cancelAction:(id)sender {
  [_session cancel];
  [self refresh];
}

- (void)copyAction:(id)sender {
  NSString* value = sender == _copy ? _session.draft : _session.selectedText;
  if (!value.length) return;
  NSPasteboard* clipboard = NSPasteboard.generalPasteboard;
  [clipboard clearContents];
  if ([clipboard setString:value forType:NSPasteboardTypeString]) _status.stringValue = @"已复制。";
}

- (void)pasteAction:(id)sender {
  NSString* value = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
  if (value.length) [_session paste:value];
  [self refresh];
}

- (BOOL)handleInput:(NSEvent*)event {
  constexpr auto shift = NSEventModifierFlagShift;
  constexpr auto ctrl = NSEventModifierFlagControl;
  constexpr auto cmd = NSEventModifierFlagCommand;
  auto mods = event.modifierFlags & (shift | ctrl | cmd | NSEventModifierFlagOption);
  if (event.type == NSEventTypeFlagsChanged) {
    // Chrome can deliver the same flagsChanged twice via IMK. Only arm
    // on an actual transition from no modifiers to a single modifier.
    if (mods == _held) return NO;
    auto released = _tap;
    _tap = !_held && (mods == shift || mods == ctrl) ? mods : 0;
    _held = mods;
    if (!mods && released) {
      [_session key:released == shift ? @"Shift" : @"Control"];
      [self refresh];
    }
    return NO;
  }
  if (event.type != NSEventTypeKeyDown) return NO;
  _held = mods;
  _tap = 0;
  if (_session.saving) return YES;
  auto code = event.keyCode;
  if (mods == ctrl && code == kVK_Space) return NO;
  if ([_engine.keyboard opensVim:event settings:_engine.configuration]) {
    if (!event.isARepeat) [self cancelAction:nil];
  } else if (((mods == ctrl || mods == cmd) &&
              (code == kVK_Return || code == kVK_ANSI_KeypadEnter)) ||
             (mods == cmd && code == kVK_ANSI_S)) {
    [self saveAction:nil];
  } else if (mods == cmd && code == kVK_ANSI_Period) {
    if (!event.isARepeat) [self cancelAction:nil];
  } else if (mods == cmd && code == kVK_ANSI_C) {
    [self copyAction:nil];
  } else if (mods == cmd && code == kVK_ANSI_V) {
    [self pasteAction:nil];
  } else if (mods == shift && code == kVK_Tab && _session.editor.mode() == Mode::Normal) {
    [_session cycleScopes:-1];
    [self refresh];
  } else if (!(mods & cmd)) {
    NSString* key = [_engine.keyboard editorKeyForEvent:event];
    if (key) [_session key:key];
    [self refresh];
  }
  return YES;
}
@end
