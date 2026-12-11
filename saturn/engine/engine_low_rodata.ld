/* Read-only data in low work RAM (ENG_LOW_COLD, engine_low.x). Only the effects tables below are read during a
 * race frame. The tables are generated and listed by section name (each name is unique in the image).
 *   fzx_course_index  the course bundle's index (8 B a course); the selected row is read from its disc file into
 *                   high work RAM at LOAD (engine_courses.c) and the race reads it through fzx_cid
 *   card_tracks, card_cells   the LOAD cards, copied to VDP2 by the CPU at LOAD
 *   stock_machine   the stock machines, read by machine select (grades) and at LOAD (fzx_machine_tune)
 *   fzx_fx_boosters, fzx_fx_guest_boosters   the race effects' booster rows (ENG_FX): a few halfwords of a row are read a
 *                   frame for each racer drawn; only the scenes image links this file (lane fx-3) */
*(.rodata.fzx_course_index)
*(.rodata.card_tracks)
*(.rodata.card_cells)
*(.rodata.stock_machine)
*(.rodata.fzx_fx_boosters)
*(.rodata.fzx_fx_guest_boosters)
*(.rodata.empty_row)
/* Menu audio (ENG_SND_MENU, engine_snd.c): its functions, effect table and state (.bss.lowcold.snd_menu) run and are
 * read only outside a race. Hand-listed because the generated cold-function census list does not name them. */
*(.text.fzx_snd_menu)
*(.rodata.fzx_snd_menu)
/* The roster's LOAD (ENG_ROSTER; lane speed-6): its set directory (read at LOAD, and two fields on a slot fill), the load functions and
 * the name lookup run outside the race frame. Hand-listed: the cold-function census was made without the roster. */
*(.rodata.fzx_rz_sets)
*(.text.fzx_roster_select_load)
*(.text.fzx_drive_roster_load)
*(.text.fzx_roster_set)
*(.text.find)
