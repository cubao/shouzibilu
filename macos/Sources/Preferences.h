// GPL-3.0.
#import <Cocoa/Cocoa.h>

@class SZBLEngine;

NS_ASSUME_NONNULL_BEGIN

@interface SZBPreferences : NSWindowController
- (instancetype)initWithEngine:(SZBLEngine*)engine;
@property(nonatomic, copy, nullable) void (^didApply)(void);
@end

NS_ASSUME_NONNULL_END
