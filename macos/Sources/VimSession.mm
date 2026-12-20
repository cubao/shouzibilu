// GPL-3.0. Hosts handle save/quit, scope and clipboard. All modal editing,
// preedit, searching and learning are performed by the shared C++ editor.
#import "VimSession.h"

#import "Engine.h"

using namespace szvim;
using namespace szvim::mac;

@implementation SZBVimSession {
  SZBLEngine* _engine;
  std::unique_ptr<Editor> _editor;
  std::unique_ptr<EditPlan> _plan;
  size_t _base;
  Range _selection;
  BOOL _hasSelection;
  BOOL _confirmDiscard;
  NSString* _pendingCommand;
  NSAttributedString* _styled;
  BOOL _previewReady;
}

- (instancetype)initWithTarget:(SZBTextTarget*)target
                        engine:(SZBLEngine*)engine
                       english:(BOOL)english {
  if ((self = [super init])) {
    _engine = engine;
    _target = target;
    _notice = @"";
    _plan = std::make_unique<EditPlan>(Scalars(target.source.string));
    auto a = _plan->index(target.selection.location);
    auto b = _plan->index(NSMaxRange(target.selection));
    if (!a || !b) {
      [_target invalidate];
      _notice = @"选区边界不可用。请复制草稿。";
    }
    _selection = {a.value_or(0), b.value_or(0)};
    _hasSelection = _selection.end > _selection.start;
    NSDictionary* cfg = engine.configuration;
    NSString* preferred = cfg[@"vim_scope"];
    SZBScope scope = SZBScopeLine;
    if (target.access == SZBAccessSelection ||
        (_hasSelection && ![preferred isEqual:@"line"] && ![preferred isEqual:@"document"]))
      scope = SZBScopeSelection;
    else if (target.access == SZBAccessDocument && _plan->text().find('\n') != Text::npos &&
             ([preferred isEqual:@"document"] || (![preferred isEqual:@"line"] && !target.rich &&
                                                  !target.partial && target.source.length <= 4096)))
      scope = SZBScopeDocument;

    Options opts;
    opts.line_numbers = !cfg[@"line_numbers"] || [cfg[@"line_numbers"] boolValue];
    opts.expand_tab = !cfg[@"expand_tab"] || [cfg[@"expand_tab"] boolValue];
    opts.mappings.clear();
    if (engine.dynamicCommaEnabled) {
      for (NSString* key in engine.mappings)
        opts.mappings[key.UTF8String] = engine.mappings[key].UTF8String;
    }
    [self loadScope:scope cursor:_selection.start english:english options:opts];
  }
  return self;
}

- (const Editor&)editor {
  return *_editor;
}
- (BOOL)dirty {
  return _plan->dirty();
}

- (NSArray<NSNumber*>*)scopes {
  if (_target.access != SZBAccessDocument) return @[@(_scope)];
  NSMutableArray* list = [NSMutableArray array];
  if (_hasSelection) [list addObject:@(SZBScopeSelection)];
  [list addObject:@(SZBScopeLine)];
  if (_scope == SZBScopeDocument || _plan->text().find('\n') != Text::npos)
    [list addObject:@(SZBScopeDocument)];
  return list;
}

- (NSString*)titleForScope:(SZBScope)scope {
  if (_target.access == SZBAccessCopyOnly) return @"仅复制";
  if (_target.access == SZBAccessInsertion) return @"光标插入";
  if (scope == SZBScopeSelection) return @"选区";
  if (scope == SZBScopeLine) return @"当前行";
  return _target.partial ? @"附近多行" : @"全文";
}

- (void)loadScope:(SZBScope)scope
           cursor:(size_t)cursor
          english:(BOOL)english
          options:(Options)options {
  Range span = {0, _plan->text().size()};
  if (scope == SZBScopeSelection) span = _selection;
  if (scope == SZBScopeLine && _target.access == SZBAccessDocument) span = _plan->line(cursor);
  _scope = scope;
  _base = span.start;
  _previewReady = NO;
  _editor = std::make_unique<Editor>(_plan->text().substr(_base, span.end - _base), english);
  _editor->Configure(std::move(options));
  size_t pos = std::clamp(cursor, span.start, span.end) - span.start;
  // Match Normal's end-of-line cursor, including a host caret just after text.
  auto& text = _editor->text();
  if (pos && (pos == text.size() || text[pos] == '\n') && text[pos - 1] != '\n') --pos;
  _editor->Sync({}, pos, pos);

  __weak SZBVimSession* weak = self;
  _editor->SetEditObserver([weak](Range r, View value) { [weak recordEdit:r value:value]; });
  _editor->SetFileCommandHandler([weak](View cmd) { [weak queueCommand:String(cmd)]; });
  // Scope changes are explicit view changes. Keep all edits, including any
  // outside this view, but never let u undo text outside the current scope.
  _changesOutsideScope = NO;
  for (auto& patch : _plan->patches()) {
    if (patch.edited.start < span.start || patch.edited.end > span.end) {
      _changesOutsideScope = YES;
      break;
    }
  }
}

- (void)recordEdit:(Range)r value:(View)value {
  _previewReady = NO;
  r.start += _base;
  r.end += _base;
  _plan->Replace(r, value);
  // Move the two edges of the original selection with the edits. Inserting
  // at either edge while editing that selection extends the pinned span.
  if (!_hasSelection) return;
  auto adjust = [&](size_t p, bool right) {
    if (p < r.start) return p;
    if (p > r.end) return p - (r.end - r.start) + value.size();
    if (r.start != r.end && p == r.end) return r.start + value.size();
    if (r.start != r.end && p == r.start) return r.start;
    return r.start + (right ? value.size() : 0);
  };
  _selection = {adjust(_selection.start, false), adjust(_selection.end, true)};
}

- (void)switchTo:(SZBScope)scope {
  if (_closed || _saving || scope == _scope || ![self.scopes containsObject:@(scope)]) return;
  if (!_editor->composition().raw.empty() || _editor->mode() == Mode::Command ||
      _editor->mode() == Mode::Search) {
    _notice = @"请先完成输入或按 Esc，再切换范围。";
    return;
  }
  _confirmDiscard = NO;
  _notice = @"";
  if (_editor->mode() == Mode::Insert) [_engine dispatchKey:@"Escape" toEditor:*_editor];
  [self loadScope:scope
           cursor:_base + _editor->cursor()
          english:_editor->english()
          options:_editor->options()];
}

- (void)cycleScopes:(NSInteger)step {
  NSArray* scopes = self.scopes;
  NSInteger count = scopes.count;
  NSInteger i = [scopes indexOfObject:@(_scope)];
  [self switchTo:(SZBScope)[scopes[(i + count + step) % count] integerValue]];
}

- (void)queueCommand:(NSString*)command {
  _pendingCommand = [command stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
}

- (void)key:(NSString*)key {
  if (_closed || _saving) return;
  _notice = @"";
  _confirmDiscard = NO;
  // A browser may handle Tab navigation before the input method sees it.
  if (_editor->mode() == Mode::Normal &&
      ([key isEqual:@"Tab"] || [key isEqual:@"Ctrl+N"] || [key isEqual:@"Ctrl+P"])) {
    [self cycleScopes:[key isEqual:@"Ctrl+P"] ? -1 : 1];
    return;
  }
  [_engine dispatchKey:key toEditor:*_editor];
  if (!_pendingCommand) return;
  NSString* cmd = _pendingCommand;
  _pendingCommand = nil;
  if ([cmd isEqual:@":w"] || [cmd isEqual:@":wq"] || [cmd isEqual:@":x"]) [self save];
  else if ([cmd isEqual:@":q!"] || ([cmd isEqual:@":q"] && !self.dirty)) [self close];
  else if ([cmd isEqual:@":q"]) _notice = @"有未保存的修改。输入 :wq 保存，或 :q! 放弃。";
  else _notice = @"支持 :set、:w、:wq、:x、:q 和 :q!。";
}

- (void)paste:(NSString*)value {
  if (_closed || _saving || !value.length) return;
  _confirmDiscard = NO;
  if (!_editor->composition().raw.empty()) {
    _notice = @"请先确认或取消拼音，再粘贴。";
    return;
  }
  _notice = @"";
  _editor->Paste(EditPlan(Scalars(value)).text());
}

- (NSString*)selectedText {
  if (!_editor->IsVisual()) return String(_editor->text());
  NSMutableArray* parts = [NSMutableArray array];
  for (auto r : _editor->SelectionRanges())
    [parts addObject:String(View(_editor->text()).substr(r.start, r.end - r.start))];
  return [parts componentsJoinedByString:@"\n"];
}

- (NSString*)draft {
  return self.changesOutsideScope ? String(_plan->text()) : String(_editor->text());
}

- (NSAttributedString*)styledText {
  if (!_target.rich || _previewReady) return _styled;
  _previewReady = YES;
  _styled = nil;
  NSAttributedString* full = [_target preview:*_plan];
  if (full) {
    NSUInteger start = String(View(_plan->text()).substr(0, _base)).length;
    NSRange range = NSMakeRange(start, String(_editor->text()).length);
    if (NSMaxRange(range) <= full.length) _styled = [full attributedSubstringFromRange:range];
  }
  return _styled;
}

- (void)save {
  if (_closed || _saving) return;
  _confirmDiscard = NO;
  if (!_editor->composition().raw.empty() || _editor->mode() == Mode::Command ||
      _editor->mode() == Mode::Search) {
    _notice = @"请先完成输入或按 Esc，再保存。";
    return;
  }
  // Escape finishes any pending rectangular insertion before computing edits.
  if (_editor->mode() == Mode::Insert) [_engine dispatchKey:@"Escape" toEditor:*_editor];
  _saving = YES;
  _notice = @"正在核对写回结果…";
  __weak SZBVimSession* weak = self;
  [_target save:*_plan completion:^(NSString* error) {
    SZBVimSession* session = weak;
    if (!session || session.closed) return;
    session->_saving = NO;
    session->_notice = error ? error : @"";
    if (!error) [session close];
    if (session.didFinishSaving) session.didFinishSaving();
  }];
}

- (void)cancel {
  if (_saving) return;
  if (!_confirmDiscard && (self.dirty || !_editor->composition().raw.empty())) {
    _confirmDiscard = YES;
    _notice = @"再按一次取消将放弃草稿。";
  } else {
    [self close];
  }
}

- (void)close {
  [_target invalidate];
  _closed = YES;
}
@end
