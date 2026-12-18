/* Engine scenes (ENG_SCENES=1): the boot-to-reset loop. See engine_scenes.h and
 * SCENES.md. The sequencing (fades, ranked requests, confirmed retirement, arenas,
 * press edges) is SH2ZAM scene-1; this file holds the game's scene table.
 *
 * TITLE, SELECT, RESULTS and RECORDS are PLACEHOLDER screens drawn as text in the
 * original font on NBG3 (the manager's layer) until Codex's C8 screens bind. LOAD
 * shows a text loading card; RACE is the E1 drive with the 3D player (engine_main.c).
 *
 * Video: the manager owns the VDP1 command list outside RACE (prelude, a black
 * full-screen polygon, END each frame), NBG3 and colour offset A (every fade). RACE owns
 * everything else while it runs; its release returns VDP2 to the boot baseline. */
#include <string.h>
#include <yaul.h>
#include "road_cd.h"
#include "texture_cd.h"
#ifndef ENG_GATE_COURSE
#define ENG_GATE_COURSE 0
#endif
#ifndef ENG_GHOST
#define ENG_GHOST 0
#endif
#if ENG_GHOST
#define FZX_GHOST_RACE_API
#include "engine_ghost.h"
#endif
#include "engine_scenes.h"
#if defined(ENG_VS_LIVE) && ENG_VS_LIVE
#include "engine_vs_measure.h"
#endif
#include "engine_closeup.h"
#ifndef FZX_P3_BASELINE
#include "title_identity.h"
#include "cards.h"
#ifndef FZX_P3_BASELINE
#include "loading_art.h"
#endif
#include "menu_pages.h"
#include "cup_ui.h"
#define FZX_GRID_GUEST_BINDING 1
#include "machine_grid.h"
#include "guest_grid.h"
#ifndef GRID_COMPACT_PATCHES
#define GRID_COMPACT_PATCHES 0
#endif
#include "machine_settings.h"
#include <fiber.h>
#ifndef ENG_SND
#define ENG_SND 0
#endif
#include "select_art.h"
#include "machine_tuning.h"
#endif
#include "engine_records.h"
#include "engine_cup.h"
#include "engine_field.h"
#ifndef ENG_MODES
#define ENG_MODES 0
#endif
#if ENG_MODES
#include "engine_modes.h"
_Static_assert(FZX_MODE_REC_TA == FZX_REC_TA && FZX_MODE_REC_DEATH == FZX_REC_DEATH_RACE, "mode record kinds");
#endif
#ifndef ENG_COURSE_SELECT
#define ENG_COURSE_SELECT 0
#endif
#ifndef ENG_COURSE_INDEX
#define ENG_COURSE_INDEX 0
#endif
#if ENG_COURSE_SELECT
#include "engine_courses.h"
#endif
#ifndef ENG_ROSTER
#define ENG_ROSTER 0
#endif
#ifndef ENG_ROSTER_CHECK
#define ENG_ROSTER_CHECK 0
#endif
#if ENG_ROSTER
#include "engine_roster.h"
/* The roster LOAD phase's field: the stock families of a full grid (time attack has no
 * rivals; this measures the E2 field's load). [0] fields, [1] raw FNV of the inflated
 * check set (family 0 near), [2] its expected FNV, [3] check result (1 equal). */
#if defined(ENG_LOW_COLD) && ENG_LOW_COLD
__attribute__((section(".bss.lowcold.scn_roster")))
#endif
volatile uint32_t fzx_scn_roster[8];
#endif
#include "engine_drive.h"
#ifndef ENG_FX
#define ENG_FX 0
#endif
#if ENG_FX
#include "engine_fx.h"
#endif
#include "sh2zam/scene_experimental.h"
#include "sh2zam/vehicle_dynamics_experimental.h"
#if ENG_SND
#include "engine_snd.h"
#if ENG_SND_MENU
/* The scene that accepts an input owns its sound. The diagnostic image can
 * independently mute music and effects to measure the underlying SCSP output. */
#define MENU_SE(id) engine_snd_menu_se(id)
#define MENU_MUSIC(id) engine_snd_menu_music(id)
#endif
/* Music fades (frames): before LOAD's first disc read, and out of a race into RESULTS. */
#define SND_LOAD_FADE 30u
#define SND_RACE_FADE 60u
#endif

#ifndef FZX_GUEST_MASK
#define FZX_GUEST_MASK 0ull
#endif
#ifndef FZX_P3_BASELINE
#if FZX_GUEST_MASK && ENDING_PAGE_COUNT != 36u
#error "Rebake ENDINGS.PAK with both guest winner portraits"
#endif
#if (FZX_GUEST_MASK & ~SELECT_GUEST_MASK)
#error "Rebake SELECT.PAK with the enabled guest portraits"
#endif
#endif
#ifndef E1_DRIVER
#define E1_DRIVER 0
#endif

const sh2z_vd_body_t *fzx_drive_state(void);
void fzx_drive_reset(void);

enum { RANK_GOTO = 1u, RANK_END_RACE = 2u, RANK_RESET = 3u };
enum { FADE_FRAMES = 16u, RETIRE_MIN = 1u };
#define PAD_RIGHT 0x8000u
#define PAD_LEFT  0x4000u
#define PAD_DOWN  0x2000u
#define PAD_UP    0x1000u
#define PAD_START 0x0800u
#define PAD_A     0x0400u
#define PAD_C     0x0200u
#define PAD_B     0x0100u
#ifndef FZX_P3_BASELINE
#define PAD_X 0x0040u
#define PAD_Y 0x0020u
#define PAD_Z 0x0010u
#define PAD_L 0x0008u
#define PAD_R 0x0080u
#endif
#define PAD_CHORD (PAD_A | PAD_B | PAD_C | PAD_START)
#define SCN_MAGIC 0x53434E31u /* "SCN1" */

/* ---- capture interface (read and poked by the harness) ------------------- */
/* [0] magic, [1] scene, [2] phase, [3] fade, [4] epoch, [5] frames, [6] switches,
 * [7] retries, [8] cold loads, [9] soft resets, [10] last load fields, [11] last load
 * kind (1 cold, 2 retry), [12] run_id, [13] last end reason, [14] probe: select
 * result (bit 8 = done), [15] probe: load admits, [16] status (0 ok, else fault),
 * [17] menu arena high, [18] race arena high, [19] fields, [20] steps, [21] chord
 * fires, [22] own frames, [23] 3D pack status, [24] family loaded, [25] redirects,
 * [26] sound events delivered, [27] sound events rejected, [28] max speed km/h,
 * [29] loaded resident key, [30] edges consumed, [31] probe count. */
volatile uint32_t fzx_scn_report[32];
volatile uint32_t fzx_scn_pad;        /* bit 16 set: use bits 0..15 as port 1 (captures) */
volatile uint32_t fzx_scn_force_end;  /* captures: nonzero ends the race now with this reason */
#if ENG_SCN_STALL_CONTROL
volatile uint32_t fzx_scn_stall_ctl; /* engine gate control: see the main loop */
#endif
#ifndef ENG_GATE_DRV_POKE
#define ENG_GATE_DRV_POKE 0
#endif
#if ENG_GATE_DRV_POKE
volatile uint32_t fzx_gate_place;  /* gate builds: see gate_place_time */
volatile uint32_t fzx_gate_cup;
#endif
volatile uint32_t fzx_scn_probe;      /* captures: 0x100 | machine id, tried in SELECT */
/* SCENES.md 11.3 (captures): nonzero classifies a Time Attack race at the GP trigger, as GP
 * does. [0] the tick that set the finish, [1] the finish timer, [2] the trigger frame,
 * [3] result hash, [4] attempt hash, [5] player place, [6] rows, [7] projected rows. */
volatile uint32_t fzx_scn_gp_probe;
volatile uint32_t fzx_scn_cls[8];
static fzx_classification_t scn_cls;
const fzx_classification_t *fzx_cup_classification(void) { return &scn_cls; }
static uint8_t load_course, course_cursor, select_mode, select_difficulty;
volatile uint32_t fzx_scn_load_fields[8];
/* Words the harness writes are read through the cache-through mirror (a debugger
 * write does not reach a cached line). */
#define POKED(w) (*(volatile uint32_t *)((uintptr_t)&(w) | CPU_CACHE_THROUGH))
void (*volatile fzx_scn_vblank_hook)(void);
fzx_session_t fzx_session;
fzx_run_result_t fzx_scn_result;

/* ---- arenas ---------------------------------------------------------------- */
/* The menu scenes' structures (a few hundred bytes of each scene's arena; nothing reads it in a race, and no DMA reads
 * it). With the race effects (ENG_FX) or the roster the scenes image keeps it in low work RAM: the effects' buffers took the
 * master's headroom (lane fx-3), the roster's load verification the rest. */
#if (ENG_FX || ENG_ROSTER) && ENG_LOW_COLD
__attribute__((section(".bss.lowcold.menu_heap")))
#endif
static uint8_t menu_heap[8192] __attribute__((aligned(16)));
static uint8_t race_heap[1024] __attribute__((aligned(16)));
static sh2z_arena_t menu_arena, race_arena;
static sh2z_arena_t *const menu_arenas[1] = { &menu_arena };
static sh2z_arena_t *const race_arenas[1] = { &race_arena };

/* ---- session and identity ------------------------------------------------ */
#ifndef FZX_P3_BASELINE
/* What the saved cup clears open (common.c func_8007E2B4, machine.c sMachinesUnlocked): machines 0..(clears / 3) * 6 + 5, and the Joker Cup once
 * Jack, Queen and King are each cleared twice (course_select.c: unlock level >= 1). FZX_MENU_UNLOCK_ALL opens everything. */
#if ENG_MODES
static unsigned machines_open(void) {
    if (FZX_MENU_UNLOCK_ALL) return 30u;
    const unsigned n = (fzx_records_clears() / 3u) * 6u + 6u;
    return n > 30u ? 30u : n;
}
static bool joker_open(void) { return FZX_MENU_UNLOCK_ALL || fzx_records_unlock_level() >= 1u; }
#else
static unsigned machines_open(void) { return FZX_MENU_UNLOCK_ALL ? 30u : 6u; }
static bool joker_open(void) { return FZX_MENU_UNLOCK_ALL; }
#endif
static bool machine_allowed(uint32_t id) {
    if (id == 33u || id == 34u) return ((FZX_GUEST_MASK >> id) & 1ull) != 0ull;
    return id < machines_open();
#else
typedef struct { uint16_t id; const char *name; } machine_t;
/* C-069 test entrants, then the guests (each behind its FZX_GUEST_MASK bit). */
static const machine_t machines[] = { { 0, "BLUE FALCON" }, { 1, "GOLDEN FOX" }, { 3, "FIRE STINGRAY" },
                                      { 33, "GUEST 33" }, { 34, "GUEST 34" } };
#define MACHINE_COUNT (sizeof(machines) / sizeof(machines[0]))

static bool machine_allowed(uint32_t id) {
    if (id >= 33u && id <= 34u) return ((FZX_GUEST_MASK >> id) & 1ull) != 0ull;
    for (unsigned i = 0; i < 3u; ++i) if (machines[i].id == id) return true;
    return false;
#endif
}
#ifndef FZX_P3_BASELINE
static const char *machine_name(unsigned id) {
    static const char *const names[] = {
        "BLUE FALCON","GOLDEN FOX","WILD GOOSE","FIRE STINGRAY","WHITE CAT","RED GAZELLE","GREAT STAR",
        "IRON TIGER","DEEP CLAW","TWIN NORITTA","SUPER PIRANHA","MIGHTY HURRICANE","LITTLE WYVERN",
        "SPACE ANGLER","GREEN PANTHER","BLACK BULL","WILD BOAR","ASTRO ROBIN","KING METEOR","QUEEN METEOR",
        "WONDER WASP","HYPER SPEEDER","DEATH ANCHOR","CRAZY BEAR","NIGHT THUNDER","BIG FANG",
        "MIGHTY TYPHOON","MAD WOLF","SONIC PHANTOM","BLOOD HAWK","SUPER FALCON","SUPER STINGRAY",
        "SUPER CAT","DR. ROBOTNIK","METAL SONIC"
    };
    return id < sizeof(names)/sizeof(names[0]) && (id < 33 || machine_allowed(id)) ? names[id] : "MACHINE";
}
static float select_balance;
static uint8_t select_skin;
#endif

static void session_defaults(void) {
    memset(&fzx_session, 0, sizeof(fzx_session));
    fzx_session.version = 1; fzx_session.menu_mode = 1; /* Time Attack */
    fzx_session.machine_id = 0; fzx_session.skin = 1; fzx_session.player_render = 1; /* 3D */
    fzx_session.slider_bits = 0x3F000000u; /* 0.5 */
#if ENG_COURSE_INDEX
    fzx_session.course = ENG_COURSE_INDEX; /* the course this image carries (ENG_COURSE) */
#endif
}

/* The catalog bit a session's mode needs (SCENES.md 11.1): GP 0, otherwise Time Attack. */
#if ENG_MODES
static uint8_t mode_avail(unsigned mode) { const fzx_mode_rules_t *r = fzx_mode_rules(mode); return r ? r->avail : 0u; }
/* SELECT offers a class where the mode lets it and the rows exist: Grand Prix classes wait for the class rows (ENG_RIVAL_CLASS,
 * or the diagnostic catalog); Practice has its own rows. */
#if defined(ENG_RIVAL_CLASS) && ENG_RIVAL_CLASS
#define GP_CLASS_ROWS 1
#else
#define GP_CLASS_ROWS FZX_CUP_DIAG_CATALOG
#endif
static bool mode_picks_class(unsigned mode) {
    const fzx_mode_rules_t *r = fzx_mode_rules(mode);
    return r && r->class_pick && (mode != FZX_MODE_GP || GP_CLASS_ROWS);
}
#else
static uint8_t mode_avail(unsigned mode) { return mode == 0u ? FZX_AVAIL_GP : FZX_AVAIL_TA; }
#endif
static bool course_ok(uint32_t course, unsigned mode) {
    const fzx_course_row_t *row = course < 256u ? fzx_course_find((uint8_t)course) : NULL;
#ifndef FZX_P3_BASELINE
    if (course >= 18u && course < 24u && !joker_open()) return false; /* Joker is locked until Jack, Queen and King are cleared twice. */
#endif
    return row && (row->avail & mode_avail(mode)) != 0;
}

/* SELECT's only write path (SCENES.md section 3). */
static bool session_edit(uint32_t machine_id, uint32_t course) {
    if (!machine_allowed(machine_id) || !course_ok(course, select_mode)) return false;
#if ENG_MODES
    if (!fzx_mode_rules(select_mode)) return false;
#endif
    fzx_session.menu_mode = select_mode;
#if ENG_MODES
    fzx_session.difficulty = (uint8_t)fzx_mode_class(select_mode, mode_picks_class(select_mode) || select_mode == FZX_MODE_DEATH ? select_difficulty : 1u);
#else
    fzx_session.difficulty = select_difficulty;
#endif
#ifdef FZX_P3_BASELINE
    fzx_session.cup = FZX_CUP_JACK;
#else
    fzx_session.cup = course < 24u ? (uint8_t)(course / 6u) : FZX_CUP_JACK; /* the four bundled cups; Death Race (54) has none */
#endif
    fzx_session.machine_id = (uint16_t)machine_id;
    fzx_session.course = (uint8_t)course;
#ifndef FZX_P3_BASELINE
    fzx_session.skin = machine_id >= 33u ? 0u : select_skin;
    memcpy(&fzx_session.slider_bits, &select_balance, sizeof(select_balance));
#endif
    fzx_session.confirmed = 1;
    return true;
}

uint32_t fzx_scn_player_family(void) { return fzx_session.machine_id; }

#ifndef FZX_P3_BASELINE
const uint8_t *fzx_scn_body_color(uint32_t family, const uint8_t fallback[3]) {
    if (fzx_session.confirmed && fzx_session.machine_id == family && family < 30 && fzx_session.skin < 4)
        return settings_rgb[family][fzx_session.skin];
    return fallback;
}
#endif

/* ---- the manager --------------------------------------------------------- */
static sh2z_scene_seq_t seq;
static sh2z_scene_input_t input;
static uint32_t frame_fields, steps_this_frame, chord_latched, own_frames, run_counter;
#ifndef FZX_P3_BASELINE
static uint8_t resident_skin;
#endif
static uint32_t resident_key;   /* 0: nothing resident; else family + 1 */
static bool retry_pending, text_dirty;
/* VDP2 registers at boot (dbgio's NBG3, black back screen): the baseline every scene's
 * release returns to. RACE's own set is kept at its release so a retry, which loads
 * nothing, gets the race's VDP2 state back unchanged (its VRAM and CRAM are untouched
 * by the placeholder screens). */
static vdp2_ioregs_t baseline_regs, race_regs;
static bool race_regs_kept, retry_entering;
#ifndef MENU_SE
#define MENU_SE(id) ((void)0)
#define MENU_MUSIC(id) ((void)0)
#endif
#if ENG_SND_MENU_TEST
/* Capture-only test hooks (ENG_SND_MENU_TEST=1, never shipped): the script pokes fzx_menu_test[0] and title_tick runs
 * [1]: a disc read under a hold, [2]: a hold granted then released unread (a cancel), [3]: a hold, then a newer music
 * request (select) before the release, [4]: music off, [6]: a read with no hold, [7]: a hold never released (controls), 0x1nn: post effect nn. [1] cycles completed, [2] reads done, [3] read result (1 ok), [4] frames the last
 * hold took to be granted, [5] 1: hold the title's demo timer off, [6] 1: no music requests, [7] 1: no effects. */
volatile uint32_t fzx_menu_test[8] __attribute__((section(".bss.lowcold.menu_test")));
#undef MENU_SE
#undef MENU_MUSIC
#define MENU_SE(id) do { if (!fzx_menu_test[7]) engine_snd_menu_se(id); } while (0)
#define MENU_MUSIC(id) do { if (!fzx_menu_test[6]) engine_snd_menu_music(id); } while (0)
#endif
static uint32_t snd_epoch_queue[8], snd_count;

static void fault(uint32_t code, const char *text) {
    fzx_scn_report[16] = code;
    dbgio_printf("\x1b[H\x1b[2J SCENES %s (%lu)\n", text, (unsigned long)code);
    dbgio_flush(); vdp2_sync(); vdp2_sync_wait();
    for (;;) {}
}

/* RESULTS over the retained race backdrop: the backdrop layers (RBG0, back screen,
 * sprite) take colour offset B, dimmed by BACKDROP_DIM steps on top of the fade. */
#define BACKDROP_DIM 12u
static bool backdrop;
static unsigned backdrop_count; /* the race's last list length (END included) */
static void apply_fade(uint32_t level) {
    vdp2_ioregs_t *r = vdp2_regs_get();
    const uint16_t v = (uint16_t)((0u - level * 8u) & 0x1FFu); /* -8 per step: 32 = -256 (black) */
    if (backdrop && seq.current == FZX_SCN_RESULTS) {
        const uint32_t d = level > BACKDROP_DIM ? level : BACKDROP_DIM;
        const uint16_t b = (uint16_t)((0u - d * 8u) & 0x1FFu);
        r->clofen = 0x007Fu;
        r->clofsl = 0x0070u; /* RBG0, back screen, sprite: offset B */
        r->coar = v; r->coag = v; r->coab = v;
        r->cobr = b; r->cobg = b; r->cobb = b;
        return;
    }
    r->clofen = level ? 0x007Fu : 0u; /* NBG0-3, RBG0, back screen, sprite */
    r->clofsl = 0u;
    r->coar = v; r->coag = v; r->coab = v;
}

static uint32_t read_pad(bool *connected) {
    const uint32_t o = POKED(fzx_scn_pad);
    if (o & 0x10000u) { *connected = true; return o & 0xFFFFu; }
    smpc_peripheral_digital_t d;
    memset(&d, 0, sizeof(d));
    smpc_peripheral_process();
    smpc_peripheral_digital_port(1, &d);
    *connected = d.connected;
    return d.connected ? d.pressed.raw : 0u;
}

/* Sound events (SCENES.md section 9): stamped with the poster's epoch; delivered once
 * at the frame boundary; posts after the poster's leave are rejected. No sound
 * driver is linked yet: delivery is counted. */
static bool leaving;
static void snd_event(uint32_t id) {
    if (leaving) { ++fzx_scn_report[27]; return; }
    if (snd_count < 8u) snd_epoch_queue[snd_count++] = (seq.epoch << 16) | (id & 0xFFFFu);
}
static void snd_deliver(void) { fzx_scn_report[26] += snd_count; snd_count = 0; }

/* The manager's VDP1 lists for frames RACE doesn't draw (SCENES.md section 8):
 * - menu_list: system clip, local origin, black erase, the scene's span (up to
 *   FZX_SCN_MENU_SPAN commands), END;
 * - bare_list: system clip, local origin, black erase, END (no art): the retirement
 *   frames, so a list that replaces a scene never references any scene's VRAM. */
enum { SPAN_FIRST = 3u };
static vdp1_cmdt_t menu_cmds[SPAN_FIRST + FZX_SCN_MENU_SPAN + 1u];
static vdp1_cmdt_t bare_cmds[SPAN_FIRST + 1u];
static vdp1_cmdt_list_t menu_list, bare_list;
/* Menu hook counters: [0] span refusals, [1] preload deferrals (lease still referenced),
 * [2] preload steps, [3] preload cancels, [4] preloads completed, [5] longest preload (frames). */
volatile uint32_t fzx_scn_ctl[8];
#if ENG_GHOST
volatile uint32_t fzx_scn_commit_ticks; /* the last name commit, FRT ticks (captures) */
volatile uint32_t fzx_scn_commit_log[8]; /* [0] commits so far; per commit (first three): video fields at entry and at exit (captures) */
extern uint32_t video_fields_get(void);
#endif
static unsigned span_count;
static bool span_open;
static fzx_scn_menu_hooks_t hooks[FZX_SCN_COUNT];
/* The lease: the scene whose commands the last displayed menu list may reference
 * (FZX_SCN_COUNT = none). Set by a drawing frame with a span; cleared by a bare frame
 * that has been drawn and shown (the retirement confirmation). */
static uint32_t lease_owner = FZX_SCN_COUNT;
static uint32_t preloading = FZX_SCN_COUNT; /* the scene whose preload is in progress */

void fzx_scn_menu_hooks_set(uint32_t scene, const fzx_scn_menu_hooks_t *h) {
    if (scene < FZX_SCN_COUNT && h) hooks[scene] = *h;
}
bool fzx_scn_span_append(const vdp1_cmdt_t *cmds, unsigned n) {
    if (!span_open || !cmds || n > FZX_SCN_MENU_SPAN - span_count) { ++fzx_scn_ctl[0]; return false; }
    memcpy(&menu_cmds[SPAN_FIRST + span_count], cmds, n * sizeof(vdp1_cmdt_t));
    span_count += n;
    return true;
}
bool fzx_scn_lease_free(void) { return lease_owner == FZX_SCN_COUNT; }
static void menu_list_init(void) {
    const int16_vec2_t clip = INT16_VEC2_INITIALIZER(319, 223);
    const int16_vec2_t origin = INT16_VEC2_INITIALIZER(0, 0);
    memset(menu_cmds, 0, sizeof(menu_cmds));
    vdp1_cmdt_system_clip_coord_set(&menu_cmds[0]);
    vdp1_cmdt_vtx_system_clip_coord_set(&menu_cmds[0], clip);
    vdp1_cmdt_local_coord_set(&menu_cmds[1]);
    vdp1_cmdt_vtx_local_coord_set(&menu_cmds[1], origin);
    {   /* Full-screen black polygon: the frame's erase. */
        const vdp1_cmdt_draw_mode_t mode = {.pre_clipping_disable = 1};
        vdp1_cmdt_polygon_set(&menu_cmds[2]);
        vdp1_cmdt_draw_mode_set(&menu_cmds[2], mode);
        vdp1_cmdt_color_set(&menu_cmds[2], RGB1555(1, 0, 0, 0));
        menu_cmds[2].cmd_xa = 0; menu_cmds[2].cmd_ya = 0; menu_cmds[2].cmd_xb = 319; menu_cmds[2].cmd_yb = 0;
        menu_cmds[2].cmd_xc = 319; menu_cmds[2].cmd_yc = 223; menu_cmds[2].cmd_xd = 0; menu_cmds[2].cmd_yd = 223;
    }
    vdp1_cmdt_end_set(&menu_cmds[3]);
    menu_list.cmdts = menu_cmds; menu_list.count = 4;
    memcpy(bare_cmds, menu_cmds, sizeof(bare_cmds));
    bare_list.cmdts = bare_cmds; bare_list.count = SPAN_FIRST + 1u;
}

/* The drawing frame's span: the scene's draw hook, bounded; END after it. */
static void span_build(uint32_t scene) {
    span_count = 0;
    span_open = true;
    const fzx_scn_menu_hooks_t *h = scene < FZX_SCN_COUNT ? &hooks[scene] : NULL;
    if (h && h->draw) {
        const unsigned n = h->draw(&menu_cmds[SPAN_FIRST + span_count], FZX_SCN_MENU_SPAN - span_count);
        if (n > FZX_SCN_MENU_SPAN - span_count) ++fzx_scn_ctl[0]; /* refused: the frame draws none */
        else span_count += n;
    }
    if (POKED(fzx_scn_probe) & 0x400u) { /* control: an append past the bound is refused */
        (void)fzx_scn_span_append(menu_cmds, FZX_SCN_MENU_SPAN + 1u);
        POKED(fzx_scn_probe) = 0;
    }
    span_open = false;
    vdp1_cmdt_end_set(&menu_cmds[SPAN_FIRST + span_count]);
    menu_list.count = (uint16_t)(SPAN_FIRST + span_count + 1u);
    if (span_count) lease_owner = scene;
}
/* A frame of the manager's (menus, loading, transitions): its VDP1 list (menu scenes
 * add their commands between the prelude and END) and the VDP2 commit.
 * Each list waits for the previous VDP1 frame to complete (vdp1_sync_wait), as the
 * race's serial frames do: a put while Yaul's previous sync is still pending stalls in
 * vdp1_sync_cmdt_put (2026-11-19, Ymir; the cause of the earlier menu-list hang). */
static void list_frame(const vdp1_cmdt_list_t *list) {
    vdp2_sync_wait();
    vdp1_sync_put_wait();
    vdp1_sync_wait();
    vdp1_sync_cmdt_list_put(list, 0);
    vdp1_sync_render();
    vdp1_sync();
    vdp2_sync();
}

/* A frame without scene art (loading card, transitions, retirement). */
static void own_frame(void) { list_frame(&bare_list); }

/* A menu scene's drawing frame: its span, then the list. NBG3 text goes to VRAM only on
 * the frames that printed. Over a retained race backdrop the list is the race's last one
 * (without its END), then the scene's span, then END. */
static vdp1_cmdt_list_t backdrop_list;
static void text_frame(bool printed) {
    if (printed) dbgio_flush();
    span_build(seq.current);
    if (backdrop && seq.current == FZX_SCN_RESULTS) {
        unsigned count, capacity;
        vdp1_cmdt_t *race = fzx_race_list(&count, &capacity);
        const unsigned first = backdrop_count - 1u;
        if (first + span_count + 1u <= capacity) {
            memcpy(&race[first], &menu_cmds[SPAN_FIRST], span_count * sizeof(vdp1_cmdt_t));
            vdp1_cmdt_end_set(&race[first + span_count]);
            backdrop_list.cmdts = race;
            backdrop_list.count = (uint16_t)(first + span_count + 1u);
            list_frame(&backdrop_list);
            return;
        }
        ++fzx_scn_ctl[0]; /* the span does not fit after the backdrop: refused */
    }
    list_frame(&menu_list);
}

static bool request(uint32_t target, uint32_t rank) {
    const bool ok = sh2z_scene_request(&seq, target, rank);
    if (ok) { sh2z_scene_input_consume(&input); ++fzx_scn_report[30]; }
    return ok;
}

/* ---- placeholder screens -------------------------------------------------- */
static uint32_t cursor;

#ifndef FZX_P3_BASELINE
/* Retain the checked title atlas at the top of the 4 MiB cartridge. TITLE borrows
 * the VDP1 texture partition only after the preceding scene has retired its list. */
extern unsigned char sat_stub_data_end[];
extern volatile uint32_t fzx_e1_driver;
static uintptr_t title_cart, title_vram;
static uint32_t title_at, title_ticks, demo_index, saved_driver;
static bool title_connected, demo, picked_mode;
static fzx_session_t demo_return_session;

/* Permanent menu art occupies the top of expansion RAM. Only one winning
 * portrait and caption is resident, fetched during the final round's cold LOAD. */
static uintptr_t cards_base(void) { return title_cart - SELECT_ART_BYTES - FZX_CARDS_BYTES; }
static uintptr_t pages_base(void) { return cards_base() - PAGES_UI_BYTES; }
uintptr_t fzx_title_cart_limit(void) { return title_cart ? pages_base() - ENDING_MAX_BYTES : 0; }

static bool title_cache(void) {
    dram_cart_init();
    if (dram_cart_id_get() != DRAM_CART_ID_4MIB) return false;
    title_cart = (uintptr_t)dram_cart_area_get() + dram_cart_size_get() - FZX_TITLE_BYTES;
    uintptr_t scratch = ((uintptr_t)sat_stub_data_end + 31u) & ~(uintptr_t)31u;
    return fzx_texture_cd_load("TITLE.PAK", FZX_TITLE_BYTES, FZX_TITLE_HASH,
                               (void *)title_cart, (void *)scratch, 4096u)
        && fzx_texture_cd_load("SELECT.PAK", SELECT_ART_BYTES, SELECT_ART_HASH,
                               (void *)(title_cart - SELECT_ART_BYTES), (void *)scratch, 4096u)
        && fzx_texture_cd_load("CARDS.PAK", FZX_CARDS_BYTES, FZX_CARDS_HASH,
                               (void *)cards_base(), (void *)scratch, 4096u)
        && fzx_texture_cd_load("PAGESUI.PAK", PAGES_UI_BYTES, PAGES_UI_HASH,
                               (void *)pages_base(), (void *)scratch, 4096u);
}
static void title_cancel(void) { title_at = 0; }

static bool art_preload(uint32_t budget, uintptr_t source, unsigned total) {
    vdp1_vram_partitions_t part;
    vdp1_vram_partitions_get(&part);
    if (total > part.texture_size) fault(61, "MENU VRAM");
    title_vram = (uintptr_t)part.texture_base;
    const uint16_t start = cpu_frt_count_get();
    do {
        unsigned bytes = total - title_at;
        if (bytes > 512u) bytes = 512u;
        volatile uint16_t *dst = (volatile uint16_t *)(title_vram + title_at);
        const uint16_t *src = (const uint16_t *)(source + title_at);
        for (unsigned i = 0; i < bytes/2u; ++i) dst[i] = src[i];
        title_at += bytes;
        if (title_at == total) { title_at = 0; return true; }
    } while ((uint16_t)(cpu_frt_count_get() - start) < budget/2u);
    return false;
}

static bool title_preload(uint32_t budget) { return art_preload(budget, title_cart, FZX_TITLE_BYTES); }
static bool select_preload(uint32_t budget) { return art_preload(budget, title_cart - SELECT_ART_BYTES, SELECT_ART_BYTES); }

static unsigned select_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (!capacity || cursor >= 35u) return 0;
    const unsigned w = select_art[cursor].width, h = select_art[cursor].height;
    if (!w || !h) return 0;
    const bool portrait = cursor >= 33u;
    const uintptr_t palette = title_vram + select_art[cursor].offset;
    const vdp1_cmdt_draw_mode_t mode = { .end_code_disable = 1,
        .color_mode = portrait ? VDP1_CMDT_CM_RGB_32768 : VDP1_CMDT_CM_CLUT_16 };
    memset(span, 0, sizeof(*span));
    vdp1_cmdt_distorted_sprite_set(span);
    vdp1_cmdt_draw_mode_set(span, mode);
    vdp1_cmdt_char_size_set(span, w, h);
    vdp1_cmdt_char_base_set(span, (vdp1_vram_t)(palette + (portrait ? 0u : 32u)));
    if (!portrait) span->cmd_colr = (uint16_t)((palette & 0x7ffffu) >> 3);
    const int width = w * 3 / 2, height = h * 3 / 2;
    span->cmd_xa = span->cmd_xd = 255 - width / 2;
    span->cmd_xb = span->cmd_xc = span->cmd_xa + width - 1;
    span->cmd_ya = span->cmd_yb = 50 - height / 2;
    span->cmd_yc = span->cmd_yd = span->cmd_ya + height - 1;
    return 1;
}



static unsigned title_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < FZX_TITLE_IMAGE_COUNT) return 0;
    const vdp1_cmdt_draw_mode_t mode = { .end_code_disable=1, .color_mode=VDP1_CMDT_CM_RGB_32768 };
    unsigned n = 0;
    for (unsigned i = 0; i < FZX_TITLE_IMAGE_COUNT; ++i) {
        if (i == 2u && (!title_connected || title_ticks < 95u)) continue;
        if (i == 4u && title_connected) continue;
        vdp1_cmdt_t *cmd = &span[n++];
        memset(cmd, 0, sizeof(*cmd));
        vdp1_cmdt_normal_sprite_set(cmd);
        vdp1_cmdt_draw_mode_set(cmd, mode);
        vdp1_cmdt_char_base_set(cmd, (vdp1_vram_t)(title_vram + fzx_title_images[i].offset));
        vdp1_cmdt_char_size_set(cmd, fzx_title_images[i].width, fzx_title_images[i].height);
        cmd->cmd_xa = fzx_title_images[i].left;
        cmd->cmd_ya = fzx_title_images[i].top - 8;
    }
    return n;
}
static const fzx_scn_menu_hooks_t title_hooks = {title_preload, title_cancel, title_span};

static void demo_stop(void) {
    if (!demo) return;
    fzx_e1_driver = saved_driver;
    fzx_session = demo_return_session;
    demo = false;
}
static bool title_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    demo_stop();
    picked_mode = false;
    title_ticks = 0;
#else
static bool title_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    (void)sh2z_arena_alloc(&menu_arena, 512u, 16u);
#endif
    MENU_MUSIC(14u);
    text_dirty = true;
    return true;
}
#if ENG_SND_MENU_TEST
static void menu_test_tick(void) {
    static uint32_t waited;
    const uint32_t cmd = fzx_menu_test[0];
#ifndef FZX_P3_BASELINE
    if (fzx_menu_test[5]) title_ticks = 100u;   /* hold the title's demo timer off while the script tests */
#endif
    if (!cmd) { waited = 0; return; }
    if (cmd & 0x100u) { if (!fzx_menu_test[7]) engine_snd_menu_se(cmd & 0xFFu); fzx_menu_test[0] = 0; ++fzx_menu_test[1]; return; }   /* post one effect */
    if (cmd == 4u) { engine_snd_menu_music(ENG_SND_BGM_NONE); fzx_menu_test[0] = 0; ++fzx_menu_test[1]; return; }   /* music off */
    if (cmd == 6u) {   /* control: the same read with no hold (music playing) */
        uintptr_t scratch = ((uintptr_t)sat_stub_data_end + 31u) & ~(uintptr_t)31u;
        fzx_menu_test[3] = fzx_texture_cd_load("TITLE.PAK", FZX_TITLE_BYTES, FZX_TITLE_HASH, (void *)title_cart, (void *)scratch, 4096u) ? 1u : 2u;
        ++fzx_menu_test[2]; fzx_menu_test[0] = 0; ++fzx_menu_test[1];
        return;
    }
    if (cmd == 7u) {   /* control: a hold that is never released */
        (void)engine_snd_disc_acquire();
        fzx_menu_test[0] = 0; ++fzx_menu_test[1];
        return;
    }
    if (!engine_snd_disc_acquire()) { ++waited; return; }          /* granted: the drive is quiet */
    fzx_menu_test[4] = waited;
    if (cmd == 1u) {
        uintptr_t scratch = ((uintptr_t)sat_stub_data_end + 31u) & ~(uintptr_t)31u;
        fzx_menu_test[3] = fzx_texture_cd_load("TITLE.PAK", FZX_TITLE_BYTES, FZX_TITLE_HASH, (void *)title_cart, (void *)scratch, 4096u) ? 1u : 2u;
        ++fzx_menu_test[2];
    } else if (cmd == 3u) engine_snd_menu_music(15u);
    engine_snd_disc_release();
    fzx_menu_test[0] = 0; ++fzx_menu_test[1]; waited = 0;
}
#endif
static void title_tick(void *u, uint32_t s) {
    (void)u; (void)s;
#if ENG_SND_MENU_TEST
    menu_test_tick();
#endif
#ifndef FZX_P3_BASELINE
    if (!title_connected) return;
    ++title_ticks;
    if (title_ticks >= 80u && (input.edges & (PAD_A | PAD_C | PAD_START))) {
        snd_event(1); if (request(FZX_SCN_MODES, RANK_GOTO)) MENU_SE(62u);
    } else if (input.edges & PAD_B) (void)request(FZX_SCN_RECORDS, RANK_GOTO);
    else if (title_ticks >= 600u) {
        /* Retail cues its demo from the soundtrack and rotates GP/VS cameras.
         * The engine uses a timed one-player demonstration on available courses. */
        static const uint8_t order[] = {3u, 1u, 2u, 4u, 0u, 5u};
        for (unsigned i = 0; i < sizeof(order); ++i) {
            const unsigned course = order[demo_index++ % sizeof(order)];
            const fzx_course_row_t *row = fzx_course_find(course);
            if (!row || !(row->avail & FZX_AVAIL_TA)) continue;
            if (!request(FZX_SCN_LOAD, RANK_GOTO)) break;
            demo_return_session = fzx_session;
            saved_driver = fzx_e1_driver;
            session_defaults();
            fzx_session.course = (uint8_t)course;
            fzx_session.confirmed = 1;
            fzx_e1_driver = 1;
            retry_pending = false;
            demo = true;
            break;
        }
    }
#else
    if (input.edges & PAD_START) { snd_event(1); MENU_SE(62u); (void)request(FZX_SCN_SELECT, RANK_GOTO); }
    else if (input.edges & PAD_B) (void)request(FZX_SCN_RECORDS, RANK_GOTO);
#endif
}
static void title_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
#ifndef FZX_P3_BASELINE
    dbgio_printf("\x1b[H\x1b[2J");
#else
    dbgio_printf("\x1b[H\x1b[2J\n\n\n     F-ZERO X  SATURN ENGINE\n\n     [PLACEHOLDER TITLE]\n\n\n"
                 "     PRESS START\n\n     B: RECORDS\n\n\n\n     ENGINE SCENES LOOP - TEST BUILD\n");
#endif
}

static const char *course_name(uint8_t course) {
#ifndef FZX_P3_BASELINE
    const fzx_course_row_t *row = fzx_course_find(course);
    return row && row->display_key < sizeof(card_names)/sizeof(card_names[0]) ? card_names[row->display_key] : "UNKNOWN";
#else
    static const char *const names[] = {
        "MUTE CITY", "SILENCE", "SAND OCEAN", "DEVIL'S FOREST", "BIG BLUE", "PORT TOWN"
    };
    const fzx_course_row_t *row = fzx_course_find(course);
    return row && row->display_key < sizeof(names) / sizeof(names[0]) ? names[row->display_key] : "UNKNOWN";
#endif
}

static const char *cup_name(unsigned cup) {
    static const char *const names[] = { "JACK CUP", "QUEEN CUP", "KING CUP", "JOKER CUP" };
    return cup < 4u ? names[cup] : "CUP";
}

static bool jack_ready(void) {
    return E1_FIELD == 29 && fzx_cup_gp_ready(FZX_CUP_JACK);
}

#if ENG_MODES
static const char *mode_name(unsigned mode) {
    switch (mode) { case FZX_MODE_GP: return "GRAND PRIX"; case FZX_MODE_TA: return "TIME ATTACK";
                    case FZX_MODE_DEATH: return "DEATH RACE"; case FZX_MODE_PRACTICE: return "PRACTICE"; default: return "?"; }
}
#endif
#ifndef FZX_P3_BASELINE
static uint8_t mode_cursor, ending_slot, ending_place;
/* The mode board's signs (GP, Time Attack, Death Race, VS Battle, Practice, Options) and the menu mode each one starts.
 * Grand Prix and Time Attack have always run from the board; with the modes (ENG_MODES) Death Race and Practice run too, so
 * the confirm path admits every mode the race path runs (Versus and Options stay as they are). Death Race has the one course
 * of its own, so its sign goes straight to the machine grid. */
static unsigned board_mode(unsigned cursor_) {
#if ENG_MODES
    static const uint8_t mode[5] = { FZX_MODE_GP, FZX_MODE_TA, FZX_MODE_DEATH, FZX_MODE_VS, FZX_MODE_PRACTICE };
    return cursor_ < 5u ? mode[cursor_] : FZX_MODE_TA;
#else
    return cursor_;
#endif
}
static unsigned board_sign(unsigned menu_mode) {
#if ENG_MODES
    return menu_mode == FZX_MODE_PRACTICE ? 4u : (menu_mode <= FZX_MODE_DEATH ? menu_mode : 1u);
#else
    return menu_mode ? 1u : 0u;
#endif
}
static bool board_open(unsigned cursor_) {
    if (cursor_ == 1u) return true;
    if (cursor_ == 0u) return jack_ready();
#if ENG_MODES
    if (cursor_ == 2u || cursor_ == 4u) return jack_ready();
#endif
    return false;
}
static bool board_direct(unsigned cursor_) {
#if ENG_MODES
    return cursor_ == 2u;
#else
    (void)cursor_; return false;
#endif
}
static void grid_home(void);
static bool ending_page_ready, browsing_courses;
static uint8_t cup_cursor, round_cursor;
_Static_assert(CUP_UI_BYTES <= PAGES_UI_BYTES, "cup board must fit the menu cache");

enum menu_bank_id { BANK_PAGES, BANK_CUPS, BANK_GRID, BANK_SETTINGS, BANK_EMPTY };
static enum menu_bank_id loaded_bank;
/* Each preload owns the released menu arena. Run its checked CD loader on
 * a private stack in that arena so polling a seek or filling a bank yields
 * to the scene manager. The CD hook runs only between sector transfers. */
static fiber_t bank_reader;
static struct {
    const char *file;
    uint32_t file_bytes, offset, bytes, hash;
    uint16_t start;
    bool active, done, range;
} bank_read;

static void *bank_stack(size_t alignment, size_t bytes) {
    return alignment <= 16 && bytes <= sizeof(menu_heap) / 2 ? menu_heap + sizeof(menu_heap) / 2 : NULL;
}
static void bank_stack_free(void *stack) { (void)stack; }
static void bank_yield(void) {
    if ((uint16_t)(cpu_frt_count_get() - bank_read.start) >= 3000u) fiber_yield(NULL);
}
static void bank_read_entry(void) {
    void *scratch = (void *)(((uintptr_t)sat_stub_data_end + 31u) & ~(uintptr_t)31u);
    bool ok;
    if (bank_read.range)
        ok = fzx_texture_cd_load_range(bank_read.file, bank_read.file_bytes, bank_read.offset, bank_read.bytes,
                                      bank_read.hash, (void *)pages_base(), scratch, 4096u);
    else
        ok = fzx_texture_cd_load(bank_read.file, bank_read.bytes, bank_read.hash, (void *)pages_base(), scratch, 4096u);
    if (!ok) fault(63, "MENU BANK");
    bank_read.done = true;
    fiber_yield(NULL);
}
static bool bank_step(const char *file, uint32_t file_bytes, uint32_t offset, uint32_t bytes, uint32_t hash, bool range) {
#if ENG_SND_MENU
    if (!engine_snd_disc_acquire()) return false;
#endif
    if (!bank_read.active) {
        bank_read.file = file; bank_read.file_bytes = file_bytes; bank_read.offset = offset;
        bank_read.bytes = bytes; bank_read.hash = hash; bank_read.range = range;
        bank_read.done = false;
        loaded_bank = BANK_EMPTY; /* a cancelled read has already overwritten the old bank */
        fiber_init();
        fiber_stack_allocator_set(bank_stack, bank_stack_free);
        if (fiber_fiber_init(&bank_reader, 4096, bank_read_entry) != 0) fault(63, "MENU STACK");
        bank_read.active = true;
    }
    bank_read.start = cpu_frt_count_get();
    fzx_cd_yield = bank_yield;
    fiber_yield(&bank_reader);
    fzx_cd_yield = NULL;
    if (!bank_read.done) return false;
    bank_read.active = false;
#if ENG_SND_MENU
    engine_snd_disc_release();
#endif
    return true;
}
static bool menu_bank(enum menu_bank_id id) {
    static const char *const names[] = {"PAGESUI.PAK", "CUPUI.PAK", "MACHGRID.PAK"};
    static const uint32_t sizes[] = {PAGES_UI_BYTES, CUP_UI_BYTES, GRID_BYTES};
    static const uint32_t hashes[] = {PAGES_UI_HASH, CUP_UI_HASH, GRID_HASH};
    if (loaded_bank == id) return true;
    if (!bank_step(names[id], sizes[id], 0, sizes[id], hashes[id], false)) return false;
    loaded_bank = id;
    return true;
}

static void sprite(vdp1_cmdt_t *cmd, unsigned at, unsigned w, unsigned h, int x, int y) {
    const vdp1_cmdt_draw_mode_t mode = { .end_code_disable = 1, .color_mode = VDP1_CMDT_CM_RGB_32768 };
    memset(cmd, 0, sizeof(*cmd));
    vdp1_cmdt_normal_sprite_set(cmd);
    vdp1_cmdt_draw_mode_set(cmd, mode);
    vdp1_cmdt_char_base_set(cmd, (vdp1_vram_t)(title_vram + at));
    vdp1_cmdt_char_size_set(cmd, w, h);
    cmd->cmd_xa = x;
    cmd->cmd_ya = y;
}
static void ui_sprite(vdp1_cmdt_t *cmd, unsigned id, int x, int y) {
    sprite(cmd, menu_sprites[id].at, menu_sprites[id].w, menu_sprites[id].h, x, y);
}
static bool pages_preload(uint32_t budget) { return menu_bank(BANK_PAGES) && art_preload(budget, pages_base(), PAGES_UI_BYTES); }
static unsigned modes_span(vdp1_cmdt_t *span, unsigned capacity) {
    static const uint8_t signs[] = {UI_aMenuSignGpRaceTex, UI_aMenuSignTimeAttackTex,
        UI_aMenuSignDeathRaceTex, UI_aMenuSignVsBattleTex, UI_aMenuSignPracticeTex, UI_aMenuSignOptionsTex};
    static const uint8_t positions[] = {0, 1, 2, 3, 5, 6};
    if (capacity < 2u) return 0;
    unsigned slot = positions[mode_cursor];
    ui_sprite(span, UI_MODE_BOARD, 0, 0);
    ui_sprite(span+1, signs[mode_cursor], 32 + 64*(slot%4), 30 + 91*(slot/4));
    return 2;
}
static unsigned options_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 9u) return 0;
    ui_sprite(span, UI_aOptionsFalconHelmetTex, 32, 0);
    ui_sprite(span+1, UI_aOptionsTex, 112, 18);
    ui_sprite(span+2, UI_aOptionsFalconHelmetTex, 224, 0);
    ui_sprite(span+3, UI_aOptionsVsCom2P3PTex, 24, 70);
    ui_sprite(span+4, UI_aOptionsVsSlotTex, 24, 90);
    ui_sprite(span+5, UI_aOptionsVsHandicapTex, 24, 110);
    ui_sprite(span+6, UI_aOptionsSoundModeTex, 24, 130);
    ui_sprite(span+7, UI_aOptionsAllDataClearTex, 24, 150);
    ui_sprite(span+8, UI_aOptionsExitTex, 24, 184);
    return 9;
}
static bool panel_enter(void *u, uint32_t scene) {
    (void)u;
    if (scene == FZX_SCN_MODES) mode_cursor = (uint8_t)board_sign(fzx_session.menu_mode);
    if (scene != FZX_SCN_ENDING) MENU_MUSIC(scene == FZX_SCN_OPTIONS ? 16u : 15u);
    text_dirty = true;
    return true;
}
static void modes_tick(void *u, uint32_t scene) {
    (void)u; (void)scene;
    if (input.edges & PAD_B) { if (request(FZX_SCN_TITLE, RANK_GOTO)) MENU_SE(16u); return; }
    if (input.repeat & PAD_LEFT) mode_cursor = (mode_cursor + 5u) % 6u;
    else if (input.repeat & PAD_RIGHT) mode_cursor = (mode_cursor + 1u) % 6u;
    else if (input.repeat & (PAD_UP | PAD_DOWN)) {
        static const uint8_t vertical[] = {4, 4, 5, 5, 1, 2};
        mode_cursor = vertical[mode_cursor];
    }
    if (input.repeat & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN)) { text_dirty = true; MENU_SE(30u); }
    if (!(input.edges & (PAD_A | PAD_START))) return;
    if (mode_cursor == 5u) { if (request(FZX_SCN_OPTIONS, RANK_GOTO)) MENU_SE(62u); }
    else if (board_open(mode_cursor)) {
        if (board_direct(mode_cursor)) {
            if (request(FZX_SCN_MACHINE_GRID, RANK_GOTO)) { MENU_SE(62u); MENU_SE(33u); grid_home(); }
        } else if (request(FZX_SCN_CUPS, RANK_GOTO)) {
            MENU_SE(62u); MENU_SE(33u);
            cup_cursor = fzx_session.course < 24u ? fzx_session.course / 6u : 0u;
            round_cursor = fzx_session.course < 24u ? fzx_session.course % 6u : 0u;
            browsing_courses = false;
        }
    } else MENU_SE(32u);
}
static unsigned cup_course(void) { return cup_cursor * 6u + round_cursor; }
static bool cups_preload(uint32_t budget) {
    if (!menu_bank(BANK_CUPS)) return false;
    return art_preload(budget, pages_base(), CUP_UI_BYTES);
}
static unsigned cups_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 5u) return 0;
    sprite(span, 0, 320, 224, 0, 0);
    for (unsigned i = 0; i < 4u; ++i) {
        const unsigned sign = i * 2u + (i == cup_cursor);
        sprite(span + 1u + i, 320u*224u*2u + sign*64u*96u*2u, 64, 96,
               23 + 70*(int)i, browsing_courses ? 29 : 77);
    }
    return 5;
}
/* The stationary C8 grid is shared. Each selection adds only the source
 * pixels that differ (portrait, miniature highlight, grades and name). */
_Static_assert(GRID_BYTES <= PAGES_UI_BYTES, "machine grid exceeds the shared cartridge bank");
_Static_assert(GRID_MAX_SPRITES + 2 <= FZX_SCN_MENU_SPAN, "machine grid exceeds the menu list");
static uint8_t grid_slot, grid_pick;
static unsigned grid_entry = 26u;
#if GRID_SLOT_COUNT == 32
_Static_assert(SETTINGS_BANK_COUNT == 32u, "rebake both guest menu banks");
#endif
static bool from_grid, grid_uploaded;
static void grid_home(void) {
    grid_slot = 0;
    for (unsigned i = 0; i < sizeof(grid_identity); ++i)
        if (grid_identity[i] == fzx_session.machine_id) grid_slot = i;
}
static unsigned grid_run_at, grid_pixels;
typedef struct { uint16_t units, x, y; uint8_t width8, height; } grid_patch_t;
_Static_assert(sizeof(grid_patch_t) == 8, "grid descriptor layout");
_Static_assert(SETTINGS_MAX_COMMANDS <= FZX_SCN_MENU_SPAN, "settings command budget");
_Static_assert(SETTINGS_MAX_BYTES <= PAGES_UI_BYTES, "settings exceed the shared cartridge bank");
static uint8_t cached_settings_id;
static unsigned settings_index(void) {
    return grid_pick >= 33u ? 30u + grid_pick - 33u : grid_pick;
}
static bool native_settings(void) {
    return from_grid && settings_index() < sizeof(settings_banks)/sizeof(settings_banks[0]);
}
static bool settings_preload(uint32_t budget) {
    if (!native_settings()) return select_preload(budget);
    const settings_bank_t *bank = &settings_banks[settings_index()];
    if (loaded_bank != BANK_SETTINGS || cached_settings_id != grid_pick) {
        if (!bank_step("SETTINGS.PAK", SETTINGS_FILE_BYTES, bank->offset, bank->bytes, bank->hash, true))
            return false;
        cached_settings_id = grid_pick;
        loaded_bank = BANK_SETTINGS;
    }
    return art_preload(budget, pages_base(), bank->descriptors);
}
static unsigned settings_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (!native_settings()) return select_span(span, capacity);
    const settings_bank_t *bank = &settings_banks[settings_index()];
    const unsigned first = bank->first[select_skin], end = bank->first[select_skin+1];
    if (capacity < 2u + end - first) return 0;
    sprite(span, 0, 320, 224, 0, 0);
    const grid_patch_t *patch = (const grid_patch_t *)(pages_base() + bank->descriptors);
    for (unsigned i = first; i < end; ++i)
        sprite(span+1+i-first, patch[i].units*8u, patch[i].width8*8u, patch[i].height, patch[i].x, patch[i].y);
    const unsigned step = (unsigned)(select_balance * 128.f + 0.5f);
    sprite(span+1+end-first, 320u*224u*2u + select_skin*16u*11u*2u, 16, 11, 154 + (int)step, 78);
    return 2 + end - first;
}
static const fzx_scn_menu_hooks_t select_hooks = {settings_preload, title_cancel, settings_span};
static void grid_cancel(void) {
    title_cancel();
    grid_uploaded = false;
    grid_run_at = grid_pixels = 0;
}
static bool grid_preload(uint32_t budget) {
    if (!menu_bank(BANK_GRID)) return false;
    if (!grid_uploaded) {
        vdp1_vram_partitions_t part;
        vdp1_vram_partitions_get(&part);
        if (GRID_ART_BYTES + 320u*224u*2u > part.texture_size) fault(61, "GRID VRAM");
        grid_uploaded = art_preload(budget, pages_base(), GRID_ART_BYTES);
        return false;
    }
    const uint16_t *runs = (const uint16_t *)(pages_base() + GRID_BACKGROUND_AT);
    volatile uint16_t *pixels = (volatile uint16_t *)(title_vram + GRID_ART_BYTES);
    const uint16_t start = cpu_frt_count_get();
    do {
        const unsigned end = grid_pixels + runs[grid_run_at++];
        const uint16_t color = runs[grid_run_at++];
        while (grid_pixels < end) pixels[grid_pixels++] = color;
        if (grid_pixels == 320u*224u) { grid_cancel(); return true; }
    } while ((uint16_t)(cpu_frt_count_get() - start) < budget/2u);
    return false;
}

static unsigned grid_span(vdp1_cmdt_t *span, unsigned capacity) {
    const unsigned scrolled = grid_slot >= 30u;
    const unsigned layers = 1u + scrolled;
    unsigned first = grid_first[grid_slot], end = grid_first[grid_slot+1];
    if (end - first + layers > capacity) return 0;
    sprite(span, GRID_ART_BYTES, 320, 224, 0, 0);
    if (scrolled) {
        sprite(span+1, GRID_ART_BYTES + 640u*63u, 320, 136, 0, 29);
    }
#if GRID_COMPACT_PATCHES
    typedef struct { uint16_t lut8, texture8; uint8_t x, y, width8, height; } grid_lut_patch_t;
    _Static_assert(sizeof(grid_lut_patch_t) == 8, "compact grid descriptor layout");
#else
    typedef struct { uint16_t lut8, texture8, x, y; uint8_t width8, height; } grid_lut_patch_t;
    _Static_assert(sizeof(grid_lut_patch_t) == 10, "grid LUT descriptor layout");
#endif
    const grid_lut_patch_t *patches = (const void *)(pages_base() + GRID_ART_BYTES);
    const vdp1_cmdt_draw_mode_t mode = {.end_code_disable=1, .color_mode=VDP1_CMDT_CM_CLUT_16};
    for (unsigned i = first; i < end; ++i) {
        const grid_lut_patch_t *p = &patches[i];
        vdp1_cmdt_t *cmd = &span[layers+i-first];
        sprite(cmd, p->texture8*8u, p->width8*8u, p->height, GRID_COMPACT_PATCHES ? 8u*p->x : p->x, p->y);
        if (p->lut8 == UINT16_MAX) continue;
        vdp1_cmdt_draw_mode_set(cmd, mode);
        cmd->cmd_colr = ((title_vram + p->lut8*8u) & 0x7ffffu) >> 3;
    }
    return layers + end - first;
}
static const fzx_scn_menu_hooks_t grid_hooks = {grid_preload, grid_cancel, grid_span};
static void grid_tick(void *u, uint32_t scene) {
    (void)u; (void)scene;
    if (input.edges & PAD_B) { if (request(board_direct(mode_cursor) ? FZX_SCN_MODES : FZX_SCN_CUPS, RANK_GOTO)) MENU_SE(16u); return; }
    const unsigned previous = grid_slot;
    const bool guest_cells = sizeof(grid_identity) > 30u;
    if (input.repeat & (PAD_LEFT | PAD_RIGHT))
        grid_slot = guest_grid_move(grid_slot, input.repeat & PAD_LEFT ? GRID_LEFT : GRID_RIGHT,
                                    guest_cells, &grid_entry);
    if (input.repeat & (PAD_UP | PAD_DOWN))
        grid_slot = guest_grid_move(grid_slot, input.repeat & PAD_UP ? GRID_UP : GRID_DOWN,
                                    guest_cells, &grid_entry);
    if (previous != grid_slot) { MENU_SE(30u); text_dirty = true; }
    uint8_t pick = grid_identity[grid_slot];
    if (input.edges & PAD_Y) {
        if (machine_allowed(33)) pick = 33;
        else if (machine_allowed(34)) pick = 34;
        else { MENU_SE(32u); return; }
        if (guest_cells) {
            if (grid_slot < 30u) grid_entry = grid_slot;
            grid_slot = 30u + pick - 33u;
            text_dirty = true;
        }
    } else if (!(input.edges & (PAD_A | PAD_C | PAD_START))) return;
    if (!machine_allowed(pick)) { MENU_SE(32u); return; }
    if (request(FZX_SCN_SELECT, RANK_GOTO)) { MENU_SE(33u); grid_pick = pick; from_grid = true; picked_mode = true; }
}
static void cups_tick(void *u, uint32_t scene) {
    (void)u; (void)scene;
    if (input.edges & PAD_B) {
        if (browsing_courses || request(FZX_SCN_MODES, RANK_GOTO)) MENU_SE(16u);
        browsing_courses = false;
        text_dirty = true;
        return;
    }
    if (input.repeat & (PAD_LEFT | PAD_RIGHT)) {
        uint8_t *position = browsing_courses ? &round_cursor : &cup_cursor;
        unsigned count = browsing_courses ? 6u : 4u;
        MENU_SE(30u);
        *position = (*position + ((input.repeat & PAD_LEFT) ? count - 1u : 1u)) % count;
        text_dirty = true;
    }
    if (!(input.edges & (PAD_A | PAD_START))) return;
    if (cup_cursor == 3u && !joker_open()) { MENU_SE(32u); return; }
    if (mode_cursor && !browsing_courses) {
        MENU_SE(33u);
        browsing_courses = true;
        round_cursor = 0;
        text_dirty = true;
        return;
    }
    if ((mode_cursor && course_ok(cup_course(), board_mode(mode_cursor))) ||
        (!mode_cursor && E1_FIELD == 29 && fzx_cup_gp_ready(cup_cursor))) {
        if (request(FZX_SCN_MACHINE_GRID, RANK_GOTO)) { MENU_SE(33u); grid_home(); }
    } else MENU_SE(32u);
}
static void cups_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    dbgio_printf("\x1b[H\x1b[2J");
    if (browsing_courses) {
        if (!course_ok(cup_course(), board_mode(mode_cursor))) dbgio_printf("\x1b[27;15HUNAVAILABLE");
    } else if ((cup_cursor == 3u && !joker_open()) ||
               (!mode_cursor && !fzx_cup_gp_ready(cup_cursor))) dbgio_printf("\x1b[27;15HUNAVAILABLE");
}
static const fzx_scn_menu_hooks_t cups_hooks = {cups_preload, title_cancel, cups_span};
static void options_tick(void *u, uint32_t scene) {
    (void)u; (void)scene;
    if (input.edges & (PAD_A | PAD_B | PAD_START)) (void)request(FZX_SCN_MODES, RANK_GOTO);
}
static void modes_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    dbgio_printf("\x1b[H\x1b[2J");
    if (mode_cursor != 5u && !board_open(mode_cursor))
        dbgio_printf("\x1b[27;15HUNAVAILABLE");
}
static void options_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    dbgio_printf("\x1b[H\x1b[2J\x1b[10;23HUNAVAILABLE\x1b[13;23HUNAVAILABLE\x1b[15;23HUNAVAILABLE\x1b[18;23H%s\x1b[20;23HUNAVAILABLE\x1b[24;23HA / B",
                 ENG_SND ? "STEREO" : "SOUND OFF");
}
static const fzx_scn_menu_hooks_t modes_hooks = {pages_preload, title_cancel, modes_span};
static const fzx_scn_menu_hooks_t options_hooks = {pages_preload, title_cancel, options_span};
#endif

static bool select_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    (void)sh2z_arena_alloc(&menu_arena, 1024u, 16u);
#ifndef FZX_P3_BASELINE
    cursor = from_grid ? grid_pick : (machine_allowed(fzx_session.machine_id) ? fzx_session.machine_id : 0);
    select_skin = native_settings() ? 0u : 1u;
    if (native_settings() && cursor < 30u && fzx_session.confirmed && fzx_session.machine_id == cursor)
        select_skin = fzx_session.skin & 3u;
    memcpy(&select_balance, &fzx_session.slider_bits, sizeof(select_balance));
#else
    cursor = 0;
    for (unsigned i = 0; i < MACHINE_COUNT; ++i) if (machines[i].id == fzx_session.machine_id) cursor = i;
#endif
    select_mode = jack_ready() ? fzx_session.menu_mode : 1u;
    MENU_MUSIC(15u);
#ifndef FZX_P3_BASELINE
    if (picked_mode) {
        select_mode = (uint8_t)board_mode(mode_cursor);
    }
#endif
    select_difficulty = !select_mode && !FZX_CUP_DIAG_CATALOG ? 1u : fzx_session.difficulty;
#if ENG_MODES && !defined(FZX_P3_BASELINE)
    if (picked_mode && (select_mode == FZX_MODE_PRACTICE || select_mode == FZX_MODE_DEATH)) select_difficulty = 1u; /* Standard; Death Race forces Master itself */
#endif
    course_cursor = course_ok(fzx_session.course, select_mode) ? fzx_session.course : fzx_course_step(fzx_session.course, 1, mode_avail(select_mode));
#ifndef FZX_P3_BASELINE
    if (picked_mode) {
#if ENG_MODES
        if (select_mode == FZX_MODE_DEATH) course_cursor = fzx_course_step(FZX_COURSE_NONE, 1, mode_avail(FZX_MODE_DEATH));
        else
#endif
        course_cursor = select_mode ? cup_course() : fzx_cup_def(cup_cursor)->course[0];
        picked_mode = false;
    }
#endif
    text_dirty = true;
    return true;
}
static void select_tick(void *u, uint32_t s) {
    (void)u; (void)s;
#ifndef FZX_P3_BASELINE
    if (from_grid && (input.edges & PAD_B)) {
        if (request(FZX_SCN_MACHINE_GRID, RANK_GOTO)) MENU_SE(16u);
        return;
    }
    if (input.edges & PAD_Y) {
        if (request(FZX_SCN_MODES, RANK_GOTO)) MENU_SE(16u);
        return;
    }
#endif
    const uint32_t probe = POKED(fzx_scn_probe);
    if (probe & 0x100u) {
        /* Capture check: can identity `probe & 0xFF` be selected, and would LOAD admit it? */
        const uint32_t id = probe & 0xFFu;
        const fzx_session_t keep = fzx_session;
        const bool sel = session_edit(id, course_cursor);
        fzx_session = keep;
        fzx_scn_report[14] = 0x100u | (sel ? 1u : 0u) | (id << 16);
        fzx_scn_report[15] = (machine_allowed(id) && fzx_closeup_has_family(id)) ? 1u : 0u;
        POKED(fzx_scn_probe) = 0;
    } else if (probe & 0x8000u) {
        /* Capture check: can course `probe & 0xFF` be confirmed in this mode? */
        const uint32_t id = probe & 0xFFu;
        const fzx_session_t keep = fzx_session;
        const bool sel = session_edit(fzx_session.machine_id, id);
        fzx_session = keep;
        fzx_scn_report[14] = 0x8000u | (sel ? 1u : 0u) | (id << 16);
        POKED(fzx_scn_probe) = 0;
    }
    bool edit_course = true;
#ifndef FZX_P3_BASELINE
    edit_course = !from_grid;
#endif
#if ENG_MODES
    if (probe & 0x400u) {
        /* Script hook (claude/modes): mode (bits 4..7) and class (bits 0..1) under the cursor, if the mode runs. */
        const uint32_t m = (probe >> 4) & 0xFu;
        if (jack_ready() && fzx_mode_rules(m)) {
            select_mode = (uint8_t)m;
            select_difficulty = (uint8_t)(probe & 3u);
            course_cursor = course_ok(course_cursor, m) ? course_cursor
                          : (fzx_mode_rules(m)->cup ? fzx_cup_def(FZX_CUP_JACK)->course[0]
                                                    : fzx_course_step(FZX_COURSE_NONE, 1, mode_avail(m)));
            text_dirty = true;
        }
        POKED(fzx_scn_probe) = 0;
    }
    if (probe & 0x4000u) {
        /* Capture check (claude/modes; 0x800 is the manager's preload control, which consumes it first): clear cup (bits 4..5) on class (bits 0..1) with the cursor's machine, then report
         * [14] = 0x4000 | result | unlock level << 8 | credits due << 12 | the Master offer << 13. */
        const fzx_rec_result_t r = fzx_records_cup_clear((uint8_t)(probe & 3u), (uint8_t)((probe >> 4) & 3u), (uint16_t)cursor);
        fzx_scn_report[14] = 0x4000u | (uint32_t)r | (fzx_records_unlock_level() << 8) | (fzx_records_credits_due() ? 0x1000u : 0u) |
                             (fzx_records_class_open(3u) ? 0x2000u : 0u);
        POKED(fzx_scn_probe) = 0;
    }
    if (edit_course && (input.edges & PAD_C) && jack_ready()) {
        /* C walks the modes the race path runs: Time Attack, Grand Prix, Practice, Death Race. */
        static const uint8_t walk[4] = { FZX_MODE_TA, FZX_MODE_GP, FZX_MODE_PRACTICE, FZX_MODE_DEATH };
        unsigned at = 0;
        for (unsigned i = 0; i < 4u; ++i) if (walk[i] == select_mode) at = i;
        select_mode = walk[(at + 1u) % 4u];
        if (!mode_picks_class(select_mode) && select_mode != FZX_MODE_DEATH) select_difficulty = 1u; /* Standard */
        course_cursor = fzx_mode_rules(select_mode)->cup ? fzx_cup_def(FZX_CUP_JACK)->course[0]
                                                         : fzx_course_step(FZX_COURSE_NONE, 1, mode_avail(select_mode));
        text_dirty = true;
    }
    if (edit_course && mode_picks_class(select_mode) && ((fzx_mode_rules(select_mode)->cup && (input.repeat & (PAD_LEFT | PAD_RIGHT))) ||
                                          (!fzx_mode_rules(select_mode)->cup && (input.edges & PAD_START)))) {
        /* Master is offered once every cup is cleared on Expert (common.c gUnlockableLevel >= 2). */
        do select_difficulty = (select_difficulty + ((input.repeat & PAD_LEFT) ? 3u : 1u)) % 4u;
        while (!fzx_records_class_open(select_difficulty));
        text_dirty = true;
    }
    if (edit_course && !fzx_mode_rules(select_mode)->cup && (input.repeat & (PAD_LEFT | PAD_RIGHT))) {
#else
    if (edit_course && (input.edges & PAD_C) && jack_ready()) {
        select_mode ^= 1u;
        if (!select_mode && !FZX_CUP_DIAG_CATALOG) select_difficulty = 1u; /* Standard */
        course_cursor = select_mode ? fzx_course_step(FZX_COURSE_NONE, 1, FZX_AVAIL_TA)
                                              : fzx_cup_def(FZX_CUP_JACK)->course[0];
        text_dirty = true;
    }
    if (edit_course && FZX_CUP_DIAG_CATALOG && !select_mode && (input.repeat & (PAD_LEFT | PAD_RIGHT))) {
        select_difficulty = (select_difficulty + ((input.repeat & PAD_LEFT) ? 3u : 1u)) % 4u;
        text_dirty = true;
    }
    if (edit_course && select_mode && (input.repeat & (PAD_LEFT | PAD_RIGHT))) {
#endif
        const uint8_t c = fzx_course_step(course_cursor, (input.repeat & PAD_LEFT) ? -1 : 1, mode_avail(select_mode));
        if (c != FZX_COURSE_NONE && c != course_cursor) { course_cursor = c; text_dirty = true; MENU_SE(30u); }
    }
    if (probe & 0x200u) {
        /* Script hook (claude/courses): course `probe & 0xFF` under the cursor, if the mode lists it. */
        const uint8_t c = (uint8_t)(probe & 0xFFu);
        if (course_ok(c, select_mode)) course_cursor = c;
        text_dirty = true;
        POKED(fzx_scn_probe) = 0;
    }
#ifndef FZX_P3_BASELINE
    if (from_grid && !native_settings() && cursor >= 33u && (input.repeat & (PAD_UP | PAD_DOWN))) {
        unsigned other = cursor == 33u ? 34u : 33u;
        if (machine_allowed(other)) { cursor = other; MENU_SE(30u); }
        text_dirty = true;
    } else if (!from_grid && (input.repeat & (PAD_UP | PAD_DOWN))) {
        do {
            cursor = (cursor + ((input.repeat & PAD_DOWN) ? 1u : 34u)) % 35u;
        } while (!machine_allowed(cursor));
        text_dirty = true;
        MENU_SE(30u);
    }
    #ifdef SETTINGS_BANK_COUNT
    const unsigned paints = native_settings() ? settings_paint_count[settings_index()] : 0u;
#else
    const unsigned paints = native_settings() ? 4u : 0u;
#endif
    if (paints > 1u) {
        if (input.edges & (PAD_R | PAD_L)) MENU_SE(30u);
        if (input.edges & PAD_R) select_skin = (select_skin + 1u) % paints;
        else if (input.edges & PAD_L) select_skin = (select_skin + paints - 1u) % paints;
    }
    float previous = select_balance;
    if (input.edges & PAD_X) select_balance = 0;
    else if (input.edges & PAD_Z) select_balance = 1;
    else if (input.held & (native_settings() ? PAD_LEFT : PAD_L)) select_balance -= 1.f/128.f;
    else if (input.held & (native_settings() ? PAD_RIGHT : PAD_R)) select_balance += 1.f/128.f;
    if (select_balance < 0) select_balance = 0;
    if (select_balance > 1) select_balance = 1;
#if ENG_SND_MENU
    if (previous != select_balance) {
        text_dirty = true;
        if ((int)(previous * 10.f) != (int)(select_balance * 10.f)) MENU_SE(22u); /* the original: each tenth crossed */
    }
#else
    if (previous != select_balance) text_dirty = true;
#endif
    if (input.edges & PAD_A) {
        if (session_edit(cursor, course_cursor)) { snd_event(2); MENU_SE(62u); MENU_SE(33u); retry_pending = false; (void)request(FZX_SCN_LOAD, RANK_GOTO); }
#if ENG_SND_MENU
        else MENU_SE(32u);
#endif
#else
    uint32_t n = 0, visible[MACHINE_COUNT];
    for (unsigned i = 0; i < MACHINE_COUNT; ++i) if (machine_allowed(machines[i].id)) visible[n++] = i;
    unsigned at = 0;
    for (unsigned i = 0; i < n; ++i) if (visible[i] == cursor) at = i;
    if (input.repeat & PAD_DOWN) { at = (at + 1u) % n; text_dirty = true; }
    if (input.repeat & PAD_UP) { at = (at + n - 1u) % n; text_dirty = true; }
    cursor = visible[at];
    if (input.edges & PAD_A) {
        if (session_edit(machines[cursor].id, course_cursor)) { snd_event(2); MENU_SE(62u); MENU_SE(33u); retry_pending = false; (void)request(FZX_SCN_LOAD, RANK_GOTO); }
#if ENG_SND_MENU
        else MENU_SE(32u);
#endif
#endif
#if ENG_SND_MENU
    } else if (input.edges & PAD_B) { MENU_SE(16u); (void)request(FZX_SCN_TITLE, RANK_GOTO); }
#else
    } else if (input.edges & PAD_B) (void)request(FZX_SCN_TITLE, RANK_GOTO);
#endif
}
static void select_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
#ifndef FZX_P3_BASELINE
    if (native_settings()) { dbgio_printf("\x1b[H\x1b[2J"); return; }
    if (from_grid) {
        const fzx_machine_grade_t g = fzx_machine_grade(cursor);
        dbgio_printf("\x1b[H\x1b[2J\n\n   MACHINE SETTINGS\x1b[12;4H%s\n", machine_name(cursor));
        dbgio_printf("   BODY %c   BOOST %c   GRIP %c\n   %u KG\n", g.body, g.boost, g.grip, g.weight);
        if (cursor >= 33u) dbgio_printf("   UP/DOWN: GUEST\n");
        dbgio_printf("\n   ENGINE BALANCE  %u%%\n   L/R: ADJUST    X/Z: MIN/MAX\n\n   A: RACE    B: MACHINE GRID\n",
                     (unsigned)(select_balance * 100.f + 0.5f));
        return;
    }
#endif
    static const char *const levels[] = { "NOVICE", "STANDARD", "EXPERT", "MASTER" };
    dbgio_printf("\x1b[H\x1b[2J\n\n   RACE SELECT\n\n");
#if ENG_MODES
    if (!fzx_mode_rules(select_mode)->cup)
        dbgio_printf("   %s\n   COURSE  < %s >\n", mode_name(select_mode), course_name(course_cursor));
    else
        dbgio_printf("   %s   %s\n", mode_name(select_mode), cup_name(course_cursor / 6u));
    if (mode_picks_class(select_mode))
        dbgio_printf("   CLASS   < %s >%s\n", levels[select_difficulty], fzx_mode_rules(select_mode)->cup ? "" : "  START");
    else if (select_mode == FZX_MODE_GP)
        dbgio_printf("   CLASS   %s\n", levels[1]);
    else if (select_mode == FZX_MODE_DEATH)
        dbgio_printf("   CLASS     MASTER\n");
#else
    if (select_mode)
        dbgio_printf("   TIME ATTACK\n   COURSE  < %s >\n", course_name(course_cursor));
    else
        dbgio_printf(FZX_CUP_DIAG_CATALOG ? "   GRAND PRIX   JACK CUP\n   CLASS   < %s >\n"
                                       : "   GRAND PRIX   JACK CUP\n   CLASS   %s\n", levels[select_difficulty]);
#endif
    if (jack_ready()) dbgio_printf("   C: CHANGE MODE\n");
#ifndef FZX_P3_BASELINE
    dbgio_printf("   Y: MODE MENU\n");
    fzx_machine_grade_t grade = fzx_machine_grade(cursor);
    dbgio_printf("\n   MACHINE %02u   UP/DOWN\n   %s\n", cursor+1u, machine_name(cursor));
    dbgio_printf("\n   BODY %c   BOOST %c   GRIP %c\n   WEIGHT %u KG\n",
                 grade.body, grade.boost, grade.grip, grade.weight);
    dbgio_printf("\n   ENGINE BALANCE   %u%%\n   ACCEL < L / R > TOP SPEED\n   X: MIN    Z: MAX\n",
                 (unsigned)(select_balance * 100.f + 0.5f));
#else
    dbgio_printf("\n   MACHINE (3D PLAYER)\n\n");
    for (unsigned i = 0; i < MACHINE_COUNT; ++i) {
        if (!machine_allowed(machines[i].id)) continue;
        dbgio_printf("   %s %-14s %s\n", i == cursor ? ">" : " ", machines[i].name,
                     fzx_closeup_has_family(machines[i].id) ? "" : "(NO 3D PACK)");
    }
#endif
    dbgio_printf("\n\n   A: RACE   B: BACK\n");
}

#ifndef FZX_P3_BASELINE
/* RECORDS owns only its cursor. The backing tables are shared, read-only here. */
typedef struct { uint8_t course, kind; } records_browser_t;
static records_browser_t *browser;

static bool records_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    browser = sh2z_arena_alloc(&menu_arena, sizeof(*browser), 16u);
    if (!browser) return false;
    const fzx_cup_def_t *jack = fzx_cup_def(FZX_CUP_JACK);
    browser->course = 0;
    for (unsigned i = 0; i < jack->rounds; ++i)
        if (jack->course[i] == fzx_session.course) browser->course = i;
    browser->kind = FZX_REC_TA;
    text_dirty = true;
    return true;
}

static void records_tick(void *u, uint32_t s) {
    (void)u; (void)s;
    if (input.edges & (PAD_B | PAD_START)) {
        (void)request(FZX_SCN_TITLE, RANK_GOTO);
        return;
    }
    unsigned rounds = fzx_cup_def(FZX_CUP_JACK)->rounds;
    if (input.repeat & (PAD_LEFT | PAD_RIGHT)) {
        unsigned step = (input.repeat & PAD_LEFT) ? rounds - 1u : 1u;
        browser->course = (browser->course + step) % rounds;
        text_dirty = true;
    }
    if (input.edges & PAD_C) {
        browser->kind = browser->kind == FZX_REC_TA ? FZX_REC_DEATH_RACE : FZX_REC_TA;
        text_dirty = true;
    }
#else
static bool records_enter(void *u, uint32_t s) { (void)u; (void)s; (void)sh2z_arena_alloc(&menu_arena, 256u, 16u); text_dirty = true; return true; }
static void records_tick(void *u, uint32_t s) {
    (void)u; (void)s;
    if (input.edges & (PAD_B | PAD_START)) (void)request(FZX_SCN_TITLE, RANK_GOTO);
#endif
}
#ifndef FZX_P3_BASELINE

static void records_line(const fzx_rec_time_t *entry) {
    if (entry->ms >= FZX_REC_MAX_TIMER) {
        dbgio_printf("  --\n");
        return;
    }
    unsigned ms = entry->ms;
    dbgio_printf(" %u:%02u.%03u  %.3s  %s\n", ms / 60000u, ms / 1000u % 60u,
                 ms % 1000u, entry->name, machine_name(entry->machine_id));
}

static void records_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    const unsigned course = fzx_cup_def(FZX_CUP_JACK)->course[browser->course];
    dbgio_printf("\x1b[H\x1b[2J\n  RECORDS    %s\n\n  < %s >\n\n",
                 browser->kind == FZX_REC_TA ? "TIME ATTACK" : "DEATH RACE", course_name(course));
    if (browser->kind == FZX_REC_TA) {
        const fzx_rec_course_t *row = fzx_records_course(course);
        for (unsigned i = 0; i < FZX_REC_TOP; ++i) {
            dbgio_printf(" %u", i + 1u);
            records_line(&row->top[i]);
        }
        dbgio_printf("\n BEST LAP\n ");
        records_line(&row->best_lap);
        if (row->max_speed)
            dbgio_printf(" MAX %lu KM/H   %s\n", (unsigned long)row->max_speed,
                         machine_name(row->max_speed_machine_id));
        else dbgio_printf(" MAX SPEED  --\n");
#if ENG_GHOST
        const int ghost_machine = fzx_records_ghost_machine(course);
        if (ghost_machine >= 0) dbgio_printf(" GHOST  %s\n", machine_name((unsigned)ghost_machine));
#endif
    } else {
        dbgio_printf(" BEST TIME\n ");
#if ENG_MODES
        records_line(&fzx_records_get()->death_race[course < 24u ? course : 0u]);
#else
        records_line(&fzx_records_get()->death_race[course]);
#endif
    }
    dbgio_printf("\n LEFT/RIGHT COURSE   C MODE   B BACK\n");
#else
static void records_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    dbgio_printf("\x1b[H\x1b[2J\n\n   [PLACEHOLDER RECORDS]\n\n   (records service not linked yet)\n\n   B: BACK\n");
#endif
}

/* The source name keyboard is ten columns wide. Blanks in its final row
 * are holes, > inserts a space, and < accepts the name. */
static const char name_keys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ'!.,0123456789       >-<";
enum { NAME_COLUMNS = 10, NAME_ROWS = 5, NAME_END = NAME_COLUMNS * NAME_ROWS - 1 };
_Static_assert(sizeof(name_keys) == NAME_END + 2, "name keyboard layout");

typedef struct {
    fzx_rank_t rank;
    fzx_rec_result_t save;
    unsigned key, length;
    char name[4];
    bool editing, standings;
    unsigned first_row;
#if ENG_MODES
    uint8_t cc_due, cc_judged, cc_idle, cc_difficulty, cc_cup;   /* the cup clear of a won cup (written on an idle frame) */
    uint16_t cc_machine;
#endif
} results_ui_t;
static results_ui_t *results;

static void name_move(int dx, int dy) {
    int x = (int)(results->key % NAME_COLUMNS);
    int y = (int)(results->key / NAME_COLUMNS);
    do {
        x = (x + dx + NAME_COLUMNS) % NAME_COLUMNS;
        y = (y + dy + NAME_ROWS) % NAME_ROWS;
        results->key = (unsigned)(y * NAME_COLUMNS + x);
    } while (name_keys[results->key] == ' ');
}

static void name_tick(void) {
    if (!input.repeat && !input.edges) return;
    text_dirty = true;
    if (results->length < 3u) {
        if (input.repeat & PAD_LEFT) name_move(-1, 0);
        if (input.repeat & PAD_RIGHT) name_move(1, 0);
        if (input.repeat & PAD_UP) name_move(0, -1);
        if (input.repeat & PAD_DOWN) name_move(0, 1);
    }
    const char key = name_keys[results->key];
    if (input.edges & (PAD_A | PAD_START)) {
        if (key == '<') {
#if ENG_GHOST
            const uint16_t c0 = cpu_frt_count_get();
            const uint32_t cf0 = video_fields_get();
#endif
            results->save = fzx_records_commit(&fzx_scn_result, results->name);
#if ENG_GHOST
            if (results->rank.place == 1u) (void)fzx_ghost_race_save(&fzx_scn_result); /* queued: results_tick writes one file a frame */
#endif
#if ENG_GHOST
            fzx_scn_commit_ticks = (uint16_t)(cpu_frt_count_get() - c0); /* FRT ticks the name commit held this menu frame (records, then the ghost) */
            { const uint32_t n = fzx_scn_commit_log[0]; if (n < 3u) { fzx_scn_commit_log[1u + 2u * n] = cf0; fzx_scn_commit_log[2u + 2u * n] = video_fields_get(); } fzx_scn_commit_log[0] = n + 1u; }
#endif
            results->editing = false;
            sh2z_scene_input_consume(&input);
        } else if (input.edges & PAD_A) {
            results->name[results->length++] = key == '>' ? ' ' : key;
            if (results->length == 3u) results->key = NAME_END;
        } else {
            results->key = NAME_END;
        }
    } else if (input.edges & PAD_B) {
        results->key = 0;
        if (results->length) {
            char removed = results->name[--results->length];
            results->name[results->length] = 0;
            results->key = (unsigned)(strchr(name_keys, removed == ' ' ? '>' : removed) - name_keys);
        }
    }
}

#if ENG_MODES
/* The clear's backup-RAM write blocks its caller for about 11 ms: RESULTS does it on an idle frame, or on leaving if the player was quicker.
 * Its state lives in the RESULTS arena (static words moved .bss and with it the LOAD timing of the no-cue race-audio images). */
static void cup_clear_commit(void) {
    results->cc_judged = 0u; results->cc_idle = 0u;
    if (results->cc_due) (void)fzx_records_cup_clear(results->cc_difficulty, results->cc_cup, results->cc_machine);
#if ENG_GATE_DRV_POKE
    fzx_gate_cup = 1u | (results->cc_due ? 2u : 0u) | (fzx_records_clears() << 8);
#endif
    results->cc_due = 0u;
}
#endif
static void results_release(void *u, uint32_t s) {
    (void)u; (void)s;
#if ENG_MODES
    if (results && results->cc_judged) cup_clear_commit();
#endif
    /* The retained backdrop goes back with RESULTS: VDP2 to the baseline. */
    if (backdrop) { backdrop = false; *vdp2_regs_get() = baseline_regs; }
    dbgio_printf("\x1b[H\x1b[2J");
    dbgio_flush();
}
static const uint8_t place_points[FZX_ENTRANTS_MAX] = {
    100,93,87,81,76,71,66,62,58,54,50,47,44,41,38,35,33,31,29,27,25,23,22,21,20,19,18,17,16,15
};
static void gp_score(const fzx_classification_t *race, int32_t total[FZX_ENTRANTS_MAX]) {
    for (unsigned p = 0; p < race->count; ++p)
        if (race->row[p].scoring) total[race->row[p].entrant] += place_points[p];
}

static bool gp_ahead(const fzx_cup_t *cup, unsigned a, unsigned b) {
    if (cup->total[a] != cup->total[b]) return cup->total[a] > cup->total[b];
    if (!a || !b) return a == 0;
    return cup->last_place[a] < cup->last_place[b];
}

#ifndef FZX_P3_BASELINE
static void ending_cache(void) {
    const fzx_cup_t *cup = fzx_cup();
    ending_page_ready = false;
    const fzx_cup_def_t *def = fzx_cup_def(cup->cup);
    if (fzx_session.menu_mode || !def || cup->round + 1u != def->rounds ||
        (!cup->difficulty && fzx_session.machine_id < 33u) || fzx_session.machine_id > 34u) return;
    unsigned id = fzx_session.machine_id;
    if (id == 0u && cup->difficulty < 3u) id = 31u;
    else if (id == 31u || id == 32u) ++id;
    if (fzx_session.machine_id >= 33u) id = fzx_session.machine_id + 1u;
    if (id >= ENDING_PAGE_COUNT) return;
    ending_slot = id;
    uintptr_t scratch = ((uintptr_t)sat_stub_data_end + 31u) & ~(uintptr_t)31u;
    ending_page_ready = fzx_texture_cd_load_range("ENDINGS.PAK", ENDINGS_BYTES,
        ending_pages[id].at, ending_pages[id].size, ending_pages[id].hash,
        (void *)fzx_title_cart_limit(), (void *)scratch, 4096u);
    if (!ending_page_ready) fault(62, "ENDING ART");
}
static bool ending_preload(uint32_t budget) {
    if (ending_place == 1u && ending_page_ready)
        return art_preload(budget, fzx_title_cart_limit(), ending_pages[ending_slot].size);
    if (!menu_bank(BANK_PAGES)) return false;
    return art_preload(budget, pages_base()+menu_sprites[UI_aCongratulationsTex].at, 264u*31u*2u);
}
static unsigned ending_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 2u) return 0;
    if (ending_place == 1u && ending_page_ready) {
        sprite(span, 0, 168, 99, 76, 32);
        if (ending_pages[ending_slot].caption) {
            sprite(span+1, ending_pages[ending_slot].caption, 200, 32, 60, 136);
            return 2;
        }
    } else if (ending_place <= 3u) sprite(span, 0, 264, 31, 28, 62);
    else return 0;
    return 1;
}
static const fzx_scn_menu_hooks_t ending_hooks = {ending_preload, title_cancel, ending_span};
static void ending_tick(void *u, uint32_t scene) {
    (void)u; (void)scene;
    if ((input.edges & (PAD_A|PAD_B|PAD_START)) && fzx_cup_intent(FZX_CUP_END, fzx_scn_result.run_id))
        (void)request(FZX_SCN_TITLE, RANK_GOTO);
}
static void ending_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    const fzx_cup_t *cup = fzx_cup();
    dbgio_printf("\x1b[H\x1b[2J\n   %s    FINAL CLASSIFICATION\n", cup_name(cup->cup));
    if (ending_place != 1u || !ending_page_ready) {
        unsigned podium[3] = {FZX_ENTRANTS_MAX, FZX_ENTRANTS_MAX, FZX_ENTRANTS_MAX};
        for (unsigned i = 0; i < cup->last.count; ++i) {
            unsigned id = cup->last.row[i].entrant;
            for (unsigned place = 0; place < 3u; ++place) {
                if (podium[place] == FZX_ENTRANTS_MAX || gp_ahead(cup, id, podium[place])) {
                    for (unsigned j = 2; j > place; --j) podium[j] = podium[j-1];
                    podium[place] = id;
                    break;
                }
            }
        }
        dbgio_printf("\x1b[14;3HPODIUM\n");
        for (unsigned p = 0; p < 3u && podium[p] < FZX_ENTRANTS_MAX; ++p) {
            for (unsigned i = 0; i < cup->entrants.count; ++i) {
                if (cup->entrants.e[i].entrant != podium[p]) continue;
                dbgio_printf("  %u  %-16s %3ld\n", p+1u,
                             machine_name(cup->entrants.e[i].machine_id), (long)cup->total[podium[p]]);
                break;
            }
        }
    }
    dbgio_printf("\x1b[23;3HPLACE %u    %ld PTS\n\n   A: TITLE", ending_place, (long)cup->total[0]);
}
#endif

static void gp_draw(const fzx_cup_t *cup) {
#ifdef FZX_P3_BASELINE
    static const char *const names[] = {
        "BLUE FALCON","GOLDEN FOX","WILD GOOSE","FIRE STINGRAY","WHITE CAT","RED GAZELLE","GREAT STAR",
        "IRON TIGER","DEEP CLAW","TWIN NORITTA","SUPER PIRANHA","MIGHTY HURRICANE","LITTLE WYVERN",
        "SPACE ANGLER","GREEN PANTHER","BLACK BULL","WILD BOAR","ASTRO ROBIN","KING METEOR","QUEEN METEOR",
        "WONDER WASP","HYPER SPEEDER","DEATH ANCHOR","CRAZY BEAR","NIGHT THUNDER","BIG FANG",
        "MIGHTY TYPHOON","MAD WOLF","SONIC PHANTOM","BLOOD HAWK","SUPER FALCON","SUPER STINGRAY",
        "SUPER CAT","ROBOTNIK","METAL SONIC"
    };
#endif
    const fzx_classification_t *race = &cup->last;
    dbgio_printf("\x1b[H\x1b[2J\n %s  %u/6   %s\n", cup_name(cup->cup), cup->round + 1u, course_name(race->course));
    if (race->outcome != FZX_OUT_FINISH) {
        dbgio_printf("\n %s\n", race->outcome == FZX_OUT_QUIT ? "QUIT" : "RETIRED");
        if (cup->state == FZX_CUP_RETIRED)
            dbgio_printf(" SPARES %d    A: RETRY    B: TITLE\n", (int)cup->live.balance);
        else dbgio_printf(" CUP OVER    A: TITLE\n");
        return;
    }
    uint8_t order[FZX_ENTRANTS_MAX];
    for (unsigned i = 0; i < race->count; ++i) {
        unsigned j = i;
        uint8_t id = race->row[i].entrant;
        while (results->standings && j && gp_ahead(cup, id, order[j-1])) {
            order[j] = order[j-1];
            --j;
        }
        order[j] = id;
    }
    dbgio_printf("\n %s\n\n", !results->standings ? "RACE RESULTS" :
                 cup->state == FZX_CUP_FINAL ? "FINAL STANDINGS" : "CUP STANDINGS");
    for (unsigned p = results->first_row; p < race->count && p < results->first_row + 10u; ++p) {
        unsigned id = order[p], machine = 255u;
        for (unsigned i = 0; i < cup->entrants.count; ++i)
            if (cup->entrants.e[i].entrant == id) { machine = cup->entrants.e[i].machine_id; break; }
#ifndef FZX_P3_BASELINE
        const char *name = machine_name(machine);
#else
        const char *name = machine < sizeof(names)/sizeof(names[0]) ? names[machine] : "MACHINE";
#endif
        dbgio_printf(" %2u %c %-16s ", p+1u, id == 0 ? '>' : ' ', name);
        if (results->standings) dbgio_printf("%3ld PTS\n", (long)cup->total[id]);
        else if (!race->row[p].scoring) dbgio_printf("RET\n");
        else dbgio_printf("+%u%s\n", (unsigned)place_points[p], race->row[p].status == FZX_CL_PROJECTED ? " EST" : "");
    }
    dbgio_printf("\n UP/DOWN: PAGE    A: %s\n", !results->standings ? "STANDINGS" :
                 cup->state == FZX_CUP_FINAL ?
#ifdef FZX_P3_BASELINE
                 "TITLE"
#else
                 "ENDING"
#endif
                 : "NEXT COURSE");
}

static bool results_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    results = sh2z_arena_alloc(&menu_arena, sizeof(*results), 16u);
    if (!results) return false;
    memset(results, 0, sizeof(*results));
    if (fzx_cup()->state == FZX_CUP_RACING) {
        if (!fzx_cup_accept(&scn_cls)) return false;
#if ENG_MODES
        if (fzx_cup()->state == FZX_CUP_FINAL) {
            /* A cup won (menus.c: the final round's results with the player first overall) marks its clear and trophy. */
            const fzx_cup_t *cup = fzx_cup();
            bool first = true;
            for (unsigned i = 1; i < cup->entrants.count; ++i) first &= !gp_ahead(cup, i, 0u);
            /* The clear's backup-RAM write blocks the caller for about 11 ms: it waits for an idle RESULTS frame instead of stretching a drawing frame. */
            results->cc_due = first; results->cc_difficulty = cup->difficulty; results->cc_cup = cup->cup; results->cc_machine = cup->entrants.e[0].machine_id; results->cc_judged = 1u;
        }
#endif
        text_dirty = true;
        return true;
    }
    fzx_records_rank(&fzx_scn_result, &results->rank);
    results->editing = results->rank.place != 0;
    if (!results->editing && (results->rank.best_lap || results->rank.max_speed))
        results->save = fzx_records_commit(&fzx_scn_result, NULL);
    text_dirty = true;
    return true;
}
static void results_tick(void *u, uint32_t s) {
    (void)u; (void)s;
#if ENG_GHOST
    {   /* the queued ghost save: one backup-RAM file a manager frame (not one per catch-up step: a write that holds the frame would book more) */
        static uint32_t pumped_at = 0xFFFFFFFFu;
        if (frame_fields != pumped_at) { pumped_at = frame_fields; fzx_ghost_race_pump(); }
    }
#endif
#if ENG_MODES
    if (results->cc_judged && !text_dirty && ++results->cc_idle >= 20u) cup_clear_commit();   /* an idle frame: the page is drawn */
#endif
    if (results->editing) { name_tick(); return; }
    if ((input.edges & PAD_C) && (results->save == FZX_REC_FULL || results->save == FZX_REC_FAILED)) {
        results->save = fzx_records_flush();
        text_dirty = true;
        return;
    }
    if (POKED(fzx_scn_probe) & 0x200u) { /* captures: commit the same run again */
        { const fzx_rec_result_t again = fzx_records_commit(&fzx_scn_result, results->name); fzx_scn_report[14] = 0x200u | (uint32_t)again; }
        POKED(fzx_scn_probe) = 0;
    }
    const fzx_cup_t *cup = fzx_cup();
    if (cup->state != FZX_CUP_IDLE) {
        /* GP: RESULTS writes intents only; the manager resolves LOAD's next course. */
        const uint32_t id = fzx_scn_result.run_id;
        if (cup->state == FZX_CUP_READY) {
            retry_pending = true;
            (void)request(FZX_SCN_LOAD, RANK_GOTO);
            return;
        }
        if ((input.edges & PAD_DOWN) && results->first_row + 10u < cup->last.count) {
            results->first_row += 10u;
            text_dirty = true;
        } else if ((input.edges & PAD_UP) && results->first_row >= 10u) {
            results->first_row -= 10u;
            text_dirty = true;
        }
        if ((input.edges & PAD_A) && cup->last.outcome == FZX_OUT_FINISH && !results->standings) {
            results->standings = true;
            results->first_row = 0;
            text_dirty = true;
            sh2z_scene_input_consume(&input);
        } else if (input.edges & PAD_A) {
            if (cup->state == FZX_CUP_SCORED && fzx_cup_intent(FZX_CUP_NEXT, id)) {
                retry_pending = false;
                (void)request(FZX_SCN_LOAD, RANK_GOTO);
            } else if (cup->state == FZX_CUP_RETIRED && fzx_cup_intent(FZX_CUP_RETRY, id)) {
                retry_pending = true;
                (void)request(FZX_SCN_LOAD, RANK_GOTO);
#ifndef FZX_P3_BASELINE
            } else if (cup->state == FZX_CUP_FINAL) {
                ending_place = 1u;
                for (unsigned i = 1; i < cup->last.count; ++i)
                    if (gp_ahead(cup, i, 0)) ++ending_place;
                (void)request(FZX_SCN_ENDING, RANK_GOTO);
#endif
            } else if (fzx_cup_intent(FZX_CUP_END, id)) (void)request(FZX_SCN_TITLE, RANK_GOTO);
        } else if ((input.edges & PAD_B) && fzx_cup_intent(FZX_CUP_END, id))
            (void)request(FZX_SCN_TITLE, RANK_GOTO);
        return;
    }
    if (input.edges & PAD_A) { snd_event(3); retry_pending = true; ++fzx_scn_report[7]; (void)request(FZX_SCN_LOAD, RANK_GOTO); }
    else if (input.edges & PAD_B) (void)request(FZX_SCN_TITLE, RANK_GOTO);
}
static void results_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    if (fzx_cup()->state != FZX_CUP_IDLE) { gp_draw(fzx_cup()); return; }
    const fzx_run_result_t *r = &fzx_scn_result;
    static const char *const why[4] = { "-", "FINISH", "RETIRE", "QUIT" };
#ifndef FZX_P3_BASELINE
    dbgio_printf("\x1b[H\x1b[2J\n\n   RACE RESULTS\n   %s\n   %s\n\n",
                 machine_name(r->machine_id), why[r->reason & 3u]);
#else
    dbgio_printf("\x1b[H\x1b[2J\n\n   RACE RESULTS\n\n   RUN %lu  %s\n\n", (unsigned long)r->run_id, why[r->reason & 3u]);
#endif
    dbgio_printf("   TIME  %lu'%02lu\"%02lu\n", (unsigned long)(r->race_ms / 60000u), (unsigned long)((r->race_ms / 1000u) % 60u),
                 (unsigned long)((r->race_ms / 10u) % 100u));
    for (unsigned i = 0; i < r->laps_done && i < 3u; ++i)
        dbgio_printf("   LAP %u %lu'%02lu\"%02lu\n", i + 1u, (unsigned long)(r->lap_ms[i] / 60000u),
                     (unsigned long)((r->lap_ms[i] / 1000u) % 60u), (unsigned long)((r->lap_ms[i] / 10u) % 100u));
    dbgio_printf("   MAX SPEED %lu KM/H\n", (unsigned long)r->max_speed);
    if (results->editing) {
        dbgio_printf("\n   PLACE %u   NAME [%s]\n\n", (unsigned)results->rank.place, results->name);
        for (unsigned row = 0; row < NAME_ROWS; ++row) {
            char line[NAME_COLUMNS * 3 + 1];
            for (unsigned col = 0; col < NAME_COLUMNS; ++col) {
                unsigned k = row * NAME_COLUMNS + col;
                line[col * 3] = k == results->key ? '[' : ' ';
                line[col * 3 + 1] = name_keys[k];
                line[col * 3 + 2] = k == results->key ? ']' : ' ';
            }
            line[NAME_COLUMNS * 3] = 0;
            dbgio_printf("   %s\n", line);
        }
        dbgio_printf("\n   A SELECT  B DELETE  START END\n   > SPACE   < ACCEPT\n");
        return;
    }
    static const char *const rec[5] = { "SAVED", "SAVED (NEW)", "NOT SAVED: FULL", "NOT SAVED: FAILED", "ALREADY" };
    const fzx_rec_course_t *c = fzx_records_course(r->course);
    dbgio_printf("\n   RECORD: PLACE %u%s%s  %s\n", (unsigned)results->rank.place, results->rank.best_lap ? " LAP" : "",
                 results->rank.max_speed ? " SPEED" : "", (results->rank.place || results->rank.best_lap || results->rank.max_speed) ? rec[results->save] : "NO CHANGE");
    if (c) for (unsigned i = 0; i < FZX_REC_TOP; ++i) {
        const uint32_t ms = c->top[i].ms;
        if (ms >= FZX_REC_MAX_TIMER) dbgio_printf("   %u --------\n", i + 1u);
        else dbgio_printf("   %u %lu'%02lu\"%02lu %s\n", i + 1u, (unsigned long)(ms / 60000u),
                          (unsigned long)((ms / 1000u) % 60u), (unsigned long)((ms / 10u) % 100u), c->top[i].name);
    }
    if (results->save == FZX_REC_FULL || results->save == FZX_REC_FAILED) dbgio_printf("   C: RETRY SAVE\n");
    if (scn_cls.valid)
        dbgio_printf("   CLASS %u/%u  %08lX\n", (unsigned)scn_cls.player_place, (unsigned)scn_cls.count,
                     (unsigned long)scn_cls.result_hash);
    dbgio_printf("\n   A: RETRY   B: TITLE\n");
}

/* ---- LOAD ------------------------------------------------------------------ */
#define NBG3_MAP 0x25E7E000u /* VDP2_MAP.md: NBG3 map, 64 x 64 one-word cells */
volatile uint32_t fzx_scn_load_cd[8][3];
static uint32_t turn_field, turn_gap_max;
static void *load_cancel[5]; /* GCC __builtin_setjmp buffer (no libc setjmp here) */
static bool load_running;
/* Progress bar: row 15, columns 3..34. It is a function of the card's own VBlank count and nothing else: columns = hooks since the load began
 * against the hooks the previous cold load took (first load: BAR_EST_FIRST), held one short of full while the load runs and full when it is done.
 * It used to follow the CD sectors read at each hook; the sector count at a given field moves by one between two builds of the same game
 * (the block's sector clock against a play command a few cycles apart), which stepped one bar cell two fields apart and failed the
 * race-audio timing row (2026-12-12). Any count sampled from the drive has that edge; the hook count has none. */
#define BAR_ROW 15u
#define BAR_COLS 32u
#define BAR_EST_FIRST 320u /* hooks (2 fields each) of a cold Mute City load, measured 2026-12-12: 313 */
static uint32_t bar_est = BAR_EST_FIRST, bar_drawn;
static bool bar_cold;
#ifdef FZX_P3_BASELINE
static uint16_t bar_on, bar_off;
#else
/* The card's art (generated/loading, tools/engine_loading_art.py) is NBG3 cells in palette 12 from char 0x100 (VDP2 B1 0x62000);
 * the bar frame, its fill states and the spinner frames are composited onto the backdrop offline, so a bar column or a
 * spinner frame is a few map words. */
#define LD_PAL 0xc000u
#define LD_TILE0 0x100u
static bool bar_fin;
static void bar_put(unsigned col, unsigned state) {
    volatile uint16_t *m = (volatile uint16_t *)NBG3_MAP;
    for (unsigned r = 0; r < 3u; ++r)
        m[(LDART_BAR_ROW + r) * 64u + LDART_BAR_COL + col] =
            (uint16_t)(LD_PAL | (LD_TILE0 + ldart_bar[(state * LDART_BAR_COLS + col) * 3u + r]));
}
#endif

static void bar_draw(uint32_t hooks) {
    if (!bar_cold) return; /* a retry keeps the card empty, as before */
    uint32_t n = load_running ? (hooks * BAR_COLS) / bar_est : BAR_COLS;
    if (load_running && n >= BAR_COLS) n = BAR_COLS - 1u;
#ifdef FZX_P3_BASELINE
    volatile uint16_t *row = (volatile uint16_t *)(NBG3_MAP + (BAR_ROW * 64u + 3u) * 2u);
    while (bar_drawn < n) row[bar_drawn++] = bar_on;
#else
    while (bar_drawn < n) { /* the leading column wears the arrow head, the columns behind it the plain fill */
        const unsigned k = bar_drawn++;
        if (k) bar_put(k - 1u, 1u);
        bar_put(k, 2u);
    }
    if (n >= BAR_COLS && !bar_fin) { bar_fin = true; bar_put(BAR_COLS - 1u, 1u); }
#endif
}

void fzx_scn_stamp(unsigned i) {
    if (i >= 8u) return;
    fzx_scn_load_fields[i] = video_fields_get();
    fzx_scn_load_cd[i][0] = fzx_cd_stats[0];
    fzx_scn_load_cd[i][1] = fzx_cd_stats[2];
    fzx_scn_load_cd[i][2] = turn_gap_max;
}

/* The loading screen's turn, called from inside the CD reads (and while they wait):
 * once per field at most it draws the progress bar, reads the pad and, on the soft
 * reset chord, abandons the load. */
static void load_turn(void) {
    const uint32_t now = video_fields_get();
    if (now == turn_field) return;
    const uint32_t gap = now - turn_field;
    if (gap > turn_gap_max) turn_gap_max = gap;
    turn_field = now;
    bool connected;
    const uint32_t pad = read_pad(&connected);
    fzx_scn_report[31] = pad | (connected ? 0x10000u : 0u);
    if ((pad & PAD_CHORD) == PAD_CHORD && load_running) {
        load_running = false;
        __builtin_longjmp(load_cancel, 1);
    }
}
#define SPIN_ROW 13u
#define SPIN_COL 3u
static volatile uint16_t spin_words[4];
static volatile uint32_t spin_fields, spin_phase;
static bool load_done, load_ran, menu_frame_prev;
static uint32_t menu_scene_prev, menu_phase_prev;
volatile uint32_t fzx_scn_gap_at[8]; /* manager frames over two fields: scene << 16 | phase << 8 | fields */

static volatile uint32_t card_updates;
/* VBlank-out: the loading card changes every 2 fields (spinner, progress bar) whatever
 * the CPU is doing in the load. */
static void spin_hook(void) {
    if (++spin_fields % 2u) return;
    spin_phase = (spin_phase + 1u) & 3u;
#ifdef FZX_P3_BASELINE
    *(volatile uint16_t *)(NBG3_MAP + (SPIN_ROW * 64u + SPIN_COL) * 2u) = spin_words[spin_phase];
#else
    volatile uint16_t *m = (volatile uint16_t *)NBG3_MAP;
    for (unsigned i = 0; i < 16u; ++i)
        m[(LDART_SPIN_ROW + i / 4u) * 64u + LDART_SPIN_COL + i % 4u] = (uint16_t)(LD_PAL | (LD_TILE0 + ldart_spin[spin_phase * 16u + i]));
#endif
    bar_draw(spin_fields / 2u);
    ++card_updates;
}

#ifndef FZX_P3_BASELINE
/* Nameplates use the original proportional Font 3, baked as 8x8 cells.
 * The manager's NBG3 map displays them while VDP1 is being reclaimed by RACE.
 * B1 0x7b000..0x7bbff and palette 62 are free in the race map. */
static uint16_t card_saved_colors[16];
static uint16_t card_saved_track_color;
static unsigned card_used;
/* The course-menu Jack preview is solid RGB(192,64,64). Its baked 128x64
 * one-bit still expands into B1 0x7a000..0x7afff, just below the nameplate.
 * Each 8x8 character has 8 source bytes and 16 destination words. */
static bool track_shown;
static void card_track(const uint16_t *card, unsigned map_row, unsigned map_col) {
    static const uint16_t four_pixels[16] = {
        0,1,0x10,0x11,0x100,0x101,0x110,0x111,
        0x1000,0x1001,0x1010,0x1011,0x1100,0x1101,0x1110,0x1111
    };
    volatile uint16_t *color = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 977);
    if (!track_shown) card_saved_track_color = *color;
    track_shown = true;
    *color = card[1];
    const uint8_t *mask = (const uint8_t *)(card + 18);
    volatile uint16_t *tiles = (volatile uint16_t *)VDP2_VRAM_ADDR(3, 0x1a000);
    for (unsigned i = 0; i < 1024u; ++i) {
        const uint8_t row = mask[i];
        tiles[2u*i] = four_pixels[row >> 4];
        tiles[2u*i+1u] = four_pixels[row & 15u];
    }
    volatile uint16_t *map = (volatile uint16_t *)NBG3_MAP;
    for (unsigned i = 0; i < 128u; ++i)
        map[(map_row+i/16u)*64u + map_col+i%16u] = (uint16_t)(0xd000u | (0xd00u+i));
}
static const uint16_t *course_card(unsigned course) {
    return (const uint16_t *)(cards_base() + fzx_cards[course].at);
}
static void card_show(unsigned course, unsigned name_row, unsigned track_row, unsigned track_col, unsigned name_col) {
    if (course >= sizeof(fzx_cards)/sizeof(fzx_cards[0])) return;
    const uint16_t *card = course_card(course);
    const unsigned cols = card[0];
    const uint16_t *cells = card + 18 + 512;
    volatile uint16_t *tiles = (volatile uint16_t *)VDP2_VRAM_ADDR(3, 0x1b000);
    volatile uint16_t *palette = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 992);
    for (unsigned i = 0; i < 16u; ++i) {
        card_saved_colors[i] = palette[i];
        palette[i] = card[2+i];
    }
    card_used = 32u * cols;
    for (unsigned i = 0; i < card_used; ++i) tiles[i] = cells[i];
    volatile uint16_t *map = (volatile uint16_t *)NBG3_MAP;
    for (unsigned i = 0; i < 2u*cols; ++i)
        map[(name_row+i/cols)*64u + (name_col == 0xffu ? (40u-cols)/2u : name_col) + i%cols] = (uint16_t)(0xe000u | (0xd80u+i));
    card_track(card, track_row, track_col);
}
static void card_release(void) {
    if (!track_shown) return;
    volatile uint16_t *palette = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 992);
    for (unsigned i = 0; i < 16u; ++i) if (card_used) palette[i] = card_saved_colors[i];
    *(volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 977) = card_saved_track_color;
    volatile uint16_t *tiles = (volatile uint16_t *)VDP2_VRAM_ADDR(3, 0x1a000);
    for (unsigned i = 0; i < 2048u + card_used; ++i) tiles[i] = 0;
    card_used = 0;
    track_shown = false;
}

/* The loading card's text is Font 3 composed at load entry from the glyph table CARDS.PAK carries (tools/engine_load_cards.py),
 * so the mode, the machine and LOADING wear the course name's lettering. A line is two rows of cells in the card palette (62),
 * char numbers 0x300 + 0x40 per line (VDP2 B1 0x66000..), at most 24 cells wide. */
#define LD_LABEL0 0x300u
#define LD_LABEL_MAX 24u
static uint8_t label_buf[LD_LABEL_MAX * 2u * 32u];
static const uint8_t *label_glyph(const uint8_t *font, unsigned ch) {
    const uint8_t *g = font + 4;
    for (unsigned i = (font[0] << 8) | font[1]; i; --i) {
        if (g[0] == ch) return g;
        g += 4 + 16u * ((g[1] + 1u) / 2u);
    }
    return NULL;
}
static void label_put(unsigned line, const char *text, unsigned row, unsigned col) {
    const uint8_t *font = (const uint8_t *)(cards_base() + FZX_CARDS_FONT_AT);
    const unsigned space = (font[2] << 8) | font[3];
    unsigned x = 0, extent = 0;
    for (const char *t = text; *t; ++t) {
        const uint8_t *g = label_glyph(font, (unsigned char)*t);
        if (!g) { x += space; continue; }
        if (x + g[1] > LD_LABEL_MAX * 8u) break;
        extent = x + g[1];
        x += g[2];
    }
    const unsigned cols = (extent + 7u) / 8u;
    if (!cols) return;
    memset(label_buf, 0, cols * 64u);
    x = 0;
    for (const char *t = text; *t; ++t) {
        const uint8_t *g = label_glyph(font, (unsigned char)*t);
        if (!g) { x += space; continue; }
        if (x + g[1] > LD_LABEL_MAX * 8u) break;
        const unsigned w = g[1], stride = (w + 1u) / 2u;
        for (unsigned y = 0; y < 16u; ++y)
            for (unsigned i = 0; i < w; ++i) {
                const uint8_t byte = g[4 + y * stride + i / 2u];
                const uint8_t v = (uint8_t)((i & 1u ? byte : byte >> 4) & 15u);
                if (!v) continue;
                const unsigned px = x + i, cell = (y / 8u) * cols + px / 8u;
                uint8_t *b = &label_buf[cell * 32u + (y % 8u) * 4u + (px % 8u) / 2u];
                *b |= (px & 1u) ? v : (uint8_t)(v << 4);
            }
        x += g[2];
    }
    volatile uint16_t *dst = (volatile uint16_t *)VDP2_VRAM_ADDR(3, (LD_LABEL0 + line * 0x40u) * 32u);
    for (unsigned i = 0; i < cols * 32u; ++i) dst[i] = (uint16_t)(label_buf[2u * i] << 8 | label_buf[2u * i + 1u]);
    volatile uint16_t *map = (volatile uint16_t *)NBG3_MAP;
    for (unsigned i = 0; i < 2u * cols; ++i)
        map[(row + i / cols) * 64u + col + i % cols] = (uint16_t)(0xe000u | (LD_LABEL0 + line * 0x40u + i));
}
static uint16_t ld_saved_pal[16], ld_saved_outline0;
static bool ld_shown;
/* NBG3 draws colour 0 of a text palette opaque (dbgio's black), so the text palette (62) and the outline's (61) get the backdrop
 * colour as entry 0; card_release puts palette 62 back, ld_release palette 61. */
static void ld_text_backing(void) {
    volatile uint16_t *text = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 992);
    volatile uint16_t *outline = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 976);
    ld_saved_outline0 = *outline;
    *text = *outline = ldart_palette[1];
}
/* The art: palette 12 (CRAM 960..975), the tiles, the backdrop map and the back screen colour, which is the art's colour 1 so
 * the transparent pixels of the text and outline cells match the backdrop. */
static void ld_show(void) {
    volatile uint16_t *pal = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 960);
    for (unsigned i = 0; i < 16u; ++i) { ld_saved_pal[i] = pal[i]; pal[i] = ldart_palette[i]; }
    volatile uint16_t *tiles = (volatile uint16_t *)VDP2_VRAM_ADDR(3, LD_TILE0 * 32u);
    for (unsigned i = 0; i < LDART_TILES * 16u; ++i) tiles[i] = ldart_cells[i];
    volatile uint16_t *map = (volatile uint16_t *)NBG3_MAP;
    for (unsigned y = 0; y < 28u; ++y)
        for (unsigned x = 0; x < 40u; ++x) map[y * 64u + x] = (uint16_t)(LD_PAL | (LD_TILE0 + ldart_map[y * 40u + x]));
    vdp2_scrn_back_color_set(VDP2_VRAM_ADDR(3, 0x01FFFE), RGB1555(1, 1, 1, 3));
    vdp2_regs_get()->bgon |= 0x0800u; /* NBG3 draws colour 0 (N3TPON): the text and outline cells carry the backdrop in palette entry 0 */
    vdp2_sync();
    ld_shown = true;
}
static void ld_release(void) {
    if (!ld_shown) return;
    ld_shown = false;
    volatile uint16_t *pal = (volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 960);
    for (unsigned i = 0; i < 16u; ++i) pal[i] = ld_saved_pal[i];
    *(volatile uint16_t *)VDP2_CRAM_MODE_1_OFFSET(0, 0, 976) = ld_saved_outline0;
    vdp2_scrn_back_color_set(VDP2_VRAM_ADDR(3, 0x01FFFE), RGB1555(1, 0, 0, 0));
    vdp2_regs_get()->bgon &= (uint16_t)~0x0800u;
    vdp2_sync();
}

#endif
static bool load_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    load_done = false;
#if ENG_SND
    engine_snd_leave(SND_LOAD_FADE); /* the music fades; load_tick waits for a quiet drive */
#endif
    /* The loading card; the spinner's four glyph words are read back from the map once
     * printed, so the interrupt animates them while the CPU sits in the CD loads. */
#ifndef FZX_P3_BASELINE
    const uint8_t course = fzx_session.menu_mode == 0u && fzx_cup()->state != FZX_CUP_IDLE
                           ? fzx_cup_next_course() : fzx_session.course;
    dbgio_printf("\x1b[H\x1b[2J");
    dbgio_flush();
    ld_show();
    card_show(course, 3, 6, 24, 5);
#if ENG_MODES
    label_put(0, demo ? "DEMO" : mode_name(fzx_session.menu_mode), 8, 5);
#else
    label_put(0, demo ? "DEMO" : fzx_session.menu_mode ? "TIME ATTACK" : "JACK CUP", 8, 5);
#endif
    label_put(1, machine_name(fzx_session.machine_id), 10, 5);
    label_put(2, "LOADING", 19, 10);
    ld_text_backing();
#else
    const char *name = "?";
    for (unsigned i = 0; i < MACHINE_COUNT; ++i) if (machines[i].id == fzx_session.machine_id) name = machines[i].name;
#if ENG_COURSE_SELECT
    const fzx_course_info_t *ci = fzx_course_info_row(
        fzx_session.menu_mode == 0u && fzx_cup()->state != FZX_CUP_IDLE ? fzx_cup_next_course() : fzx_session.course);
    dbgio_printf("\x1b[H\x1b[2J\n\n\n\n\n     %s\n\n     TIME ATTACK\n\n     %s\n\n\n\n   |/-\\  LOADING\n",
                 ci ? ci->key : "?", name);
#else
    dbgio_printf("\x1b[H\x1b[2J\n\n\n\n\n     MUTE CITY\n\n     TIME ATTACK\n\n     %s\n\n\n\n   |/-\\  LOADING\n", name);
#endif
#endif
#ifdef FZX_P3_BASELINE
    dbgio_flush();
    for (unsigned k = 0; k < 4u; ++k) spin_words[k] = *(volatile uint16_t *)(NBG3_MAP + (SPIN_ROW * 64u + 3u + k) * 2u);
    dbgio_printf("\x1b[14;5H   ");
    dbgio_printf("\x1b[16;4H                                ");
    dbgio_flush();
    /* The bar's glyphs: the card's full-block-like '=' and the space, read back. */
    dbgio_printf("\x1b[16;4H=");
    dbgio_flush();
    bar_on = *(volatile uint16_t *)(NBG3_MAP + (BAR_ROW * 64u + 3u) * 2u);
    bar_off = *(volatile uint16_t *)(NBG3_MAP + (BAR_ROW * 64u + 4u) * 2u);
    *(volatile uint16_t *)(NBG3_MAP + (BAR_ROW * 64u + 3u) * 2u) = bar_off;
#endif
    text_dirty = false;
    return true;
}

static void load_tick(void *u, uint32_t s) __attribute__((noinline));
static void load_tick(void *u, uint32_t s) {
    (void)u; (void)s;
    if (load_done || seq.phase != SH2Z_SCENE_RUN) return;
#if ENG_SND
    if (!engine_snd_quiet()) return; /* no disc read until the music has faded and the drive paused */
#endif
    const uint32_t family = fzx_session.machine_id;
    load_course = fzx_session.course;
    if (fzx_session.menu_mode == 0u && fzx_session.confirmed) {
        /* GP: the manager owns the course (SCENES.md 11.5); a confirmed GP session with no cup begins one. */
        if (fzx_cup()->state == FZX_CUP_IDLE) {
            fzx_entrants_t e;
            if (
#if E1_FIELD
                fzx_field_entrants(&e, (uint8_t)fzx_session.machine_id, fzx_session.skin) &&
#else
                false &&
#endif
                fzx_cup_gp_ready(fzx_session.cup)) (void)fzx_cup_begin(fzx_session.cup, fzx_session.difficulty, &e);
        }
        load_course = fzx_cup_next_course();
    }
#if ENG_COURSE_SELECT
    if (course_ok(load_course, fzx_session.menu_mode) && !fzx_course_use(load_course)) { /* no packs for it on this disc: back to select */
        fzx_scn_report[16] = 61u;
        load_done = true;
#ifndef FZX_P3_BASELINE
        (void)request(demo ? FZX_SCN_TITLE : FZX_SCN_SELECT, RANK_GOTO);
#else
        (void)request(FZX_SCN_SELECT, RANK_GOTO);
#endif
        return;
    }
#endif
    if (!fzx_session.confirmed || !machine_allowed(family) || !fzx_closeup_has_family(family) || !course_ok(load_course, fzx_session.menu_mode)) {
        fzx_scn_report[16] = 60u; /* refused: back to select */
        load_done = true;
#ifndef FZX_P3_BASELINE
        (void)request(demo ? FZX_SCN_TITLE : FZX_SCN_SELECT, RANK_GOTO);
#else
        (void)request(FZX_SCN_SELECT, RANK_GOTO);
#endif
        return;
    }
    const uint32_t f0 = video_fields_get();
    load_ran = true;
    spin_fields = 0;
    fzx_scn_vblank_hook = spin_hook;
#if ENG_COURSE_SELECT
    const uint32_t key = ((uint32_t)load_course << 16) + family + 1u; /* course and family */
#else
    const uint32_t key = family + 1u;
#endif
    bool resident = resident_key == key;
#ifndef FZX_P3_BASELINE
    resident = resident && resident_skin == fzx_session.skin;
#endif
    if (retry_pending && resident) {
        /* Retry: everything is resident; only race-local state goes back to its start. */
        bar_cold = false;
        fzx_drive_reset();
        fzx_closeup_reset();
#if ENG_FX
        fzx_fx_reset();
#endif
        retry_entering = race_regs_kept;
        memset((void *)fzx_scn_load_fields, 0, sizeof(fzx_scn_load_fields));
        fzx_scn_report[11] = 2;
    } else {
        /* Cold load: the loading screen takes a turn inside every CD read (load_turn). */
        turn_field = video_fields_get(); turn_gap_max = 0; bar_drawn = 0; bar_cold = true;
#ifndef FZX_P3_BASELINE
        bar_fin = false;
#endif
        fzx_cd_clock = video_fields_get;
        fzx_cd_yield = load_turn;
        load_running = true;
        if (__builtin_setjmp(load_cancel)) {
            /* Soft reset mid-load: drop everything the load made, back to TITLE. */
            fzx_cd_yield = NULL;
            fzx_scn_vblank_hook = NULL;
            fzx_texture_cd_reset();
#ifndef FZX_P3_BASELINE
            ld_release();
#endif
            *vdp2_regs_get() = baseline_regs;
            resident_key = 0; race_regs_kept = false; retry_entering = false;
            ++fzx_scn_report[9]; ++fzx_scn_report[21];
            chord_latched = 1;
#ifndef FZX_P3_BASELINE
            demo_stop();
#endif
            session_defaults();
            sh2z_scene_input_consume(&input);
            load_done = true;
            fzx_scn_report[10] = video_fields_get() - f0;
            fzx_scn_report[11] = 3; /* cancelled */
            /* As a finished load does (below): settle VDP1 and VDP2 and put the first list after
             * the idle load inside this frame, so the LEAVE frame that follows does not take the
             * three-field first show (2026-11-20, Ymir gap dump: LOAD LEAVE, 3 fields, at cancel 30). */
            vdp1_sync_wait();
            vdp2_sync_wait();
            own_frame();
            vdp1_sync_wait();
            vdp2_sync_wait();
            (void)sh2z_scene_request(&seq, FZX_SCN_TITLE, RANK_RESET);
            return;
        }
#ifndef FZX_P3_BASELINE
        ending_cache();
#endif
        fzx_race_load();
#if ENG_ROSTER && ENG_ROSTER_CHECK
        {   /* The roster: fzx_race_load has loaded the field's families selectively
             * (fzx_drive_roster_load, fzx_scn_roster[0] its fields). Check: the first
             * loaded family's near set, inflated back to RSP1 1.1, against its raw FNV. */
            uint32_t fam = 0;
            while (fam < 30u && !fzx_roster_set(fam, FZX_ROSTER_NEAR)) ++fam;
            uint32_t expected = 0;
            fzx_scn_roster[1] = fzx_roster_check_fnv(fam, FZX_ROSTER_NEAR, &expected);
            fzx_scn_roster[2] = expected;
            fzx_scn_roster[3] = fzx_scn_roster[1] && fzx_scn_roster[1] == fzx_scn_roster[2];
            fzx_scn_roster[4] = fam;
            fzx_scn_stamp(7);
        }
#endif
        fzx_race_render_callback(false); /* until RACE enters */
        load_running = false;
        fzx_cd_yield = NULL;
        bar_est = spin_fields / 2u ? spin_fields / 2u : 1u;
        race_regs_kept = false; retry_entering = false;
        resident_key = key;
#ifndef FZX_P3_BASELINE
        resident_skin = fzx_session.skin;
#endif
        ++fzx_scn_report[8];
        fzx_scn_report[11] = 1;
    }
    /* The card's VBlank animation stays on until LOAD leaves (its first frames after the
     * load can wait on VDP1, see load_leave). */
    fzx_scn_report[10] = video_fields_get() - f0;
    fzx_scn_report[23] = fzx_ab_report[0];
    fzx_scn_report[24] = family;
    fzx_scn_report[29] = resident_key;
    retry_pending = false;
    load_done = true;
    /* Settle VDP1 and VDP2 inside the load's own frame, and put the first list after the
     * load here too: the first put after an idle VDP1 is shown three fields later, which
     * the next manager frame would otherwise take (2026-11-19, Ymir probe on the first LOAD
     * LEAVE frames). The load's frame then puts no list of its own (see fzx_scn_main), and
     * the manager frames after it start at a frame change, on the two-field cadence. */
    vdp1_sync_wait();
    vdp2_sync_wait();
    own_frame();
    vdp1_sync_wait();
    vdp2_sync_wait();
    (void)request(FZX_SCN_RACE, RANK_GOTO);
}
static void load_draw(void) {}
/* The VBlank spinner stays on until LOAD leaves, so the card moves from the first field
 * of the load to the fade out. */
#ifndef FZX_P3_BASELINE
static void load_leave(void *u, uint32_t s) { (void)u; (void)s; leaving = true; fzx_scn_vblank_hook = NULL; }
/* The card stays whole through the fade out; its palettes and back screen colour go back when the fade is over. */
static void common_release(void *u, uint32_t s);
static void load_release(void *u, uint32_t s) {
    card_release();
    ld_release();
    common_release(u, s);
}
#else
static void load_leave(void *u, uint32_t s) { (void)u; (void)s; leaving = true; fzx_scn_vblank_hook = NULL; }
#endif

/* ---- RACE ------------------------------------------------------------------ */
static uint32_t end_reason, end_wait, max_kmh;
static bool cls_armed, cls_done;
static uint32_t race_run_id;

/* SCENES.md 11.3: the classification at the official trigger, from the drive's finish timer
 * (one menu update per simulation tick). */
static fzx_cl_key_t cls_key(uint8_t outcome) {
    fzx_cl_key_t k;
    memset(&k, 0, sizeof(k));
    const fzx_cup_t *cup = fzx_cup();
    k.run_id = race_run_id; k.cup = cup->state ? cup->cup : 0u; k.round = cup->state ? cup->round : 0u;
    k.course = load_course; k.outcome = outcome; k.player_kos = cup->live.kos;
    return k;
}
#ifndef ENG_GATE_DRV_POKE
#define ENG_GATE_DRV_POKE 0
#endif
#if ENG_GATE_DRV_POKE
/* Gate and test builds only (ENG_GATE_DRV_POKE=1, the Grand Prix cup rows): a script pokes fzx_gate_place (1..30) mid-race and the race ends there
 * as a finish with the player classified at that place: the player's official time is set between the rivals' (finished and projected) times, and
 * the classification, scoring and standings are the engine's own. fzx_gate_cup is the cup-clear observation: bit 0 the final round was judged,
 * bit 1 the player was first overall, bits 8.. the difficulties cleared over the four cups after it. */
static uint32_t gate_place_want;
static void gate_place_time(fzx_cl_in_t *in, unsigned n, const fzx_cl_key_t *k) {
    fzx_classification_t t;
    uint32_t tm[FZX_ENTRANTS_MAX];
    unsigned m = 0;
    if (!gate_place_want || !fzx_classify(&t, k, in, n)) return;
    for (unsigned p = 0; p < t.count; ++p)
        if (t.row[p].entrant != 0u && t.row[p].status != FZX_CL_RETIRED && t.row[p].time_ms) tm[m++] = t.row[p].time_ms;
    if (!m) return;
    unsigned w = gate_place_want > m + 1u ? m + 1u : gate_place_want;
    uint32_t T;
    if (w == 1u) T = tm[0] > 1u ? tm[0] - 1u : 1u;
    else if (w == m + 1u) T = tm[m - 1u] + 1u;
    else T = (tm[w - 2u] + tm[w - 1u]) / 2u;
    for (unsigned i = 0; i < n; ++i) if (in[i].entrant == 0u) { in[i].state = FZX_CLIN_FINISHED; in[i].race_ms = (int32_t)T; }
}
#endif
static void race_finish_hook(uint32_t timer, uint32_t tick) {
    if (timer == 1u) fzx_scn_cls[0] = tick;
    if (cls_done || timer < FZX_FINISH_TRIGGER_TICKS) return;
    fzx_cl_in_t in[FZX_ENTRANTS_MAX];
    fzx_cl_key_t k = cls_key(FZX_OUT_FINISH);
#if E1_FIELD
    const unsigned n = fzx_field_classify_in(in, fzx_drive_state()->race_time, &k);
#else
    const unsigned n = 0u; /* no rival field: nothing to classify */
#endif
#if ENG_GATE_DRV_POKE
    if (n) gate_place_time(in, n, &k);
#endif
    cls_done = true;
    if (!n || !fzx_classify(&scn_cls, &k, in, n)) { fzx_scn_cls[3] = 0xBADu; return; }
    unsigned projected = 0;
    for (unsigned p = 0; p < scn_cls.count; ++p) projected += scn_cls.row[p].status == FZX_CL_PROJECTED;
    fzx_scn_cls[1] = timer; fzx_scn_cls[2] = (uint32_t)k.frame; fzx_scn_cls[3] = scn_cls.result_hash;
    fzx_scn_cls[4] = scn_cls.attempt_hash; fzx_scn_cls[5] = scn_cls.player_place; fzx_scn_cls[6] = scn_cls.count;
    fzx_scn_cls[7] = projected;
    if (fzx_cup()->state == FZX_CUP_RACING) end_wait = 1u; /* GP: RESULTS at the trigger */
}
extern void (*volatile fzx_drive_finish_hook)(uint32_t timer, uint32_t tick);
#if ENG_ATTACKS
#include "engine_attacks.h"
/* Each KO the player scores counts in the cup (the fifth gives a spare machine, racer.c). */
static void race_ko_hook(uint32_t victim) { (void)victim; (void)fzx_cup_race_ko(race_run_id); }
#endif

static bool race_enter(void *u, uint32_t s) {
    (void)u; (void)s;
    (void)sh2z_arena_alloc(&race_arena, 256u, 16u);
    if (retry_entering) { *vdp2_regs_get() = race_regs; retry_entering = false; }
    fzx_race_render_callback(true);
#if ENG_SND
    engine_snd_start(seq.epoch); /* engine voices, the race's sound epoch, the course music (no waits) */
#endif
    fzx_race_begin();
    end_reason = FZX_END_NONE; end_wait = 0; max_kmh = 0;
#if ENG_GATE_DRV_POKE
    POKED(fzx_gate_place) = 0u; /* a poke that came after its race ended must not end the next one */
#endif
    ++run_counter;
    fzx_scn_report[12] = (fzx_records_boot_id() << 16) | (run_counter & 0xFFFFu);
    race_run_id = fzx_scn_report[12];
#if ENG_VS_LIVE
    fzx_vs_begin(race_run_id);   /* race side: clears the VS snapshot's published flag at every run's start */
#endif
    memset(&scn_cls, 0, sizeof(scn_cls));
    for (unsigned i = 0; i < 8u; ++i) fzx_scn_cls[i] = 0;
    const bool gp = fzx_cup()->state == FZX_CUP_READY && fzx_cup_race_start(race_run_id);
    cls_armed = gp || POKED(fzx_scn_gp_probe) != 0u; cls_done = false;
    fzx_drive_finish_hook = cls_armed ? race_finish_hook : NULL;
#if ENG_ATTACKS
    fzx_atk_ko_hook = race_ko_hook;
#endif
    dbgio_printf("\x1b[H\x1b[2J");
    return true;
}

static void race_snapshot(uint32_t reason) {
    const sh2z_vd_body_t *b = fzx_drive_state();
    fzx_run_result_t *r = &fzx_scn_result;
    memset(r, 0, sizeof(*r));
    r->run_id = (fzx_records_boot_id() << 16) | (run_counter & 0xFFFFu); r->reason = (uint8_t)reason;
    r->menu_mode = fzx_session.menu_mode; r->course = load_course; r->skin = fzx_session.skin;
    r->machine_id = fzx_session.machine_id; r->slider_bits = fzx_session.slider_bits;
    r->laps_done = (uint8_t)(b->laps_done > 0 ? b->laps_done : 0);
    r->race_ms = b->race_time > 0 ? (uint32_t)b->race_time : 0u;
    r->best_lap_ms = 3599999u;
    for (unsigned i = 0; i < FZX_LAPS_MAX && i < (unsigned)r->laps_done; ++i) {
        r->lap_ms[i] = (uint32_t)b->lap_times[i];
        if (r->lap_ms[i] && r->lap_ms[i] < r->best_lap_ms) { r->best_lap_ms = r->lap_ms[i]; r->best_lap_index = (uint8_t)i; }
    }
    r->max_speed = max_kmh;
    fzx_scn_report[13] = reason;
}

/* The pause menu (SCENES.md 11.4). START pauses a race in progress: the drive holds at its tick
 * (frames keep presenting, physics and rivals frozen, no catch-up after). RETRY produces the
 * PAUSE_RETRY outcome: in GP the manager applies it (fzx_cup_accept checks the lock before any
 * change; a refusal keeps the race paused); in Time Attack it restarts the run. QUIT ends the
 * race as the forced QUIT does. fzx_scn_pause: [0] pauses, [1] retries produced, [2] retries
 * refused (locked), [3] resumes, [4] quits, [5] the menu cursor. */
volatile uint32_t fzx_scn_pause[8];
extern volatile uint32_t fzx_e0_hold_tick;
#define HOLD (*(volatile uint32_t *)((uintptr_t)&fzx_e0_hold_tick | CPU_CACHE_THROUGH))
static bool paused;
static unsigned pause_at;
static void pause_draw(bool locked) {
    static const char *const item[3] = { "CONTINUE", "RETRY", "QUIT" };
    dbgio_printf("\x1b[H\x1b[2J\n\n\n\n\n\n\n\n             PAUSE\n\n");
    for (unsigned i = 0; i < 3u; ++i)
        dbgio_printf("           %s %s%s\n", i == pause_at ? ">" : " ", item[i], i == 1u && locked ? " (NO SPARES)" : "");
    dbgio_flush();
    fzx_scn_pause[5] = pause_at;
}
static void pause_end(void) {
    paused = false; HOLD = 0u;
    dbgio_printf("\x1b[H\x1b[2J");
    dbgio_flush();
}
static void race_quit(void);
static void race_pause_retry(void);
static void pause_tick(void) {
    const bool gp = fzx_cup()->state == FZX_CUP_RACING;
    const bool locked = gp && fzx_cup_live()->retry_locked;
    if (input.repeat & (PAD_UP | PAD_DOWN)) {
        pause_at = (pause_at + ((input.repeat & PAD_UP) ? 2u : 1u)) % 3u;
        pause_draw(locked);
    }
    if (!(input.edges & (PAD_A | PAD_START))) return;
    sh2z_scene_input_consume(&input);
    if (pause_at == 0u || (input.edges & PAD_START && !(input.edges & PAD_A))) { ++fzx_scn_pause[3]; pause_end(); }
    else if (pause_at == 1u) race_pause_retry();
    else { ++fzx_scn_pause[4]; pause_end(); race_quit(); }
}

static void race_tick(void *u, uint32_t s) {
    (void)u; (void)s;
#ifndef FZX_P3_BASELINE
    if (demo) {
        const uint32_t ticks = fzx_drive_tick();
        if ((input.edges & (PAD_A | PAD_C | PAD_START)) || ticks >= 1800u ||
            (fzx_drive_state()->flags & (SH2Z_VD_FINISHED | SH2Z_VD_CRASHED | SH2Z_VD_FALLING)))
            (void)request(FZX_SCN_TITLE, RANK_GOTO);
        return;
    }
#endif
    if (paused) { pause_tick(); return; }
    if (end_reason == FZX_END_NONE && (input.edges & PAD_START) && fzx_drive_tick() > 0u) {
        paused = true; pause_at = 0u; HOLD = fzx_drive_tick();
        ++fzx_scn_pause[0];
        sh2z_scene_input_consume(&input);
        pause_draw(fzx_cup()->state == FZX_CUP_RACING && fzx_cup_live()->retry_locked);
        return;
    }
    const sh2z_vd_body_t *b = fzx_drive_state();
    const uint32_t kmh = (uint32_t)(((int64_t)(b->speed < 0 ? -b->speed : b->speed) * 216) / (65536 * 10));
    if (kmh > max_kmh) max_kmh = kmh;
    fzx_scn_report[28] = max_kmh;
    if (end_reason == FZX_END_NONE) {
        const uint32_t forced = POKED(fzx_scn_force_end);
        if (forced) { end_reason = forced & 3u; POKED(fzx_scn_force_end) = 0; end_wait = 30u; }
#if ENG_VS_LIVE
        else if (true) {   /* VS: the race runs until both humans have a terminal outcome (engine_vs.c publishes the snapshot) */
            if (fzx_vs_over()) { end_reason = ((b->flags & SH2Z_VD_FINISHED) || (fzx_vs_body2()->flags & SH2Z_VD_FINISHED)) ? FZX_END_FINISH : FZX_END_RETIRE; end_wait = 120u; }
        }
#endif
        else if (b->flags & SH2Z_VD_FINISHED) { end_reason = FZX_END_FINISH; end_wait = 120u; }
#if ENG_GATE_DRV_POKE
        else if (POKED(fzx_gate_place) && cls_armed && !cls_done && fzx_cup()->state == FZX_CUP_RACING && fzx_drive_tick() >= 480u) {
            gate_place_want = POKED(fzx_gate_place); POKED(fzx_gate_place) = 0u;
            end_reason = FZX_END_FINISH; end_wait = 120u;
            race_finish_hook(FZX_FINISH_TRIGGER_TICKS, fzx_drive_tick());
        }
#endif
#if ENG_MODES && E1_FIELD
        /* Death Race: every rival retired is the win (racer.c ~979); the player's time at that tick is the record. */
        else if (fzx_mode_rules(fzx_session.menu_mode) && fzx_mode_rules(fzx_session.menu_mode)->win_all_retired &&
                 fzx_field_retired_now() >= FZX_FIELD_CARS - 1u) { end_reason = FZX_END_FINISH; end_wait = 120u; }
#endif
        else if (b->flags & (SH2Z_VD_SPINNING | SH2Z_VD_CRASHED | SH2Z_VD_FALLING)) { end_reason = FZX_END_RETIRE; end_wait = 120u; }
        if (end_reason != FZX_END_NONE) race_snapshot(end_reason);
        /* GP: a retire or quit is outcome-only, written at the event (SCENES.md 11.3). */
        if (end_reason != FZX_END_NONE && end_reason != FZX_END_FINISH && fzx_cup()->state == FZX_CUP_RACING) {
            const fzx_cl_key_t k = cls_key(end_reason == FZX_END_RETIRE ? FZX_OUT_RETIRE : FZX_OUT_QUIT);
            (void)fzx_cl_outcome_only(&scn_cls, &k);
            cls_done = true;
        }
    } else if (end_reason == FZX_END_FINISH && cls_armed && !cls_done) {
        /* The rivals race on until the classification trigger. */
    } else if (end_wait && --end_wait == 0u) {
        (void)request(FZX_SCN_RESULTS, RANK_END_RACE);
    }
}

static void race_quit(void) {
    end_reason = FZX_END_QUIT; end_wait = 30u;
#if ENG_VS_LIVE
    fzx_vs_quit();
#endif
    race_snapshot(end_reason);
    if (fzx_cup()->state == FZX_CUP_RACING) {
        const fzx_cl_key_t k = cls_key(FZX_OUT_QUIT);
        (void)fzx_cl_outcome_only(&scn_cls, &k);
        cls_done = true;
    }
}
static void race_pause_retry(void) {
    if (fzx_cup()->state == FZX_CUP_RACING) {
        fzx_classification_t c;
        const fzx_cl_key_t k = cls_key(FZX_OUT_PAUSE_RETRY);
        if (!fzx_cl_outcome_only(&c, &k) || !fzx_cup_accept(&c)) {
            ++fzx_scn_pause[2]; /* locked (no spares at race start): no debit, no transition */
            pause_draw(true);
            return;
        }
        scn_cls = c; cls_done = true;
    }
    ++fzx_scn_pause[1];
    end_reason = FZX_END_PAUSE_RETRY;
    race_snapshot(end_reason);
    pause_end();
    retry_pending = true; /* same course: the resident set is reused */
    (void)request(FZX_SCN_LOAD, RANK_GOTO);
}

static void race_release(void *u, uint32_t s) {
    (void)u; (void)s;
    paused = false; HOLD = 0u;
    fzx_race_render_callback(false);
    race_regs = *vdp2_regs_get();
    race_regs_kept = true;
    if (seq.next == FZX_SCN_RESULTS) {
        /* The backdrop is handed to RESULTS as a retained lease: RBG0, the back screen and
         * the race's last VDP1 list (its textures and the bank it read stay as they are). */
        unsigned capacity;
        (void)fzx_race_list(&backdrop_count, &capacity);
        backdrop = backdrop_count >= 3u;
    } else {
        /* RACE's VDP2 lease back to the baseline (registers; RBG0 off, the back screen black). */
        *vdp2_regs_get() = baseline_regs;
    }
    dbgio_printf("\x1b[H\x1b[2J");
    dbgio_flush();
    vdp2_sync(); vdp2_sync_wait();
}

/* ---- the table ----------------------------------------------------------- */
static bool boot_enter(void *u, uint32_t s) {
    (void)u; (void)s;
#ifndef FZX_P3_BASELINE
    if (!title_cache()) fault(62, "TITLE PACK");
#if ENG_SND_MENU
    (void)engine_snd_menu_load((void *)(((uintptr_t)sat_stub_data_end + 31u) & ~(uintptr_t)31u), 4096u); /* silent menu on failure */
#endif
    fzx_scn_menu_hooks_set(FZX_SCN_TITLE, &title_hooks);
    fzx_scn_menu_hooks_set(FZX_SCN_SELECT, &select_hooks);
    fzx_scn_menu_hooks_set(FZX_SCN_MACHINE_GRID, &grid_hooks);
    fzx_scn_menu_hooks_set(FZX_SCN_CUPS, &cups_hooks);
    fzx_scn_menu_hooks_set(FZX_SCN_MODES, &modes_hooks);
    fzx_scn_menu_hooks_set(FZX_SCN_OPTIONS, &options_hooks);
    fzx_scn_menu_hooks_set(FZX_SCN_ENDING, &ending_hooks);
#endif
    fzx_cup_score_hook(gp_score);
    (void)fzx_records_load(); /* SCENES.md section 5: the saved tables and a new boot id */
    return true;
}
static void boot_tick(void *u, uint32_t s) { (void)u; (void)s; (void)request(FZX_SCN_TITLE, RANK_GOTO); }
static void common_leave(void *u, uint32_t s) { (void)u; (void)s; leaving = true; }
#if ENG_SND
static void race_leave(void *u, uint32_t s) { common_leave(u, s); engine_snd_leave(SND_RACE_FADE); }
#else
#define race_leave common_leave
#endif

/* ---- menu preload dispatch (SCENES.md section 2; C-070) ----------------------------- */
#define PRELOAD_BUDGET_FRT 7000u /* about 7.8 ms a frame (FRT at master clock / 32) */
static uint32_t preload_frames;
static void preload_cancel(void) {
#ifndef FZX_P3_BASELINE
    if (bank_read.active) {
        bank_read.active = false;
        fzx_road_stream_invalidate();
    }
#endif
#if ENG_SND_MENU
    if (preloading < FZX_SCN_COUNT) engine_snd_disc_release();
#endif
    if (preloading < FZX_SCN_COUNT && hooks[preloading].preload_cancel) hooks[preloading].preload_cancel();
    if (preloading < FZX_SCN_COUNT) ++fzx_scn_ctl[3];
    preloading = FZX_SCN_COUNT;
}
/* scene-1 calls this once per frame in PRELOAD, after the previous scene's release. */
static bool menu_preload(void *u, uint32_t scene) {
    (void)u;
    if (preloading != scene) { preload_cancel(); preloading = scene; preload_frames = 0; }
    /* Never write VRAM a displayed list may still read: defer until the lease is free. */
    if (!fzx_scn_lease_free()) { ++fzx_scn_ctl[1]; return false; }
    const fzx_scn_menu_hooks_t *h = &hooks[scene];
    if (!h->preload_step) { preloading = FZX_SCN_COUNT; return true; }
    ++fzx_scn_ctl[2];
    if (++preload_frames > fzx_scn_ctl[5]) fzx_scn_ctl[5] = preload_frames;
    if (h->preload_step(PRELOAD_BUDGET_FRT)) { preloading = FZX_SCN_COUNT; ++fzx_scn_ctl[4]; return true; }
    return false;
}

/* Capture-only test hooks (probe 0x1000): a one-command span and a 30-frame preload, to
 * exercise the span, the lease and the stepped preload before the C8 screens bind. */
static uint32_t test_steps;
static unsigned test_draw(vdp1_cmdt_t *span, unsigned capacity) {
    if (!capacity) return 0;
    span[0] = menu_cmds[2];
    return 1;
}
static bool test_preload(uint32_t budget) { (void)budget; return ++test_steps >= 30u; }
static void test_cancel(void) { test_steps = 0; }
static void common_release(void *u, uint32_t s) {
    (void)u; (void)s;
    dbgio_printf("\x1b[H\x1b[2J");
    dbgio_flush();
}
#ifndef FZX_P3_BASELINE
static void select_release(void *u, uint32_t s) {
    if (s == FZX_SCN_SELECT) from_grid = false;
    card_release();
    common_release(u, s);
}
#else
#define select_release common_release
#endif
static void title_release(void *u, uint32_t s) {
    /* TITLE releases the resident race set (SCENES.md section 7). */
    common_release(u, s);
    resident_key = 0;
}

static const sh2z_scene_t table[FZX_SCN_COUNT] = {
#ifndef FZX_P3_BASELINE
    [FZX_SCN_MACHINE_GRID] = {menu_preload, panel_enter, grid_tick, common_leave, common_release, menu_arenas, 1},
    [FZX_SCN_CUPS] = {menu_preload, panel_enter, cups_tick, common_leave, select_release, menu_arenas, 1},
    [FZX_SCN_MODES] = {menu_preload, panel_enter, modes_tick, common_leave, common_release, menu_arenas, 1},
    [FZX_SCN_OPTIONS] = {menu_preload, panel_enter, options_tick, common_leave, common_release, menu_arenas, 1},
    [FZX_SCN_ENDING] = {menu_preload, panel_enter, ending_tick, common_leave, common_release, menu_arenas, 1},
#endif
    [FZX_SCN_BOOT]    = { NULL, boot_enter, boot_tick, common_leave, common_release, NULL, 0 },
    [FZX_SCN_TITLE]   = { menu_preload, title_enter, title_tick, common_leave, title_release, menu_arenas, 1 },
    [FZX_SCN_SELECT]  = { menu_preload, select_enter, select_tick, common_leave, select_release, menu_arenas, 1 },
#ifndef FZX_P3_BASELINE
    [FZX_SCN_LOAD]    = { NULL, load_enter, load_tick, load_leave, load_release, NULL, 0 },
#else
    [FZX_SCN_LOAD]    = { NULL, load_enter, load_tick, load_leave, common_release, NULL, 0 },
#endif
    [FZX_SCN_RACE]    = { NULL, race_enter, race_tick, race_leave, race_release, race_arenas, 1 },
    [FZX_SCN_RESULTS] = { menu_preload, results_enter, results_tick, common_leave, results_release, menu_arenas, 1 },
    [FZX_SCN_RECORDS] = { menu_preload, records_enter, records_tick, common_leave, common_release, menu_arenas, 1 },
};

static void draw_current(void) {
    switch (seq.current) {
    case FZX_SCN_TITLE: title_draw(); break;
    case FZX_SCN_SELECT: select_draw(); break;
#ifndef FZX_P3_BASELINE
    case FZX_SCN_MACHINE_GRID:
        if (text_dirty) {
            dbgio_printf("\x1b[H\x1b[2J");
            if (sizeof(grid_identity) > 30u && grid_slot >= 30u && !machine_allowed(grid_identity[grid_slot]))
                dbgio_printf("\x1b[28;2HLOCKED");
            else if (sizeof(grid_identity) > 30u && grid_slot < 30u)
                dbgio_printf("\x1b[28;2H%s: GUESTS", "DOWN");
            else if (sizeof(grid_identity) == 30u && (machine_allowed(33) || machine_allowed(34)))
                dbgio_printf("\x1b[28;2HY: GUESTS");
            text_dirty = false;
        }
        break;
    case FZX_SCN_CUPS: cups_draw(); break;
    case FZX_SCN_MODES: modes_draw(); break;
    case FZX_SCN_OPTIONS: options_draw(); break;
    case FZX_SCN_ENDING: ending_draw(); break;
#endif
    case FZX_SCN_LOAD: load_draw(); break;
    case FZX_SCN_RESULTS: results_draw(); break;
    case FZX_SCN_RECORDS: records_draw(); break;
    default: break;
    }
}

void fzx_scn_main(void) {

    menu_list_init();
    /* Yaul leaves the end-of-draw interrupt masked; unmask it as the race load does
     * (which later chains its stamp ahead of Yaul's handler). */
    {
        const uint32_t mask = cpu_intc_mask_get();
        cpu_intc_mask_set(15);
        scu_ic_mask_chg(SCU_IC_MASK_ALL & ~SCU_IC_MASK_SPRITE_END, SCU_IC_MASK_NONE);
        cpu_intc_mask_set(mask);
    }
    sh2z_arena_init(&menu_arena, menu_heap, sizeof(menu_heap));
    sh2z_arena_init(&race_arena, race_heap, sizeof(race_heap));
    sh2z_scene_input_init(&input, PAD_UP | PAD_DOWN | PAD_LEFT | PAD_RIGHT, 20u, 6u);
    session_defaults();
    vdp2_scrn_back_color_set(VDP2_VRAM_ADDR(3, 0x01FFFE), RGB1555(1, 0, 0, 0));
    vdp2_sync(); vdp2_sync_wait();
    baseline_regs = *vdp2_regs_get();
    fzx_scn_report[0] = SCN_MAGIC;
    if (!sh2z_scene_init(&seq, table, FZX_SCN_COUNT, FZX_SCN_BOOT, FADE_FRAMES, RETIRE_MIN, RANK_RESET, NULL))
        fault(1, "INIT");
#ifndef FZX_P3_BASELINE
    /* Queue the manager's black VDP1 list after the CD reads, so its first
     * visible frame starts with the same active display pipeline as later ones.
     * Then wait for it, as a load's end does (load_tick): the first put after the idle
     * boot is shown two or three fields later, by where in a field the CD reads end, and
     * the first manager frame would otherwise take that wait (2026-11-20, Ymir gap dump:
     * BOOT phase 0, 3 fields, on images whose layout moved). */
    own_frame();
    vdp1_sync_wait();
    vdp2_sync_wait();
#endif
    frame_fields = video_fields_get();
    for (;;) {
        const uint32_t now = video_fields_get();
        uint32_t steps = now - frame_fields;
        /* Manager frame cadence outside RACE (fzx_scn_ctl[6] worst gap, [7] gaps over two
         * fields): the gap measured here belongs to the previous iteration, counted only when
         * that iteration was a manager frame that ran no blocking load. */
        if (menu_frame_prev && steps > fzx_scn_ctl[6]) fzx_scn_ctl[6] = steps;
        if (menu_frame_prev && steps > 2u) { ++fzx_scn_ctl[7]; fzx_scn_gap_at[fzx_scn_ctl[7] & 7u] = (menu_scene_prev << 16) | menu_phase_prev << 8 | steps; }
        frame_fields = now;
        if (steps == 0u) steps = 1u;
        if (steps > 4u) steps = 4u;
        steps_this_frame = steps;
        fzx_scn_report[20] += steps;
        bool connected = false;
        const uint32_t pad = read_pad(&connected);
#ifndef FZX_P3_BASELINE
        title_connected = connected;
#endif
        fzx_scn_report[31] = pad | (connected ? 0x10000u : 0u);
        {   /* Captures: the menu hook controls. */
            const uint32_t probe = POKED(fzx_scn_probe);
            if (probe & 0x1000u) {
                static const fzx_scn_menu_hooks_t t = { test_preload, test_cancel, test_draw };
                fzx_scn_menu_hooks_set(FZX_SCN_TITLE, &t);
                fzx_scn_menu_hooks_set(FZX_SCN_SELECT, &t);
                POKED(fzx_scn_probe) = 0;
            } else if (probe & 0x2000u) {
                (void)fzx_records_rewrite();
                POKED(fzx_scn_probe) = 0;
            } else if (probe & 0x800u) {
                /* Control: a preload that starts while the current scene's lease is still
                 * referenced must defer. */
                const uint32_t before = fzx_scn_ctl[1];
                (void)menu_preload(NULL, FZX_SCN_SELECT);
                fzx_scn_report[14] = 0x800u | (fzx_scn_ctl[1] - before);
                preload_cancel();
                POKED(fzx_scn_probe) = 0;
            }
        }
        /* Soft reset: the chord fires once, then stays latched until all four are released. */
        if ((pad & PAD_CHORD) == PAD_CHORD) {
            if (!chord_latched) {
                chord_latched = 1;
                if (seq.current != FZX_SCN_BOOT && sh2z_scene_request(&seq, FZX_SCN_TITLE, RANK_RESET)) {
                    preload_cancel(); /* a preload in progress is abandoned */
                    ++fzx_scn_report[9];
                    ++fzx_scn_report[21];
#ifndef FZX_P3_BASELINE
                    demo_stop();
#endif
                    session_defaults();
                    fzx_cup_reset();
                    fzx_drive_finish_hook = NULL;
                    resident_key = 0;
                    retry_pending = false;
                    sh2z_scene_input_consume(&input);
                }
            }
        } else if ((pad & PAD_CHORD) == 0u) chord_latched = 0;
        /* The race reads the pad through the drive's capture override (one reading a frame). */
        fzx_e1_pad_override = 0x10000u | (chord_latched ? 0u : pad);
        /* 60 Hz steps: the first step sees the edges, the rest only the held state. */
        (void)sh2z_scene_input_update(&input, chord_latched ? 0u : pad);
        const uint32_t before = seq.epoch;
        const uint32_t level = sh2z_scene_frame(&seq);
        if (seq.epoch != before) leaving = false;
        /* Extra 60 Hz steps for the menus (LOAD starts its load from the frame's own tick, so
         * the frame before it has reported RUN). */
        for (uint32_t k = 1; k < steps && seq.phase <= SH2Z_SCENE_RUN && seq.current != FZX_SCN_RACE &&
                             seq.current != FZX_SCN_LOAD; ++k) {
            (void)sh2z_scene_input_update(&input, chord_latched ? 0u : pad);
            if (seq.pending == SH2Z_SCENE_NONE) table[seq.current].tick(NULL, seq.current);
        }
        if (seq.phase == SH2Z_SCENE_FAULT) fault(2, "ENTER");
        apply_fade(level);
        snd_deliver();
#if ENG_SND
        if (seq.current != FZX_SCN_RACE) engine_snd_idle(); /* the race frame services the CD itself */
#endif
        if (load_ran) {
            /* The frame that ran a blocking load has put its list inside the load (load_tick);
             * the card stays on screen, its spinner is VBlank-driven. */
        } else if (sh2z_scene_drawing(&seq)) {
            own_frames = 0;
            if (seq.current == FZX_SCN_RACE) (void)fzx_race_frame();
            else {
                const bool printed = text_dirty;
                draw_current();
                text_frame(printed);
#ifndef FZX_P3_BASELINE
                if (seq.current == FZX_SCN_CUPS && printed) {
                    card_release();
                    if (browsing_courses) card_show(cup_course(), 24, 16, 12, 0xffu);
                }
                if (seq.current == FZX_SCN_SELECT && !from_grid && printed && course_cursor < sizeof(fzx_cards)/sizeof(fzx_cards[0]))
                    card_track(course_card(course_cursor), 16, 22);
#endif
            }
        } else {
            own_frame();
            ++own_frames;
            ++fzx_scn_report[22];
            /* Confirmed retirement: the manager's own list has replaced the scene's last
             * one. own_frame waits for the previous VDP1 frame (vdp1_sync_wait) before it
             * puts its list, so at the second own frame the first manager list has been
             * drawn and shown: nothing VDP1 reads or shows still references the scene. */
            if (seq.phase == SH2Z_SCENE_RETIRE && own_frames >= 2u) {
                lease_owner = FZX_SCN_COUNT; /* the bare list has replaced every span */
                sh2z_scene_retired(&seq);
            }
        }
#if ENG_SCN_STALL_CONTROL
        /* Engine gate control (ctl-menus): a write to fzx_scn_stall_ctl holds this menu frame for 3 fields. */
        if (POKED(fzx_scn_stall_ctl) && seq.current != FZX_SCN_RACE && !load_ran) {
            POKED(fzx_scn_stall_ctl) = 0;
            const uint32_t f0 = video_fields_get();
            while (video_fields_get() - f0 < 3u) { }
        }
#endif
        menu_scene_prev = seq.current; menu_phase_prev = seq.phase;
        menu_frame_prev = seq.current != FZX_SCN_RACE && !load_ran && !(seq.phase <= SH2Z_SCENE_RUN && seq.current == FZX_SCN_RACE)
                          ;
        load_ran = false;
        fzx_scn_report[1] = seq.current; fzx_scn_report[2] = seq.phase; fzx_scn_report[3] = level;
        fzx_scn_report[4] = seq.epoch; fzx_scn_report[5] = seq.frames; fzx_scn_report[6] = seq.switches;
        fzx_scn_report[17] = menu_arena.high; fzx_scn_report[18] = race_arena.high;
        fzx_scn_report[19] = video_fields_get(); fzx_scn_report[25] = seq.redirects;
        (void)connected;
    }
}
