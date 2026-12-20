// Physical US positions → the same layout used by szvim. GPL-3.0.
#import <Cocoa/Cocoa.h>

NS_ASSUME_NONNULL_BEGIN

@interface SZBKeyboard : NSObject
@property(nonatomic, readonly) NSString* name;
- (nullable instancetype)initWithName:(NSString*)name error:(NSError**)error;
+ (nullable NSData*)exportLayout:(NSString*)name error:(NSError**)error;
// nil for non-printable keys. Do not apply to paste or application shortcuts.
- (nullable NSString*)characterForEvent:(NSEvent*)event;
@end

NS_ASSUME_NONNULL_END
