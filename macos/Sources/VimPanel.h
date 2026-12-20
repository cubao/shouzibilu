// GPL-3.0. The host application keeps keyboard focus throughout editing.
#import <Cocoa/Cocoa.h>

@class SZBLEngine, SZBVimSession;
NS_ASSUME_NONNULL_BEGIN

@interface SZBVimPanel : NSPanel
@property(nonatomic, readonly, nullable) SZBVimSession* session;
@property(nonatomic, readonly) BOOL active;
- (instancetype)initWithSession:(SZBVimSession*)session engine:(SZBLEngine*)engine;
- (void)showNear:(NSRect)caret;
- (void)suspend;
- (void)discard;
- (BOOL)handleInput:(NSEvent*)event;
@end

NS_ASSUME_NONNULL_END
