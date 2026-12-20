// GPL-3.0. Exercise the real editor, AppKit insertion and the IMK boundary
// without installing an input source, using the pasteboard or touching user data.
#import "../Sources/Engine.h"
#import "../Sources/AppDelegate.h"
#import "../Sources/CandidatePanel.h"
#import "../Sources/InputSession.h"
#import "../Sources/Keyboard.h"
#import "../Sources/VimSession.h"
#import "../Sources/VimPanel.h"
#import "../Sources/Preferences.h"
#import "../Sources/TextTarget.h"

#include "test_framework.h"

using namespace szvim;
using namespace szvim::mac;

void TestWebKit(SZBLEngine* engine, NSString* fixture);

static NSBundle* bundle;
static SZBLEngine* engine;
static NSString* fields;

@interface SZBPreferences (Testing)
- (void)changePage:(id)sender;
- (void)apply:(id)sender;
- (void)query:(id)sender;
- (void)loadSettings;
- (void)setLayout:(NSString*)name;
@end

@interface SZBVimPanel (Testing)
- (void)refresh;
@end

@interface TestApp : SZBAppDelegate
@property SZBLEngine* currentEngine;
@end
@implementation TestApp
- (SZBLEngine*)engine {
  return _currentEngine ? _currentEngine : engine;
}
@end

// Run the entire event router without putting windows over the user's desktop.
@interface TestPanel : SZBVimPanel
@end
@implementation TestPanel
- (void)orderFront:(id)sender {
}
@end

@interface TestCandidates : SZBCandidatePanel
@end
@implementation TestCandidates
- (void)orderFront:(id)sender {
}
@end

@interface TestInput : SZBInputSession
@end
@implementation TestInput
- (void)updateCandidatesDisplay:(id)client {
}
- (SZBVimPanel*)panelForSession:(SZBVimSession*)session {
  return [[TestPanel alloc] initWithSession:session engine:engine];
}
@end

@interface TestClient : NSObject
@property NSTextView* view;
@property NSMutableArray<NSValue*>* calls;
@property NSString* identity;
@property BOOL noRanges, unreadable, ignoreRange, noSelection, marked;
@property(copy) void (^afterWrite)(void);
- (instancetype)initWithText:(NSString*)text selection:(NSRange)selection;
- (SZBTextTarget*)capture;
@end

@implementation TestClient
- (instancetype)initWithText:(NSString*)text selection:(NSRange)selection {
  if ((self = [super init])) {
    _view = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 500, 300)];
    _view.richText = YES;
    _view.string = text;
    _view.selectedRange = selection;
    _identity = @"test-client";
    _calls = [NSMutableArray array];
  }
  return self;
}
- (SZBTextTarget*)capture {
  return [[SZBTextTarget alloc] initWithClient:(id)self];
}
- (NSString*)uniqueClientIdentifierString {
  return _identity;
}
- (NSRange)markedRange {
  return _marked ? NSMakeRange(0, 1) : NSMakeRange(NSNotFound, 0);
}
- (NSRange)selectedRange {
  return _noSelection ? NSMakeRange(NSNotFound, 0) : _view.selectedRange;
}
- (NSInteger)length {
  return _noRanges ? NSNotFound : _view.string.length;
}
- (BOOL)supportsProperty:(TSMDocumentPropertyTag)tag {
  return !_noRanges && tag == kTSMDocumentSupportDocumentAccessPropertyTag;
}
- (NSAttributedString*)attributedSubstringFromRange:(NSRange)range {
  if (_unreadable) return nil;
  if (_noRanges) range = _view.selectedRange;
  NSRange actual;
  return [_view attributedSubstringForProposedRange:range actualRange:&actual];
}
- (void)setMarkedText:(id)text selectionRange:(NSRange)caret replacementRange:(NSRange)range {
  [_view setMarkedText:text selectedRange:caret replacementRange:range];
}
- (NSDictionary*)attributesForCharacterIndex:(NSUInteger)pos lineHeightRectangle:(NSRect*)r {
  *r = NSMakeRect(160, 400, 1, 16);
  return @{};
}
- (void)insertText:(id)value replacementRange:(NSRange)range {
  [_calls addObject:[NSValue valueWithRange:range]];
  if (_ignoreRange) range = NSMakeRange(NSNotFound, 0);
  [_view insertText:value replacementRange:range];
  if (_afterWrite) _afterWrite();
}
@end

// Chromium over IMK can expose a bounded cache, reject overlong reads,
// generate a different identifier each time and update text asynchronously.
@interface ExactClient : TestClient
@property BOOL delayed;
@property NSUInteger radius;
@end
@implementation ExactClient
- (NSInteger)length {
  return 0;
}
- (NSString*)uniqueClientIdentifierString {
  return NSProcessInfo.processInfo.globallyUniqueString;
}
- (NSAttributedString*)attributedSubstringFromRange:(NSRange)r {
  NSRange caret = self.view.selectedRange;
  if (NSMaxRange(r) > self.view.string.length ||
      (_radius && (r.location + _radius < caret.location ||
                   NSMaxRange(r) > NSMaxRange(caret) + _radius)))
    return nil;
  return [self.view.textStorage attributedSubstringFromRange:r];
}
- (void)insertText:(id)value replacementRange:(NSRange)r {
  if (![value length]) return;
  if (!_delayed) return [super insertText:value replacementRange:r];
  [self.calls addObject:[NSValue valueWithRange:r]];
  dispatch_async(dispatch_get_main_queue(), ^{
    [self.view insertText:value replacementRange:r];
  });
}
@end

namespace {
void WaitFor(BOOL (^ready)(void)) {
  NSDate* end = [NSDate dateWithTimeIntervalSinceNow:2];
  while (!ready() && end.timeIntervalSinceNow > 0)
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.005]];
  ASSERT(ready());
}

NSString* Save(SZBTextTarget* target, const EditPlan& plan) {
  __block NSString* error;
  __block BOOL finished = NO;
  [target save:plan completion:^(NSString* result) {
    ASSERT(!finished);
    error = result;
    finished = YES;
  }];
  WaitFor(^BOOL { return finished; });
  return error;
}

TEST(macos, appkit_bold_insertion_and_disjoint_changes) {
  auto host = [[TestClient alloc] initWithText:@"😀 前段加粗文字，后段"
                                     selection:NSMakeRange(6, 0)];
  auto bold = [NSFont boldSystemFontOfSize:17];
  auto span = [host.view.string rangeOfString:@"加粗文字"];
  [host.view.textStorage addAttribute:NSFontAttributeName value:bold range:span];
  auto target = host.capture;
  ASSERT_EQ(target.access, SZBAccessDocument);
  ASSERT(target.rich);
  EditPlan plan(Scalars(target.source.string));
  plan.Replace({9, 10}, U"末");
  plan.Replace({6, 6}, U"很");
  NSString* error = Save(target, plan);
  if (error) NSLog(@"AppKit test: %@", error);
  ASSERT(!error);
  ASSERT([host.view.string isEqual:@"😀 前段加粗很文字，末段"]);
  ASSERT_EQ(host.calls.count, 2u);
  ASSERT(NSEqualRanges(host.calls[0].rangeValue, NSMakeRange(10, 1)));
  ASSERT(NSEqualRanges(host.calls[1].rangeValue, NSMakeRange(7, 0)));
  NSRange run;
  NSFont* font = [host.view.textStorage attribute:NSFontAttributeName
                                          atIndex:7
                                   effectiveRange:&run];
  ASSERT([font isEqual:bold]);
  ASSERT(NSEqualRanges(run, NSMakeRange(span.location, span.length + 1)));
}

TEST(macos, preserve_mixed_styles_and_repeated_characters) {
  auto host = [[TestClient alloc] initWithText:@"甲乙丙丁哈哈哈哈" selection:NSMakeRange(0, 0)];
  auto bold = [NSFont boldSystemFontOfSize:17];
  for (NSUInteger i : {1u, 4u})
    [host.view.textStorage addAttribute:NSFontAttributeName value:bold range:NSMakeRange(i, 2)];
  auto target = host.capture;
  EditPlan plan(Scalars(target.source.string));
  plan.Replace({5, 5}, U"哈");
  plan.Replace({0, 4}, U"a😀中d");
  ASSERT(!Save(target, plan));
  ASSERT([host.view.string isEqual:@"a😀中d哈哈哈哈哈"]);
  ASSERT(NSEqualRanges(host.calls.firstObject.rangeValue, NSMakeRange(5, 0)));
  for (NSUInteger i = 0; i < host.view.string.length; ++i) {
    NSFont* font = [host.view.textStorage attribute:NSFontAttributeName
                                            atIndex:i
                                     effectiveRange:nil];
    ASSERT([font isEqual:bold] == ((i >= 1 && i < 4) || (i >= 5 && i < 8)));
  }
}

TEST(macos, write_complete_composed_characters) {
  auto host = [[TestClient alloc] initWithText:@"甲e\u0301乙👨‍👩‍👧丙"
                                     selection:NSMakeRange(0, 0)];
  auto target = host.capture;
  EditPlan plan(Scalars(target.source.string));
  plan.Replace({1, 3}, U"e\u0300");
  plan.Replace({4, 5}, U"👩");
  plan.Replace({8, 9}, U"👦");
  ASSERT(!Save(target, plan));
  ASSERT([host.view.string isEqual:@"甲e\u0300乙👩‍👩‍👦丙"]);
  ASSERT_EQ(host.calls.count, 2u);
  ASSERT(NSEqualRanges(host.calls[0].rangeValue, NSMakeRange(4, 8)));
  ASSERT(NSEqualRanges(host.calls[1].rangeValue, NSMakeRange(1, 2)));
}

TEST(macos, rejected_and_interrupted_writes) {
  auto host = [[TestClient alloc] initWithText:@"a\ufffcb" selection:NSMakeRange(0, 0)];
  auto target = host.capture;
  EditPlan plan(Scalars(target.source.string));
  plan.Replace({1, 2}, U"");
  plan.Replace({2, 2}, U"!");
  ASSERT(Save(target, plan) && !host.calls.count);
  plan.Replace({1, 1}, U"\ufffc");
  plan.Replace({0, 0}, U"?");
  __weak SZBTextTarget* weak = target;
  host.afterWrite = ^{
    [weak suspend];
  };
  ASSERT(Save(target, plan));
  ASSERT_EQ(host.calls.count, 1u);
  ASSERT(!target.writable && ![target resumeInClient:(id)host]);
}

TEST(macos, no_op_and_conflicts_never_write) {
  for (int action = 0; action < 6; ++action) {
    auto host = [[TestClient alloc] initWithText:@"abc" selection:NSMakeRange(1, 0)];
    auto target = host.capture;
    EditPlan plan(U"abc");
    if (action) plan.Replace({1, 2}, U"3");
    if (action == 1) host.view.selectedRange = NSMakeRange(2, 0);
    if (action == 2) {
      host.view.string = @"xyz";
      host.view.selectedRange = NSMakeRange(1, 0);
    }
    if (action == 3) host.identity = @"different-field";
    if (action == 4) [target invalidate];
    if (action == 5) host.marked = YES;
    ASSERT((Save(target, plan) != nil) == (action != 0));
    ASSERT(!host.calls.count);
  }
}

TEST(macos, limited_clients) {
  auto host = [[TestClient alloc] initWithText:@"one two" selection:NSMakeRange(4, 3)];
  host.noRanges = YES;
  auto target = host.capture;
  ASSERT_EQ(target.access, SZBAccessSelection);
  ASSERT([target.source.string isEqual:@"two"]);
  EditPlan d(U"two");
  d.Replace({0, 1}, U"T");
  d.Replace({2, 3}, U"O");
  ASSERT(!Save(target, d));
  ASSERT_EQ(host.calls.count, 1u);
  ASSERT_EQ(host.calls.lastObject.rangeValue.location, (NSUInteger)NSNotFound);
  ASSERT([host.view.string isEqual:@"one TwO"]);

  host.view.selectedRange = NSMakeRange(3, 0);
  host.unreadable = YES;
  target = host.capture;
  ASSERT_EQ(target.access, SZBAccessInsertion);
  EditPlan insert(U"");
  insert.Replace({0, 0}, U"字");
  ASSERT(!Save(target, insert));
  ASSERT([host.view.string isEqual:@"one字 TwO"]);
  host.noSelection = YES;
  target = host.capture;
  ASSERT_EQ(target.access, SZBAccessCopyOnly);
  ASSERT(Save(target, insert));
  ASSERT_EQ(host.calls.count, 2u);
}

TEST(macos, ignore_range_stops_after_one_unconfirmed_write) {
  auto host = [[TestClient alloc] initWithText:@"a b c" selection:NSMakeRange(2, 0)];
  host.ignoreRange = YES;
  auto target = host.capture;
  EditPlan d(U"a b c");
  d.Replace({0, 1}, U"1");
  d.Replace({4, 5}, U"2");
  ASSERT(Save(target, d));
  ASSERT(!target.writable);
  ASSERT(Save(target, d));
  ASSERT_EQ(host.calls.count, 1u);
}

TEST(macos, bounded_window_uses_absolute_ranges) {
  auto text = [@"abc\n" stringByPaddingToLength:40000 withString:@"abc\n" startingAtIndex:0];
  auto host = [[TestClient alloc] initWithText:text selection:NSMakeRange(31234, 0)];
  auto target = host.capture;
  ASSERT(target.partial);
  ASSERT(target.source.length <= 16384);
  EditPlan d(Scalars(target.source.string));
  size_t p = target.selection.location;
  d.Replace({p, p}, U"汉字");
  ASSERT(!Save(target, d));
  ASSERT(NSEqualRanges(host.calls.firstObject.rangeValue, NSMakeRange(31234, 0)));
}

TEST(macos, exact_reads_zero_length_and_volatile_identifier) {
  for (NSUInteger caret : {0u, 2u, 4u, 8u}) {
    auto host = [[ExactClient alloc] initWithText:@"😀甲乙丙丁😀" selection:NSMakeRange(caret, 0)];
    auto target = host.capture;
    ASSERT(target.access == SZBAccessDocument && target.partial);
    ASSERT([target.source.string isEqual:host.view.string]);
    ASSERT_EQ(target.selection.location, caret);
    EditPlan plan(Scalars(target.source.string));
    plan.Replace({1, 2}, U"");
    ASSERT(!Save(target, plan));
    ASSERT([host.view.string isEqual:@"😀乙丙丁😀"]);
    ASSERT_EQ(host.calls.count, 1u);
    ASSERT(NSEqualRanges(host.calls.firstObject.rangeValue, NSMakeRange(0, 3)));
  }
  auto host = [[ExactClient alloc] initWithText:@"aabb" selection:NSMakeRange(1, 0)];
  auto target = host.capture;
  EditPlan plan(U"aabb");
  plan.Replace({0, 1}, U"c");
  host.view.string = @"aabb😀";
  host.view.selectedRange = NSMakeRange(1, 0);
  ASSERT(Save(target, plan) && !host.calls.count);
  [target suspend];
  ASSERT(![target resumeInClient:(id)host]);
}

TEST(macos, deferred_write_confirmation_is_ordered_and_never_replays) {
  auto host = [[ExactClient alloc] initWithText:@"alpha\n一二三\nlast" selection:NSMakeRange(7, 2)];
  host.delayed = YES;
  auto vim = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:YES];
  ASSERT_EQ(vim.scope, SZBScopeSelection);
  [vim key:@"Ctrl+N"];
  ASSERT_EQ(vim.scope, SZBScopeLine);
  [vim key:@"x"];
  [vim key:@"Ctrl+N"];
  ASSERT_EQ(vim.scope, SZBScopeDocument);
  [vim key:@"G"];
  [vim key:@"A"];
  [vim paste:@"!"];
  [vim save];
  ASSERT(vim.saving && host.calls.count == 1);
  [vim save];
  [vim key:@"x"];
  [vim paste:@"x"];
  ASSERT_EQ(host.calls.count, 1u);
  WaitFor(^BOOL { return !vim.saving; });
  ASSERT(vim.closed && host.calls.count == 2);
  ASSERT([host.view.string isEqual:@"alpha\n一三\nlast!"]);
  ASSERT(host.calls.firstObject.rangeValue.location > host.calls.lastObject.rangeValue.location);

  host.view.selectedRange = NSMakeRange(2, 0);
  auto next = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:YES];
  [next switchTo:SZBScopeDocument];
  [next key:@"x"];
  [next key:@"G"];
  [next key:@"A"];
  [next paste:@"?"];
  [next save];
  [next.target suspend];
  WaitFor(^BOOL { return !next.saving; });
  ASSERT(!next.closed && next.notice.length && !next.target.writable);
  ASSERT_EQ(host.calls.count, 3u);
}

TEST(macos, moving_browser_window_confirms_only_visible_changes) {
  for (bool insert : {false, true}) {
    auto host = [[ExactClient alloc] initWithText:@"123456789一二三四五六七八九"
                                       selection:NSMakeRange(9, 0)];
    host.radius = 5;
    host.delayed = YES;
    auto target = host.capture;
    ASSERT([target.source.string isEqual:@"56789一二三四五"]);
    ASSERT_EQ(target.selection.location, 5u);
    EditPlan plan(Scalars(target.source.string));
    if (insert) plan.Replace({5, 5}, U"汉");
    else plan.Replace({5, 6}, U"");
    ASSERT(!Save(target, plan));
    ASSERT_EQ(host.calls.count, 1u);
    ASSERT([host.view.string isEqual:insert ? @"123456789汉一二三四五六七八九"
                                             : @"123456789二三四五六七八九"]);
  }
  auto host = [[ExactClient alloc] initWithText:@"" selection:NSMakeRange(0, 0)];
  auto target = host.capture;
  EditPlan plan(U"");
  plan.Replace({0, 0}, U"X");
  ASSERT(!Save(target, plan));
  ASSERT([host.view.string isEqual:@"X"]);
  ASSERT(NSEqualRanges(host.calls.firstObject.rangeValue, NSMakeRange(0, 0)));
}

TEST(macos, browser_deletion_at_start_of_bounded_text) {
  auto host = [[ExactClient alloc] initWithText:@"一二三四五六七八九" selection:NSMakeRange(1, 0)];
  host.radius = 5;
  auto target = host.capture;
  ASSERT([target.source.string isEqual:@"一二三四五六"]);
  EditPlan plan(Scalars(target.source.string));
  plan.Replace({1, 2}, U"");
  ASSERT(!Save(target, plan));
  ASSERT([host.view.string isEqual:@"一三四五六七八九"]);
  ASSERT_EQ(host.calls.count, 1u);
}

TEST(macos, delayed_delete_rechecks_position_and_rejects_stale_echo) {
  auto host = [[ExactClient alloc] initWithText:@"字" selection:NSMakeRange(0, 0)];
  auto target = host.capture;
  EditPlan plan(U"字");
  plan.Replace({0, 1}, U"");
  __block BOOL finished = NO;
  [target save:plan completion:^(NSString* error) {
    ASSERT(error.length);
    finished = YES;
  }];
  ASSERT(!finished);
  host.view.selectedRange = NSMakeRange(1, 0);
  WaitFor(^BOOL { return finished; });
  ASSERT([host.view.string isEqual:@"字"]);

  // A stale prefix of repeated characters must not authorize a second patch.
  auto stale = [[ExactClient alloc] initWithText:@"一二哈哈哈" selection:NSMakeRange(2, 0)];
  target = stale.capture;
  EditPlan edits(U"一二哈哈哈");
  edits.Replace({4, 5}, U"");
  edits.Replace({0, 1}, U"三");
  __weak ExactClient* weak = stale;
  stale.afterWrite = ^{
    weak.view.string = @"一二哈哈哈";
    weak.view.selectedRange = NSMakeRange(2, 0);
  };
  ASSERT(Save(target, edits));
  ASSERT_EQ(stale.calls.count, 1u);
  ASSERT(!target.writable);
}

void Keys(SZBVimSession* vim, View sequence) {
  for (char32_t c : sequence) {
    if (c == 27) [vim key:@"Escape"];
    else if (c == '\n') [vim key:@"Enter"];
    else if (c == '\t') [vim key:@"Tab"];
    else [vim key:String(Text(1, c))];
  }
}

void Preview(NSWindow* window, NSString* name) {
  NSString* directory = NSProcessInfo.processInfo.environment[@"SZB_TEST_PREVIEWS"];
  if (!directory.length) return;
  NSView* view = window.contentView;
  [view layoutSubtreeIfNeeded];
  NSRect rect = view.bounds;
  auto bitmap = [view bitmapImageRepForCachingDisplayInRect:rect];
  [view cacheDisplayInRect:rect toBitmapImageRep:bitmap];
  auto png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  ASSERT([png writeToFile:[directory stringByAppendingPathComponent:name] atomically:YES]);
}

TEST(macos, candidate_grid_tracks_columns_and_screen) {
  auto panel = [[TestCandidates alloc] init];
  NSArray* first = @[@"试", @"是", @"势", @"时", @"事", @"十", @"使", @"市", @"式", @"石"];
  NSArray* second = @[@"时间", @"世界", @"事情", @"实际", @"时光", @"时代", @"事实", @"市场"];
  NSRect screen = NSScreen.mainScreen.visibleFrame;
  NSRect caret = NSMakeRect(NSMaxX(screen) - 2, NSMinY(screen) + 4, 1, 18);
  [panel updateWithRows:@[first, second] highlightRow:0];
  [panel showAtCaretRect:caret];
  Preview(panel, @"candidates.png");
  CGFloat ten = NSWidth(panel.frame);
  ASSERT(NSContainsRect(screen, panel.frame));
  [panel updateWithRows:@[@[@"试", @"是"]] highlightRow:0];
  [panel showAtCaretRect:caret];
  ASSERT(NSWidth(panel.frame) < ten);
  auto longText = [@"长句" stringByPaddingToLength:500 withString:@"字" startingAtIndex:0];
  [panel updateWithRows:@[first, @[longText, @"词"]] highlightRow:1];
  [panel showAtCaretRect:caret];
  ASSERT(NSContainsRect(screen, panel.frame));
}

TEST(macos, vim_scopes_keep_edits_until_save) {
  auto host = [[TestClient alloc] initWithText:@"first\n一段示例\nlast"
                                     selection:NSMakeRange(7, 2)];
  auto vim = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:YES];
  ASSERT_EQ(vim.scope, SZBScopeSelection);
  ASSERT_EQ(vim.editor.text(), U"段示");
  Keys(vim, U"aX\033\t");
  ASSERT_EQ(vim.scope, SZBScopeLine);
  ASSERT_EQ(vim.editor.text(), U"一段X示例");
  Keys(vim, U"\t");
  ASSERT_EQ(vim.scope, SZBScopeDocument);
  ASSERT_EQ(vim.editor.text(), U"first\n一段X示例\nlast");
  Keys(vim, U"ggI!\033\t");
  ASSERT_EQ(vim.scope, SZBScopeSelection);
  ASSERT_EQ(vim.editor.text(), U"段X示");
  ASSERT(vim.changesOutsideScope);
  ASSERT(!host.calls.count);
  Keys(vim, U":q\n");
  ASSERT(!vim.closed && vim.notice.length);
  Keys(vim, U":wq\n");
  ASSERT(vim.closed);
  ASSERT_EQ(host.calls.count, 2u);
  ASSERT([host.view.string isEqual:@"!first\n一段X示例\nlast"]);
}

TEST(macos, rich_preview_follows_scope_insert_and_undo) {
  auto host = [[TestClient alloc] initWithText:@"开头😀\r\n前面加粗文字后面\r\n链接与下划线"
                                     selection:NSMakeRange(6, 0)];
  auto bold = [NSFont boldSystemFontOfSize:17];
  auto storage = host.view.textStorage;
  [storage addAttribute:NSFontAttributeName
                  value:bold
                  range:[storage.string rangeOfString:@"加粗文字"]];
  [storage addAttribute:NSLinkAttributeName
                  value:@"https://example.org"
                  range:[storage.string rangeOfString:@"链接"]];
  [storage addAttribute:NSUnderlineStyleAttributeName
                  value:@1
                  range:[storage.string rangeOfString:@"下划线"]];
  auto vim = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:NO];
  ASSERT_EQ(vim.scope, SZBScopeLine);
  ASSERT([vim.styledText.string isEqual:@"前面加粗文字后面"]);
  Keys(vim, U"llla");
  [vim paste:@"了"];
  Keys(vim, U"\033");
  ASSERT([vim.styledText.string isEqual:@"前面加粗了文字后面"]);
  ASSERT([[vim.styledText attribute:NSFontAttributeName atIndex:4
                     effectiveRange:nil] isEqual:bold]);
  Keys(vim, U"u");
  ASSERT([vim.styledText.string isEqual:@"前面加粗文字后面"]);
  Keys(vim, U"\t0llla");
  [vim paste:@"了"];
  ASSERT([vim.styledText.string isEqual:@"开头😀\n前面加粗了文字后面\n链接与下划线"]);
  auto panel = [[SZBVimPanel alloc] initWithSession:vim engine:engine];
  [panel refresh];
  Preview(panel, @"vim-rich.png");
  ASSERT(!host.calls.count);
  [vim save];
  ASSERT(vim.closed && host.calls.count == 1);
  ASSERT([host.view.string isEqual:@"开头😀\r\n前面加粗了文字后面\r\n链接与下划线"]);
}

TEST(macos, vim_pinyin_search_and_cancel) {
  auto host = [[TestClient alloc] initWithText:@"中文\n你好\n最后一行" selection:NSMakeRange(0, 0)];
  auto vim = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:NO];
  ASSERT_EQ(vim.scope, SZBScopeDocument);
  Keys(vim, U"/nihao \n");
  ASSERT_EQ(vim.editor.commits(), 0u);
  ASSERT_EQ(vim.editor.cursor(), 3u);
  Keys(vim, U"\t");
  ASSERT_EQ(vim.scope, SZBScopeLine);
  ASSERT_EQ(vim.editor.text(), U"你好");
  Keys(vim, U"Anihao");
  [vim save];
  ASSERT(!vim.closed && vim.notice.length);
  [vim switchTo:SZBScopeDocument];
  ASSERT_EQ(vim.scope, SZBScopeLine);
  Keys(vim, U" \033");
  ASSERT_EQ(vim.editor.text(), U"你好你好");
  ASSERT_EQ(vim.editor.commits(), 1u);
  Keys(vim, U":q!\n");
  ASSERT(vim.closed);
  ASSERT(!host.calls.count);
}

TEST(macos, native_panel_never_takes_focus) {
  auto host = [[TestClient alloc] initWithText:@"春天到了，去山里走走。\n今天阳光很好。\nLet’s go!"
                                     selection:NSMakeRange(13, 0)];
  auto vim = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:NO];
  auto panel = [[SZBVimPanel alloc] initWithSession:vim engine:engine];
  ASSERT(!panel.canBecomeKeyWindow && !panel.canBecomeMainWindow);
  ASSERT(panel.styleMask & NSWindowStyleMaskNonactivatingPanel);
  [panel refresh];
  Preview(panel, @"vim-normal.png");
  Keys(vim, U"inihao");
  [panel refresh];
  Preview(panel, @"vim-pinyin.png");
  Keys(vim, U" \033");
  [panel suspend];
  ASSERT(panel.session && !vim.target.writable);
  ASSERT([vim.target resumeInClient:(id)host]);
  [panel suspend];
  host.identity = @"another-input";
  ASSERT(![vim.target resumeInClient:(id)host]);
  [panel discard];
  ASSERT(!host.calls.count);
}
NSEvent* KeyEvent(unsigned short code, NSString* key, NSEventModifierFlags mods = 0) {
  return [NSEvent keyEventWithType:NSEventTypeKeyDown
                          location:NSZeroPoint
                     modifierFlags:mods
                         timestamp:0
                      windowNumber:0
                           context:nil
                        characters:key
       charactersIgnoringModifiers:key
                         isARepeat:NO
                           keyCode:code];
}

TEST(macos, webkit_input_textarea_and_contenteditable) { TestWebKit(engine, fields); }

TEST(macos, physical_layouts_and_shortcuts) {
  for (NSString* name in @[@"qwerty", @"dvorak", @"dvorak-mod", @"colemak"]) {
    NSError* error = nil;
    NSData* json = [SZBKeyboard exportLayout:name error:&error];
    ASSERT(!error && json.length);
    NSDictionary* table = [NSJSONSerialization JSONObjectWithData:json options:0 error:&error];
    auto keys = [[SZBKeyboard alloc] initWithName:name error:&error];
    ASSERT(!error && keys);
    ASSERT([[keys editorKeyForEvent:KeyEvent(kVK_ANSI_F, @"f")] isEqual:table[@"KeyF"][0]]);
    ASSERT([[keys editorKeyForEvent:KeyEvent(kVK_ANSI_L, @"L", NSEventModifierFlagShift)]
        isEqual:table[@"KeyL"][1]]);
    ASSERT([[keys editorKeyForEvent:KeyEvent(kVK_ANSI_V, @"v", NSEventModifierFlagControl)]
        isEqual:@"Ctrl+V"]);
    ASSERT([[keys editorKeyForEvent:KeyEvent(kVK_LeftArrow, @"")] isEqual:@"ArrowLeft"]);
  }
  auto event = KeyEvent(kVK_ANSI_V, @"v", NSEventModifierFlagShift | NSEventModifierFlagControl);
  auto keys = [[SZBKeyboard alloc] initWithName:@"system" error:nil];
  ASSERT([keys opensVim:event settings:@{}]);
  ASSERT(![keys opensVim:event settings:@{@"vim_shortcut": @"仅菜单"}]);
  ASSERT([keys opensVim:KeyEvent(kVK_F6, @"") settings:@{@"vim_shortcut": @"F6"}]);
  auto mods = NSEventModifierFlagShift | NSEventModifierFlagControl;
  auto dvorakV = KeyEvent(kVK_ANSI_Period, @"V", mods);
  ASSERT([keys opensVim:dvorakV settings:@{}]);
  ASSERT(![keys opensVim:dvorakV settings:@{@"vim_shortcut": @"F6"}]);
  ASSERT(![keys opensVim:KeyEvent(kVK_ANSI_Period, @">", mods) settings:@{}]);
  ASSERT(![keys opensVim:KeyEvent(kVK_ANSI_V, @"K", mods) settings:@{}]);
  ASSERT([keys opensVim:KeyEvent(kVK_ANSI_V, @"", mods) settings:@{}]);
  ASSERT(![keys editorKeyForEvent:KeyEvent(kVK_ANSI_N, @"b", NSEventModifierFlagControl)]);
  ASSERT([[keys editorKeyForEvent:KeyEvent(kVK_ANSI_L, @"n", NSEventModifierFlagControl)]
      isEqual:@"Ctrl+N"]);
  ASSERT(![keys opensVim:KeyEvent(kVK_ANSI_Period, @"V", mods | NSEventModifierFlagOption)
                settings:@{}]);
  keys = [[SZBKeyboard alloc] initWithName:@"dvorak" error:nil];
  ASSERT([keys opensVim:KeyEvent(kVK_ANSI_Period, @">", mods) settings:@{}]);
}

TEST(macos, regular_input_vim_and_return) {
  auto app = [[TestApp alloc] init];
  auto router = [[TestInput alloc] initWithApp:app];
  auto host = [[TestClient alloc] initWithText:@"Hello " selection:NSMakeRange(6, 0)];
  auto type = [&](NSEvent* key) { return [router handleEvent:key client:(id)host]; };
  auto trigger = KeyEvent(kVK_ANSI_V, @"V", NSEventModifierFlagControl | NSEventModifierFlagShift);
  ASSERT(!type(KeyEvent(kVK_ANSI_S, @"s", NSEventModifierFlagCommand)));
  for (NSString* key in @[@"n", @"i", @"h", @"a", @"o"]) ASSERT(type(KeyEvent(kVK_ANSI_N, key)));
  ASSERT(type(KeyEvent(kVK_Space, @" ")));
  ASSERT([host.view.string isEqual:@"Hello 你好"]);
  ASSERT_EQ(host.calls.count, 1u);
  ASSERT(type(trigger));
  ASSERT(router.vim.active);
  ASSERT(type(KeyEvent(kVK_ANSI_A, @"A", NSEventModifierFlagShift)));
  ASSERT_EQ(router.vim.session.editor.mode(), Mode::Insert);
  auto flags = [&](NSEventModifierFlags mods) {
    return [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                            location:NSZeroPoint
                       modifierFlags:mods
                           timestamp:0
                        windowNumber:0
                             context:nil
                          characters:@""
         charactersIgnoringModifiers:@""
                           isARepeat:NO
                             keyCode:kVK_Shift];
  };
  type(flags(0));  // Release Shift from A, which must not be a tap.
  ASSERT(!router.vim.session.editor.english());
  type(flags(NSEventModifierFlagShift));
  type(flags(NSEventModifierFlagShift));  // Duplicate IMK notification.
  type(flags(0));
  type(flags(0));
  ASSERT(router.vim.session.editor.english());
  ASSERT(type(KeyEvent(kVK_ANSI_X, @"x")));
  ASSERT_EQ(host.calls.count, 1u);
  ASSERT([host.view.string isEqual:@"Hello 你好"]);
  [router deactivate:(id)host];
  ASSERT(!router.vim.active && router.vim.session.dirty);
  ASSERT(type(trigger));
  ASSERT(router.vim.active && router.vim.session.target.writable);
  ASSERT(type(KeyEvent(kVK_Return, @"\r", NSEventModifierFlagControl)));
  ASSERT([host.view.string isEqual:@"Hello 你好x"]);
  ASSERT(!router.vim.session && !router.vim.active && !app.asciiMode);
  ASSERT(type(KeyEvent(kVK_ANSI_Period, @".")));
  ASSERT([host.view.string isEqual:@"Hello 你好x。"]);
  ASSERT(type(trigger));
  ASSERT(type(KeyEvent(kVK_ANSI_X, @"x")));
  [router deactivate:(id)host];
  host.identity = @"different";
  ASSERT(type(trigger));
  ASSERT(!router.vim.session.target.writable);
  ASSERT(type(KeyEvent(kVK_Return, @"\r", NSEventModifierFlagControl)));
  ASSERT([host.view.string isEqual:@"Hello 你好x。"]);
  [router close];
  ASSERT(!router.vim.session);
}

TEST(macos, changed_event_client_cannot_save_a_draft) {
  auto router = [[TestInput alloc] initWithApp:[[TestApp alloc] init]];
  auto first = [[TestClient alloc] initWithText:@"同一段文字" selection:NSMakeRange(0, 0)];
  auto other = [[TestClient alloc] initWithText:@"同一段文字" selection:NSMakeRange(0, 0)];
  [router toggleVim:(id)first];
  ASSERT([router handleEvent:KeyEvent(kVK_ANSI_X, @"x") client:(id)first]);
  auto save = KeyEvent(kVK_Return, @"\r", NSEventModifierFlagControl);
  ASSERT(![router handleEvent:save client:(id)other]);
  ASSERT(!router.vim.active && !router.vim.session.target.writable);
  [router toggleVim:(id)other];
  ASSERT(router.vim.active && !router.vim.session.target.writable);
  ASSERT([router handleEvent:save client:(id)other]);
  ASSERT(!other.calls.count && !first.calls.count);
  [router close];
}

TEST(macos, modifier_taps_in_insert_and_search_ignore_chords) {
  auto app = [[TestApp alloc] init];
  auto router = [[TestInput alloc] initWithApp:app];
  auto host = [[TestClient alloc] initWithText:@"一行" selection:NSMakeRange(0, 0)];
  [router toggleVim:(id)host];
  auto vim = router.vim.session;
  auto flags = [&](unsigned short code, NSEventModifierFlags mods) {
    auto event = [NSEvent keyEventWithType:NSEventTypeFlagsChanged location:NSZeroPoint
                             modifierFlags:mods timestamp:0 windowNumber:0 context:nil
                                characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO
                                   keyCode:code];
    for (int i = 0; i < 2; ++i) [router handleEvent:event client:(id)host];
  };
  constexpr auto ctrl = NSEventModifierFlagControl;
  constexpr auto shift = NSEventModifierFlagShift;
  for (NSString* key in @[@"i", @"/"]) {
    [vim key:key];
    flags(kVK_RightControl, ctrl);
    flags(kVK_RightControl, 0);
    ASSERT(vim.editor.english());
    flags(kVK_Shift, shift);
    [router handleEvent:KeyEvent(kVK_ANSI_X, @"X", shift) client:(id)host];
    flags(kVK_Shift, 0);
    ASSERT(vim.editor.english());
    flags(kVK_Control, ctrl);
    flags(kVK_Shift, shift | ctrl);
    flags(kVK_Control, shift);
    flags(kVK_Shift, 0);
    ASSERT(vim.editor.english());
    flags(kVK_RightShift, shift);
    flags(kVK_RightShift, 0);
    ASSERT(!vim.editor.english());
    [vim key:@"Escape"];
  }
  ASSERT([host.view.string isEqual:@"一行"]);
  [router close];
}

SZBLEngine* FreshEngine() {
  NSURL* dir = [engine.supportDir URLByAppendingPathComponent:NSUUID.UUID.UUIDString
                                                  isDirectory:YES];
  auto result = [[SZBLEngine alloc] initWithSupportDir:dir bundle:bundle];
  ASSERT(result);
  return result;
}

TEST(macos, candidate_columns_settings_and_numeric_selection) {
  auto local = FreshEngine();
  auto prefs = [[SZBPreferences alloc] initWithEngine:local];
  NSPopUpButton* columns = [prefs valueForKey:@"columns"];
  ASSERT_EQ(columns.numberOfItems, 10);
  ASSERT([columns.selectedItem.representedObject isEqual:@9]);
  for (id invalid in @[@0, @11, @3.5, @YES, @"6", NSNull.null])
    ASSERT_EQ([SZBLEngine candidateColumnsForConfiguration:@{@"candidate_columns":invalid}], 9);
  auto app = [[TestApp alloc] init];
  app.currentEngine = local;
  for (NSInteger count : {9, 10, 5, 1}) {
    [columns selectItemAtIndex:count - 1];
    [prefs apply:nil];
    ASSERT([local.configuration[@"candidate_columns"] isEqual:@(count)]);
    ASSERT([local reload:nil]);
    ASSERT_EQ([SZBLEngine candidateColumnsForConfiguration:local.configuration], count);
    auto router = [[TestInput alloc] initWithApp:app];
    auto host = [[TestClient alloc] initWithText:@"" selection:NSMakeRange(0, 0)];
    auto type = [&](unsigned short code, NSString* key) {
      ASSERT([router handleEvent:KeyEvent(code, key) client:(id)host]);
    };
    for (int rows : {0, 1, 4}) {
      auto list = [local candidatesForInput:@"shi"];
      ASSERT(list.count >= 10);
      NSUInteger index = MIN(list.count, (NSUInteger)((rows + 1) * count)) - 1;
      NSUInteger column = index % count + 1;
      NSString* before = [host.view.string copy];
      type(kVK_ANSI_S, @"s");
      type(kVK_ANSI_H, @"h");
      type(kVK_ANSI_I, @"i");
      if (rows == 1) type(kVK_DownArrow, @"");
      if (rows == 4) type(kVK_PageDown, @"");
      if (count < 10) type(kVK_ANSI_0, @"0");
      if (column < (NSUInteger)count) type(kVK_ANSI_1, @(count % 10).stringValue);
      type(kVK_ANSI_1, @(column % 10).stringValue);
      ASSERT([host.view.string isEqual:[before stringByAppendingString:list[index][@"text"]]]);
    }
    [router close];
  }
}

TEST(macos, settings_scheme_titles_are_unicode) {
  auto prefs = [[SZBPreferences alloc] initWithEngine:engine];
  NSPopUpButton* scheme = [prefs valueForKey:@"scheme"];
  NSDictionary* labels = @{
    @"full": @"全拼", @"ziranma": @"自然码", @"xiaohe": @"小鹤", @"microsoft": @"微软",
    @"sogou": @"搜狗", @"smartabc": @"智能 ABC", @"jiajia": @"拼音加加",
    @"ziguang": @"紫光", @"guobiao": @"国标", @"shoudao": @"首道"
  };
  ASSERT_EQ(scheme.numberOfItems, (NSInteger)labels.count);
  for (NSString* name in labels) {
    NSInteger index = [scheme indexOfItemWithRepresentedObject:name];
    ASSERT(index >= 0);
    [scheme selectItemAtIndex:index];
    ASSERT([scheme.titleOfSelectedItem hasPrefix:labels[name]]);
  }
  [scheme selectItemAtIndex:[scheme indexOfItemWithRepresentedObject:@"ziranma"]];
  Preview(prefs.window, @"settings-shuangpin.png");
}

TEST(macos, preferences_and_live_engine) {
  auto engine = FreshEngine();
  auto prefs = [[SZBPreferences alloc] initWithEngine:engine];
  NSSegmentedControl* tabs = [prefs valueForKey:@"tabs"];
  for (NSInteger i = 0; i < tabs.segmentCount; ++i) {
    tabs.selectedSegment = i;
    [prefs changePage:tabs];
    Preview(prefs.window, [NSString stringWithFormat:@"settings-%ld.png", (long)i]);
  }
  NSPopUpButton* scheme = [prefs valueForKey:@"scheme"];
  NSPopUpButton* layout = [prefs valueForKey:@"layout"];
  ASSERT_EQ(scheme.numberOfItems, 10L);
  ASSERT_EQ(layout.numberOfItems, 5L);
  ASSERT([scheme.selectedItem.representedObject isEqual:@"full"]);
  ASSERT([layout.selectedItem.representedObject isEqual:@"system"]);

  [scheme selectItemAtIndex:[scheme indexOfItemWithRepresentedObject:@"microsoft"]];
  [layout selectItemAtIndex:[layout indexOfItemWithRepresentedObject:@"dvorak-mod"]];
  ((NSButton*)[prefs valueForKey:@"english"]).state = NSControlStateValueOn;
  ((NSButton*)[prefs valueForKey:@"lm"]).state = NSControlStateValueOff;
  ((NSButton*)[prefs valueForKey:@"expand"]).state = NSControlStateValueOff;
  ((NSButton*)[prefs valueForKey:@"numbers"]).state = NSControlStateValueOff;
  [prefs apply:nil];
  ASSERT([engine.configuration[@"shuangpin"] isEqual:@"microsoft"]);
  ASSERT([engine.configuration[@"english"] boolValue] &&
         [engine.configuration[@"no_lm"] boolValue]);
  ASSERT([engine.keyboard.name isEqual:@"dvorak-mod"]);
  ASSERT([engine canTypeSemicolon:@"bzj" caret:3]);
  ASSERT(![engine canTypeSemicolon:@"bz" caret:2]);
  ASSERT([[[engine candidatesForInput:@"bzj;"] firstObject][@"text"] isEqual:@"北京"]);
  auto app = [[TestApp alloc] init];
  app.currentEngine = engine;
  auto router = [[TestInput alloc] initWithApp:app];
  auto regular = [[TestClient alloc] initWithText:@"" selection:NSMakeRange(0, 0)];
  for (NSEvent* key in @[
         KeyEvent(kVK_ANSI_N, @"n"), KeyEvent(kVK_ANSI_P, @"p"), KeyEvent(kVK_ANSI_C, @"c"),
         KeyEvent(kVK_ANSI_Q, @"q"), KeyEvent(kVK_Space, @" ")
       ])
    ASSERT([router handleEvent:key client:(id)regular]);
  ASSERT([regular.view.string isEqual:@"北京"]);
  app.asciiMode = YES;
  ASSERT([router handleEvent:KeyEvent(kVK_ANSI_F, @"f") client:(id)regular]);
  ASSERT([regular.view.string isEqual:@"北京i"]);
  ((NSTextField*)[prefs valueForKey:@"query"]).stringValue = @"bzj;";
  [prefs query:nil];
  ASSERT([((NSTextView*)[prefs valueForKey:@"result"]).string containsString:@"北京"]);

  auto host = [[TestClient alloc] initWithText:@"a" selection:NSMakeRange(0, 0)];
  auto vim = [[SZBVimSession alloc] initWithTarget:host.capture engine:engine english:NO];
  ASSERT(!vim.editor.options().line_numbers && !vim.editor.options().expand_tab);
  auto panel = [[SZBVimPanel alloc] initWithSession:vim engine:engine];
  [panel handleInput:KeyEvent(kVK_ANSI_F, @"f")];  // i
  ASSERT_EQ(vim.editor.mode(), Mode::Insert);
  [vim paste:@"Raw[]"];
  Keys(vim, U"bzj; ");
  [panel handleInput:KeyEvent(kVK_Return, @"\r", NSEventModifierFlagControl)];
  ASSERT(vim.closed && [host.view.string isEqual:@"Raw[]北京a"]);

  auto file = [engine.supportDir URLByAppendingPathComponent:@"custom keys.json"];
  ASSERT([@"{\"KeyQ\":[\"i\",\"I\"]}" writeToURL:file
                                      atomically:YES
                                        encoding:NSUTF8StringEncoding
                                           error:nil]);
  [prefs setLayout:file.path];
  [prefs apply:nil];
  ASSERT([engine.keyboard.name isEqual:file.path]);
  ASSERT([[engine.keyboard editorKeyForEvent:KeyEvent(kVK_ANSI_Q, @"q")] isEqual:@"i"]);
  ASSERT([engine reload:nil]);
  ASSERT([engine.keyboard.name isEqual:file.path]);
  ASSERT([engine.configuration isEqual:[engine readConfiguration:nil]]);
  ASSERT(!engine.configuration[@"user_freq"]);
  NSURL* freq = [engine.supportDir URLByAppendingPathComponent:@"user_freq.json"];
  ASSERT([[NSString stringWithContentsOfURL:freq encoding:NSUTF8StringEncoding
                                      error:nil] containsString:@"北京"]);
}

TEST(macos, settings_preserve_custom_maps_and_reject_conflicts) {
  auto engine = FreshEngine();
  NSDictionary* original = @{
    @"shuangpin": @{@"map": @{@"ni": @"ni", @"hk": @"hao"}},
    @"fuzzy": @[@[@"n", @"l"]],
    @"extra": @42
  };
  ASSERT([engine applyConfiguration:original replacing:engine.configuration error:nil]);
  auto prefs = [[SZBPreferences alloc] initWithEngine:engine];
  [prefs apply:nil];
  for (NSString* key in original) ASSERT([engine.configuration[key] isEqual:original[key]]);
  auto before = engine.configuration;
  NSError* error = nil;
  ASSERT(![engine applyConfiguration:@{@"keyboard_layout": @"missing.json"}
                           replacing:before
                               error:&error]);
  ASSERT(error && [engine.configuration isEqual:before]);
  ASSERT(![engine applyConfiguration:@{@"shuangpin": @"missing"} replacing:before error:&error]);
  ASSERT(error && [engine.configuration isEqual:before]);
  ASSERT([[engine readConfiguration:nil] isEqual:before]);

  NSURL* file = [engine.supportDir URLByAppendingPathComponent:@"config.json"];
  ASSERT([@"{\"modified\":true}" writeToURL:file
                                 atomically:YES
                                   encoding:NSUTF8StringEncoding
                                      error:nil]);
  [prefs apply:nil];
  ASSERT([[engine readConfiguration:nil][@"modified"] boolValue]);
  ASSERT([engine.configuration isEqual:before]);
  ASSERT([@"{broken" writeToURL:file atomically:YES encoding:NSUTF8StringEncoding error:nil]);
  [prefs loadSettings];
  ASSERT(!((NSButton*)[prefs valueForKey:@"apply"]).enabled);
  ASSERT(![engine reload:&error] && error);
  ASSERT([engine.configuration isEqual:before]);
  ASSERT([[[engine candidatesForInput:@"nihk"] firstObject][@"text"] isEqual:@"你好"]);
}

TEST(macos, repair_invalid_settings_and_keep_decoder_options) {
  auto engine = FreshEngine();
  auto file = [engine.supportDir URLByAppendingPathComponent:@"config.json"];
  auto freq = [engine.supportDir URLByAppendingPathComponent:@"user_freq.json"];
  NSString* malformed = @"[{}]";
  ASSERT([malformed writeToURL:freq atomically:YES encoding:NSUTF8StringEncoding error:nil]);
  NSDictionary* config = @{
    @"english": NSNull.null,
    @"max_candidates": @[],
    @"dynamic_comma": @YES,
    @"expand_tab": @{},
    @"lattice": @{@"enabled": @NO, @"beam": @7}
  };
  auto data = [NSJSONSerialization dataWithJSONObject:config options:0 error:nil];
  ASSERT([data writeToURL:file atomically:YES]);
  ASSERT(![engine reload:nil]);
  auto prefs = [[SZBPreferences alloc] initWithEngine:engine];
  auto lm = (NSButton*)[prefs valueForKey:@"lm"];
  auto limit = (NSTextField*)[prefs valueForKey:@"limit"];
  ASSERT(!lm.state && ((NSButton*)[prefs valueForKey:@"comma"]).state);
  ASSERT_EQ(limit.integerValue, 200L);
  lm.state = NSControlStateValueOn;
  limit.stringValue = @"0";
  [prefs apply:nil];
  ASSERT([[engine readConfiguration:nil] isEqual:config]);
  limit.stringValue = @"5";
  [prefs apply:nil];
  ASSERT([SZBLEngine usesLanguageModel:engine.configuration]);
  ASSERT([engine.configuration[@"lattice"][@"enabled"] boolValue]);
  ASSERT_EQ([engine.configuration[@"lattice"][@"beam"] integerValue], 7L);
  ASSERT(engine.dynamicCommaEnabled);
  ASSERT_EQ([engine candidatesForInput:@"ni"].count, 5u);
  [engine learnWord:@"甲" key:@"jia"];
  ASSERT([engine saveUserIfNeeded]);
  ASSERT([[NSString stringWithContentsOfURL:freq encoding:NSUTF8StringEncoding
                                      error:nil] isEqual:malformed]);
}
}  // namespace

int main(int argc, const char** argv) {
  @autoreleasepool {
    if (argc != 3) return 2;
    [NSApplication sharedApplication];
    bundle = [NSBundle bundleWithPath:@(argv[1])];
    fields = [NSString stringWithContentsOfFile:@(argv[2]) encoding:NSUTF8StringEncoding error:nil];
    if (!bundle || !fields.length) return 2;
    auto tmp = [NSURL fileURLWithPath:[NSTemporaryDirectory()
                                          stringByAppendingPathComponent:NSUUID.UUID.UUIDString]
                          isDirectory:YES];
    engine = [[SZBLEngine alloc] initWithSupportDir:tmp bundle:bundle];
    if (!engine) return 2;
    int result = tfw::RunAll();
    engine = nil;
    [NSFileManager.defaultManager removeItemAtURL:tmp error:nil];
    return result;
  }
}
