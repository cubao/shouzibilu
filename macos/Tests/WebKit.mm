// GPL-3.0. Test the editor against a real, local WKWebView. Only this test
// adapter knows about WebKit's asynchronous NSTextInputClient methods. The
// input method itself only calls the public IMKTextInput protocol.
#import <WebKit/WebKit.h>

#import "../Sources/Engine.h"
#import "../Sources/VimSession.h"

#include "test_framework.h"

@interface WKWebView (TextClientTests)
- (void)selectedRangeWithCompletionHandler:(void (^)(NSRange))handler;
- (void)attributedSubstringForProposedRange:(NSRange)range
                          completionHandler:(void (^)(NSAttributedString*, NSRange))handler;
@end

namespace {
void Wait(BOOL (^done)(void)) {
  auto deadline = [NSDate dateWithTimeIntervalSinceNow:5];
  while (!done() && deadline.timeIntervalSinceNow > 0)
    [NSRunLoop.mainRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.002]];
  ASSERT(done());
}
}  // namespace

@interface WebClient : NSObject
@property WKWebView* web;
@property NSWindow* window;
- (instancetype)initWithHTML:(NSString*)html;
- (id)js:(NSString*)script;
@end

@implementation WebClient
- (instancetype)initWithHTML:(NSString*)html {
  if ((self = [super init])) {
    auto config = [[WKWebViewConfiguration alloc] init];
    config.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 500, 300)
                                          styleMask:NSWindowStyleMaskTitled
                                            backing:NSBackingStoreBuffered
                                              defer:NO];
    _web = [[WKWebView alloc] initWithFrame:_window.contentView.bounds configuration:config];
    _window.contentView = _web;
    [_window makeFirstResponder:_web];
    [_web loadHTMLString:html baseURL:nil];
    Wait(^BOOL {
      return !self.web.loading;
    });
  }
  return self;
}

- (id)js:(NSString*)script {
  __block id response = nil;
  __block BOOL complete = NO;
  [_web evaluateJavaScript:script
         completionHandler:^(id value, NSError* error) {
           if (!error) response = value;
           complete = YES;
         }];
  Wait(^BOOL {
    return complete;
  });
  return response;
}

- (NSRange)selectedRange {
  __block NSRange result = NSMakeRange(NSNotFound, 0);
  __block BOOL done = NO;
  [_web selectedRangeWithCompletionHandler:^(NSRange range) {
    result = range;
    done = YES;
  }];
  Wait(^BOOL {
    return done;
  });
  return result;
}

// Intentionally no document length. Only the returned range is known.
- (NSAttributedString*)read:(NSRange)range actual:(NSRange*)actual {
  __block NSAttributedString* result = nil;
  __block NSRange received;
  __block BOOL done = NO;
  [_web attributedSubstringForProposedRange:range
                          completionHandler:^(NSAttributedString* text, NSRange r) {
                            result = text;
                            received = r;
                            done = YES;
                          }];
  Wait(^BOOL {
    return done;
  });
  if (actual) *actual = received;
  return result;
}

- (NSAttributedString*)attributedSubstringFromRange:(NSRange)range {
  return [self read:range actual:nullptr];
}
- (NSString*)stringFromRange:(NSRange)range actualRange:(NSRangePointer)actual {
  return [self read:range actual:actual].string;
}
- (void)insertText:(id)value replacementRange:(NSRange)range {
  [(id<NSTextInputClient>)_web insertText:value replacementRange:range];
}
@end

void TestWebKit(SZBLEngine* engine, NSString* fixture) {
  auto host = [[WebClient alloc] initWithHTML:fixture];
  ASSERT([host.web respondsToSelector:@selector(selectedRangeWithCompletionHandler:)]);
  ASSERT([host.web respondsToSelector:@selector(attributedSubstringForProposedRange:
                                                                  completionHandler:)]);
  auto open = [&](NSString* script) {
    ASSERT([host js:script]);
    auto target = [[SZBTextTarget alloc] initWithClient:(id)host];
    ASSERT_EQ(target.access, SZBAccessDocument);
    return [[SZBVimSession alloc] initWithTarget:target engine:engine english:YES];
  };
  auto vim = open(@"i.focus(); i.setSelectionRange(3, 3); i.value");
  ASSERT_EQ(vim.editor.text(), U"😀汉字abc");
  [vim key:@"i"];
  [vim paste:@"新"];
  [vim save];
  ASSERT([[host js:@"i.value"] isEqual:@"😀汉新字abc"]);
  ASSERT(vim.closed);

  vim = open(@"t.focus(); t.setSelectionRange(7, 9); t.value");
  ASSERT_EQ(vim.scope, SZBScopeSelection);
  ASSERT_EQ(vim.editor.text(), U"二三");
  [vim switchTo:SZBScopeLine];
  ASSERT_EQ(vim.editor.text(), U"一二三");
  [vim key:@"x"];
  [vim switchTo:SZBScopeDocument];
  ASSERT_EQ(vim.editor.text(), U"alpha\n一三\nlast");
  [vim key:@"G"];
  [vim key:@"A"];
  [vim key:@"!"];
  [vim save];
  ASSERT([[host js:@"t.value"] isEqual:@"alpha\n一三\nlast!"]);
  ASSERT(vim.closed);

  // Host caret outside bold text. Move inside it *in Vim*, not in JS.
  vim = open(@"r.focus(); getSelection().collapse(r.firstChild, 0); r.innerHTML");
  ASSERT(vim.target.rich);
  [vim key:@"f"];
  [vim key:@"粗"];
  [vim key:@"a"];
  [vim paste:@"了"];
  [vim save];
  ASSERT([[host js:@"r.innerHTML"] isEqual:@"前面<b>加粗了文字</b>后面"]);
  ASSERT(vim.closed);

  vim = open(@"i.focus(); i.setSelectionRange(3, 3); i.value");
  [vim key:@"x"];
  [host js:@"i.value += 'z'; i.setSelectionRange(3, 3)"];
  [vim save];
  ASSERT(!vim.closed && vim.notice.length);
  ASSERT([[host js:@"i.value"] isEqual:@"😀汉新字abcz"]);
}
