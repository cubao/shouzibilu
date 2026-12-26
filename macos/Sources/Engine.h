// SZBLEngine - naive_pinyin C++ 核心的 ObjC 封装
//
// Distributed under the GPL-3.0; see LICENSE.
#import <Foundation/Foundation.h>

@class SZBKeyboard;
NS_ASSUME_NONNULL_BEGIN

// 进程内单实例（由 AppDelegate 持有，所有 InputController 共享）。
// 所有方法须在主线程调用（np_query/np_dump_user 返回内部静态缓冲区）。
@interface SZBLEngine : NSObject

// 用户目录：~/Library/Application Support/Shouzibilu
//   config.json       可选，核心配置（同 npm 包格式：
//                     {"shuangpin":{"map":{...}}, "fuzzy":[["z","zh"]],
//                      "activation_mode":"chinese", ...}）
//   *.dict.txt        可选，追加词表（与 data/naive_pinyin.dict.txt 同格式）
//   user_freq.json    自动维护的动态调频叠加层（np_dump_user 导出）
//   mappings.json     可选，动态词映射表（同 web 版 cfg.mappings：
//                     {",check": "✅", ...}；eval:date/time/datetime/uuid
//                     内置求值，其它 eval: 项忽略）。不存在时从 app 内
//                     置默认表拷贝一份，方便用户手动改。
//   punct            标点风格：zh（默认）、tw 或 en。
@property(nonatomic, readonly) NSURL* supportDir;
@property(nonatomic, readonly) SZBKeyboard* keyboard;
// config.json 的 paging_keys，未指定时使用默认的候选导航键。
@property(nonatomic, readonly, copy) NSString* pagingKeys;
// Increments whenever the loaded configuration, dictionary, or user
// frequency overlay changes. Input sessions use it to invalidate caches.
@property(nonatomic, readonly) NSUInteger queryGeneration;
// 仅含 config.json 的内容，不含 user_freq.json 的运行时叠加层。
@property(nonatomic, readonly) NSDictionary* configuration;

- (instancetype)initWithSupportDir:(NSURL*)supportDir;
- (instancetype)initWithSupportDir:(NSURL*)supportDir bundle:(NSBundle*)bundle;
+ (BOOL)usesLanguageModel:(NSDictionary*)configuration;
+ (NSInteger)candidateColumnsForConfiguration:(NSDictionary*)configuration;

- (BOOL)canTypeSemicolon:(NSString*)input caret:(NSUInteger)caret;

// 查询候选。返回 [{@"text": NSString, @"consumed": NSNumber,
//                  @"score": NSNumber,
//                  @"segments": @[@{@"key":.., @"word":..}]}]
// 输入非法或无候选时返回空数组。
- (NSArray<NSDictionary*>*)candidatesForInput:(NSString*)input;

// 动态调频：segments 为候选 JSON 的 segments 字段。
- (void)commitSegments:(NSArray<NSDictionary*>*)segments;

// 学习自造词：key 为空格分隔音节（如 "tang zhi xiong"）。
- (void)learnWord:(NSString*)word key:(NSString*)key;

// 导出用户词频统计：np_dump_user 全量（每次上屏的 segment 都计数，
// 含自造词），写成 TSV（count 降序，表头 count/word/pinyin）到
// 支持目录 exports/ 下，返回文件 URL 供 Finder 定位。失败返回 nil。
- (nullable NSURL*)exportUserFreq;

// 动态词映射表（"," 开头触发，同 web 版语义）。
- (NSDictionary<NSString*, NSString*>*)mappings;

// 动态词触发开关（config.json 里 "dynamic_comma": true 才开，默认关：
// 空缓冲逗号直接上屏「，」）。
- (BOOL)dynamicCommaEnabled;

// 音节边界（np_segment，供组词光标按音节左右移动）。
// 返回升序下标数组（含 0 与 input.length），无结果返回空数组。
- (NSArray<NSNumber*>*)segmentBoundariesForInput:(NSString*)input;

// 将用户调频叠加层写回 user_freq.json（仅在有变更时真正写盘）。
- (BOOL)saveUserIfNeeded;

// 先验证并建立新引擎，保存失败时保留当前的设置与词库。
- (nullable NSDictionary*)readConfiguration:(NSError**)error;
- (BOOL)applyConfiguration:(NSDictionary*)configuration
                 replacing:(NSDictionary*)original
                     error:(NSError**)error;
- (BOOL)reload:(NSError**)error;

// Complete dictionary profiles stored under supportDir/dictionaries. The
// first profile is always "default" and means the bundled dictionary.
- (NSArray<NSString*>*)dictionaryProfiles;
- (NSString*)dictionaryProfile;
- (BOOL)selectDictionaryProfile:(NSString*)profile error:(NSError**)error;
- (nullable NSString*)importDictionaryAtURL:(NSURL*)url error:(NSError**)error;

@end

NS_ASSUME_NONNULL_END
