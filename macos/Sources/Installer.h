// SZBInstaller - 输入法注册/启用/选中（移植自 Squirrel 的 InputSource.swift）
//
// Distributed under the GPL-3.0; see LICENSE.
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface SZBInstaller : NSObject

+ (NSString*)help;
+ (void)quitOtherInstances;
// The menu and command line use exactly the same TIS operations and errors.
+ (nullable NSError*)performAction:(NSString*)action;

@end

NS_ASSUME_NONNULL_END
