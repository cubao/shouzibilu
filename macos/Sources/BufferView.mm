// GPL-3.0. Render visible rows without a field editor or a second IMK session.
#import "BufferView.h"

#import <CoreText/CoreText.h>

#import "VimSession.h"

using namespace szvim;
using namespace szvim::mac;

namespace {
constexpr CGFloat kLineHeight = 26, kInset = 10;
constexpr size_t kMaxRows = 11;

NSDictionary* TextAttrs(NSFont* font, NSColor* color) {
  return @{
    NSFontAttributeName: font,
    NSForegroundColorAttributeName: color,
    NSLigatureAttributeName: @0
  };
}

// Keep the Vim grid, foreground contrast and tab stops intact. Show common
// rich-text boundaries without importing host fonts, sizes or active links.
void DrawStyles(NSMutableAttributedString* line, NSAttributedString* source, NSUInteger pos,
                View text, const std::vector<size_t>& offsets, NSFont* font) {
  size_t i = 0;
  while (i < text.size() && pos < source.length) {
    NSRange run;
    auto attrs = [source attributesAtIndex:pos effectiveRange:&run];
    size_t start = i;
    while (i < text.size() && pos < NSMaxRange(run)) pos += 1 + (text[i++] > 0xffff);
    NSRange r = NSMakeRange(offsets[start], offsets[i] - offsets[start]);
    auto traits = [(NSFont*)attrs[NSFontAttributeName] fontDescriptor].symbolicTraits;
    if (traits & NSFontDescriptorTraitBold)
      [line addAttribute:NSFontAttributeName
                   value:[NSFont monospacedSystemFontOfSize:font.pointSize weight:NSFontWeightBold]
                   range:r];
    if ((traits & NSFontDescriptorTraitItalic) || [attrs[NSObliquenessAttributeName] doubleValue])
      [line addAttribute:NSObliquenessAttributeName value:@0.18 range:r];
    if (attrs[NSLinkAttributeName])
      [line addAttribute:NSForegroundColorAttributeName value:NSColor.linkColor range:r];
    if (attrs[NSLinkAttributeName] || [attrs[NSUnderlineStyleAttributeName] integerValue])
      [line addAttribute:NSUnderlineStyleAttributeName value:@(NSUnderlineStyleSingle) range:r];
    if ([attrs[NSStrikethroughStyleAttributeName] integerValue])
      [line addAttribute:NSStrikethroughStyleAttributeName value:@(NSUnderlineStyleSingle) range:r];
  }
}
}  // namespace

@implementation SZBBufferView {
  __weak SZBVimSession* _session;
  std::vector<size_t> _lines, _lineUnits;
  size_t _row, _column, _top, _rows;
  CGFloat _left;
}

- (BOOL)isFlipped {
  return YES;
}

- (CGFloat)update:(SZBVimSession*)session {
  _session = session;
  const Editor& editor = session.editor;
  auto& text = editor.text();
  _lines = {0};
  _lineUnits = {0};
  size_t units = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    units += 1 + (text[i] > 0xffff);
    if (text[i] == '\n') {
      _lines.push_back(i + 1);
      _lineUnits.push_back(units);
    }
  }
  size_t pos = editor.cursor();
  _row = std::upper_bound(_lines.begin(), _lines.end(), pos) - _lines.begin() - 1;
  _column = Cells(View(text).substr(_lines[_row], pos - _lines[_row]));
  _rows = std::clamp(_lines.size(), size_t{2}, kMaxRows);
  if (_row < _top) _top = _row;
  if (_row >= _top + _rows) _top = _row - _rows + 1;
  _top = std::min(_top, _lines.size() - std::min(_rows, _lines.size()));
  self.needsDisplay = YES;
  return kLineHeight * _rows + kInset * 2;
}

- (NSString*)position {
  return [NSString stringWithFormat:@"%zu:%zu", _row + 1, _column + 1];
}

- (void)scrollWheel:(NSEvent*)event {
  if (event.scrollingDeltaY == 0 || _lines.size() <= _rows) return;
  if (event.scrollingDeltaY > 0) _top -= std::min(size_t{1}, _top);
  else _top = std::min(_top + 1, _lines.size() - _rows);
  self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirty {
  [NSColor.textBackgroundColor setFill];
  NSRectFill(self.bounds);
  SZBVimSession* session = _session;
  if (!session || _lines.empty()) return;
  const Editor& editor = session.editor;
  View text = editor.text();
  NSFont* font = [NSFont monospacedSystemFontOfSize:16 weight:NSFontWeightRegular];
  NSFont* small = [NSFont monospacedDigitSystemFontOfSize:12 weight:NSFontWeightRegular];
  NSColor* accent = NSColor.controlAccentColor;
  NSAttributedString* styled = session.styledText;
  CGFloat gutter = editor.options().line_numbers ? 58 : 16;
  auto selected = editor.SelectionRanges();
  std::vector<Range> matches;
  auto pattern = editor.Highlight();
  if (!pattern.empty()) {
    for (size_t p = text.find(pattern); p != View::npos; p = text.find(pattern, p + pattern.size()))
      matches.push_back({p, p + pattern.size()});
  }

  // Calculate the horizontal scroll from the cursor row before drawing the others.
  auto drawRow = [&](size_t row) {
    CGFloat y = kInset + (row - _top) * kLineHeight;
    bool current = row == _row;
    if (current) {
      [[accent colorWithAlphaComponent:0.07] setFill];
      NSRectFillUsingOperation(NSMakeRect(0, y, NSWidth(self.bounds), kLineHeight),
                               NSCompositingOperationSourceOver);
    }
    if (editor.options().line_numbers) {
      NSString* number = [NSString stringWithFormat:@"%zu", row + 1];
      NSDictionary* attrs = TextAttrs(small, current ? accent : NSColor.tertiaryLabelColor);
      [number drawAtPoint:NSMakePoint(gutter - 16 - [number sizeWithAttributes:attrs].width, y + 5)
           withAttributes:attrs];
    }

    const size_t start = _lines[row];
    const size_t end = row + 1 == _lines.size() ? text.size() : _lines[row + 1] - 1;
    // Expand tabs with the same display-column model as block operations.
    Text line;
    std::vector<size_t> offsets;
    size_t col = 0, units = 0;
    for (size_t i = start; i < end; ++i) {
      offsets.push_back(units);
      auto width = Width(text[i], col);
      if (text[i] == '\t') {
        line.append(width, ' ');
        units += width;
      } else {
        line += text[i];
        units += 1 + (text[i] > 0xffff);
      }
      col += width;
    }
    offsets.push_back(units);
    offsets.push_back(units + 1);
    line += ' ';  // a visible cursor on an empty line or just after the last glyph
    auto rendered =
        [[NSMutableAttributedString alloc] initWithString:String(line)
                                               attributes:TextAttrs(font, NSColor.labelColor)];
    if (styled)
      DrawStyles(rendered, styled, _lineUnits[row], text.substr(start, end - start), offsets, font);
    auto paint = [&](const std::vector<Range>& ranges, NSColor* color) {
      auto i = std::lower_bound(ranges.begin(), ranges.end(), start,
                                [](Range r, size_t p) { return r.end <= p; });
      for (; i != ranges.end() && i->start <= end; ++i) {
        auto a = offsets[std::max(start, i->start) - start];
        auto b = offsets[std::min(end + 1, i->end) - start];
        [rendered addAttribute:NSBackgroundColorAttributeName
                         value:color
                         range:NSMakeRange(a, b - a)];
      }
    };
    paint(matches, [NSColor.systemYellowColor colorWithAlphaComponent:0.45]);
    paint(selected, [accent colorWithAlphaComponent:0.24]);

    CGFloat caret = 0;
    bool bar = current && editor.mode() == Mode::Insert;
    if (current) {
      auto p = editor.cursor() - start;
      auto ct = CTLineCreateWithAttributedString((__bridge CFAttributedStringRef)rendered);
      caret = CTLineGetOffsetForStringIndex(ct, offsets[p], nullptr);
      CFRelease(ct);
      CGFloat width = NSWidth(self.bounds) - gutter - 20;
      _left =
          std::clamp(_left, std::max(CGFloat{0}, caret - width + 22), std::max(CGFloat{0}, caret));
      if (!bar) {
        NSRange range = NSMakeRange(offsets[p], offsets[p + 1] - offsets[p]);
        [rendered addAttribute:NSBackgroundColorAttributeName value:accent range:range];
        [rendered addAttribute:NSForegroundColorAttributeName value:NSColor.whiteColor range:range];
      }
    }

    [NSGraphicsContext saveGraphicsState];
    NSRectClip(NSMakeRect(gutter - 1, y, NSWidth(self.bounds) - gutter - 8, kLineHeight));
    [rendered drawAtPoint:NSMakePoint(gutter - _left, y + 2)];
    if (bar) {
      [accent setFill];
      NSRectFill(NSMakeRect(gutter + caret - _left, y + 2, 2, kLineHeight - 4));
    }
    [NSGraphicsContext restoreGraphicsState];
  };
  size_t limit = std::min(_lines.size(), _top + _rows);
  if (_top <= _row && _row < limit) drawRow(_row);
  for (size_t row = _top; row < limit; ++row)
    if (row != _row) drawRow(row);
  if (_lines.size() > _rows) {
    CGFloat h = NSHeight(self.bounds) / _lines.size();
    [[NSColor.tertiaryLabelColor colorWithAlphaComponent:0.35] setFill];
    NSRectFillUsingOperation(NSMakeRect(NSWidth(self.bounds) - 5, _top * h, 3, MAX(4, h * _rows)),
                             NSCompositingOperationSourceOver);
  }
}
@end
