#ifndef FZX_CELL4Z_FAST_H
#define FZX_CELL4Z_FAST_H
#include "sh2zam/sprite_cache_experimental.h"
#define FZX_C4ZF_BLK 196u
#define FZX_C4ZF_NT (16u * FZX_C4ZF_BLK)
#define FZX_C4ZF_K (FZX_C4ZF_NT + 64u)
#define FZX_C4ZF_BYTES (FZX_C4ZF_K + 256u)
#define FZX_C4ZF_TMP 1024u
bool fzx_cell4z_fast_build(uint8_t *fast, uint8_t *tmp, const uint8_t *len, const uint8_t *arena, const sh2z_cell4z_tables_t *t);
bool fzx_cell4z_fast_decode(volatile uint16_t *dst, uint32_t w, uint32_t h, const uint8_t *stream, size_t readable,
                 const uint8_t *arena, const sh2z_cell4z_tables_t *t, const uint8_t *fast, size_t *bits_used);
#endif
