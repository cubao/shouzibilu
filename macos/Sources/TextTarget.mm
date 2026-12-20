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

// Chromium's IMK proxy can report a document length of zero and reject a
// request extending even one unit past the available text. Find each edge
// using exact reads anchored at the selection. An endpoint in the middle of
// a surrogate pair can also fail, so try one unit farther before shrinking.
NSUInteger ReadableSpan(Client client, NSUInteger anchor, NSUInteger limit, bool left) {
  auto readable = [&](NSUInteger size) {
    return Read(client, NSMakeRange(left ? anchor - size : anchor, size)) != nil;
  };
  if (!limit || readable(limit)) return limit;
  if (limit > 2 && !readable(1) && !readable(2)) return 0;
  NSUInteger low = 0, high = limit - 1;
  while (low < high) {
    NSUInteger mid = low + (high - low + 1) / 2;
    if (readable(mid))
      low = mid;
    else if (mid < high && readable(mid + 1))
      low = mid + 1;
    else
      high = mid - 1;
  }
  return low;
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

// IMK drops empty insertText: messages. For an exact-range-only client an
// empty composition may also leave the browser's text cache stale. Retain
// one unchanged neighbouring grapheme in the same replacement. Never reach
// across another patch, a line break or an attachment to do this.
void AnchorDeletions(NSAttributedString* source, std::vector<Write>& writes) {
  for (size_t i = 0; i < writes.size(); ++i) {
    auto& edit = writes[i];
    if (edit.value.length) continue;
    NSUInteger lower = i + 1 < writes.size() ? NSMaxRange(writes[i + 1].range) : 0;
    NSUInteger upper = i ? writes[i - 1].range.location : source.length;
    for (bool left : {true, false}) {
      if (left ? edit.range.location <= lower : NSMaxRange(edit.range) >= upper) continue;
      NSUInteger pos = left ? edit.range.location - 1 : NSMaxRange(edit.range);
      NSRange anchor = [source.string rangeOfComposedCharacterSequenceAtIndex:pos];
      auto keep = [source attributedSubstringFromRange:anchor];
      if (anchor.location < lower || NSMaxRange(anchor) > upper ||
          [keep.string containsString:@"\ufffc"] ||
          [keep.string rangeOfCharacterFromSet:NSCharacterSet.newlineCharacterSet].length)
        continue;
      edit = {NSUnionRange(edit.range, anchor), keep};
      break;
    }
  }
}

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
  BOOL _exactOnly;
  BOOL _attempted;
  BOOL _suspended;
  std::vector<Write> _writes;
  size_t _sent;
  NSMutableString* _expected;
  NSString* _beforeWrite;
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
  // Apple's IMK proxy wraps NSProcessInfo.globallyUniqueString and can
  // generate a new value on *every call*, even in the same key event.
  // Only use a repeatable token as an additional identity check. The IMK
  // session, proxy, selection and original text are still checked separately.
  if ([_client respondsToSelector:@selector(uniqueClientIdentifierString)]) {
    NSString* token = [_client.uniqueClientIdentifierString copy];
    if (token.length && [token isEqual:_client.uniqueClientIdentifierString]) _identifier = token;
  }

  BOOL ranges = ![_client respondsToSelector:@selector(supportsProperty:)] ||
                [_client supportsProperty:kTSMDocumentSupportDocumentAccessPropertyTag];
  _length = Length(_client);
  BOOL empty = _length == 0 && !NSMaxRange(_initial);
  if (ranges && _length == 0) _length = NSNotFound;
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
    if (!text && _length == NSNotFound) {
      _exactOnly = YES;
      NSUInteger before = ReadableSpan(_client, _initial.location, MIN(_initial.location, left), true);
      NSUInteger end = NSMaxRange(_initial);
      NSUInteger limit = MIN(kMaxContext - before - _initial.length, NSNotFound - end - 1);
      NSUInteger after = ReadableSpan(_client, end, limit, false);
      start = _initial.location - before;
      size = before + _initial.length + after;
      if (size || empty) {
        text = Read(_client, NSMakeRange(start, size));
        _checkWindowEnd = after < limit;
      }
    }
    if (text) {
      _partial = size && size != (NSUInteger)_length;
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
  // Reading only the expected prefix could miss an append or an ignored
  // deletion. A single unit may be the first half of a surrogate pair.
  return _base + size < NSNotFound - 2 && !ReadableSpan(_client, _base + size, 2, false);
}

- (BOOL)confirmedWrite {
  NSRange all = NSMakeRange(_base, _expected.length);
  if ([self matchesLength:all.length] && [Read(_client, all).string isEqualToString:_expected])
    return YES;
  if (!_exactOnly || !_expected.length) return NO;

  // A fixed-size browser cache follows the caret. After an insertion it
  // may drop the first unit, or expose another unit after a deletion.
  // Verify the entire remaining overlap, including this edit and the next
  // pending range. An unchanged or ambiguous prefix is never confirmation.
  NSRange caret = _client.selectedRange;
  if (!Valid(caret) || caret.location < _base || NSMaxRange(caret) > NSMaxRange(all)) return NO;
  NSUInteger start = caret.location - ReadableSpan(_client, caret.location,
                                                   caret.location - _base, true);
  NSUInteger end = NSMaxRange(caret);
  end += ReadableSpan(_client, end, NSMaxRange(all) - end, false);
  NSRange local = NSMakeRange(start - _base, end - start);
  if (!local.length) return NO;
  // Even a window starting at offset zero can be clipped on the right.
  // A deletion near the start can pull extra characters into view. Only
  // accept a longer visible suffix if the new caret is closer to that edge.
  if (!local.location && local.length == all.length &&
      NSMaxRange(all) - NSMaxRange(caret) >= _source.length - NSMaxRange(_selection))
    return NO;
  const auto& last = _writes[_sent - 1];
  if (local.location > last.range.location ||
      NSMaxRange(local) < last.range.location + last.value.length ||
      (_sent < _writes.size() && local.location > _writes[_sent].range.location))
    return NO;
  NSString* visible = Read(_client, NSMakeRange(start, local.length)).string;
  return [visible isEqualToString:[_expected substringWithRange:local]] &&
         (NSMaxRange(local) > _beforeWrite.length ||
          ![visible isEqualToString:[_beforeWrite substringWithRange:local]]);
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

- (NSString*)prepareSave:(const EditPlan&)plan {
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

    if (_exactOnly) AnchorDeletions(current, writes);
    _expected = [current.string mutableCopy];
    _writes = std::move(writes);
    _attempted = YES;
  } @catch (NSException*) {
    return _attempted ? @"写入中断，请核对原文并复制草稿。" : @"无法核对原文。请复制草稿。";
  }
  return nil;
}

// Check each issued patch before advancing to the next one. Chromium
// publishes the changed text after the key event returns. Waiting inside
// that event would deadlock the update. Only retry reads, never writes.
- (void)advanceSave:(NSUInteger)retry completion:(void (^)(NSString*))done {
  NSString* error = nil;
  @try {
    while (true) {
      if (![self sameClient]) {
        error = @"写入中断，请核对原文并复制草稿。";
        break;
      }
      if (!_sent && _exactOnly && !_writes.front().value.length &&
          (!NSEqualRanges(_initial, _client.selectedRange) ||
           ![self matchesLength:_source.length] ||
           ![Read(_client, NSMakeRange(_base, _source.length)).string isEqual:_source.string])) {
        error = @"原输入位置或正文已改变，未写入。请复制草稿。";
        break;
      }
      if (_sent && ![self confirmedWrite]) {
        if (retry < 16) {
          dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 20 * NSEC_PER_MSEC),
                         dispatch_get_main_queue(), ^{
                           [self advanceSave:retry + 1 completion:done];
                         });
          return;
        }
        error = _expected.length
                    ? @"应用未确认写入，已停止。请核对原文，必要时复制草稿。"
                    : @"已请求删除，应用未确认。请核对原文，已删除可用 :q! 关闭。";
        break;
      }
      if (_sent == _writes.size()) break;
      if (_suspended || !_client) {
        error = @"写入中断，请核对原文并复制草稿。";
        break;
      }
      const auto& write = _writes[_sent++];
      NSRange r = write.range;
      if (_exactOnly) _beforeWrite = [_expected copy];
      [_expected replaceCharactersInRange:r withString:write.value.string];
      r.location += _base;
      retry = 0;
      if (!write.value.length &&
          [_client respondsToSelector:@selector(setMarkedText:selectionRange:replacementRange:)])
        [_client setMarkedText:@"" selectionRange:NSMakeRange(0, 0) replacementRange:r];
      else
        [_client insertText:Payload(write.value) replacementRange:r];
    }
  } @catch (NSException*) {
    error = @"写入中断，请核对原文并复制草稿。";
  }
  _writes.clear();
  _beforeWrite = nil;
  _expected = nil;
  done(error);
}

- (void)save:(const EditPlan&)plan completion:(void (^)(NSString*))completion {
  NSString* error = [self prepareSave:plan];
  if (error || _writes.empty())
    completion(error);
  else if (_exactOnly && !_writes.front().value.length)
    // A browser can drop cancellation of an empty composition during
    // keyDown. Revalidate the target in the next turn before deleting.
    dispatch_async(dispatch_get_main_queue(), ^{
      [self advanceSave:0 completion:completion];
    });
  else
    [self advanceSave:0 completion:completion];
}
@end
