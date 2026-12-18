/* Pause, records and options screens (lane polish-menus). Included three times by engine_scenes.c, once per part,
 * so the code lives here while the scene state it reads stays private to that file:
 *   FZX_MENUS_PART 1 (before options_tick): shapes and the options screen
 *   FZX_MENUS_PART 2 (after the records browser): the records draw
 *   FZX_MENUS_PART 3 (before the pause tick): the pause draw
 * Stand-ins: filled VDP1 plates and VDP2 text until the art of generated/menus/ arrives (docs/MENUS.md). */
#if FZX_MENUS_PART == 1
#include "engine_settings.h"
/* One filled rectangle (inclusive corners). half: a half-transparent black shade (greys what is below). */
static void ui_rect(vdp1_cmdt_t *cmd, int x0, int y0, int x1, int y1, uint16_t color, bool half) {
    vdp1_cmdt_draw_mode_t mode = {.pre_clipping_disable = 1, .end_code_disable = 1};
    if (half) mode.cc_mode = VDP1_CMDT_CC_HALF_TRANSPARENT;
    memset(cmd, 0, sizeof(*cmd));
    vdp1_cmdt_polygon_set(cmd);
    vdp1_cmdt_draw_mode_set(cmd, mode);
    vdp1_cmdt_color_set(cmd, color);
    cmd->cmd_xa = x0; cmd->cmd_ya = y0; cmd->cmd_xb = x1; cmd->cmd_yb = y0;
    cmd->cmd_xc = x1; cmd->cmd_yc = y1; cmd->cmd_xd = x0; cmd->cmd_yd = y1;
}
#define UI_NAVY  RGB1555(1, 2, 3, 10)
#define UI_BLUE  RGB1555(1, 4, 9, 22)
#define UI_SKY   RGB1555(1, 10, 20, 31)
#define UI_RED   RGB1555(1, 24, 3, 3)
#define UI_BLACK RGB1555(1, 0, 0, 0)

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
static void options_draw(void) {
    if (!text_dirty) return;
    text_dirty = false;
    dbgio_printf("\x1b[H\x1b[2J");
    for (unsigned i = 0; i < 3u; ++i) dbgio_printf("\x1b[%u;23H-- --", (unsigned)(opt_y[i] + 4) / 8u + 1u);
    dbgio_printf("\x1b[%u;23H%s%s%s", (unsigned)(opt_y[OPT_SOUND] + 4) / 8u + 1u,
                 fzx_settings_mono() ? " STEREO  " : "<STEREO> ", "", fzx_settings_mono() ? "<MONO>" : " MONO ");
    if (opt_ask == OPT_ASK_ERASE) {
        dbgio_printf("\x1b[11;11HERASE ALL DATA?\x1b[13;7HRECORDS, GHOSTS AND PROGRESS\x1b[15;9H%sYES%s    %sNO%s",
                     opt_yes ? "<" : " ", opt_yes ? ">" : " ", opt_yes ? " " : "<", opt_yes ? " " : ">");
    } else if (opt_ask == OPT_ASK_DONE) {
        dbgio_printf(opt_failed ? "\x1b[13;12HERASE FAILED" : "\x1b[13;12HDATA ERASED");
        dbgio_printf("\x1b[15;13HA: OK");
    }
    dbgio_printf("\x1b[26;3HUP/DOWN SELECT  LEFT/RIGHT CHANGE  B BACK");
}
static unsigned options_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 18u) return 0;
    unsigned n = 0;
    ui_rect(span + n++, 12, 62, 307, 205, UI_NAVY, false);          /* panel behind the rows */
    if (opt_ask == OPT_ASK_NONE) ui_rect(span + n++, 16, opt_y[opt_row] - 3, 303, opt_y[opt_row] + 15, UI_BLUE, false); /* cursor bar */
    ui_sprite(span + n++, UI_aOptionsFalconHelmetTex, 32, 0);
    ui_sprite(span + n++, UI_aOptionsTex, 112, 18);
    ui_sprite(span + n++, UI_aOptionsFalconHelmetTex, 224, 0);
    ui_sprite(span + n++, UI_aOptionsVsCom2P3PTex, 24, 70);
    ui_sprite(span + n++, UI_aOptionsVsSlotTex, 24, 90);
    ui_sprite(span + n++, UI_aOptionsVsHandicapTex, 24, 110);
    ui_sprite(span + n++, UI_aOptionsSoundModeTex, 24, 130);
    ui_sprite(span + n++, UI_aOptionsAllDataClearTex, 24, 150);
    ui_sprite(span + n++, UI_aOptionsExitTex, 24, 184);
    ui_rect(span + n++, 16, 67, 303, 125, UI_BLACK, true);          /* greys the three VS rows */
    if (opt_ask != OPT_ASK_NONE) {
        ui_rect(span + n++, 40, 72, 279, 152, UI_BLACK, false);
        ui_rect(span + n++, 44, 76, 275, 148, UI_NAVY, false);
        ui_rect(span + n++, 44, 76, 275, 84, UI_RED, false);
    }
    return n;
}
#elif FZX_MENUS_PART == 2
/* The records page: a header with the two mode tabs, five row plates, best lap and max speed plates, the ghost marker. */
static unsigned records_span(vdp1_cmdt_t *span, unsigned capacity) {
    if (capacity < 16u) return 0;
    const bool ta = browser->kind == FZX_REC_TA;
    unsigned n = 0;
    ui_rect(span + n++, 0, 0, 319, 33, UI_NAVY, false);
    ui_rect(span + n++, ta ? 16 : 144, 10, ta ? 135 : 263, 27, UI_BLUE, false);   /* the selected tab */
    ui_rect(span + n++, 8, 48, 311, 63, UI_BLUE, false);                            /* course banner */
    if (ta) {
        for (unsigned i = 0; i < FZX_REC_TOP; ++i)
            ui_rect(span + n++, 8, 76 + 16 * (int)i, 311, 89 + 16 * (int)i, i ? UI_NAVY : UI_BLUE, false);
        ui_rect(span + n++, 8, 164, 311, 177, UI_NAVY, false);
        ui_rect(span + n++, 8, 180, 311, 193, UI_NAVY, false);
#if ENG_GHOST
        const int ghost = fzx_records_ghost_machine(fzx_cup_def(FZX_CUP_JACK)->course[browser->course]);
        if (ghost >= 0) ui_rect(span + n++, 8, 196, 311, 209, UI_RED, false);
#endif
    } else {
        ui_rect(span + n++, 8, 92, 311, 105, UI_BLUE, false);
    }
    return n;
}
static const fzx_scn_menu_hooks_t records_hooks = {NULL, NULL, records_span};
#endif
#elif FZX_MENUS_PART == 3
/* The pause panel (text stand-in until the pause art lands): the race stays on screen behind it. Items and logic as before. */
static void pause_draw(bool locked) {
    static const char *const item[3] = { "CONTINUE", "RETRY", "QUIT" };
    dbgio_printf("\x1b[H\x1b[2J");
    dbgio_printf("\x1b[8;9H+----------------------+");
    dbgio_printf("\x1b[9;9H|        PAUSE         |");
    dbgio_printf("\x1b[10;9H+----------------------+");
    for (unsigned i = 0; i < 3u; ++i)
        dbgio_printf("\x1b[%u;9H|  %s %-8s%-9s|", 11u + i, i == pause_at ? ">" : " ", item[i], i == 1u && locked ? "NO SPARES" : "");
    dbgio_printf("\x1b[14;9H+----------------------+");
    dbgio_printf("\x1b[16;9H UP/DOWN  A SELECT  START BACK");
    dbgio_flush();
    fzx_scn_pause[5] = pause_at;
}
#endif
