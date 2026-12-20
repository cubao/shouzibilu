// GPL-3.0. IMK replacement ranges are absolute UTF-16 offsets. Clients vary
// in how much context they provide and whether they honour those ranges.
#import "TextTarget.h"

using szvim::EditPlan;
using szvim::mac::String;

namespace {
using Client = id<IMKTextInput, NSObject>;
constexpr NSUInteger kMaxContext = 16384;
constexpr size_t kMaxPatches = 128;

bool Valid(NSRange range) {
  return range.location < NSNotFound && range.length < NSNotFound - range.location;
}

NSInteger Length(Client client) {
  if (![client respondsToSelector:@selector(length)]) return NSNotFound;
  NSInteger size = [client length];
  return size < 0 ? NSNotFound : size;
}

bool HasMarkedText(Client client) {
  if (![client respondsToSelector:@selector(markedRange)]) return false;
  auto marked = client.markedRange;
  return Valid(marked) && marked.length;
}

NSAttributedString* Read(Client client, NSRange range) {
  if (!range.length) return [[NSAttributedString alloc] initWithString:@""];
  if ([client respondsToSelector:@selector(attributedSubstringFromRange:)]) {
    NSAttributedString* part = [client attributedSubstringFromRange:range];
    if ([part isKindOfClass:NSAttributedString.class] && part.length == range.length &&
        part.string.UTF8String)
      return [part copy];
  }
  if ([client respondsToSelector:@selector(stringFromRange:actualRange:)]) {
    NSRange actual = range;
    NSString* s = [client stringFromRange:range actualRange:&actual];
    if (NSEqualRanges(actual, range) && s.length == range.length && s.UTF8String)
      return [[NSAttributedString alloc] initWithString:s];
  }
  return nil;
}

// Some hosts know the caret and can return a bounded substring with its
// actual range, but cannot answer length. Never infer its base from a string
// of unknown provenance (it might just be the current selection).
NSString* ReadWindow(Client client, NSRange proposed, NSRange* actual) {
  if (!Valid(proposed) || ![client respondsToSelector:@selector(stringFromRange:actualRange:)])
    return nil;
  *actual = NSMakeRange(NSNotFound, 0);
  NSString* value = [client stringFromRange:proposed actualRange:actual];
  if (!value || !Valid(*actual) || actual->length != value.length ||
      actual->length > proposed.length + 2 || !value.UTF8String)
    return nil;
  return value;
}

bool Rich(NSAttributedString* value) {
  if (!value.length) return false;
  NSRange run;
  NSDictionary* attrs = [value attributesAtIndex:0 effectiveRange:&run];
  auto traits = [(NSFont*)attrs[NSFontAttributeName] fontDescriptor].symbolicTraits;
  return run.length != value.length || attrs[NSLinkAttributeName] ||
         attrs[NSAttachmentAttributeName] || [attrs[NSUnderlineStyleAttributeName] integerValue] ||
         [attrs[NSStrikethroughStyleAttributeName] integerValue] ||
         (traits & (NSFontDescriptorTraitBold | NSFontDescriptorTraitItalic));
}

// Inherit the first replaced character's formatting, or the left neighbour
// inside a run. Do not copy marked clauses, spelling metadata or attachments.
NSDictionary* TypingAttributes(NSAttributedString* source, NSRange r) {
  NSUInteger pos = r.location;
  if (!r.length && pos &&
      (pos == source.length || ![NSCharacterSet.newlineCharacterSet
                                   characterIsMember:[source.string characterAtIndex:pos - 1]]))
    --pos;
  NSDictionary* attrs = [source attributesAtIndex:pos effectiveRange:nullptr];
  NSMutableDictionary* safe = [NSMutableDictionary dictionary];
  for (NSString* name in @[
         NSFontAttributeName, NSForegroundColorAttributeName, NSBackgroundColorAttributeName,
         NSUnderlineStyleAttributeName, NSStrikethroughStyleAttributeName,
         NSParagraphStyleAttributeName, NSKernAttributeName, NSBaselineOffsetAttributeName,
         NSObliquenessAttributeName, NSStrokeWidthAttributeName
       ]) {
    if (attrs[name]) safe[name] = attrs[name];
  }
  // A boundary after a link must not extend it accidentally.
  if (attrs[NSLinkAttributeName] && (r.length || (r.location && r.location < source.length &&
                                                  [attrs[NSLinkAttributeName]
                                                      isEqual:[source attribute:NSLinkAttributeName
                                                                         atIndex:r.location
                                                                  effectiveRange:nullptr]])))
    safe[NSLinkAttributeName] = attrs[NSLinkAttributeName];
  return safe;
}

struct Splice {
  NSRange range;
  NSString* text;
};

// The core works in scalars, while a host can expand a range that cuts a
// grapheme. Send it the complete grapheme with the unchanged parts restored.
// Edits arrive right to left, so only the last splice can overlap this one.
void AppendSplice(std::vector<Splice>& out, NSString* source, NSRange r, NSString* text) {
  NSUInteger start = r.location, end = NSMaxRange(r);
  if (start < source.length)
    start = [source rangeOfComposedCharacterSequenceAtIndex:start].location;
  if (end < source.length) {
    NSRange cluster = [source rangeOfComposedCharacterSequenceAtIndex:end];
    if (cluster.location < end) end = NSMaxRange(cluster);
  }
  NSRange whole = NSMakeRange(start, end - start);
  bool merge = !out.empty() && end > out.back().range.location;
  if (merge) whole = NSUnionRange(whole, out.back().range);
  if (merge || !NSEqualRanges(whole, r)) {
    NSMutableString* combined = [[source substringWithRange:whole] mutableCopy];
    if (merge) {
      auto later = out.back();
      later.range.location -= whole.location;
      [combined replaceCharactersInRange:later.range withString:later.text];
      out.pop_back();
    }
    r.location -= whole.location;
    [combined replaceCharactersInRange:r withString:text];
    text = combined;
  }
  out.push_back({whole, text});
}

// Some clients normalize the font size of a mixed-style replacement to
// the first run. Split one-for-one edits at the old style boundaries so
// each operation is local to its run. Never bisect a composed character.
void SplitRuns(std::vector<Splice>& out, NSAttributedString* source, const Splice& edit) {
  auto r = edit.range;
  NSString* value = edit.text;
  if (r.length < 2 || !value.length) {
    out.push_back(edit);
    return;
  }
  NSRange run;
  [source attributesAtIndex:r.location effectiveRange:&run];
  if (NSMaxRange(run) >= NSMaxRange(r)) {
    out.push_back(edit);
    return;
  }
  size_t first = out.size();
  NSUInteger a = r.location, b = 0, start = a, offset = b;
  while (a < NSMaxRange(r) && b < value.length) {
    a = NSMaxRange([source.string rangeOfComposedCharacterSequenceAtIndex:a]);
    b = NSMaxRange([value rangeOfComposedCharacterSequenceAtIndex:b]);
    if (a >= NSMaxRange(run) || a == NSMaxRange(r)) {
      out.push_back({NSMakeRange(start, a - start),
                     [value substringWithRange:NSMakeRange(offset, b - offset)]});
      start = a;
      offset = b;
      if (a < NSMaxRange(r)) [source attributesAtIndex:a effectiveRange:&run];
    }
  }
  if (a != NSMaxRange(r) || b != value.length) {
    // No unambiguous 1:1 mapping. Inherit the first replaced character.
    out.resize(first);
    out.push_back(edit);
  } else {
    std::reverse(out.begin() + first, out.end());
  }
}

NSAttributedString* Replacement(NSAttributedString* source, NSRange r, NSString* value) {
  if (!value.length || !source.length) return [[NSAttributedString alloc] initWithString:value];
  return [[NSAttributedString alloc] initWithString:value attributes:TypingAttributes(source, r)];
}

struct Write {
  NSRange range;
  NSAttributedString* value;
};

// Prepare the complete write list before mutating the client. The offscreen
// preview uses the same attributes and edit boundaries, with no client calls.
NSString* PlanWrites(NSAttributedString* current, const EditPlan& plan, SZBAccess access,
                     std::vector<Write>& writes) {
  auto edits = plan.patches();
  if (edits.size() > kMaxPatches) return @"改动点超过 128 处。请撤销部分修改或复制草稿。";
  std::vector<Splice> clusters;
  for (auto it = edits.rbegin(); it != edits.rend(); ++it) {
    auto a = plan.offset(it->original.start), b = plan.offset(it->original.end);
    if (b > current.length) return @"改动超出原文范围，未写入。请复制草稿。";
    AppendSplice(clusters, current.string, NSMakeRange(a, b - a),
                 String(plan.replacement(it->edited)));
  }
  std::vector<Splice> runs;
  for (const auto& edit : clusters) SplitRuns(runs, current, edit);
  if (runs.size() > kMaxPatches && access == SZBAccessDocument)
    return @"格式变化过多，未写入。请分段修改或复制草稿。";
  for (const auto& run : runs) {
    // A plain-text editor cannot recreate an attachment from its placeholder.
    if ((access == SZBAccessSelection && [current.string containsString:@"\ufffc"]) ||
        [[current.string substringWithRange:run.range] containsString:@"\ufffc"] ||
        [run.text containsString:@"\ufffc"])
      return @"改动包含附件，无法安全替换。请保留附件或复制草稿。";
    writes.push_back({run.range, Replacement(current, run.range, run.text)});
  }
  return nil;
}

NSMutableAttributedString* Apply(NSAttributedString* source, const std::vector<Write>& writes) {
  NSMutableAttributedString* result = [source mutableCopy];
  for (const auto& write : writes)
    [result replaceCharactersInRange:write.range withAttributedString:write.value];
  return result;
}

id Payload(NSAttributedString* s) {
  if (!s.length) return @"";
  NSRange run;
  return [s attributesAtIndex:0 effectiveRange:&run].count || run.length != s.length ? s : s.string;
}
}  // namespace

@implementation SZBTextTarget {
  Client _client;
  NSString* _identifier;
  NSRange _initial;
  NSInteger _length;
  NSUInteger _base;
  BOOL _checkWindowEnd;
  BOOL _attempted;
  BOOL _suspended;
}

- (instancetype)initWithClient:(Client)client {
  if ((self = [super init])) {
    _client = client;
    _access = SZBAccessCopyOnly;
    _source = [[NSAttributedString alloc] initWithString:@""];
    _length = NSNotFound;
    @try {
      [self capture];
    } @catch (NSException*) {
      // Disconnected proxies and unsupported document requests must not
      // leak the original keystroke or authorize an unchecked replacement.
      _access = SZBAccessCopyOnly;
    }
  }
  return self;
}

- (void)capture {
  if (IsSecureEventInputEnabled() || ![_client respondsToSelector:@selector(selectedRange)] ||
      HasMarkedText(_client))
    return;
  _initial = _client.selectedRange;
  if (!Valid(_initial) || _initial.length > kMaxContext) return;
  if ([_client respondsToSelector:@selector(uniqueClientIdentifierString)])
    _identifier = [_client.uniqueClientIdentifierString copy];

  BOOL ranges = ![_client respondsToSelector:@selector(supportsProperty:)] ||
                [_client supportsProperty:kTSMDocumentSupportDocumentAccessPropertyTag];
  _length = Length(_client);
  if (_length != NSNotFound && NSMaxRange(_initial) > (NSUInteger)_length) return;
  if (ranges) {
    // A very large document exposes a bounded window around the selection.
    NSUInteger size = MIN((NSUInteger)_length, kMaxContext);
    NSUInteger left = (size - _initial.length) / 2;
    NSUInteger start =
        MIN(_initial.location - MIN(_initial.location, left), (NSUInteger)_length - size);
    NSRange window = NSMakeRange(start, size);
    NSAttributedString* text = _length == NSNotFound ? nil : Read(_client, window);
    if (!text) {
      NSRange actual;
      NSString* value = ReadWindow(_client, window, &actual);
      if (value.length && actual.location <= _initial.location &&
          NSMaxRange(actual) >= NSMaxRange(_initial) &&
          (_length == NSNotFound || NSMaxRange(actual) <= (NSUInteger)_length)) {
        start = actual.location;
        size = actual.length;
        _checkWindowEnd = _length == NSNotFound && NSMaxRange(actual) < NSMaxRange(window);
        text = Read(_client, actual);
        if (![text.string isEqualToString:value]) text = nil;
      }
    }
    if (text) {
      _partial = size != (NSUInteger)_length;
      _base = start;
      _source = text;
      _selection = NSMakeRange(_initial.location - start, _initial.length);
      _access = SZBAccessDocument;
      _rich = Rich(text);
      return;
    }
  }
  _base = _initial.location;
  if (_initial.length) {
    NSAttributedString* text = Read(_client, _initial);
    if (text) {
      _source = text;
      _selection = NSMakeRange(0, text.length);
      _access = SZBAccessSelection;
      _rich = Rich(text);
    }
  } else {
    _access = SZBAccessInsertion;
  }
}

- (BOOL)writable {
  return _client && !_suspended && !_attempted && _access != SZBAccessCopyOnly;
}

- (BOOL)belongsToClient:(Client)client {
  return _client == client;
}

- (void)suspend {
  _suspended = YES;
}

- (void)invalidate {
  _client = nil;
}

- (BOOL)sameClient {
  return _client && !_suspended && !IsSecureEventInputEnabled() && !HasMarkedText(_client) &&
         (!_identifier || [_identifier isEqual:_client.uniqueClientIdentifierString]);
}

- (BOOL)matchesLength:(NSUInteger)size {
  if (_length != NSNotFound)
    return Length(_client) == _length - (NSInteger)_source.length + (NSInteger)size;
  if (!_checkWindowEnd) return YES;
  NSRange actual;
  // Probe one unit past the captured end to detect appends and failed
  // deletions. Reading only the expected prefix could report false success.
  return ReadWindow(_client, NSMakeRange(_base, size + 1), &actual) &&
         NSEqualRanges(actual, NSMakeRange(_base, size));
}

- (BOOL)resumeInClient:(Client)client {
  _suspended = NO;
  @try {
    if (self.writable && _client == client && _identifier.length && [self sameClient] &&
        NSEqualRanges(_initial, client.selectedRange) &&
        (_length != NSNotFound || _source.length) && [self matchesLength:_source.length] &&
        [Read(client, NSMakeRange(_base, _source.length)).string isEqualToString:_source.string] &&
        !_suspended)
      return YES;
  } @catch (NSException*) {
    // A disconnected client leaves a copyable draft.
  }
  [self invalidate];
  return NO;
}

- (NSAttributedString*)preview:(const EditPlan&)plan {
  if (!_rich) return nil;
  std::vector<Write> writes;
  if (PlanWrites(_source, plan, _access, writes)) return nil;
  auto preview = Apply(_source, writes);
  // Keep preview UTF-16 positions in sync with the LF-normalized Vim buffer.
  [preview.mutableString replaceOccurrencesOfString:@"\r\n"
                                         withString:@"\n"
                                            options:NSLiteralSearch
                                              range:NSMakeRange(0, preview.length)];
  return preview;
}

- (NSString*)save:(const EditPlan&)plan {
  if (!self.writable) return @"无法验证原输入位置。请复制草稿。";
  if (!plan.dirty()) return nil;
  @try {
    if (![self sameClient] || !NSEqualRanges(_initial, _client.selectedRange) ||
        ![self matchesLength:_source.length])
      return @"原输入位置已改变，未写入。请复制草稿。";
    NSAttributedString* current = Read(_client, NSMakeRange(_base, _source.length));
    if (!current || ![current.string isEqualToString:_source.string])
      return @"原文已改变或无法读取，未写入。请复制草稿。";
    if (_access == SZBAccessDocument && [_client respondsToSelector:@selector(supportsProperty:)] &&
        ![_client supportsProperty:kTSMDocumentSupportDocumentAccessPropertyTag])
      return @"应用已不支持指定位置写回。请复制草稿。";

    std::vector<Write> writes;
    if (NSString* reason = PlanWrites(current, plan, _access, writes)) return reason;
    // Selection-only clients ignore explicit ranges. Send exactly one
    // attributed replacement at the verified selection, never several.
    if (_suspended || !_client) return @"原输入位置已失去焦点，未写入。请复制草稿。";
    if (_access != SZBAccessDocument) {
      auto result = Apply(current, writes);
      _attempted = YES;
      [_client insertText:Payload(result) replacementRange:NSMakeRange(NSNotFound, 0)];
      return nil;
    }

    // Descending order leaves all pending offsets valid. There is no IMK
    // transaction or success result, so re-read after *each* write. Never
    // fall back to overwriting the whole input if a client ignores a range.
    NSMutableString* expected = [current.string mutableCopy];
    for (const auto& write : writes) {
      if (_suspended || !_client) return @"写入中断，请核对原文并复制草稿。";
      NSRange r = write.range;
      [expected replaceCharactersInRange:r withString:write.value.string];
      r.location += _base;
      _attempted = YES;
      [_client insertText:Payload(write.value) replacementRange:r];
      if (![self sameClient] || ![self matchesLength:expected.length] ||
          ![Read(_client, NSMakeRange(_base, expected.length)).string isEqualToString:expected])
        return @"应用未确认写入，已停止。请核对原文，必要时复制草稿。";
    }
  } @catch (NSException*) {
    return _attempted ? @"写入中断，请核对原文并复制草稿。" : @"无法核对原文。请复制草稿。";
  }
  return nil;
}
@end
