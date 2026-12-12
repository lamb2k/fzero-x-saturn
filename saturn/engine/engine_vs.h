/* VS Battle hand-off (draft 2, O-200 / C-195): the plain-C types shared by the front end (Codex) and the race lane.
 * Race-lane owned. The front end defines `fzx_vs_entry` beside fzx_session in engine_scenes.c (outside the scene arenas);
 * the race lane defines `fzx_vs_result` in engine_vs.c. The GP session and the 60-byte single-player result are unchanged.
 * Mode: FZX_MODE_VS (3), two humans in physical port order, cropped split, optional two COM entrants. */
#ifndef FZX_ENGINE_VS_H
#define FZX_ENGINE_VS_H
#ifndef ENG_VS_LIVE
#define ENG_VS_LIVE 0
#endif
#include <stdint.h>

#define FZX_VS_PLAYERS 2u
#define FZX_VS_COM_COUNT 2u

/* The confirmed selection. The front end publishes it once, validated, before it sets the session confirmed and requests LOAD. */
typedef struct {
    uint16_t machine_id;     /* catalog id; guests and matching machines allowed */
    uint8_t skin;            /* guests: signature skin 0 */
    uint8_t pad0;
    uint32_t slider_bits;    /* the existing binary32 balance encoding */
} fzx_vs_player_t;
typedef struct {
    uint8_t players;         /* exactly FZX_VS_PLAYERS */
    uint8_t course;          /* catalog id */
    uint8_t com_enabled;     /* 0 or 1, default 1: 1 adds exactly FZX_VS_COM_COUNT COM entrants, 0 adds none */
    uint8_t pad0;
    fzx_vs_player_t player[FZX_VS_PLAYERS]; /* physical port order: [0] pad 1, [1] pad 2 */
} fzx_vs_entry_t;
extern fzx_vs_entry_t fzx_vs_entry;   /* defined by the front end, engine_scenes.c, beside fzx_session */

/* Finish status of one human. */
enum { FZX_VS_FINISHED = 1, FZX_VS_RETIRED = 2, FZX_VS_QUIT = 3 };
typedef struct {
    uint16_t machine_id;
    uint8_t status;          /* FZX_VS_FINISHED, FZX_VS_RETIRED, FZX_VS_QUIT */
    uint8_t place;           /* overall 1..entrant_count including COM; 0 when unclassified (retired or quit) */
    uint32_t race_ms;        /* elapsed at this player's finish; 0 when unclassified */
} fzx_vs_row_t;
/* Immutable snapshot: published once, when both humans have a terminal outcome or the run is quit. Same-tick finishes
 * are resolved by the race lane. RESULTS reads it only for the current run_id. VS writes no GP points, records or ghosts. */
typedef struct {
    uint32_t run_id;
    uint8_t course;
    uint8_t entrant_count;   /* 2 or 4 */
    uint8_t published;       /* written last: 1 once the snapshot is complete */
    uint8_t pad0;
    fzx_vs_row_t player[FZX_VS_PLAYERS]; /* port order */
} fzx_vs_result_t;
extern fzx_vs_result_t fzx_vs_result; /* defined by the race lane, engine_vs.c */
#endif
