/* HOST check of the Saturn pad's side and spin attacks (saturn/physics_native.c fzx_phys_pad + the SH2ZAM vehicle model): scripted pad words,
 * one per 30 Hz frame, held for two 60 Hz ticks with the press edge on the first tick only (engine_drive.c), against a course pack.
 *   fzx-pad-attack PHYS.PAK [DOUBLE_TAP_TICKS]
 * Each case races from the start with A held, then plays its pad frames from frame 300 on, and reports the attack the body began. Exit 0 when every case gives
 * what the original's rule gives (racer.c: a second press of one lean button within 15 ticks of its last press starts an attack, a spin when the
 * other lean button is held at that moment, else a side attack; both pressed in one frame start nothing; a slow double tap starts nothing).
 * The failing controls are cases that must NOT attack. HOST only; the pack is ROM-derived and stays local. MIT; see ../../LICENSE. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "physics_native.h"

typedef struct { const char *name; uint16_t frames[12]; int n; int want; } pad_case_t;   /* want: 0 none, 1 side, 2 spin */
#define L FZX_PAD_L
#define R FZX_PAD_R
#define A FZX_PAD_A
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 2;
    fseek(f, 0, SEEK_END); size_t n = (size_t)ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *img = malloc(n + 8);
    if (!img || fread(img, 1, n, f) != n) return 2;
    fclose(f);
    static FzxPhysCourse course;
    if (fzx_phys_load(&course, img, n, 1) != 0) return 2;
    static const pad_case_t cases[] = {
        { "R double tap: side attack", { A | R, A, A | R, A }, 4, 1 },
        { "L double tap: side attack", { A | L, A, A | L, A }, 4, 1 },
        { "hold L, double tap R: spin attack", { A | L, A | L | R, A | L, A | L | R, A }, 5, 2 },
        { "hold R, double tap L: spin attack", { A | R, A | R | L, A | R, A | R | L, A }, 5, 2 },
        { "single R tap: nothing", { A | R, A, A, A, A }, 5, 0 },
        { "L then R, once each (no double tap): nothing", { A | L, A, A | R, A, A }, 5, 0 },
        { "slow R double tap (8 frames apart, 16 ticks): nothing", { A | R, A, A, A, A, A, A, A, A | R, A }, 10, 0 },
        { "L and R together in one frame: nothing", { A | L | R, A, A | L | R, A }, 4, 0 },
        { "X, Y and Z do not attack", { A | FZX_PAD_X, A, A | FZX_PAD_Y, A, A | FZX_PAD_Z, A }, 6, 0 },
    };
    sh2z_vd_rules_t rules = fzx_phys_rules;
    if (argc > 2) rules.double_tap = atoi(argv[2]);   /* the failing control: a double-tap window of 3 ticks (the pad's quickest double tap is 4) must break the first four cases */
    int bad = 0;
    for (unsigned c = 0; c < sizeof(cases) / sizeof(cases[0]); ++c) {
        sh2z_vd_body_t b = course.start;
        FzxPadState ps = { 0, 0 };
        int got = 0;
        for (int frame = 0; frame < 340 && !got; ++frame) {
            uint16_t pad = frame >= 80 ? A : 0;   /* the race starts and the machine gets going */
            if (frame >= 300 && frame - 300 < cases[c].n) pad = cases[c].frames[frame - 300];
            sh2z_vd_input_t in;
            fzx_phys_pad(&ps, pad, &in);
            for (int k = 0; k < 2; ++k) {
                fzx_phys_step(&course, &b, &rules, &in);
                in.pressed = 0; in.released = 0;
                if (frame >= 300 && b.attack != SH2Z_VD_ATTACK_NONE) { got = b.attack == SH2Z_VD_ATTACK_SPIN ? 2 : 1; break; }
            }
        }
        const int ok = got == cases[c].want;
        printf("%-4s %s: attack %d (want %d)\n", ok ? "ok" : "BAD", cases[c].name, got, cases[c].want);
        bad += !ok;
    }
    printf("pad-attack %s: %d of %u cases wrong\n", bad ? "FAIL" : "PASS", bad, (unsigned)(sizeof(cases) / sizeof(cases[0])));
    return bad ? 1 : 0;
}
