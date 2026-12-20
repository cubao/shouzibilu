// GPL-3.0. A single scratch buffer bound to the invoking IMK client.
#import "TextTarget.h"

@class SZBLEngine;
NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, SZBScope) {
  SZBScopeSelection,
  SZBScopeLine,
  SZBScopeDocument,
};

@interface SZBVimSession : NSObject
- (instancetype)initWithTarget:(SZBTextTarget*)target
                        engine:(SZBLEngine*)engine
                       english:(BOOL)english;
@property(nonatomic, readonly) const szvim::Editor& editor;
@property(nonatomic, readonly) SZBTextTarget* target;
@property(nonatomic, readonly) BOOL dirty;
@property(nonatomic, readonly) BOOL saving;
@property(nonatomic, copy, nullable) void (^didFinishSaving)(void);
@property(nonatomic, readonly) BOOL closed;
@property(nonatomic, readonly) BOOL changesOutsideScope;
@property(nonatomic, readonly) SZBScope scope;
@property(nonatomic, readonly) NSArray<NSNumber*>* scopes;
@property(nonatomic, readonly) NSString* notice;
@property(nonatomic, readonly) NSString* draft;
@property(nonatomic, readonly, nullable) NSAttributedString* styledText;
- (NSString*)titleForScope:(SZBScope)scope;
- (void)switchTo:(SZBScope)scope;
- (void)cycleScopes:(NSInteger)step;
- (void)key:(NSString*)key;
- (void)paste:(NSString*)value;
- (NSString*)selectedText;
- (void)save;
- (void)cancel;
- (void)close;
@end

NS_ASSUME_NONNULL_END
