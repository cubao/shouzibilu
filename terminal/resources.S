// Read-only assets for the standalone executable and Python extension.
// .incbin keeps the compiler from parsing 30 MB of C++ literals.
#ifndef SZ_DICT
#define SZ_DICT "data/naive_pinyin.dict.txt"
#define SZ_BIGRAM "data/naive_pinyin.bigram.bin"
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
.globl SYMBOL(sz_bigram)
.globl SYMBOL(sz_bigram_end)
.globl SYMBOL(sz_layouts)
.globl SYMBOL(sz_layouts_end)

// Python maps this same read-only region from the bundled executable. The
// marker and two native-endian lengths survive stripping and code signing.
.ascii "SZVIM:assets:v1\0"
.long SYMBOL(sz_dictionary_end) - SYMBOL(sz_dictionary)
.long SYMBOL(sz_bigram_end) - SYMBOL(sz_bigram)
SYMBOL(sz_dictionary):
.incbin SZ_DICT
SYMBOL(sz_dictionary_end):
SYMBOL(sz_bigram):
.incbin SZ_BIGRAM
SYMBOL(sz_bigram_end):
SYMBOL(sz_layouts):
.incbin SZ_LAYOUTS
SYMBOL(sz_layouts_end):

#ifndef __APPLE__
.section .note.GNU-stack,"",@progbits
#endif
