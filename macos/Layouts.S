// GPL-3.0. Provide the same table to terminal/layout.cc without embedding a
// second copy of the dictionary and language model in the input method.
.section __TEXT,__const
.globl _sz_layouts
.globl _sz_layouts_end
_sz_layouts:
.incbin "data/keyboard-layouts.json"
_sz_layouts_end:
