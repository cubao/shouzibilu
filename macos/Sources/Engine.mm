// SZBLEngine 实现
//
// Distributed under the GPL-3.0; see LICENSE.
#import "Engine.h"
#import "Keyboard.h"
#include <cstring>
#include <string>

#include <naive_pinyin/c_api.h>
#include "../../naive_pinyin/src/engine.h"
#include "input_keys.h"

static BOOL Fail(NSError** error, NSString* message) {
  if (error) {
    *error = [NSError errorWithDomain:@"Shouzibilu.Config"
                                 code:1
                             userInfo:@{NSLocalizedDescriptionKey: message}];
  }
  return NO;
}

static BOOL ValidDictionaryProfile(NSString* profile) {
  if (![profile isKindOfClass:NSString.class] || profile.length == 0 ||
      [profile isEqualToString:@"."] || [profile isEqualToString:@".."])
    return NO;
  return [profile rangeOfCharacterFromSet:
                    [NSCharacterSet characterSetWithCharactersInString:@"/\\:"]]
             .location == NSNotFound;
}

@implementation SZBLEngine {
  void* _ctx;
  BOOL _dirty;
  BOOL _protectUserFile;
  NSUInteger _queryGeneration;
  NSDictionary<NSString*, NSString*>* _mappings;
  NSBundle* _bundle;
}

- (instancetype)initWithSupportDir:(NSURL*)supportDir {
  return [self initWithSupportDir:supportDir bundle:NSBundle.mainBundle];
}

- (instancetype)initWithSupportDir:(NSURL*)supportDir bundle:(NSBundle*)bundle {
  self = [super init];
  if (self) {
    _supportDir = supportDir;
    _bundle = bundle;
    [[NSFileManager defaultManager]
        createDirectoryAtURL:supportDir
withIntermediateDirectories:YES
                 attributes:nil
                      error:nil];
    NSError* error = nil;
    if (![self reload:&error]) {
      NSLog(@"Shouzibilu: cannot load settings: %@", error.localizedDescription);
      // A broken custom layout/config must not disable typing or be overwritten.
      if (![self load:@{} persist:NO error:&error]) return nil;
    }
  }
  return self;
}

- (void)dealloc {
  if (_ctx) np_destroy(_ctx);
}

- (NSURL*)configURL {
  return [_supportDir URLByAppendingPathComponent:@"config.json"];
}

- (NSURL*)userFreqURL {
  return [_supportDir URLByAppendingPathComponent:@"user_freq.json"];
}

- (NSURL*)mappingsURL {
  return [_supportDir URLByAppendingPathComponent:@"mappings.json"];
}

- (NSURL*)dictionariesURL {
  return [_supportDir URLByAppendingPathComponent:@"dictionaries"
                                       isDirectory:YES];
}

- (NSURL*)dictionaryURLForProfile:(NSString*)profile {
  return [[self dictionariesURL]
      URLByAppendingPathComponent:[profile stringByAppendingPathExtension:@"dict.txt"]];
}

- (NSDictionary*)readConfiguration:(NSError**)error {
  NSError* failure = nil;
  NSData* data = [NSData dataWithContentsOfURL:self.configURL options:0 error:&failure];
  if (!data) {
    if ([failure.domain isEqual:NSCocoaErrorDomain] && failure.code == NSFileReadNoSuchFileError)
      return @{};
    if (error) *error = failure;
    return nil;
  }
  id cfg = [NSJSONSerialization JSONObjectWithData:data options:0 error:error];
  if ([cfg isKindOfClass:NSDictionary.class]) return cfg;
  if (cfg) Fail(error, @"config.json 最外层必须是 JSON 对象。");
  return nil;
}

- (BOOL)applyConfiguration:(NSDictionary*)configuration
                 replacing:(NSDictionary*)original
                     error:(NSError**)error {
  NSDictionary* disk = [self readConfiguration:error];
  if (!disk) return NO;
  if (![disk isEqual:original])
    return Fail(error, @"config.json 已在其他位置修改。请关闭设置后重新打开。");
  return [self load:configuration persist:YES error:error];
}

- (BOOL)reload:(NSError**)error {
  NSDictionary* cfg = [self readConfiguration:error];
  return cfg && [self load:cfg persist:NO error:error];
}

+ (BOOL)usesLanguageModel:(NSDictionary*)configuration {
  id disabled = configuration[@"no_lm"];
  if ([disabled isKindOfClass:NSNumber.class] && [disabled boolValue]) return NO;
  id value = configuration[@"lattice"];
  if ([value isKindOfClass:NSDictionary.class]) value = value[@"enabled"];
  return ![value isKindOfClass:NSNumber.class] || [value boolValue];
}

+ (NSInteger)candidateColumnsForConfiguration:(NSDictionary*)configuration {
  NSNumber* value = configuration[@"candidate_columns"];
  if (![value isKindOfClass:NSNumber.class] ||
      CFGetTypeID((__bridge CFTypeRef)value) == CFBooleanGetTypeID())
    return 9;
  NSInteger count = value.integerValue;
  return count >= 1 && count <= 10 && value.doubleValue == count ? count : 9;
}

- (BOOL)load:(NSDictionary*)settings persist:(BOOL)persist error:(NSError**)error {
  NSString* layout = settings[@"keyboard_layout"];
  if (!layout) layout = @"system";
  if (![layout isKindOfClass:NSString.class] || !layout.length)
    return Fail(error, @"keyboard_layout 应为布局名称或 JSON 文件路径。");
  NSString* dictionaryProfile = settings[@"dictionary"];
  if (!dictionaryProfile) dictionaryProfile = @"default";
  if (![dictionaryProfile isKindOfClass:NSString.class] ||
      !ValidDictionaryProfile(dictionaryProfile))
    return Fail(error, @"dictionary 应为 default 或 dictionaries 目录中的码表名称。");
  SZBKeyboard* keyboard = [[SZBKeyboard alloc] initWithName:layout error:error];
  if (!keyboard) return NO;
  for (NSString* key in @[@"english", @"no_lm"]) {
    if (settings[key] && ![settings[key] isKindOfClass:NSNumber.class])
      return Fail(error, [key stringByAppendingString:@" 应为布尔值。"]);
  }
  id punct = settings[@"punct"];
  if (punct && (![punct isKindOfClass:NSString.class] ||
                ![@[@"zh", @"tw", @"en"] containsObject:punct]))
    return Fail(error, @"punct 必须是 zh、tw 或 en。");
  NSString* paging = settings[@"paging_keys"];
  if (!paging) paging = @(szvim::kDefaultPagingKeys);
  if (![paging isKindOfClass:NSString.class] ||
      ![paging canBeConvertedToEncoding:NSASCIIStringEncoding] ||
      !szvim::ValidPagingKeys({paging.UTF8String, paging.length}))
    return Fail(error, @"翻页键须为成对、不重复的英文标点，单引号和分号除外。也可填 none。");
  id activationMode = settings[@"activation_mode"];
  if (activationMode &&
      (![activationMode isKindOfClass:NSString.class] ||
       ![@[@"chinese", @"english", @"previous"] containsObject:activationMode]))
    return Fail(error, @"activation_mode 应为 chinese、english 或 previous。");
  if (![self saveUserIfNeeded]) return Fail(error, @"无法保存用户词频，已保留现有设置。");

  NSMutableDictionary* cfg = [settings mutableCopy];
  if (!cfg[@"max_candidates"]) cfg[@"max_candidates"] = @200;
  NSData* freqData = [NSData dataWithContentsOfURL:self.userFreqURL];
  BOOL protectUserFile = NO;
  if (freqData) {
    id obj = [NSJSONSerialization JSONObjectWithData:freqData options:0 error:nil];
    protectUserFile = ![obj isKindOfClass:NSArray.class];
    if (!protectUserFile) {
      for (id entry in obj) {
        if (![entry isKindOfClass:NSDictionary.class] ||
            ![entry[@"pinyin"] isKindOfClass:NSString.class] ||
            ![entry[@"word"] isKindOfClass:NSString.class] ||
            (entry[@"count"] && ![entry[@"count"] isKindOfClass:NSNumber.class])) {
          protectUserFile = YES;
          break;
        }
      }
    }
    if (protectUserFile) {
      NSLog(@"Shouzibilu: invalid user_freq.json, leaving it untouched");
    } else {
      NSArray* preset = [cfg[@"user_freq"] isKindOfClass:NSArray.class] ? cfg[@"user_freq"] : @[];
      cfg[@"user_freq"] = [preset arrayByAddingObjectsFromArray:obj];
    }
  }
  NSData* json = [NSJSONSerialization dataWithJSONObject:cfg options:0 error:error];
  if (!json) return NO;
  std::string reason;
  auto next = naive_pinyin::Engine::CreateFromJson(
      std::string((const char*)json.bytes, json.length), &reason);
  if (!next) return Fail(error, [@"配置有误，" stringByAppendingString:@(reason.c_str())]);

  auto loadDict = [&](NSURL* url) {
    NSData* data = url ? [NSData dataWithContentsOfURL:url] : nil;
    return data.length && next->LoadDict((const char*)data.bytes, data.length);
  };
  if ([dictionaryProfile isEqualToString:@"default"]) {
    if (!loadDict([_bundle URLForResource:@"naive_pinyin.dict" withExtension:@"txt"]))
      return Fail(error, @"无法载入内置词典。");
  } else {
    NSURL* source = [self dictionaryURLForProfile:dictionaryProfile];
    NSURL* cache = [source URLByAppendingPathExtension:@"npdict"];
    if (![[NSFileManager defaultManager] fileExistsAtPath:source.path] ||
        !next->LoadDictFile(source.path.UTF8String, cache.path.UTF8String))
      return Fail(error, [NSString stringWithFormat:@"无法载入码表：%@。", dictionaryProfile]);
  }

  // Preserve the legacy append-only files for the bundled default. A selected
  // complete profile intentionally replaces the base dictionary.
  if ([dictionaryProfile isEqualToString:@"default"]) {
    NSArray* files = [[NSFileManager defaultManager]
        contentsOfDirectoryAtURL:_supportDir
      includingPropertiesForKeys:nil
                         options:NSDirectoryEnumerationSkipsHiddenFiles
                          error:nil];
    for (NSURL* file in files) {
      if ([file.lastPathComponent hasSuffix:@".dict.txt"] && !loadDict(file))
        NSLog(@"Shouzibilu: failed to load user dict %@", file.path);
    }
  }

  if ([SZBLEngine usesLanguageModel:cfg]) {
    NSURL* builtin = [_bundle URLForResource:@"wanxiang.gram" withExtension:@"bin"];
    NSData* lm = builtin ? [NSData dataWithContentsOfURL:builtin] : nil;
    if (!lm.length || !np_load_lm(next.get(), (const char*)lm.bytes, (int)lm.length))
      NSLog(@"Shouzibilu: no valid Wanxiang grammar, using unigram");
  }
  if (persist) {
    NSData* data =
        [NSJSONSerialization dataWithJSONObject:settings
                                        options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                          error:error];
    if (![data writeToURL:self.configURL options:NSDataWritingAtomic error:error]) return NO;
  }

  if (_ctx) np_destroy(_ctx);
  _ctx = next.release();
  ++_queryGeneration;
  _protectUserFile = protectUserFile;
  _dirty = NO;
  _keyboard = keyboard;
  _pagingKeys = [paging copy];
  _configuration = [settings copy];
  [self loadMappings];
  return YES;
}

- (NSArray<NSString*>*)dictionaryProfiles {
  NSMutableArray<NSString*>* profiles = [NSMutableArray arrayWithObject:@"default"];
  NSArray* files = [[NSFileManager defaultManager]
      contentsOfDirectoryAtURL:[self dictionariesURL]
    includingPropertiesForKeys:nil
                       options:NSDirectoryEnumerationSkipsHiddenFiles
                        error:nil];
  for (NSURL* file in files) {
    NSString* name = file.lastPathComponent;
    if (![name hasSuffix:@".dict.txt"]) continue;
    NSString* profile = [name substringToIndex:name.length - @".dict.txt".length];
    if (ValidDictionaryProfile(profile) && ![profiles containsObject:profile])
      [profiles addObject:profile];
  }
  return [profiles sortedArrayUsingComparator:^NSComparisonResult(NSString* a, NSString* b) {
    if ([a isEqualToString:@"default"]) return NSOrderedAscending;
    if ([b isEqualToString:@"default"]) return NSOrderedDescending;
    return [a localizedStandardCompare:b];
  }];
}

- (NSString*)dictionaryProfile {
  NSString* profile = _configuration[@"dictionary"];
  return ValidDictionaryProfile(profile) ? profile : @"default";
}

- (BOOL)selectDictionaryProfile:(NSString*)profile error:(NSError**)error {
  if (!ValidDictionaryProfile(profile))
    return Fail(error, @"无效的码表名称。");
  NSDictionary* original = [self readConfiguration:error];
  if (!original) return NO;
  NSMutableDictionary* next = [original mutableCopy];
  next[@"dictionary"] = profile;
  return [self applyConfiguration:next replacing:original error:error];
}

- (NSString*)importDictionaryAtURL:(NSURL*)url error:(NSError**)error {
  if (!url.isFileURL) {
    Fail(error, @"码表必须来自本地文件。");
    return nil;
  }
  NSString* name = url.lastPathComponent;
  if (![name hasSuffix:@".dict.txt"])
    name = [name stringByAppendingPathExtension:@"dict.txt"];
  NSString* profile = [name substringToIndex:name.length - @".dict.txt".length];
  if (!ValidDictionaryProfile(profile)) {
    Fail(error, @"码表文件名只能包含字母、数字、下划线、短横线或点。");
    return nil;
  }
  NSError* copyError = nil;
  NSFileManager* manager = [NSFileManager defaultManager];
  [manager createDirectoryAtURL:[self dictionariesURL]
     withIntermediateDirectories:YES
                      attributes:nil
                           error:&copyError];
  NSURL* destination = [self dictionaryURLForProfile:profile];
  NSURL* temporary = [[self dictionariesURL]
      URLByAppendingPathComponent:[NSString stringWithFormat:@".%@.%@.tmp",
                                   profile, [NSUUID UUID].UUIDString]];
  if (!copyError && ![manager copyItemAtURL:url toURL:temporary error:&copyError]) {
    // Leave an existing profile untouched when staging the new file fails.
  } else if (!copyError && [manager fileExistsAtPath:destination.path]) {
    NSURL* backup = [[self dictionariesURL]
        URLByAppendingPathComponent:[NSString stringWithFormat:@".%@.%@.bak",
                                     profile, [NSUUID UUID].UUIDString]];
    if (![manager moveItemAtURL:destination toURL:backup error:&copyError]) {
      [manager removeItemAtURL:temporary error:nil];
    } else if (![manager moveItemAtURL:temporary toURL:destination error:&copyError]) {
      [manager removeItemAtURL:destination error:nil];
      [manager moveItemAtURL:backup toURL:destination error:nil];
    } else {
      [manager removeItemAtURL:backup error:nil];
    }
  } else if (!copyError && ![manager moveItemAtURL:temporary
                                            toURL:destination
                                             error:&copyError]) {
    // The staged file is cleaned up below.
  }
  if (copyError) {
    [manager removeItemAtURL:temporary error:nil];
    if (error) *error = copyError;
    return nil;
  }
  return profile;
}

- (BOOL)canTypeSemicolon:(NSString*)input caret:(NSUInteger)caret {
  return static_cast<naive_pinyin::EngineImpl*>(_ctx)->CanTypeSemicolon(input.UTF8String, caret);
}

// mappings.json：用户目录没有就从 bundle 内置默认表拷一份（可手动改）。
- (void)loadMappings {
  NSURL* url = [self mappingsURL];
  if (![[NSFileManager defaultManager] fileExistsAtPath:url.path]) {
    NSURL* builtin = [_bundle URLForResource:@"mappings" withExtension:@"json"];
    if (builtin) {
      [[NSFileManager defaultManager] copyItemAtURL:builtin
                                              toURL:url
                                              error:nil];
    }
  }
  NSMutableDictionary* result = [NSMutableDictionary dictionary];
  NSData* data = [NSData dataWithContentsOfURL:url];
  if (data) {
    id obj = [NSJSONSerialization JSONObjectWithData:data
                                             options:0
                                               error:nil];
    if ([obj isKindOfClass:[NSDictionary class]]) {
      for (NSString* key in obj) {
        id value = obj[key];
        if (![value isKindOfClass:[NSString class]]) continue;
        NSString* text = [self evalMapping:value forKey:key];
        if (text) result[key] = text;
      }
    } else {
      NSLog(@"Shouzibilu: ignoring invalid mappings.json");
    }
  }
  _mappings = [result copy];
}

// "eval:xxx" 内置求值（web 版是 JS eval，这里只支持固定的四项）；
// 静态字符串原样返回。不认识的 eval 返回 nil（忽略该项）。
- (NSString*)evalMapping:(NSString*)value forKey:(NSString*)key {
  if (![value hasPrefix:@"eval:"]) return value;
  NSString* what = [value substringFromIndex:5];
  NSDateFormatter* fmt = [[NSDateFormatter alloc] init];
  fmt.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
  if ([what isEqualToString:@"date"]) {
    fmt.dateFormat = @"yyyy-MM-dd";
    return [fmt stringFromDate:[NSDate date]];
  }
  if ([what isEqualToString:@"time"]) {
    fmt.dateFormat = @"HH:mm:ss";
    return [fmt stringFromDate:[NSDate date]];
  }
  if ([what isEqualToString:@"datetime"]) {
    fmt.dateFormat = @"yyyy-MM-dd HH:mm:ss";
    return [fmt stringFromDate:[NSDate date]];
  }
  if ([what isEqualToString:@"uuid"]) {
    return [[NSUUID UUID] UUIDString].lowercaseString;
  }
  NSLog(@"Shouzibilu: unsupported mapping %@ -> %@, skipped", key, value);
  return nil;
}

- (NSDictionary<NSString*, NSString*>*)mappings {
  return _mappings ? _mappings : @{};
}

- (BOOL)dynamicCommaEnabled {
  id v = _configuration[@"dynamic_comma"];
  return [v respondsToSelector:@selector(boolValue)] && [v boolValue];
}

- (NSArray<NSNumber*>*)segmentBoundariesForInput:(NSString*)input {
  if (!_ctx || input.length == 0) return @[];
  const char* utf8 = input.UTF8String;
  if (!utf8) return @[];
  auto* impl = static_cast<naive_pinyin::EngineImpl*>(_ctx);
  if (!impl->ValidInput(utf8)) return @[];
  naive_pinyin::EngineImpl::Preedit preedit = impl->Split(utf8);
  NSMutableArray<NSNumber*>* boundaries =
      [NSMutableArray arrayWithCapacity:preedit.boundaries.size()];
  for (int boundary : preedit.boundaries) [boundaries addObject:@(boundary)];
  return boundaries;
}

- (void)learnWord:(NSString*)word key:(NSString*)key {
  if (!_ctx || word.length == 0 || key.length == 0) return;
  np_learn_word(_ctx, key.UTF8String, word.UTF8String);
  ++_queryGeneration;
  _dirty = YES;
}

- (NSURL*)exportUserFreq {
  if (!_ctx) return nil;
  const char* raw = np_dump_user(_ctx);
  if (!raw) return nil;
  NSData* data = [NSData dataWithBytes:raw length:strlen(raw)];
  id obj = [NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
  if (![obj isKindOfClass:[NSArray class]]) return nil;
  NSArray* entries = obj;
  entries = [entries
      sortedArrayUsingComparator:^NSComparisonResult(NSDictionary* a,
                                                     NSDictionary* b) {
        return [b[@"count"] compare:a[@"count"]];  // count 降序
      }];
  NSMutableString* tsv = [NSMutableString stringWithString:@"count\tword\tpinyin\n"];
  for (NSDictionary* e in entries) {
    [tsv appendFormat:@"%@\t%@\t%@\n", e[@"count"], e[@"word"], e[@"pinyin"]];
  }
  NSURL* dir = [[self supportDir] URLByAppendingPathComponent:@"exports"
                                                  isDirectory:YES];
  [[NSFileManager defaultManager] createDirectoryAtURL:dir
                           withIntermediateDirectories:YES
                                            attributes:nil
                                                 error:nil];
  NSDateFormatter* fmt = [[NSDateFormatter alloc] init];
  fmt.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
  fmt.dateFormat = @"yyyyMMdd-HHmmss";
  NSURL* file = [dir
      URLByAppendingPathComponent:[NSString stringWithFormat:
                                                @"user_freq_%@.tsv",
                                                [fmt stringFromDate:[NSDate date]]]];
  if (![tsv writeToURL:file atomically:YES encoding:NSUTF8StringEncoding error:nil]) {
    return nil;
  }
  return file;
}

- (NSArray<NSDictionary*>*)candidatesForInput:(NSString*)input {
  if (!_ctx || input.length == 0) return @[];
  const char* utf8 = input.UTF8String;
  if (!utf8) return @[];

  // The input method is in the same process as the engine. Avoid going
  // through np_query's JSON boundary for every keystroke. That boundary is
  // still used by WASM, npm, and the command-line API.
  auto* impl = static_cast<naive_pinyin::EngineImpl*>(_ctx);
  if (!impl->ValidInput(utf8)) return @[];
  std::vector<naive_pinyin::MatchCandidate> matches = impl->Lookup(utf8);
  NSMutableArray<NSDictionary*>* result =
      [NSMutableArray arrayWithCapacity:matches.size()];
  for (const auto& candidate : matches) {
    NSMutableArray<NSDictionary*>* segments =
        [NSMutableArray arrayWithCapacity:candidate.segments.size()];
    for (const auto& segment : candidate.segments) {
      NSString* key = [NSString stringWithUTF8String:segment.first.c_str()];
      NSString* word = [NSString stringWithUTF8String:segment.second.c_str()];
      if (key && word) [segments addObject:@{@"key" : key, @"word" : word}];
    }
    NSString* text = [NSString stringWithUTF8String:candidate.text.c_str()];
    if (!text) continue;
    [result addObject:@{
      @"text" : text,
      @"consumed" : @(candidate.consumed),
      @"score" : @(candidate.score),
      @"segments" : segments,
    }];
  }
  return result;
}

- (void)commitSegments:(NSArray<NSDictionary*>*)segments {
  if (!_ctx || ![segments isKindOfClass:[NSArray class]] ||
      segments.count == 0) {
    return;
  }
  NSData* json = [NSJSONSerialization dataWithJSONObject:segments
                                                 options:0
                                                   error:nil];
  if (!json) return;
  NSString* str = [[NSString alloc] initWithData:json
                                        encoding:NSUTF8StringEncoding];
  np_commit(_ctx, str.UTF8String);
  ++_queryGeneration;
  _dirty = YES;
}

- (BOOL)saveUserIfNeeded {
  if (!_ctx || !_dirty || _protectUserFile) return YES;
  const char* raw = np_dump_user(_ctx);
  if (!raw) return NO;
  NSString* str = [NSString stringWithUTF8String:raw];
  if (![str writeToURL:self.userFreqURL atomically:YES encoding:NSUTF8StringEncoding error:nil])
    return NO;
  _dirty = NO;
  return YES;
}

@end
