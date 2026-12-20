// Read-only assets for the standalone executable and Python extension.
// .incbin keeps the compiler from parsing 30 MB of C++ literals.
#ifndef SZ_DICT
#define SZ_DICT "data/naive_pinyin.dict.txt"
#define SZ_BIGRAM "data/naive_pinyin.bigram.bin"
#define SZ_ZIRANMA "wasm/ziranma.json"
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
.globl SYMBOL(sz_ziranma)
.globl SYMBOL(sz_ziranma_end)

SYMBOL(sz_dictionary):
.incbin SZ_DICT
SYMBOL(sz_dictionary_end):
SYMBOL(sz_bigram):
.incbin SZ_BIGRAM
SYMBOL(sz_bigram_end):
SYMBOL(sz_ziranma):
.incbin SZ_ZIRANMA
SYMBOL(sz_ziranma_end):

#ifndef __APPLE__
.section .note.GNU-stack,"",@progbits
#endif
