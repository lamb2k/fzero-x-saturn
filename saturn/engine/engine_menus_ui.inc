/* Pause, records and options screens (lane polish-menus). Included three times by engine_scenes.c, once per part,
 * so the code lives here while the scene state it reads stays private to that file:
 *   FZX_MENUS_PART 1 (before options_tick): shapes and the options screen
 *   FZX_MENUS_PART 2 (after the records browser): the records draw
 *   FZX_MENUS_PART 3 (before the pause tick): the pause draw
 * Stand-ins: filled VDP1 plates and VDP2 text until the art of generated/menus/ arrives (docs/MENUS.md). */
#if FZX_MENUS_PART == 1
#include "engine_settings.h"
/* One filled rectangle (inclusive corners). half: a half-transparent black shade (greys what is below). */
static void ui_rect(vdp1_cmdt_t *cmd, int x0, int y0, int x1, int y1, rgb1555_t color, bool half) {
    vdp1_cmdt_draw_mode_t mode = {.pre_clipping_disable = 1, .end_code_disable = 1};
    if (half) mode.cc_mode = VDP1_CMDT_CC_HALF_TRANSPARENT;
    memset(cmd, 0, sizeof(*cmd));
    vdp1_cmdt_polygon_set(cmd);
    vdp1_cmdt_draw_mode_set(cmd, mode);
    vdp1_cmdt_color_set(cmd, color);
    cmd->cmd_xa = x0; cmd->cmd_ya = y0; cmd->cmd_xb = x1; cmd->cmd_yb = y0;
    cmd->cmd_xc = x1; cmd->cmd_yc = y1; cmd->cmd_xd = x0; cmd->cmd_yd = y1;
}
#define UI_BG    RGB1555(1, 1, 2, 5)
#define UI_BLACK RGB1555(1, 0, 0, 0)

/* The baked beta sprites (tools/menus_embed.py, docs/POLISH_MENUS_ART.md) ride in the image and are copied into
 * VDP1 VRAM above the pages bank when a menu scene preloads. They are linear CLUT4 sprites with three 16-colour
 * tables: normal, selected and greyed. */
#define MENUS_VRAM_BASE ((PAGES_UI_BYTES + 31u) & ~31u)
static unsigned menus_at;
static bool menus_preload(uint32_t budget) {
    vdp1_vram_partitions_t part;
    vdp1_vram_partitions_get(&part);
    if (MENUS_VRAM_BASE + MENUS_ART_BYTES > part.texture_size) fault(61, "MENU VRAM");
    title_vram = (uintptr_t)part.texture_base;
    const uint16_t start = cpu_frt_count_get();
    do {
        unsigned bytes = MENUS_ART_BYTES - menus_at;
        if (bytes > 512u) bytes = 512u;
        volatile uint16_t *dst = (volatile uint16_t *)(title_vram + MENUS_VRAM_BASE + menus_at);
        const uint16_t *src = (const uint16_t *)(menus_art_base() + menus_at);
        for (unsigned i = 0; i < bytes / 2u; ++i) dst[i] = src[i];
        menus_at += bytes;
        if (menus_at == MENUS_ART_BYTES) { menus_at = 0; return true; }
    } while ((uint16_t)(cpu_frt_count_get() - start) < budget / 2u);
    return false;
}
static void menus_cancel(void) { menus_at = 0; }
/* One CLUT4 sprite of the bank: offset/size from the MA_ macros, palette MA_PAL_*. */
static void msprite_at(vdp1_cmdt_t *cmd, uintptr_t base, unsigned at, unsigned w, unsigned h, int x, int y, unsigned pal) {
    const vdp1_cmdt_draw_mode_t mode = { .end_code_disable = 1, .color_mode = VDP1_CMDT_CM_CLUT_16 };
    memset(cmd, 0, sizeof(*cmd));
    vdp1_cmdt_normal_sprite_set(cmd);
    vdp1_cmdt_draw_mode_set(cmd, mode);
    vdp1_cmdt_char_base_set(cmd, (vdp1_vram_t)(base + at));
    vdp1_cmdt_char_size_set(cmd, w, h);
    cmd->cmd_colr = (uint16_t)(((base + pal) & 0x7ffffu) >> 3);
    cmd->cmd_xa = x;
    cmd->cmd_ya = y;
}
static void msprite(vdp1_cmdt_t *cmd, unsigned at, unsigned w, unsigned h, int x, int y, unsigned pal) {
    msprite_at(cmd, title_vram + MENUS_VRAM_BASE, at, w, h, x, y, pal);
}
#define MSPRITE(cmd, name, x, y, pal) msprite((cmd), MA_##name, MA_##name##_W, MA_##name##_H, (x), (y), (pal))
static bool options_preload(uint32_t budget) { return pages_preload(budget) && menus_preload(budget); }
static void options_cancel(void) { title_cancel(); menus_cancel(); }

/* Options rows, top to bottom: the three VS rows are shown greyed and read-only (VS stays UNAVAILABLE). */
enum { OPT_VS_COM, OPT_VS_SLOT, OPT_VS_HANDICAP, OPT_SOUND, OPT_CLEAR, OPT_EXIT, OPT_ROWS };
enum { OPT_ASK_NONE, OPT_ASK_ERASE, OPT_ASK_DONE };
static const int16_t opt_y[OPT_ROWS] = {70, 90, 110, 130, 150, 184};
static uint8_t opt_row = OPT_SOUND, opt_ask, opt_yes, opt_failed;
/* Captures: [0] sound mode changes, [1] erases run, [2] erases cancelled, [3] row, [4] ask state, [5] mono, [6] erase status. */
volatile uint32_t fzx_opt_report[8];
static void opt_step(int d) {
    static const uint8_t live[] = {OPT_SOUND, OPT_CLEAR, OPT_EXIT};
    unsigned at = 0;
    for (unsigned i = 0; i < 3u; ++i) if (live[i] == opt_row) at = i;
    opt_row = live[(at + 3u + (unsigned)(d + 3)) % 3u];
}
static void options_tick(void *u, uint32_t scene) {
    (void)u; (void)scene;
    fzx_opt_report[3] = opt_row; fzx_opt_report[4] = opt_ask; fzx_opt_report[5] = fzx_settings_mono();
    if (opt_ask == OPT_ASK_ERASE) {
        if (input.repeat & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN)) { opt_yes = !opt_yes; text_dirty = true; MENU_SE(30u); }
        if (input.edges & PAD_B) { opt_ask = OPT_ASK_NONE; ++fzx_opt_report[2]; text_dirty = true; MENU_SE(16u); }
        else if (input.edges & (PAD_A | PAD_START)) {
            if (opt_yes) {
                const fzx_rec_result_t r = fzx_records_erase_all();
                fzx_settings_reset();
                fzx_opt_report[6] = r; ++fzx_opt_report[1];
                opt_failed = r != FZX_REC_OK;
                opt_ask = OPT_ASK_DONE;
                MENU_SE(62u);
            } else { opt_ask = OPT_ASK_NONE; ++fzx_opt_report[2]; MENU_SE(16u); }
            text_dirty = true;
        }
        return;
    }
    if (opt_ask == OPT_ASK_DONE) {
        if (input.edges & (PAD_A | PAD_B | PAD_START)) { opt_ask = OPT_ASK_NONE; text_dirty = true; MENU_SE(16u); }
        return;
    }
    if (input.repeat & PAD_UP) { opt_step(-1); text_dirty = true; MENU_SE(30u); }
    else if (input.repeat & PAD_DOWN) { opt_step(1); text_dirty = true; MENU_SE(30u); }
    if (opt_row == OPT_SOUND && ((input.repeat & (PAD_LEFT | PAD_RIGHT)) || (input.edges & PAD_A))) {
        (void)fzx_settings_set_mono(!fzx_settings_mono());
        ++fzx_opt_report[0]; fzx_opt_report[5] = fzx_settings_mono();
        text_dirty = true; MENU_SE(30u);
        return;
    }
    if (opt_row == OPT_CLEAR && (input.edges & PAD_A)) { opt_ask = OPT_ASK_ERASE; opt_yes = 0; text_dirty = true; MENU_SE(62u); return; }
    const bool leave = (input.edges & (PAD_B | PAD_START)) || (opt_row == OPT_EXIT && (input.edges & PAD_A));
    if (leave) { opt_row = OPT_SOUND; if (request(FZX_SCN_MODES, RANK_GOTO)) MENU_SE(16u); }
}
/* The screen is all sprites (no text): the cursor row uses the selected table, the VS rows the greyed one. */
static void options_draw(void) { text_dirty = false; }
static unsigned options_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 40u) return 0;
    unsigned n = 0;
    static const uint16_t label_at[OPT_ROWS] = {UI_aOptionsVsCom2P3PTex, UI_aOptionsVsSlotTex, UI_aOptionsVsHandicapTex,
        UI_aOptionsSoundModeTex, UI_aOptionsAllDataClearTex, UI_aOptionsExitTex};
    ui_rect(span + n++, 0, 0, 319, 223, UI_BG, false);
    ui_sprite(span + n++, UI_aOptionsFalconHelmetTex, 32, 0);
    ui_sprite(span + n++, UI_aOptionsTex, 112, 18);
    ui_sprite(span + n++, UI_aOptionsFalconHelmetTex, 224, 0);
    for (unsigned i = 0; i < OPT_ROWS; ++i) {
        if (i == OPT_EXIT) continue;
        const bool here = i == opt_row && opt_ask == OPT_ASK_NONE;
        const unsigned pal = i < OPT_SOUND ? MA_PAL_GREY : here ? MA_PAL_SELECTED : MA_PAL_NORMAL;
        MSPRITE(span + n++, OPT_SELECT_OPTION_ROW, 20, opt_y[i] - 2, pal);
        ui_sprite(span + n++, label_at[i], 24, opt_y[i]);
        if (i < OPT_SOUND) ui_rect(span + n++, 24, opt_y[i], 211, opt_y[i] + 15, UI_BLACK, true);   /* greys the label */
        if (here) MSPRITE(span + n++, OPT_SELECT_OPTION_ARROW, 206, opt_y[i], pal);
    }
    ui_sprite(span + n++, UI_aOptionsExitTex, 24, opt_y[OPT_EXIT]);
    if (opt_row == OPT_EXIT && opt_ask == OPT_ASK_NONE) MSPRITE(span + n++, OPT_SELECT_OPTION_ARROW, 100, opt_y[OPT_EXIT], MA_PAL_SELECTED);
    {   /* the sound mode value */
        const bool here = opt_row == OPT_SOUND && opt_ask == OPT_ASK_NONE;
        const unsigned pal = here ? MA_PAL_SELECTED : MA_PAL_NORMAL;
        if (fzx_settings_mono()) { if (here) MSPRITE(span + n++, OPT_VALUES_MONO_SELECTED, 140, opt_y[OPT_SOUND], pal); else MSPRITE(span + n++, OPT_VALUES_MONO, 140, opt_y[OPT_SOUND], pal); }
        else { if (here) MSPRITE(span + n++, OPT_VALUES_STEREO_SELECTED, 140, opt_y[OPT_SOUND], pal); else MSPRITE(span + n++, OPT_VALUES_STEREO, 140, opt_y[OPT_SOUND], pal); }
    }
    if (opt_ask == OPT_ASK_ERASE) {
        MSPRITE(span + n++, OPT_CONFIRM_CONFIRM, 80, 72, MA_PAL_NORMAL);
        if (opt_yes) MSPRITE(span + n++, OPT_CONFIRM_YES_SELECTED, 104, 106, MA_PAL_SELECTED); else MSPRITE(span + n++, OPT_CONFIRM_YES, 104, 106, MA_PAL_NORMAL);
        if (opt_yes) MSPRITE(span + n++, OPT_CONFIRM_NO, 176, 106, MA_PAL_NORMAL); else MSPRITE(span + n++, OPT_CONFIRM_NO_SELECTED, 176, 106, MA_PAL_SELECTED);
    } else if (opt_ask == OPT_ASK_DONE) {
        MSPRITE(span + n++, OPT_CONFIRM_ERASED, 80, 96, opt_failed ? MA_PAL_GREY : MA_PAL_NORMAL);
    }
    return n;
}
#elif FZX_MENUS_PART == 2
/* The records page: a header with the two mode tabs, five row plates, best lap and max speed plates, the ghost marker. */
static unsigned records_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 24u) return 0;
    const bool ta = browser->kind == FZX_REC_TA;
    unsigned n = 0;
    ui_rect(span + n++, 0, 0, 319, 223, UI_BG, false);
    if (ta) MSPRITE(span + n++, REC_TABS_TIME_ATTACK_SELECTED, 40, 12, MA_PAL_SELECTED); else MSPRITE(span + n++, REC_TABS_TIME_ATTACK, 40, 12, MA_PAL_NORMAL);
    if (ta) MSPRITE(span + n++, REC_TABS_DEATH_RACE, 144, 12, MA_PAL_NORMAL); else MSPRITE(span + n++, REC_TABS_DEATH_RACE_SELECTED, 144, 12, MA_PAL_SELECTED);
    MSPRITE(span + n++, REC_ARROWS_LEFT, 24, 36, MA_PAL_NORMAL);
    MSPRITE(span + n++, REC_ARROWS_RIGHT, 288, 36, MA_PAL_NORMAL);
    if (ta) {
        MSPRITE(span + n++, REC_ROWBAR_TOP_FIVE_PLATE, 16, 52, MA_PAL_NORMAL);
        for (unsigned i = 0; i < FZX_REC_TOP; ++i) MSPRITE(span + n++, REC_ROWBAR_RECORD_ROW, 16, 68 + 16 * (int)i, i ? MA_PAL_NORMAL : MA_PAL_SELECTED);
        MSPRITE(span + n++, REC_ROWBAR_BEST_LAP_PLATE, 16, 156, MA_PAL_NORMAL);
        MSPRITE(span + n++, REC_ROWBAR_MAX_SPEED_PLATE, 16, 180, MA_PAL_NORMAL);
#if ENG_GHOST
        const int ghost = fzx_records_ghost_machine(fzx_cup_def(FZX_CUP_JACK)->course[browser->course]);
        if (ghost >= 0) MSPRITE(span + n++, REC_GHOST_GHOST, 16, 204, MA_PAL_SELECTED);
#endif
    } else {
        MSPRITE(span + n++, REC_ROWBAR_BEST_LAP_PLATE, 16, 100, MA_PAL_NORMAL);
        MSPRITE(span + n++, REC_ROWBAR_RECORD_ROW, 16, 116, MA_PAL_SELECTED);
    }
    return n;
}
static const fzx_scn_menu_hooks_t records_hooks = {menus_preload, menus_cancel, records_span};
#elif FZX_MENUS_PART == 3
/* The pause panel. With the art placed in the race's VRAM (fzx_pause_art_place) it is sprites appended to each race
 * frame's list; without room it is a text panel. Items and logic as before. */
#define PAUSE_ART_BYTES ((MA_PAUSE_CURSOR_CURSOR + 128u + 31u) & ~31u)
static uintptr_t pause_vram;
static bool pause_locked;
void fzx_pause_art_place(const vdp1_vram_partitions_t *parts, uint32_t top, uint32_t floor_min) {
    pause_vram = 0;
    if (top < PAUSE_ART_BYTES) return;
    const uint32_t at = (top - PAUSE_ART_BYTES) & ~31u;
    if (at < floor_min) return;
    const uint16_t *src = (const uint16_t *)menus_art_base();
    volatile uint16_t *dst = (volatile uint16_t *)((uintptr_t)parts->texture_base + at);
    for (unsigned i = 0; i < PAUSE_ART_BYTES / 2u; ++i) dst[i] = src[i];
    pause_vram = (uintptr_t)parts->texture_base + at;
}
/* Called while building each race frame's list (engine_main.c): the pause panel over the frozen race. */
unsigned fzx_pause_append(vdp1_cmdt_t *cmds, unsigned cap) {
    if (!paused || !pause_vram || cap < 8u) return 0;
    const uintptr_t b = pause_vram;
    const int px = 96, py = 56;
    unsigned n = 0;
    msprite_at(cmds + n++, b, MA_PAUSE_PANEL_PANEL, MA_PAUSE_PANEL_PANEL_W, MA_PAUSE_PANEL_PANEL_H, px, py, MA_PAL_NORMAL);
    msprite_at(cmds + n++, b, MA_PAUSE_TITLE_PAUSE, MA_PAUSE_TITLE_PAUSE_W, MA_PAUSE_TITLE_PAUSE_H, px + 32, py + 6, MA_PAL_NORMAL);
    for (unsigned i = 0; i < 3u; ++i) {
        const bool on = i == pause_at;
        unsigned at;
        if (i == 0u) at = on ? MA_PAUSE_ITEMS_CONTINUE_SELECTED : MA_PAUSE_ITEMS_CONTINUE;
        else if (i == 1u) at = pause_locked ? (on ? MA_PAUSE_ITEMS_RETRY_NO_SPARES_SELECTED : MA_PAUSE_ITEMS_RETRY_NO_SPARES)
                                            : (on ? MA_PAUSE_ITEMS_RETRY_SELECTED : MA_PAUSE_ITEMS_RETRY);
        else at = on ? MA_PAUSE_ITEMS_QUIT_SELECTED : MA_PAUSE_ITEMS_QUIT;
        msprite_at(cmds + n++, b, at, 96, 16, px + 28, py + 34 + 22 * (int)i, on ? MA_PAL_SELECTED : MA_PAL_NORMAL);
    }
    msprite_at(cmds + n++, b, MA_PAUSE_CURSOR_CURSOR, 16, 16, px + 8, py + 34 + 22 * (int)pause_at, MA_PAL_SELECTED);
    return n;
}
static void pause_draw(bool locked) {
    static const char *const item[3] = { "CONTINUE", "RETRY", "QUIT" };
    pause_locked = locked;
    dbgio_printf("[H[2J");
    if (!pause_vram) {   /* no room in this race's VRAM: the text panel */
        dbgio_printf("[8;9H+----------------------+");
        dbgio_printf("[9;9H|        PAUSE         |");
        dbgio_printf("[10;9H+----------------------+");
        for (unsigned i = 0; i < 3u; ++i)
            dbgio_printf("[%u;9H|  %s %-8s%-9s|", 11u + i, i == pause_at ? ">" : " ", item[i], i == 1u && locked ? "NO SPARES" : "");
        dbgio_printf("[14;9H+----------------------+");
    }
    dbgio_flush();
    fzx_scn_pause[5] = pause_at;
}
#endif
