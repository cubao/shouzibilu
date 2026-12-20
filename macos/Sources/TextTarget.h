// GPL-3.0. One immutable snapshot per invocation. Only save talks back to IMK.
#import <InputMethodKit/InputMethodKit.h>

#include "edit_plan.h"

NS_ASSUME_NONNULL_BEGIN

namespace szvim::mac {
inline NSString* String(View text) {
  auto s = Encode(text);
  return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding];
}

inline Text Scalars(NSString* text) {
  auto utf8 = text.UTF8String;
  if (!utf8) return {};
  return Decode({utf8, [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]});
}
}  // namespace szvim::mac

typedef NS_ENUM(NSInteger, SZBAccess) {
  SZBAccessDocument,   // explicit replacement ranges
  SZBAccessSelection,  // can only replace the original selection as a unit
  SZBAccessInsertion,  // collapsed selection, no surrounding text
  SZBAccessCopyOnly,   // cannot verify even the insertion point
};

@interface SZBTextTarget : NSObject
@property(nonatomic, readonly) SZBAccess access;
@property(nonatomic, readonly) BOOL partial;
@property(nonatomic, readonly) BOOL rich;
@property(nonatomic, readonly) NSAttributedString* source;
@property(nonatomic, readonly) NSRange selection;  // UTF-16, local to source
@property(nonatomic, readonly) BOOL writable;

- (instancetype)initWithClient:(id<IMKTextInput, NSObject>)client;
- (BOOL)belongsToClient:(id<IMKTextInput, NSObject>)client;
- (void)suspend;
- (BOOL)resumeInClient:(id<IMKTextInput, NSObject>)client;
- (void)invalidate;
// Project styles from the immutable snapshot, without querying the host.
- (nullable NSAttributedString*)preview:(const szvim::EditPlan&)plan;
// Called once on the main thread, immediately for synchronous clients.
// Only the read-back may retry. Never send a replacement twice.
- (void)save:(const szvim::EditPlan&)plan completion:(void (^)(NSString* _Nullable error))completion;
@end

NS_ASSUME_NONNULL_END
