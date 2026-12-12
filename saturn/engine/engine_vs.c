/* VS Battle race side (ENG_VS_LIVE; docs/VS_BUILD.md): finish handling and the result snapshot of the two humans, their live places,
 * and, until the front end (Codex, C-195 / C-196) publishes its own, a gate-only entry. Draft: to be matched to the front end. */
#include <string.h>
#include "engine_vs.h"

#if ENG_VS_LIVE
#include <yaul.h>
#include "sh2zam/vehicle_dynamics_experimental.h"
#include "engine_vs_measure.h"

#ifndef ENG_VS_ENTRY_EXTERNAL
/* Gate-only entry: two distinct machines, COM on. The front end's SELECT replaces this (define ENG_VS_ENTRY_EXTERNAL). */
fzx_vs_entry_t fzx_vs_entry = { FZX_VS_PLAYERS, 9, 1, 0, { { 0, 0, 0, 0 }, { 1, 0, 0, 0 } } };
#endif
fzx_vs_result_t fzx_vs_result;

extern const sh2z_vd_body_t *fzx_drive_body(void);
extern const sh2z_vd_body_t *fzx_vs_body2(void);
void fzx_vs_progress_reset(void);
int32_t fzx_vs_progress(unsigned human, const sh2z_vd_body_t *p);
unsigned fzx_vs_com_count(void);
int32_t fzx_vs_com_progress(unsigned i);
int32_t fzx_vs_com_finish_ms(unsigned i);

/* Gate pokes (controls): bit 0 never publishes (an unfinished current snapshot), bit 1 publishes the previous run's id (a stale
 * snapshot): RESULTS' check (published == 1 and run_id == the current run) must refuse both. */
volatile uint32_t fzx_vs_ctl;
/* [0] current run id, [1] published, [2],[3] human 0/1 state, [4],[5] their places (classified), [6],[7] race_ms, [8],[9] live places,
 * [10] frames the update ran, [11] entrant count, [12] publish tick. */
volatile uint32_t fzx_vs_report[16];

static uint32_t cur_run;
static struct { uint8_t state, place; uint32_t ms; } hum[2];
static unsigned live[2];

static unsigned com_n(void) { return fzx_vs_entry.com_enabled ? fzx_vs_com_count() : 0u; }
unsigned fzx_vs_entrants(void) { return FZX_VS_PLAYERS + com_n(); }
unsigned fzx_vs_hud_place(unsigned h) { return live[h & 1u] ? live[h & 1u] : 1u; }

void fzx_vs_begin(uint32_t run_id) {
    fzx_vs_result.published = 0;   /* cleared first, at every run's start, a retry included */
    memset(hum, 0, sizeof(hum));
    live[0] = live[1] = 1u;
    cur_run = run_id;
    fzx_vs_progress_reset();
    memset((void *)fzx_vs_report, 0, sizeof(fzx_vs_report));
    fzx_vs_report[0] = run_id;
}

static void publish(void) {
    fzx_vs_result_t r;
    memset(&r, 0, sizeof(r));
    r.run_id = (fzx_vs_ctl & 2u) ? cur_run - 1u : cur_run;
    r.course = fzx_vs_entry.course;
    r.entrant_count = (uint8_t)fzx_vs_entrants();
    for (unsigned h = 0; h < FZX_VS_PLAYERS; ++h) {
        r.player[h].machine_id = fzx_vs_entry.player[h].machine_id;
        r.player[h].status = hum[h].state;
        r.player[h].place = hum[h].state == FZX_VS_FINISHED ? hum[h].place : 0u;
        r.player[h].race_ms = hum[h].state == FZX_VS_FINISHED ? hum[h].ms : 0u;
    }
    {
        uint8_t *dst = (uint8_t *)&fzx_vs_result;
        const uint8_t *src = (const uint8_t *)&r;
        for (unsigned i = 0; i < sizeof(r); ++i) dst[i] = src[i];   /* published is 0 in r: the snapshot is complete before the flag */
    }
    __asm__ volatile("" ::: "memory");
    if (!(fzx_vs_ctl & 1u)) fzx_vs_result.published = 1;   /* last */
    fzx_vs_report[1] = fzx_vs_result.published;
    for (unsigned h = 0; h < 2u; ++h) {
        fzx_vs_report[2u + h] = hum[h].state; fzx_vs_report[4u + h] = fzx_vs_result.player[h].place; fzx_vs_report[6u + h] = fzx_vs_result.player[h].race_ms;
    }
    fzx_vs_report[11] = r.entrant_count;
}

static bool terminal_both(void) { return hum[0].state && hum[1].state; }

/* The scenes' quit: humans still racing are marked quit and the snapshot is published. */
void fzx_vs_quit(void) {
    if (fzx_vs_result.published) return;
    for (unsigned h = 0; h < 2u; ++h) if (!hum[h].state) hum[h].state = FZX_VS_QUIT;
    publish();
}

/* True when the VS race is over for the scenes: both humans have a terminal outcome. */
bool fzx_vs_over(void) { return terminal_both(); }

/* Once a frame after both machines' steps. */
void fzx_vs_update(void) {
    const sh2z_vd_body_t *b[2] = { fzx_drive_body(), fzx_vs_body2() };
    ++fzx_vs_report[10];
    if (fzx_vs_result.published) return;
    uint8_t fresh[2] = { 0, 0 };
    for (unsigned h = 0; h < 2u; ++h) {
        if (hum[h].state) continue;
        if (b[h]->flags & SH2Z_VD_FINISHED) {
            hum[h].state = FZX_VS_FINISHED; fresh[h] = 1;
            const int32_t t = b[h]->done_time > 0 ? b[h]->done_time : b[h]->race_time;
            hum[h].ms = t > 0 ? (uint32_t)t : 0u;
        } else if (b[h]->flags & (SH2Z_VD_SPINNING | SH2Z_VD_CRASHED | SH2Z_VD_FALLING)) hum[h].state = FZX_VS_RETIRED;
    }
    /* Places of the humans that finished this frame: after both are known, so a same-frame finish is ordered by its time
     * (an equal time goes to the first port) and not by which seat is examined first. */
    for (unsigned h = 0; h < 2u; ++h) {
        if (!fresh[h]) continue;
        unsigned ahead = 0;
        const unsigned o = h ^ 1u;
        if (hum[o].state == FZX_VS_FINISHED && (hum[o].ms < hum[h].ms || (hum[o].ms == hum[h].ms && o < h))) ++ahead;
        for (unsigned i = 0; i < com_n(); ++i) {
            const int32_t f = fzx_vs_com_finish_ms(i);
            if (f >= 0 && (uint32_t)f < hum[h].ms) ++ahead;   /* a COM that crossed first; one that has not is behind */
        }
        hum[h].place = (uint8_t)(1u + ahead);
    }
    {   /* live places for the HUD: progress along the line, everyone */
        int32_t p[2 + 8];
        unsigned n = 0;
        p[n++] = fzx_vs_progress(0, b[0]);
        p[n++] = fzx_vs_progress(1, b[1]);
        for (unsigned i = 0; i < com_n() && n < 10u; ++i) p[n++] = fzx_vs_com_progress(i);
        for (unsigned h = 0; h < 2u; ++h) {
            unsigned pl = 1;
            for (unsigned k = 0; k < n; ++k) if (k != h && (p[k] > p[h] || (p[k] == p[h] && k < h))) ++pl;
            live[h] = hum[h].state == FZX_VS_FINISHED ? hum[h].place : pl;
            fzx_vs_report[8u + h] = live[h];
        }
    }
    if (terminal_both()) { fzx_vs_report[12] = (uint32_t)b[0]->race_ticks; publish(); }
}
#endif
