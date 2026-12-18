/* Guest rivals (ENG_GUEST_RIVAL): Dr. Robotnik (machine 33) and Metal Sonic (machine 34) race as computer rivals.
 * Each takes one rival's place in the field, enabled by its own FZX_GUEST_MASK bit (33, 34): Robotnik is rival ENG_GUEST_R (14), Metal
 * Sonic rival ENG_GUEST_M (6), the two rivals that start directly ahead of the player in the Standard grid. A fixed id keeps a guest the
 * same rival in every mode and round. The rival's row (physics, tuning, attacks, finish) is unchanged: the guest is the rival's look
 * (its roster sprite sets) and its name in the results, standings and podium (the cup's entrant machine id).
 * A guest the player picked does not race as a rival too (the original never races the player's own machine as a rival: Racer_UpdateRivalRacer
 * skips it): its rival keeps the stock machine its row names, with the stock look. Every other combination is unchanged.
 * The same holds for a stock machine the player picked (1..29): the rival rows come from a reference whose player is Blue Falcon, so one row
 * names the machine P the player picked, and the player would race its own machine twice with Falcon absent. The original deals the rivals
 * 0..29 skipping the player's machine (Racer_UpdateRivalRacer), so Blue Falcon (0) takes the place of that row: the row's look and name are
 * Falcon's, its driver data (physics, tuning, pace, attacks, finish) stay the row's own, as for a guest. If that row is a guest's rival, the
 * guest moves to the next row (fzx_guest_row) so both still race. A player of Blue Falcon (0), or no session (0xFF), changes nothing. */
#ifndef FZX_ENGINE_GUEST_H
#define FZX_ENGINE_GUEST_H
#include <stdint.h>
#ifndef ENG_GUEST_RIVAL
#define ENG_GUEST_RIVAL 0
#endif
#ifndef ENG_GUEST_R
#define ENG_GUEST_R 14
#endif
#ifndef ENG_GUEST_M
#define ENG_GUEST_M 6
#endif
#ifndef FZX_GUEST_MASK
#define FZX_GUEST_MASK 0ull
#endif
#if ENG_GUEST_RIVAL
#define FZX_GUEST_ID_R ((((FZX_GUEST_MASK) >> 33) & 1ull) ? (uint32_t)(ENG_GUEST_R) : 0u)
#define FZX_GUEST_ID_M ((((FZX_GUEST_MASK) >> 34) & 1ull) ? (uint32_t)(ENG_GUEST_M) : 0u)
/* The rival the guest on row `g` (its fixed rival) really sits on: its own row, unless that row names the machine the player picked (a stock
 * player's own row goes to Blue Falcon, below), then the next row that is not the other guest's. `rows`: the field's rows (machine in column 5). */
static inline uint32_t fzx_guest_row(uint32_t player, uint32_t g, const int32_t (*rows)[8]) {
    if (!(player - 1u < 29u && (uint32_t)rows[g][5] == player)) return g;
    uint32_t r = g + 1u;
    if (r == FZX_GUEST_ID_R || r == FZX_GUEST_ID_M) ++r;
    return r;
}
#endif
/* The machine (0..29, 33, 34) rival `id` is drawn and named as: its row's stock machine (column 5), or a guest (33 / 34) on the guest's rival,
 * except that the guest the player picked is not also a rival (that rival keeps its stock machine), and a stock machine the player picked is
 * replaced by Blue Falcon (0). `player`: the player's machine id (0xFF: no session). */
static inline uint32_t fzx_guest_machine(uint32_t player, uint32_t id, const int32_t (*rows)[8]) {
    const uint32_t stock = (uint32_t)rows[id][5];
#if ENG_GUEST_RIVAL
    if (FZX_GUEST_ID_R && id == fzx_guest_row(player, FZX_GUEST_ID_R, rows) && player != 33u) return 33u;
    if (FZX_GUEST_ID_M && id == fzx_guest_row(player, FZX_GUEST_ID_M, rows) && player != 34u) return 34u;
#endif
    if (player - 1u < 29u && stock == player) return 0u; /* a stock player's own machine is not a rival: Blue Falcon races in its place */
    return stock;
}
#endif
