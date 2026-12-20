// GPL-3.0. One local event router per IMK input controller.
#import <InputMethodKit/InputMethodKit.h>

@class SZBAppDelegate;

NS_ASSUME_NONNULL_BEGIN
@interface SZBInputSession : NSObject
- (instancetype)initWithApp:(SZBAppDelegate*)app;
- (BOOL)handleEvent:(NSEvent*)event client:(id)client;
- (void)commitLiteral:(id<IMKTextInput, NSObject>)client;
- (void)deactivate:(id)client;
- (void)close;
@end
NS_ASSUME_NONNULL_END
