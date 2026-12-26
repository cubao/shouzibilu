// GPL-3.0. Exercise the remaining native input method without opening an
// input source or touching user data.
#import "../Sources/AppDelegate.h"
#import "../Sources/Engine.h"
#import "../Sources/InputSession.h"
#import <InputMethodKit/InputMethodKit.h>

#include "test_framework.h"

static NSBundle* gBundle;
static NSURL* gSupportDir;

@interface ShouzibiluInputController : IMKInputController
@end

@interface SZBAppDelegate (Testing)
- (void)installStatusItem;
@end

@interface SZBTestApp : SZBAppDelegate
@property(nonatomic) SZBLEngine* currentEngine;
@end
@implementation SZBTestApp
- (SZBLEngine*)engine { return _currentEngine; }
@end

@interface SZBTestInput : SZBInputSession
@end
@implementation SZBTestInput
- (void)updateCandidatesDisplay:(id)client {}
@end

@interface SZBTestClient : NSObject
@property(nonatomic) NSTextView* view;
@end
@implementation SZBTestClient
- (instancetype)init {
  if ((self = [super init])) {
    _view = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 500, 300)];
    _view.richText = NO;
    _view.string = @"";
    _view.selectedRange = NSMakeRange(0, 0);
  }
  return self;
}
- (NSRange)selectedRange { return _view.selectedRange; }
- (NSRange)markedRange { return _view.markedRange; }
- (void)setMarkedText:(id)text
       selectionRange:(NSRange)selection
     replacementRange:(NSRange)replacement {
  [_view setMarkedText:text selectedRange:selection replacementRange:replacement];
}
- (void)insertText:(id)text replacementRange:(NSRange)replacement {
  [_view insertText:text replacementRange:replacement];
}
- (NSDictionary*)attributesForCharacterIndex:(NSUInteger)index
                         lineHeightRectangle:(NSRect*)rect {
  *rect = NSMakeRect(0, 0, 1, 20);
  return @{};
}
@end

static NSEvent* Key(unsigned short code, NSString* chars, NSEventModifierFlags flags = 0) {
  return [NSEvent keyEventWithType:NSEventTypeKeyDown
                          location:NSZeroPoint
                     modifierFlags:flags
                         timestamp:0
                      windowNumber:0
                           context:nil
                        characters:chars
       charactersIgnoringModifiers:chars
                         isARepeat:NO
                           keyCode:code];
}

static NSEvent* Flags(unsigned short code, NSEventModifierFlags flags) {
  return [NSEvent keyEventWithType:NSEventTypeFlagsChanged
                          location:NSZeroPoint
                     modifierFlags:flags
                      timestamp:0
                      windowNumber:0
                           context:nil
                        characters:@""
       charactersIgnoringModifiers:@""
                         isARepeat:NO
                           keyCode:code];
}

TEST(macos, regular_input_still_composes_and_switches_language) {
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  auto input = [[SZBTestInput alloc] initWithApp:app];
  auto client = [[SZBTestClient alloc] init];
  auto send = ^BOOL(NSEvent* event) {
    return [input handleEvent:event client:client];
  };
  for (NSString* key in @[@"n", @"i", @"h", @"a", @"o"])
    ASSERT(send(Key(0, key)));
  ASSERT(send(Key(kVK_Space, @" ")));
  ASSERT([client.view.string isEqual:@"你好"]);

  ASSERT(!send(Flags(kVK_Shift, NSEventModifierFlagShift)));
  ASSERT(!send(Flags(kVK_Shift, 0)));
  ASSERT(app.asciiMode);
  ASSERT(send(Key(kVK_ANSI_X, @"x")) == NO);
  ASSERT([client.view.string isEqual:@"你好"]);

  ASSERT(!send(Flags(kVK_Control, NSEventModifierFlagControl)));
  ASSERT(!send(Flags(kVK_Control, 0)));
  ASSERT(app.asciiMode);
}

TEST(macos, punctuation_style_maps_symbols_and_traditional_quotes) {
  NSURL* config = [gSupportDir URLByAppendingPathComponent:@"config.json"];
  NSData* zh = [@"{\"punct\":\"zh\"}" dataUsingEncoding:NSUTF8StringEncoding];
  ASSERT([zh writeToURL:config options:NSDataWritingAtomic error:nil]);
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  auto input = [[SZBTestInput alloc] initWithApp:app];
  auto client = [[SZBTestClient alloc] init];
  ASSERT([input handleEvent:Key(0, @"$") client:client]);
  ASSERT([input handleEvent:Key(0, @"^") client:client]);
  ASSERT([input handleEvent:Key(0, @"\\") client:client]);
  ASSERT([client.view.string isEqual:@"￥……、"]);

  NSData* tw = [@"{\"punct\":\"tw\"}" dataUsingEncoding:NSUTF8StringEncoding];
  ASSERT([tw writeToURL:config options:NSDataWritingAtomic error:nil]);
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  input = [[SZBTestInput alloc] initWithApp:app];
  client = [[SZBTestClient alloc] init];
  ASSERT([input handleEvent:Key(0, @"\"") client:client]);
  ASSERT([client.view.string isEqual:@"「"]);
  [[NSFileManager defaultManager] removeItemAtURL:config error:nil];
}

TEST(macos, fuzzy_rules_from_config_reach_input_engine) {
  NSData* data = [@"{\"fuzzy\":[[\"z\",\"zh\"]]}"
      dataUsingEncoding:NSUTF8StringEncoding];
  NSURL* config = [gSupportDir URLByAppendingPathComponent:@"config.json"];
  ASSERT([data writeToURL:config options:NSDataWritingAtomic error:nil]);

  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  auto input = [[SZBTestInput alloc] initWithApp:app];
  auto client = [[SZBTestClient alloc] init];
  for (NSString* key in @[@"z", @"i"]) {
    ASSERT([input handleEvent:Key(0, key) client:client]);
  }
  ASSERT([input handleEvent:Key(kVK_Space, @" ") client:client]);
  ASSERT([client.view.string isEqual:@"只"]);
  [[NSFileManager defaultManager] removeItemAtURL:config error:nil];
}

TEST(macos, native_engine_query_keeps_unicode_and_boundaries) {
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  NSDictionary* wanxiang = [app.engine candidatesForInput:@"wanxiangpinyin"].firstObject;
  ASSERT([wanxiang[@"text"] isEqualToString:@"万象拼音"]);
  ASSERT_EQ([wanxiang[@"consumed"] intValue], 14);
  NSDictionary* sentence = [app.engine candidatesForInput:@"wokuaibuzouguolai"].firstObject;
  ASSERT([sentence[@"text"] isEqualToString:@"我快步走过来"]);
  NSArray<NSDictionary*>* candidates = [app.engine candidatesForInput:@"de"];
  BOOL foundExtensionCharacter = NO;
  for (NSDictionary* candidate in candidates) {
    if ([candidate[@"text"] isEqualToString:@"𠮊"]) {
      foundExtensionCharacter = YES;
      break;
    }
  }
  ASSERT(foundExtensionCharacter);
  ASSERT(([[app.engine segmentBoundariesForInput:@"nihao"]
      isEqualToArray:@[@0, @2, @4, @5]]));
  ASSERT([[app.engine candidatesForInput:@"?"] count] == 0);
}

TEST(macos, input_menu_has_only_native_actions) {
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  auto controller = [[ShouzibiluInputController alloc] initWithServer:nil
                                                              delegate:app
                                                                client:nil];
  NSMenu* menu = [controller menu];
  for (NSMenuItem* item in menu.itemArray)
    ASSERT(![item.title containsString:@"编辑"]);
}

TEST(macos, complete_dictionary_profile_replaces_builtin) {
  NSURL* dir = [gSupportDir URLByAppendingPathComponent:@"dictionaries"
                                            isDirectory:YES];
  [[NSFileManager defaultManager] createDirectoryAtURL:dir
                           withIntermediateDirectories:YES
                                            attributes:nil
                                                 error:nil];
  NSURL* table = [dir URLByAppendingPathComponent:@"OnlyDe.dict.txt"];
  ASSERT([[@"de\t得:900\n" dataUsingEncoding:NSUTF8StringEncoding]
      writeToURL:table options:NSDataWritingAtomic error:nil]);
  NSURL* config = [gSupportDir URLByAppendingPathComponent:@"config.json"];
  NSData* configData = [NSJSONSerialization dataWithJSONObject:@{ @"dictionary" : @"OnlyDe" }
                                                             options:0
                                                               error:nil];
  ASSERT([configData writeToURL:config options:NSDataWritingAtomic error:nil]);
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  ASSERT([[app.engine dictionaryProfiles] containsObject:@"OnlyDe"]);
  NSArray* candidates = [app.engine candidatesForInput:@"de"];
  ASSERT_EQ(candidates.count, 1u);
  ASSERT([candidates[0][@"text"] isEqual:@"得"]);
  [[NSFileManager defaultManager] removeItemAtURL:config error:nil];
  [[NSFileManager defaultManager] removeItemAtURL:dir error:nil];
}

TEST(macos, status_icon_tracks_language) {
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  [app installStatusItem];
  NSStatusItem* item = [app valueForKey:@"_statusItem"];
  app.asciiMode = NO;
  ASSERT([item.button.title isEqual:@"中"]);
  app.asciiMode = YES;
  ASSERT([item.button.title isEqual:@"英"]);
}

TEST(macos, input_source_activation_mode_controls_language) {
  NSURL* config = [gSupportDir URLByAppendingPathComponent:@"config.json"];
  for (NSDictionary* entry : @[
         @{ @"activation_mode" : @"chinese" },
         @{ @"activation_mode" : @"english" },
         @{ @"activation_mode" : @"previous" },
       ]) {
    NSData* data = [NSJSONSerialization dataWithJSONObject:entry options:0 error:nil];
    ASSERT([data writeToURL:config options:NSDataWritingAtomic error:nil]);
    auto app = [[SZBTestApp alloc] init];
    app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
    app.asciiMode = YES;
    [app inputSourceDidActivate];
    if ([entry[@"activation_mode"] isEqual:@"chinese"])
      ASSERT(!app.asciiMode);
    else if ([entry[@"activation_mode"] isEqual:@"english"])
      ASSERT(app.asciiMode);
    else
      ASSERT(app.asciiMode);
  }
  [[NSFileManager defaultManager] removeItemAtURL:config error:nil];
}

TEST(macos, input_source_activation_defaults_to_chinese) {
  NSURL* config = [gSupportDir URLByAppendingPathComponent:@"config.json"];
  [[NSFileManager defaultManager] removeItemAtURL:config error:nil];
  auto app = [[SZBTestApp alloc] init];
  app.currentEngine = [[SZBLEngine alloc] initWithSupportDir:gSupportDir bundle:gBundle];
  app.asciiMode = YES;
  [app inputSourceDidActivate];
  ASSERT(!app.asciiMode);
}


int main(int argc, const char** argv) {
  @autoreleasepool {
    if (argc != 2) return 2;
    [NSApplication sharedApplication];
    gBundle = [NSBundle bundleWithPath:@(argv[1])];
    if (!gBundle) return 2;
    gSupportDir = [NSURL fileURLWithPath:[NSTemporaryDirectory()
        stringByAppendingPathComponent:[NSString stringWithFormat:@"szb-macos-test-%@", NSUUID.UUID.UUIDString]]
                              isDirectory:YES];
    [[NSFileManager defaultManager] createDirectoryAtURL:gSupportDir
                             withIntermediateDirectories:YES
                                              attributes:nil
                                                   error:nil];
    int result = tfw::RunAll();
    [NSFileManager.defaultManager removeItemAtURL:gSupportDir error:nil];
    return result;
  }
}
