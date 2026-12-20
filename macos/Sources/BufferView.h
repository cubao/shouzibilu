// GPL-3.0. Read-only presentation of the shared Vim editor.
#import <Cocoa/Cocoa.h>

@class SZBVimSession;

@interface SZBBufferView : NSView
- (CGFloat)update:(SZBVimSession*)session;
- (NSString*)position;
@end
