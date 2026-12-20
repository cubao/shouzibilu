// GPL-3.0.
#import "Keyboard.h"

#import <Carbon/Carbon.h>

#include <memory>

#include "layout.h"

namespace {
// Carbon's virtual key codes are physical positions, even when the host is
// producing Dvorak characters. Slots containing 0 are not layout keys.
constexpr char kUS[] = {'a',  's', 'd', 'f',  'h', 'g', 'z', 'x', 'c', 'v', 0,   'b', 'q',
                        'w',  'e', 'r', 'y',  't', '1', '2', '3', '4', '6', '5', '=', '9',
                        '7',  '-', '8', '0',  ']', 'o', 'u', '[', 'i', 'p', 0,   'l', 'j',
                        '\'', 'k', ';', '\\', ',', '/', 'n', 'm', '.', 0,   ' ', '`'};
static_assert(kUS[kVK_ANSI_Q] == 'q' && kUS[kVK_ANSI_Semicolon] == ';' &&
              kUS[kVK_ANSI_Grave] == '`');

void LayoutError(NSError** error, const std::exception& e) {
  if (error) {
    *error = [NSError errorWithDomain:@"Shouzibilu.Layout"
                                 code:1
                             userInfo:@{
                               NSLocalizedDescriptionKey: @(e.what())
                             }];
  }
}
}  // namespace

@implementation SZBKeyboard {
  std::unique_ptr<szvim::KeyboardLayout> _layout;
}

- (instancetype)initWithName:(NSString*)name error:(NSError**)error {
  if ((self = [super init])) {
    _name = [name copy];
    if (![name isEqual:@"system"]) {
      try {
        _layout =
            std::make_unique<szvim::KeyboardLayout>(name.stringByExpandingTildeInPath.UTF8String);
      } catch (const std::exception& e) {
        LayoutError(error, e);
        return nil;
      }
    }
  }
  return self;
}

+ (NSData*)exportLayout:(NSString*)name error:(NSError**)error {
  try {
    auto json = szvim::KeyboardLayout::Export(name.UTF8String);
    return [NSData dataWithBytes:json.data() length:json.size()];
  } catch (const std::exception& e) {
    LayoutError(error, e);
    return nil;
  }
}

+ (NSArray<NSString*>*)vimShortcuts {
  return @[@"⌃⇧V", @"⌃`", @"F6", @"仅菜单"];
}

+ (NSString*)shortcutForSettings:(NSDictionary*)settings {
  NSString* value = settings[@"vim_shortcut"];
  return value && [self.vimShortcuts containsObject:value] ? value : self.vimShortcuts.firstObject;
}

// IMK may report a control character (e.g. U+0016) in characters. Check
// both the macOS and configured layouts. Only fall back to a bare key
// code when there's no printable key, so Dvorak Ctrl+Shift+K stays free.
- (BOOL)matchesKey:(NSString*)key physical:(unsigned short)code event:(NSEvent*)event {
  NSString* logical = event.charactersIgnoringModifiers.lowercaseString;
  if ([logical isEqual:key]) return YES;
  if (_layout) return [[self characterForEvent:event].lowercaseString isEqual:key];
  return event.keyCode == code &&
         (!logical.length || [logical rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].length);
}

- (BOOL)opensVim:(NSEvent*)event settings:(NSDictionary*)settings {
  if (event.type != NSEventTypeKeyDown) return NO;
  auto mods = event.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagOption |
                                     NSEventModifierFlagControl | NSEventModifierFlagShift);
  if (mods == (NSEventModifierFlagControl | NSEventModifierFlagShift))
    return [[SZBKeyboard shortcutForSettings:settings] isEqual:@"⌃⇧V"] &&
           [self matchesKey:@"v" physical:kVK_ANSI_V event:event];
  if (mods == NSEventModifierFlagControl)
    return [[SZBKeyboard shortcutForSettings:settings] isEqual:@"⌃`"] &&
           [self matchesKey:@"`" physical:kVK_ANSI_Grave event:event];
  return event.keyCode == kVK_F6 && !mods && [[SZBKeyboard shortcutForSettings:settings] isEqual:@"F6"];
}

- (NSString*)characterForEvent:(NSEvent*)event {
  unsigned short code = event.keyCode;
  if (_layout && code < sizeof kUS && kUS[code]) {
    int key = kUS[code];
    if (event.modifierFlags & NSEventModifierFlagShift) key = _layout->Shifted(key);
    NSString* value = @((*_layout)[key].c_str());
    if ((event.modifierFlags & NSEventModifierFlagCapsLock) && value.length == 1 &&
        [value characterAtIndex:0] >= 'a' && [value characterAtIndex:0] <= 'z')
      return value.uppercaseString;
    return value;
  }
  NSString* value = event.characters;
  if (!value.length || [value rangeOfCharacterFromSet:NSCharacterSet.controlCharacterSet].length)
    return nil;
  unichar ch = [value characterAtIndex:0];
  return ch >= 0xf700 && ch <= 0xf8ff ? nil : value;
}

- (NSString*)editorKeyForEvent:(NSEvent*)event {
  if (event.modifierFlags & NSEventModifierFlagControl) {
    if ([self matchesKey:@"v" physical:kVK_ANSI_V event:event]) return @"Ctrl+V";
    if ([self matchesKey:@"c" physical:kVK_ANSI_C event:event]) return @"Ctrl+C";
    if ([self matchesKey:@"[" physical:kVK_ANSI_LeftBracket event:event]) return @"Ctrl+[";
    if ([self matchesKey:@"n" physical:kVK_ANSI_N event:event]) return @"Ctrl+N";
    if ([self matchesKey:@"p" physical:kVK_ANSI_P event:event]) return @"Ctrl+P";
    return nil;
  }
  switch (event.keyCode) {
    case kVK_Return:
    case kVK_ANSI_KeypadEnter:
      return @"Enter";
    case kVK_Escape:
      return @"Escape";
    case kVK_Delete:
      return @"Backspace";
    case kVK_ForwardDelete:
      return @"Delete";
    case kVK_Tab:
      return @"Tab";
    case kVK_LeftArrow:
      return @"ArrowLeft";
    case kVK_RightArrow:
      return @"ArrowRight";
    case kVK_UpArrow:
      return @"ArrowUp";
    case kVK_DownArrow:
      return @"ArrowDown";
    case kVK_Home:
      return @"Home";
    case kVK_End:
      return @"End";
    case kVK_PageUp:
      return @"PageUp";
    case kVK_PageDown:
      return @"PageDown";
    case kVK_F2:
      return @"F2";
    default:
      return [self characterForEvent:event];
  }
}
@end
