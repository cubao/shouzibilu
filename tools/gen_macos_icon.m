// 生成 macOS 输入法的图标和菜单栏模板，见 make macos-icons。
// GPL-3.0.
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>

// 两个画布都以左下为原点。字体的行框包含基线与行距，不能当作「手」的轮廓。
static void DrawGlyph(CGContextRef ctx, CGFloat size, BOOL badge) {
  if (badge) {
    CGFloat r = size * 0.225;
    CGPathRef background = CGPathCreateWithRoundedRect(CGRectMake(0, 0, size, size), r, r, NULL);
    CGContextSetRGBFillColor(ctx, 0.04, 0.48, 0.95, 1);
    CGContextAddPath(ctx, background);
    CGContextFillPath(ctx);
    CGPathRelease(background);
  }
  CTFontRef font = CTFontCreateWithName(CFSTR("PingFangSC-Semibold"), size * 0.62, NULL);
  UniChar character = 0x624b;  // 手
  CGGlyph glyph;
  if (!CTFontGetGlyphsForCharacters(font, &character, &glyph, 1)) {
    NSLog(@"字体中找不到「手」。");
    exit(1);
  }
  CGPathRef path = CTFontCreatePathForGlyph(font, glyph, NULL);
  CGRect ink = CGPathGetPathBoundingBox(path);
  CGContextTranslateCTM(ctx, size / 2 - CGRectGetMidX(ink), size / 2 - CGRectGetMidY(ink));
  CGContextSetGrayFillColor(ctx, badge ? 1 : 0, 1);
  CGContextAddPath(ctx, path);
  CGContextFillPath(ctx);
  CGPathRelease(path);
  CFRelease(font);
}

static void WritePNG(NSInteger px, NSString* path) {
  // 显式指定像素，避免 lockFocus 在 Retina 屏上把每个尺寸都再翻倍。
  NSBitmapImageRep* rep = [[NSBitmapImageRep alloc]
      initWithBitmapDataPlanes:NULL pixelsWide:px pixelsHigh:px bitsPerSample:8
               samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
                    bytesPerRow:0 bitsPerPixel:0];
  NSGraphicsContext* gc = [NSGraphicsContext graphicsContextWithBitmapImageRep:rep];
  DrawGlyph(gc.CGContext, px, YES);
  NSData* png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
  if (![png writeToFile:path atomically:YES]) exit(1);
}

static void WriteMenuPDF(NSString* path) {
  const CGFloat size = 18;
  CGRect box = CGRectMake(0, 0, size, size);
  NSURL* url = [NSURL fileURLWithPath:path];
  CGContextRef pdf = CGPDFContextCreateWithURL((__bridge CFURLRef)url, &box, NULL);
  if (!pdf) exit(1);
  CGPDFContextBeginPage(pdf, NULL);
  DrawGlyph(pdf, size, NO);
  CGPDFContextEndPage(pdf);
  CGContextRelease(pdf);
}

int main(int argc, const char* argv[]) {
  @autoreleasepool {
    NSString* dir = argc > 1 ? @(argv[1]) : @"macos";
    NSString* iconset = [dir stringByAppendingPathComponent:@"icon.iconset"];
    if (![NSFileManager.defaultManager createDirectoryAtPath:iconset
                                withIntermediateDirectories:YES attributes:nil error:nil])
      return 1;
    for (NSNumber* edge in @[@16, @32, @128, @256, @512]) {
      for (NSInteger scale = 1; scale <= 2; ++scale) {
        NSString* name = [NSString stringWithFormat:@"icon_%@x%@%@.png", edge, edge,
                                                    scale == 1 ? @"" : @"@2x"];
        WritePNG(edge.integerValue * scale, [iconset stringByAppendingPathComponent:name]);
      }
    }
    WriteMenuPDF([dir stringByAppendingPathComponent:@"menuicon.pdf"]);
  }
  return 0;
}
