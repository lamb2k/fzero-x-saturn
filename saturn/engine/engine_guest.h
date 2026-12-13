/* Guest rivals (ENG_GUEST_RIVAL): Dr. Robotnik (machine 33) and Metal Sonic (machine 34) race as computer rivals.
 * Each takes one rival's place in the field, enabled by its own FZX_GUEST_MASK bit (33, 34): Robotnik is rival ENG_GUEST_R (14), Metal
 * Sonic rival ENG_GUEST_M (6), the two rivals that start directly ahead of the player in the Standard grid. A fixed id keeps a guest the
 * same rival in every mode and round. The rival's row (physics, tuning, attacks, finish) is unchanged: the guest is the rival's look
 * (its roster sprite sets) and its name in the results, standings and podium (the cup's entrant machine id).
 * A guest the player picked does not race as a rival too (the original never races the player's own machine as a rival: Racer_UpdateRivalRacer
 * skips it): its rival keeps the stock machine its row names, with the stock look. Every other combination is unchanged. */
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
/* The machine (33, 34) rival `id` is drawn and named as, or `stock` when it is not a guest or the player is that guest (`player`: the player's machine id). */
static inline uint32_t fzx_guest_machine(uint32_t player, uint32_t id, uint32_t stock) {
    if (id && id == FZX_GUEST_ID_R && player != 33u) return 33u;
    if (id && id == FZX_GUEST_ID_M && player != 34u) return 34u;
    return stock;
}
#else
static inline uint32_t fzx_guest_machine(uint32_t player, uint32_t id, uint32_t stock) { (void)player; (void)id; return stock; }
#endif
#endif
