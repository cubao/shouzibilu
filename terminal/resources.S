// Read-only assets for the standalone executable and Python extension.
// .incbin keeps the compiler from parsing the data as C++ literals.
#ifndef SZ_DICT
#define SZ_DICT "data/naive_pinyin.dict.txt"
#define SZ_GRAMMAR "data/wanxiang.gram.bin"
#define SZ_LAYOUTS "data/keyboard-layouts.json"
#endif

#ifdef __APPLE__
.section __TEXT,__const
#define SYMBOL(x) _##x
#else
.section .rodata
#define SYMBOL(x) x
#endif

.globl SYMBOL(sz_dictionary)
.globl SYMBOL(sz_dictionary_end)
.globl SYMBOL(sz_grammar)
.globl SYMBOL(sz_grammar_end)
.globl SYMBOL(sz_layouts)
.globl SYMBOL(sz_layouts_end)

// Python maps this same read-only region from the bundled executable. The
// marker and two native-endian lengths survive stripping and code signing.
.ascii "SZVIM:assets:v1\0"
.long SYMBOL(sz_dictionary_end) - SYMBOL(sz_dictionary)
.long SYMBOL(sz_grammar_end) - SYMBOL(sz_grammar)
SYMBOL(sz_dictionary):
.incbin SZ_DICT
SYMBOL(sz_dictionary_end):
SYMBOL(sz_grammar):
.incbin SZ_GRAMMAR
SYMBOL(sz_grammar_end):
SYMBOL(sz_layouts):
.incbin SZ_LAYOUTS
SYMBOL(sz_layouts_end):

#ifndef __APPLE__
.section .note.GNU-stack,"",@progbits
#endif
