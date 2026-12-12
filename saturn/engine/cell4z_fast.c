/* Fast cell4z decoder (SH2ZAM sprite-cache-1 stream format, unchanged). A pair table turns
 * the next six stream bits of each context into up to two pixels at once, so most symbol
 * pairs cost one table step instead of two vlc-2 decodes. Everything else (zero runs, codes
 * longer than six bits, the last pixel of a row) takes the original vlc-2 symbol path. The
 * output is byte-identical to sh2z_cell4z_decode.
 *
 * Candidate for SH2ZAM (a later sprite-cache contract tag): kept in the engine tree for now.
 *
 * Tables (FZX_FZX_C4ZF_BYTES, 4-byte aligned), built once from the code lengths: 16 blocks of
 * FZX_FZX_C4ZF_BLK bytes, one per context (the previous pixel). A block holds three 64-byte
 * fields indexed by the next six stream bits, then the context's vlc-2 table pointer:
 *   A[i] the two pixels (first in the high nibble), or the one pixel of a single
 *   F[i] 4 * the context after this step
 *   N[i] 4 * bits consumed; 64 + 4 * bits for a single pixel; 64 when the slow path is needed
 * and after the blocks the 16 block pointers. */
#include "cell4z_fast.h"

/* First-level tables of the 16 contexts at window 6: tmp[ctx * 64 + idx] = sym << 3 | len, or 0. */
static void first_level(uint8_t *tmp, const uint8_t *len) {
    for (uint32_t k = 0; k < 16; ++k) {
        const uint8_t *l = len + 30u * k;
        uint32_t first[17], cnt[17];
        for (uint32_t i = 0; i < 17; ++i) cnt[i] = 0;
        for (uint32_t s = 0; s < 30; ++s) ++cnt[l[s]];
        cnt[0] = 0;
        first[0] = 0;
        for (uint32_t i = 1; i <= 16; ++i) first[i] = (first[i - 1] + cnt[i - 1]) << 1;
        uint8_t *row = tmp + 64u * k;
        for (uint32_t i = 0; i < 64; ++i) row[i] = 0;
        for (uint32_t s = 0; s < 30; ++s) {
            const uint32_t n = l[s];
            if (!n) continue;
            const uint32_t code = first[n]++;
            if (n > 6u) continue;
            uint32_t rev = 0;
            for (uint32_t b = 0; b < n; ++b) rev |= ((code >> b) & 1u) << (n - 1u - b);
            for (uint32_t i = rev; i < 64u; i += 1u << n) row[i] = (uint8_t)(s << 3 | n);
        }
    }
}

bool fzx_cell4z_fast_build(uint8_t *fast, uint8_t *tmp, const uint8_t *len, const uint8_t *arena, const sh2z_cell4z_tables_t *t) {
#if !defined(__sh__)
    (void)arena; /* the portable path keeps offsets, not pointers */
#endif
    first_level(tmp, len);
    /* The fast loop's constants: the vlc-2 block with words 16..31 (escapes there) made shifts for the
     * table's single-pixel (N = 64 + 4 * len) and run (N = 96 + 4 * len) entries; stored big-endian. */
    for (uint32_t i = 0; i < 64; ++i) {
        uint32_t v = sh2z_vlc2_consts[i];
        if (i >= 16 && i < 32) v = 1u;
        if (i >= 17 && i <= 22) v = UINT32_C(0x80000000) >> (i - 17);
        if (i >= 25 && i <= 30) v = UINT32_C(0x80000000) >> (i - 25);
        uint8_t *q = fast + FZX_C4ZF_K + 4u * i;
        q[0] = (uint8_t)(v >> 24); q[1] = (uint8_t)(v >> 16); q[2] = (uint8_t)(v >> 8); q[3] = (uint8_t)v;
    }
    for (uint32_t k = 0; k < 16; ++k) {
        uint8_t *blk = fast + k * FZX_C4ZF_BLK;
#if defined(__sh__)
        ((const uint8_t **)(void *)(fast + FZX_C4ZF_NT))[k] = blk;
        *(const uint8_t **)(void *)(blk + 192) = arena + t->offset[k];
#else
        ((uint32_t *)(void *)(fast + FZX_C4ZF_NT))[k] = k * FZX_C4ZF_BLK;
        *(uint32_t *)(void *)(blk + 192) = t->offset[k];
#endif
        for (uint32_t i = 0; i < 64; ++i) {
            blk[i] = 0; blk[64 + i] = 0; blk[128 + i] = 64;
            const uint32_t e1 = tmp[64u * k + i];
            if (!e1) continue;
            const uint32_t s1 = e1 >> 3, l1 = e1 & 7u;
            if (s1 >= 16u) {
                /* a run symbol with a short code (N = 96 + 4 * len, F = the run length) */
                if (s1 < 30u) { blk[64 + i] = sh2z_cell4z_runs[s1 - 16u]; blk[128 + i] = (uint8_t)(96 + 4 * l1); }
                continue;
            }
            /* a pixel whose successor is not a pixel in the window: a single (N = 64 + 4 * len) */
            blk[i] = (uint8_t)s1; blk[64 + i] = (uint8_t)(4 * s1); blk[128 + i] = (uint8_t)(64 + 4 * l1);
            const uint32_t e2 = tmp[64u * s1 + (i >> l1)];
            if (!e2) continue;
            const uint32_t s2 = e2 >> 3, l2 = e2 & 7u;
            if (s2 >= 16u || l1 + l2 > 6u) continue;
            blk[i] = (uint8_t)(s1 << 4 | s2);
            blk[64 + i] = (uint8_t)(4 * s2);
            blk[128 + i] = (uint8_t)(4 * (l1 + l2));
        }
    }
    return true;
}

#if defined(__sh__)
typedef struct { uint32_t bits, cnt; const uint8_t *p; volatile uint16_t *dst; uint32_t w; const uint32_t *k; const uint8_t *nt; const uint8_t *runs; const uint32_t *k0; const uint8_t *stream; uint32_t row_bits, readable, h, bias; } fzx_c4zf_state_t;
extern int fzx_cell4z_fast_row(fzx_c4zf_state_t *s);
/* SH-2 row decoder, hand-written (src/row3.s). r4 = state block S:
 *  +0 bits +4 cnt +8 p +12 dst +16 width +20 fast constants +24 next-block table +28 run lengths +32 vlc-2 constants
 * Decodes one row of S->width pixels; returns 1 (state written back) or 0 (bad stream).
 * r1 acc (marker), r2 dst, r3 sym/X, r4 bits, r5 cnt, r6 p, r7 pixels left - 1, r8 block, r9 K, r10 NT,
 * r11 0xFFFF, r13 F/scratch, r14 Y/scratch. */
__asm__(
".pushsection .text.fzx_cell4z_fast_row,\"ax\"\n"
".align 2\n"
".global _fzx_cell4z_fast_row\n"
"_fzx_cell4z_fast_row:\n"
"    mov.l   r8,@-r15\n"
"    mov.l   r9,@-r15\n"
"    mov.l   r10,@-r15\n"
"    mov.l   r11,@-r15\n"
"    mov.l   r12,@-r15\n"
"    mov.l   r13,@-r15\n"
"    mov.l   r14,@-r15\n"
"    mov.l   r4,@-r15\n"
"    mov.l   @(4,r4),r5\n"
"    mov.l   @(8,r4),r6\n"
"    mov.l   @(12,r4),r2\n"
"    mov.l   @(20,r4),r9\n"
"    mov.l   @(24,r4),r10\n"
"    mov.l   @r4,r4\n"
"    mov     #-1,r11\n"
"    extu.w  r11,r11\n"
"fzr_row:\n"
"    mov.l   @r15,r3\n"
"    mov     r6,r0\n"
"    mov.l   @(36,r3),r14\n"
"    sub     r14,r0\n"
"    shll2   r0\n"
"    shll    r0\n"
"    mov     r5,r14\n"
"    mov.l   @(52,r3),r13\n"
"    sub     r13,r14\n"
"    shlr2   r14\n"
"    sub     r14,r0\n"
"    mov.l   @(40,r3),r14\n"
"    add     r14,r0\n"
"    add     #31,r0\n"
"    shlr2   r0\n"
"    shlr2   r0\n"
"    shll    r0\n"
"    mov.l   @(44,r3),r14\n"
"    cmp/hi  r14,r0\n"
"    bt      fzr_err\n"
"    mov.l   @(16,r3),r7\n"
"    add     #-1,r7\n"
"    mov     #1,r1\n"
"    mov.l   @r10,r8\n"
"fzr_top:\n"
"    cmp/pl  r7\n"
"    bf      fzr_slow\n"
"    mov     r4,r0\n"
"fzr_f1:\n"
"    and     #63,r0\n"
"    mov.b   @(r0,r8),r3\n"
"    add     #64,r0\n"
"    mov.b   @(r0,r8),r13\n"
"    add     #64,r0\n"
"    mov.b   @(r0,r8),r0\n"
"    shll8   r1\n"
"    mov.l   @(r0,r9),r14\n"
"    extu.b  r3,r3\n"
"    dmulu.l r14,r4\n"
"    or      r3,r1\n"
"    sts     mach,r4\n"
"    subv    r0,r5\n"
"    bf      fzr_f3\n"
"    tst     #64,r0\n"
"    bf      fzr_miss\n"
"    extu.b  r5,r0\n"
"    mov.l   @(r0,r9),r14\n"
"    mov.w   @r6+,r0\n"
"    swap.b  r0,r0\n"
"    mulu.w  r14,r0\n"
"    add     #64,r5\n"
"    sts     macl,r0\n"
"    or      r0,r4\n"
"fzr_f3:\n"
"    mov     r13,r0\n"
"    mov.l   @(r0,r10),r8\n"
"    cmp/hi  r11,r1\n"
"    bt/s    fzr_fl\n"
"    mov     r1,r0\n"
"fzr_f5:\n"
"    add     #-2,r7\n"
"    cmp/pl  r7\n"
"    bt/s    fzr_f1\n"
"    mov     r4,r0\n"
"    cmp/pz  r7\n"
"    bt      fzr_slow\n"
"    bra     fzr_done\n"
"    nop\n"
"fzr_fl:\n"
"    shlr16  r0\n"
"    tst     #240,r0\n"
"    bt      fzr_fl4\n"
"    mov     r1,r0\n"
"    shlr2   r0\n"
"    shlr2   r0\n"
"    mov.w   r0,@r2\n"
"    add     #2,r2\n"
"    mov     r1,r0\n"
"    and     #15,r0\n"
"    or      #16,r0\n"
"    bra     fzr_f5\n"
"    mov     r0,r1\n"
"fzr_fl4:\n"
"    mov.w   r1,@r2\n"
"    add     #2,r2\n"
"    bra     fzr_f5\n"
"    mov     #1,r1\n"
"fzr_miss:\n"
"    shlr8   r1\n"
"    cmp/eq  #64,r0\n"
"    bt      fzr_gen\n"
"    mov     #92,r14\n"
"    cmp/hi  r14,r0\n"
"    bt      fzr_rk\n"
"    add     #64,r5\n"
"    cmp/pz  r5\n"
"    bf      fzr_sa\n"
"    extu.b  r5,r0\n"
"    mov.l   @(r0,r9),r14\n"
"    mov.w   @r6+,r0\n"
"    swap.b  r0,r0\n"
"    mulu.w  r14,r0\n"
"    add     #64,r5\n"
"    sts     macl,r0\n"
"    or      r0,r4\n"
"fzr_sa:\n"
"    shll2   r1\n"
"    shll2   r1\n"
"    or      r3,r1\n"
"    mov     r13,r0\n"
"    mov.l   @(r0,r10),r8\n"
"    add     #-1,r7\n"
"    cmp/hi  r11,r1\n"
"    bf      fzr_sb\n"
"    mov.w   r1,@r2\n"
"    add     #2,r2\n"
"    mov     #1,r1\n"
"fzr_sb:\n"
"    cmp/pl  r7\n"
"    bt/s    fzr_f1\n"
"    mov     r4,r0\n"
"    bra     fzr_chk\n"
"    nop\n"
"fzr_rk:\n"
"    add     #96,r5\n"
"    cmp/pz  r5\n"
"    bf      fzr_rk2\n"
"    extu.b  r5,r0\n"
"    mov.l   @(r0,r9),r14\n"
"    mov.w   @r6+,r0\n"
"    swap.b  r0,r0\n"
"    mulu.w  r14,r0\n"
"    add     #64,r5\n"
"    sts     macl,r0\n"
"    or      r0,r4\n"
"fzr_rk2:\n"
"    mov     r7,r0\n"
"    add     #1,r0\n"
"    cmp/hi  r0,r13\n"
"    bt      fzr_err\n"
"    sub     r13,r7\n"
"    mov.l   @r10,r8\n"
"    bra     fzr_r1\n"
"    nop\n"
"fzr_gen:\n"
"    sts     macl,r4\n"
"    add     r0,r5\n"
"fzr_slow:\n"
"    mov.l   @r15,r14\n"
"    mov.l   @(32,r14),r9\n"
"    mov     #96,r0\n"
"    add     r0,r0\n"
"    mov.l   @(r0,r8),r13\n"
"    mov     r4,r0\n"
"    and     #63,r0\n"
"    mov.b   @(r0,r13),r3\n"
"    or      #64,r0\n"
"    mov.b   @(r0,r13),r0\n"
"fzr_s1:\n"
"    mov.l   @(r0,r9),r14\n"
"    dmulu.l r14,r4\n"
"    sts     mach,r4\n"
"    subv    r0,r5\n"
"    bf/s    fzr_s3\n"
"    extu.b  r3,r3\n"
"    tst     #64,r0\n"
"    bf      fzr_s2\n"
"    extu.b  r5,r0\n"
"    mov.l   @(r0,r9),r14\n"
"    mov.w   @r6+,r0\n"
"    swap.b  r0,r0\n"
"    mulu.w  r14,r0\n"
"    add     #64,r5\n"
"    sts     macl,r0\n"
"    bra     fzr_s3\n"
"    or      r0,r4\n"
"fzr_s2:\n"
"    sts     macl,r4\n"
"    add     r0,r5\n"
"    add     #64,r0\n"
"    mov.l   @(r0,r9),r14\n"
"    mov.l   @(24,r9),r0\n"
"    dmulu.l r0,r4\n"
"    mov     r3,r0\n"
"    shll2   r0\n"
"    sts     mach,r3\n"
"    and     r14,r3\n"
"    add     r3,r0\n"
"    add     r3,r0\n"
"    mov.b   @(r0,r13),r3\n"
"    add     #1,r0\n"
"    bra     fzr_s1\n"
"    mov.b   @(r0,r13),r0\n"
"fzr_s3:\n"
"    mov.l   @r15,r14\n"
"    mov.l   @(20,r14),r9\n"
"    mov     #15,r0\n"
"    cmp/hi  r0,r3\n"
"    bt      fzr_run\n"
"    shll2   r1\n"
"    shll2   r1\n"
"    or      r3,r1\n"
"    mov     r3,r0\n"
"    shll2   r0\n"
"    mov.l   @(r0,r10),r8\n"
"    add     #-1,r7\n"
"    cmp/hi  r11,r1\n"
"    bf      fzr_chk\n"
"    mov.w   r1,@r2\n"
"    add     #2,r2\n"
"    mov     #1,r1\n"
"fzr_chk:\n"
"    cmp/pz  r7\n"
"    bt      fzr_top\n"
"    bra     fzr_done\n"
"    nop\n"
"fzr_run:\n"
"    mov     #29,r0\n"
"    cmp/hi  r0,r3\n"
"    bt      fzr_err\n"
"    mov.l   @r15,r13\n"
"    mov.l   @(28,r13),r13\n"
"    add     r3,r13\n"
"    add     #-16,r13\n"
"    mov.b   @r13,r13\n"
"    extu.b  r13,r13\n"
"    mov     r7,r0\n"
"    add     #1,r0\n"
"    cmp/hi  r0,r13\n"
"    bt      fzr_err\n"
"    sub     r13,r7\n"
"    mov.l   @r10,r8\n"
"fzr_r1:\n"
"    mov     r1,r0\n"
"    cmp/eq  #1,r0\n"
"    bt      fzr_z\n"
"    shlr8   r0\n"
"    tst     r0,r0\n"
"    bt      fzr_n3\n"
"    cmp/eq  #1,r0\n"
"    bt      fzr_n2\n"
"    bra     fzr_nn\n"
"    mov     #1,r14\n"
"fzr_n3:\n"
"    bra     fzr_nn\n"
"    mov     #3,r14\n"
"fzr_n2:\n"
"    mov     #2,r14\n"
"fzr_nn:\n"
"    cmp/hs  r14,r13\n"
"    bf      fzr_short\n"
"    sub     r14,r13\n"
"fzr_sh:\n"
"    shll2   r1\n"
"    shll2   r1\n"
"    dt      r14\n"
"    bf      fzr_sh\n"
"    mov.w   r1,@r2\n"
"    add     #2,r2\n"
"    mov     #1,r1\n"
"fzr_z:\n"
"    mov     #7,r14\n"
"    cmp/hi  r14,r13\n"
"    bf      fzr_z2\n"
"    mov     r2,r0\n"
"    tst     #2,r0\n"
"    bt      fzr_z1\n"
"    mov     #0,r0\n"
"    mov.w   r0,@r2\n"
"    add     #2,r2\n"
"    add     #-4,r13\n"
"fzr_z1:\n"
"    cmp/hi  r14,r13\n"
"    bf      fzr_z2\n"
"    mov     #0,r0\n"
"    mov.l   r0,@r2\n"
"    add     #4,r2\n"
"    bra     fzr_z1\n"
"    add     #-8,r13\n"
"fzr_z2:\n"
"    mov     #3,r14\n"
"    cmp/hi  r14,r13\n"
"    bf      fzr_z3\n"
"    mov     #0,r0\n"
"    mov.w   r0,@r2\n"
"    add     #2,r2\n"
"    add     #-4,r13\n"
"fzr_z3:\n"
"    tst     r13,r13\n"
"    bt      fzr_chk\n"
"fzr_z4:\n"
"    shll2   r1\n"
"    shll2   r1\n"
"    dt      r13\n"
"    bf      fzr_z4\n"
"    bra     fzr_chk\n"
"    nop\n"
"fzr_short:\n"
"    shll2   r1\n"
"    shll2   r1\n"
"    dt      r13\n"
"    bf      fzr_short\n"
"    bra     fzr_chk\n"
"    nop\n"
"fzr_done:\n"
"    mov.l   @r15,r3\n"
"    mov.l   @(48,r3),r0\n"
"    add     #-1,r0\n"
"    mov.l   r0,@(48,r3)\n"
"    tst     r0,r0\n"
"    bf      fzr_row\n"
"    mov.l   r4,@r3\n"
"    mov.l   r5,@(4,r3)\n"
"    mov.l   r6,@(8,r3)\n"
"    mov.l   r2,@(12,r3)\n"
"    bra     fzr_ret\n"
"    mov     #1,r0\n"
"fzr_err:\n"
"    mov     #0,r0\n"
"fzr_ret:\n"
"    add     #4,r15\n"
"    mov.l   @r15+,r14\n"
"    mov.l   @r15+,r13\n"
"    mov.l   @r15+,r12\n"
"    mov.l   @r15+,r11\n"
"    mov.l   @r15+,r10\n"
"    mov.l   @r15+,r9\n"
"    rts\n"
"    mov.l   @r15+,r8\n"
".popsection\n"
".popsection\n"
);

bool fzx_cell4z_fast_decode(volatile uint16_t *dst, uint32_t w, uint32_t h, const uint8_t *stream, size_t readable,
                 const uint8_t *arena, const sh2z_cell4z_tables_t *t, const uint8_t *fast, size_t *bits_used) {
    (void)arena;
    if (w == 0u || (w & 7u) || w > SH2Z_CELL4Z_WMAX || h == 0u || h > SH2Z_CELL4Z_HMAX) return false;
    if (t->lmax == 0u || t->lmax > SH2Z_VLC2_LMAX || readable < 2u) return false;
    const size_t row_bits = (size_t)w * t->lmax;
    sh2z_vlc2_reader_t r;
    sh2z_vlc2_begin(&r, stream, 0u);
    fzx_c4zf_state_t st = { r.bits, r.cnt, r.p, dst, w, (const uint32_t *)(const void *)(fast + FZX_C4ZF_K), fast + FZX_C4ZF_NT, sh2z_cell4z_runs, sh2z_vlc2_consts,
                        stream, (uint32_t)row_bits, (uint32_t)readable, h, UINT32_C(0x7FFFFFC0) };
    if (!fzx_cell4z_fast_row(&st)) return false;
    r.bits = st.bits; r.cnt = st.cnt; r.p = st.p;
    if (bits_used) *bits_used = sh2z_vlc2_bitpos(&r, stream);
    return true;
}
#else

bool fzx_cell4z_fast_decode(volatile uint16_t *dst, uint32_t w, uint32_t h, const uint8_t *stream, size_t readable,
                 const uint8_t *arena, const sh2z_cell4z_tables_t *t, const uint8_t *fast, size_t *bits_used) {
    if (w == 0u || (w & 7u) || w > SH2Z_CELL4Z_WMAX || h == 0u || h > SH2Z_CELL4Z_HMAX) return false;
    if (t->lmax == 0u || t->lmax > SH2Z_VLC2_LMAX || readable < 2u) return false;
    const size_t row_bits = (size_t)w * t->lmax;
#if 0
    const uint8_t *const *nt = (const uint8_t *const *)(const void *)(fast + FZX_C4ZF_NT);
#define NTP(i) (nt[i])
#define SLOW(tb) (*(const uint8_t *const *)(const void *)((tb) + 192))
#else
    const uint32_t *nt = (const uint32_t *)(const void *)(fast + FZX_C4ZF_NT);
#define NTP(i) (fast + nt[i])
#define SLOW(tb) (arena + *(const uint32_t *)(const void *)((tb) + 192))
#endif
    sh2z_vlc2_reader_t r;
    sh2z_vlc2_begin(&r, stream, 0u);
    uint32_t bits = r.bits, cnt = r.cnt;
    const uint8_t *p = r.p;
    for (uint32_t y = 0u; y < h; ++y) {
        r.bits = bits; r.cnt = cnt; r.p = p;
        if (sh2z_vlc2_reach(0u, sh2z_vlc2_bitpos(&r, stream) + row_bits) > readable) return false;
        uint32_t left_px = w, acc = 1u;
        const uint8_t *tb = NTP(0);
        do {
            if (left_px >= 2u) {
                uint32_t lp = left_px >> 1;
                const uint32_t lp0 = lp;
#if 0
                uint32_t x, f, yv;
                __asm__ volatile(
                    "1:\n\t"
                    "mov     %[b],r0\n\t"
                    "and     #63,r0\n\t"
                    "mov.b   @(r0,%[tb]),%[x]\n\t"
                    "add     #64,r0\n\t"
                    "mov.b   @(r0,%[tb]),%[f]\n\t"
                    "add     #64,r0\n\t"
                    "mov.b   @(r0,%[tb]),r0\n\t"
                    "mov.l   @(r0,%[k]),%[y]\n\t"
                    "dmulu.l %[y],%[b]\n\t"
                    "shll8   %[a]\n\t"
                    "sts     mach,%[b]\n\t"
                    "subv    r0,%[c]\n\t"
                    "bf/s    3f\n\t"
                    "extu.b  %[x],%[x]\n\t"
                    "tst     #64,r0\n\t"
                    "bf      9f\n\t"
                    "extu.b  %[c],r0\n\t"
                    "mov.l   @(r0,%[k]),%[y]\n\t"
                    "mov.w   @%[p]+,r0\n\t"
                    "swap.b  r0,r0\n\t"
                    "mulu.w  %[y],r0\n\t"
                    "add     #64,%[c]\n\t"
                    "sts     macl,r0\n\t"
                    "or      r0,%[b]\n"
                    "3:\n\t"
                    "or      %[x],%[a]\n\t"
                    "mov     %[f],r0\n\t"
                    "mov.l   @(r0,%[nt]),%[tb]\n\t"
                    "cmp/hi  %[m],%[a]\n\t"
                    "bt      4f\n"
                    "5:\n\t"
                    "dt      %[lp]\n\t"
                    "bf      1b\n\t"
                    "bra     8f\n\t"
                    "nop\n"
                    "4:\n\t"
                    "mov     %[a],r0\n\t"
                    "shlr16  r0\n\t"
                    "tst     #240,r0\n\t"
                    "bt      6f\n\t"
                    "mov     %[a],r0\n\t"
                    "shlr2   r0\n\t"
                    "shlr2   r0\n\t"
                    "mov.w   r0,@%[d]\n\t"
                    "add     #2,%[d]\n\t"
                    "mov     %[a],r0\n\t"
                    "and     #15,r0\n\t"
                    "or      #16,r0\n\t"
                    "bra     5b\n\t"
                    "mov     r0,%[a]\n"
                    "6:\n\t"
                    "mov.w   %[a],@%[d]\n\t"
                    "add     #2,%[d]\n\t"
                    "bra     5b\n\t"
                    "mov     #1,%[a]\n"
                    "9:\n\t"
                    "sts     macl,%[b]\n\t"
                    "add     r0,%[c]\n\t"
                    "shlr8   %[a]\n"
                    "8:"
                    : [b] "+r"(bits), [c] "+r"(cnt), [p] "+r"(p), [a] "+r"(acc), [d] "+r"(dst), [lp] "+r"(lp),
                      [tb] "+r"(tb), [x] "=&r"(x), [f] "=&r"(f), [y] "=&r"(yv)
                    : [k] "r"(sh2z_vlc2_consts), [nt] "r"(nt), [m] "r"(0xFFFFu)
                    : "r0", "mach", "macl", "t", "memory");
#else
                (void)lp0;
                while (lp) {
                    const uint32_t idx = bits & 63u;
                    const uint32_t n = tb[128 + idx];
                    if (n >= 64u) break;
                    const uint32_t X = tb[idx];
                    const uint32_t F = tb[64 + idx];
                    uint32_t c4 = cnt - UINT32_C(0x7FFFFFC0) - n;
                    uint32_t lf = bits >> (n >> 2);
                    if (c4 < 64u) { lf |= ((uint32_t)p[0] | (uint32_t)p[1] << 8) << (c4 >> 2); p += 2; c4 += 64u; }
                    bits = lf; cnt = c4 + UINT32_C(0x7FFFFFC0);
                    acc = (acc << 8) | X;
                    tb = NTP(F >> 2);
                    if (acc > 0xFFFFu) {
                        if (acc > 0xFFFFFu) { *dst++ = (uint16_t)(acc >> 4); acc = 0x10u | (acc & 15u); }
                        else { *dst++ = (uint16_t)acc; acc = 1u; }
                    }
                    --lp;
                }
#endif
                left_px -= 2u * (lp0 - lp);
                if (!left_px) break;
            }
            {
                r.bits = bits; r.cnt = cnt; r.p = p;
                const uint32_t s = sh2z_vlc2_decode(&r, SLOW(tb), SH2Z_CELL4Z_W);
                bits = r.bits; cnt = r.cnt; p = r.p;
                if (s < 16u) {
                    acc = (acc << 4) | s;
                    tb = NTP(s);
                    --left_px;
                    if (acc > 0xFFFFu) { *dst++ = (uint16_t)acc; acc = 1u; }
                    continue;
                }
                if (s >= SH2Z_CELL4Z_SYMBOLS) return false;
                uint32_t run = sh2z_cell4z_runs[s - 16u];
                if (run > left_px) return false;
                left_px -= run;
                tb = NTP(0);
                while (acc != 1u && run) {
                    acc <<= 4;
                    --run;
                    if (acc > 0xFFFFu) { *dst++ = (uint16_t)acc; acc = 1u; }
                }
                for (; run >= 4u; run -= 4u) *dst++ = 0u;
                while (run--) acc <<= 4;
            }
        } while (left_px);
    }
    r.bits = bits; r.cnt = cnt; r.p = p;
    if (bits_used) *bits_used = sh2z_vlc2_bitpos(&r, stream);
    return true;
}
#endif
