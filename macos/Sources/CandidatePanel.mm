// SZBCandidatePanel 实现
//
// Distributed under the GPL-3.0; see LICENSE.
#import "CandidatePanel.h"

#import <CoreText/CoreText.h>

#include <vector>

static const CGFloat kRowHeight = 30;
static const CGFloat kPadH = 10;        // 面板左右内边距
static const CGFloat kPadV = 6;         // 面板上下内边距
static const CGFloat kColGap = 12;      // 列间距
static const CGFloat kKeyHintWidth = 20;  // 列选择键提示宽度
static const CGFloat kFontSize = 18;
static const CGFloat kCornerRadius = 8;

// AppKit's normal CJK fallback covers the BMP but macOS does not ship a font
// with the complete CJK Extension B repertoire. Do not let those characters
// turn into a misleading tofu box in the candidate panel. The selected word
// remains the original string and is still committed unchanged.
static BOOL HasGlyphs(NSString* text, NSFont* font) {
  if (text.length == 0) return YES;
  // Ask CoreText for the font it would actually fall back to. Checking the
  // panel's base font directly would report every Chinese character missing
  // because the system UI font delegates CJK glyphs to PingFang.
  CTFontRef chosen = CTFontCreateForString((__bridge CTFontRef)font,
                                           (__bridge CFStringRef)text,
                                           CFRangeMake(0, text.length));
  if (!chosen) return NO;
  CFStringRef family = CTFontCopyFamilyName(chosen);
  BOOL lastResort = family &&
      (CFStringCompare(family, CFSTR(".LastResort"), 0) == kCFCompareEqualTo ||
       CFStringCompare(family, CFSTR("LastResort"), 0) == kCFCompareEqualTo);
  if (family) CFRelease(family);
  if (lastResort) {
    CFRelease(chosen);
    return NO;
  }
  std::vector<UniChar> chars(text.length);
  std::vector<CGGlyph> glyphs(text.length);
  [text getCharacters:chars.data() range:NSMakeRange(0, text.length)];
  BOOL result = CTFontGetGlyphsForCharacters(chosen, chars.data(), glyphs.data(),
                                             text.length);
  CFRelease(chosen);
  return result;
}

static NSString* CodePointLabel(NSString* text) {
  if (text.length == 1) {
    return [NSString stringWithFormat:@"U+%04X", [text characterAtIndex:0]];
  }
  if (text.length == 2) {
    unichar hi = [text characterAtIndex:0];
    unichar lo = [text characterAtIndex:1];
    if (hi >= 0xD800 && hi <= 0xDBFF && lo >= 0xDC00 && lo <= 0xDFFF) {
      uint32_t cp = 0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00);
      return [NSString stringWithFormat:@"U+%05X", cp];
    }
  }
  return nil;
}

@interface SZBCandidateView : NSView
@property(nonatomic) NSArray<NSArray<NSString*>*>* rows;
@property(nonatomic) NSInteger highlightRow;  // 窗口内下标，-1 = 无
- (NSSize)sizeForWidth:(CGFloat)width;
@end

@implementation SZBCandidateView {
  std::vector<CGFloat> _widths;
}

- (BOOL)isFlipped {
  return YES;  // 第 0 行画在顶部
}

- (NSDictionary*)textAttrs {
  return @{
    NSFontAttributeName : [NSFont systemFontOfSize:kFontSize],
    NSForegroundColorAttributeName : [NSColor labelColor],
  };
}

- (NSDictionary*)hintAttrs {
  return @{
    NSFontAttributeName : [NSFont systemFontOfSize:kFontSize - 6],
    NSForegroundColorAttributeName : [NSColor secondaryLabelColor],
  };
}

- (NSDictionary*)highlightTextAttrs {
  return @{
    NSFontAttributeName : [NSFont systemFontOfSize:kFontSize],
    NSForegroundColorAttributeName : [NSColor whiteColor],
  };
}

- (NSDictionary*)highlightHintAttrs {
  return @{
    NSFontAttributeName : [NSFont systemFontOfSize:kFontSize - 6],
    NSForegroundColorAttributeName : [NSColor colorWithWhite:1 alpha:0.7],
  };
}

- (NSString*)displayText:(NSString*)text {
  NSFont* font = self.textAttrs[NSFontAttributeName];
  NSMutableString* result = [NSMutableString stringWithCapacity:text.length];
  for (NSUInteger i = 0; i < text.length;) {
    NSUInteger length = 1;
    unichar hi = [text characterAtIndex:i];
    if (hi >= 0xD800 && hi <= 0xDBFF && i + 1 < text.length) {
      unichar lo = [text characterAtIndex:i + 1];
      if (lo >= 0xDC00 && lo <= 0xDFFF) length = 2;
    }
    NSString* scalar = [text substringWithRange:NSMakeRange(i, length)];
    // The system's CJK fallback handles the BMP. Probe surrogate pairs,
    // where an absent Extension B glyph otherwise becomes a tofu box.
    NSString* label = length == 2 ? CodePointLabel(scalar) : nil;
    if (label && !HasGlyphs(scalar, font))
      [result appendString:label];
    else
      [result appendString:scalar];
    i += length;
  }
  return result;
}

// 每列按本列最宽的候选对齐。长句只占一列，多列时仍须留在当前屏幕内。
- (NSSize)sizeForWidth:(CGFloat)width {
  _widths.clear();
  NSDictionary* attrs = self.textAttrs;
  for (NSArray<NSString*>* row in _rows) {
    if (row.count > _widths.size()) _widths.resize(row.count);
    for (NSUInteger i = 0; i < row.count; ++i)
      _widths[i] = MAX(_widths[i], ceil([[self displayText:row[i]]
                                         sizeWithAttributes:attrs].width) +
                                   kKeyHintWidth);
  }
  if (_widths.empty()) return NSZeroSize;
  CGFloat spacing = 2 * kPadH + (_widths.size() - 1) * kColGap;
  CGFloat available = MAX(0, width - spacing);
  // 短列用实际宽度，剩下的宽度均分给仍放不下的长列。
  CGFloat cap = floor(available / _widths.size());
  for (size_t pass = 0; pass < _widths.size(); ++pass) {
    CGFloat rest = available;
    size_t wide = 0;
    for (CGFloat w : _widths) {
      if (w > cap) ++wide;
      else rest -= w;
    }
    if (!wide || floor(rest / wide) <= cap) break;
    cap = floor(rest / wide);
  }
  CGFloat total = spacing;
  for (CGFloat& w : _widths) {
    w = MIN(w, cap);
    total += w;
  }
  return NSMakeSize(total, kPadV * 2 + kRowHeight * _rows.count);
}

- (void)drawRect:(NSRect)dirtyRect {
  // 圆角背景
  [[NSColor windowBackgroundColor] setFill];
  [[NSBezierPath bezierPathWithRoundedRect:self.bounds
                                   xRadius:kCornerRadius
                                   yRadius:kCornerRadius] fill];

  for (NSInteger r = 0; r < (NSInteger)_rows.count; r++) {
    NSRect rowRect = NSMakeRect(kPadH - 4, kPadV + r * kRowHeight,
                                self.bounds.size.width - (kPadH - 4) * 2,
                                kRowHeight);
    BOOL hl = (r == _highlightRow);
    if (hl) {
      [[NSColor controlAccentColor] setFill];
      [[NSBezierPath bezierPathWithRoundedRect:rowRect
                                       xRadius:5
                                       yRadius:5] fill];
    }
    NSArray<NSString*>* row = _rows[r];
    CGFloat x = kPadH;
    for (NSUInteger c = 0; c < row.count && c < _widths.size(); ++c) {
      NSString* hint = [NSString stringWithFormat:@"%lu", (unsigned long)((c + 1) % 10)];
      CGFloat textY = kPadV + r * kRowHeight +
                      (kRowHeight - kFontSize) / 2 - 2;  // 视觉垂直居中
      [hint drawAtPoint:NSMakePoint(x, textY + 3)
                 withAttributes:hl ? [self highlightHintAttrs]
                                   : [self hintAttrs]];
      NSRect box = NSMakeRect(x + kKeyHintWidth, textY, MAX(0, _widths[c] - kKeyHintWidth),
                              kRowHeight);
      [[self displayText:row[c]] drawWithRect:box
                   options:NSStringDrawingTruncatesLastVisibleLine | NSStringDrawingUsesLineFragmentOrigin
                attributes:hl ? self.highlightTextAttrs : self.textAttrs];
      x += _widths[c] + kColGap;
    }
  }
}

@end

@implementation SZBCandidatePanel {
  SZBCandidateView* _view;
}

- (instancetype)init {
  self = [super initWithContentRect:NSMakeRect(0, 0, 100, 40)
                          styleMask:NSWindowStyleMaskBorderless |
                                    NSWindowStyleMaskNonactivatingPanel
                            backing:NSBackingStoreBuffered
                              defer:NO];
  if (self) {
    self.level = NSStatusWindowLevel;
    self.opaque = NO;
    self.backgroundColor = [NSColor clearColor];
    self.hasShadow = YES;
    _view = [[SZBCandidateView alloc] initWithFrame:NSZeroRect];
    self.contentView = _view;
  }
  return self;
}

- (void)updateWithRows:(NSArray<NSArray<NSString*>*>*)rows
          highlightRow:(NSInteger)highlightRow {
  _view.rows = rows;
  _view.highlightRow = highlightRow;
  [_view setNeedsDisplay:YES];
}

- (void)showAtCaretRect:(NSRect)rect {
  // 夹到光标所在屏幕的可见区域
  NSScreen* screen = [NSScreen mainScreen];
  for (NSScreen* s in [NSScreen screens]) {
    if (NSPointInRect(rect.origin, s.frame)) {
      screen = s;
      break;
    }
  }
  NSRect vf = screen.visibleFrame;
  NSSize size = [_view sizeForWidth:NSWidth(vf) - 8];
  [self setContentSize:size];
  NSPoint origin;
  origin.x = MIN(MAX(rect.origin.x, vf.origin.x + 4),
                 vf.origin.x + vf.size.width - size.width - 4);
  CGFloat belowY = rect.origin.y - size.height - 2;
  if (belowY >= vf.origin.y + 4) {
    origin.y = belowY;  // 下方空间够：贴光标行下方
  } else {
    // 不够：翻转到行上方（面板底边贴行顶，不遮挡光标与文本）
    origin.y = rect.origin.y + rect.size.height + 2;
  }
  origin.y = MIN(MAX(origin.y, vf.origin.y + 4),
                 vf.origin.y + vf.size.height - size.height - 4);
  [self setFrameOrigin:origin];
  [self orderFront:nil];
}

- (void)hide {
  [self orderOut:nil];
}

@end
