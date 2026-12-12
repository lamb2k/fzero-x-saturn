/* HOST check of saturn/engine/cell4z_fast.c (the portable path, same tables and the same
 * decisions as the SH-2 row decoder): every cell of an RSZ1 pack is decoded with
 * fzx_cell4z_fast_decode and compared with the raw RSP1 1.1 roster and with the bit count the
 * pack records. Prints "cells N bad M"; exit status 1 if any cell differs.
 *
 *   cc -O2 -std=gnu11 -Isaturn/engine -I$SH2ZAM/saturn/include tools/cell4z_fast_host.c \
 *      saturn/engine/cell4z_fast.c $SH2ZAM/saturn/src/sh2zam_sprite_cache.c \
 *      $SH2ZAM/saturn/src/sh2zam_vlc2.c -o cell4z_fast_host
 *   ./cell4z_fast_host ROSTERZ.PAK ROSTER.PAK [FAST_TABLE_OUT]
 *
 * The inputs are ROM-derived and stay local; this file holds no game data. FAST_TABLE_OUT
 * receives the built tables (host pointers: for the SH-2 cycle model they are rewritten by the
 * driver). */
#include "cell4z_fast.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *slurp(const char *path, size_t *n) {
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); exit(2); }
    fseek(f, 0, SEEK_END);
    const long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)len + 1);
    if (!b || fread(b, 1, (size_t)len, f) != (size_t)len) { perror(path); exit(2); }
    fclose(f);
    *n = (size_t)len;
    return b;
}
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s ROSTERZ.PAK ROSTER.PAK [FAST_TABLE_OUT]\n", argv[0]); return 2; }
    size_t pn, rn;
    const uint8_t *pk = slurp(argv[1], &pn), *ro = slurp(argv[2], &rn);
    uint8_t len[SH2Z_CELL4Z_CONTEXTS][SH2Z_CELL4Z_SYMBOLS];
    memcpy(len, pk + 8, sizeof len);
    static uint8_t arena[16384];
    sh2z_cell4z_tables_t t;
    if (!sh2z_cell4z_build(arena, sizeof arena, &len[0][0], &t)) { fprintf(stderr, "table build refused\n"); return 1; }
    static uint8_t fast[FZX_C4ZF_BYTES], tmp[FZX_C4ZF_TMP];
    fzx_cell4z_fast_build(fast, tmp, &len[0][0], arena, &t);
    if (argc > 3) {
        FILE *f = fopen(argv[3], "wb");
        if (!f) { perror(argv[3]); return 2; }
        fwrite(fast, 1, sizeof fast, f);
        fclose(f);
    }
    const uint32_t sets = be16(pk + 6);
    uint64_t cells = 0, bad = 0;
    static uint16_t out[504 * 255 / 4];
    for (uint32_t s = 0; s < sets; ++s) {
        const uint8_t *e = pk + 8 + sizeof len + 32u * s;
        const uint8_t *hdr = pk + be32(e + 12);
        const uint32_t st = be32(e + 20), nc = (uint32_t)be16(hdr + 8) * be16(hdr + 10);
        const uint8_t *raw = 0;
        for (uint32_t i = 0; (i + 1) * 32u <= rn && be16(ro + 32u * i + 24) == 0x101; ++i)
            if (!memcmp(ro + 32u * i, e, 12)) { raw = ro + be32(ro + 32u * i + 12); break; }
        if (!raw) { fprintf(stderr, "set %u missing from the roster\n", s); return 1; }
        for (uint32_t c = 0; c < nc; ++c) {
            const uint8_t *cd = hdr + 168u + 16u * c;
            const uint32_t w = be16(cd), h = be16(cd + 2), off = be32(cd + 8);
            if (be16(pk + st + 8u * nc + 2u * c) & 0x8000u) continue; /* flip alias: no stream */
            const uint32_t so = st + 10u * nc + be32(pk + st + 8u * c), sb = be32(pk + st + 8u * c + 4);
            size_t bits = 0;
            memset(out, 0xEE, sizeof out);
            if (!fzx_cell4z_fast_decode(out, w, h, pk + so, pn - so, arena, &t, fast, &bits) || (bits + 15u) / 16u * 2u != sb) {
                ++bad;
                continue;
            }
            for (uint32_t i = 0; i < w * h / 4u; ++i)
                if (out[i] != be16(raw + off + 2u * i)) { ++bad; break; }
            ++cells;
        }
    }
    printf("cells %llu bad %llu\n", (unsigned long long)cells, (unsigned long long)bad);
    return bad != 0;
}
