# Beta menu sprites

Run `python tools/menus_polish_art.py --finish-dir path/to/finish_menu_ui` from the
worktree root, pointing to the existing local FINMENU bake, its JSON descriptor and
receipt. The generated banks, HOST-preview.png and art.receipt stay in generated/menus/.
The receipt specifies each sprite's byte offset and native dimensions within its bank.

All sprite pixels are linear CLUT4, high nibble first. Each palette is 16 big-endian
RGB1555 entries with transparent index zero. Use menu_palette.pal for normal sprites,
menu_selected.pal for selected sprites and opt_greyed.pal for unavailable VS rows.
Draw the pause panel over the frozen race; its centre is transparent. The pause items
include local FINMENU Continue, Retry and Quit labels. The no-spares version retains
Retry and adds the qualifier. Use the corresponding normal or selected row offset.

The records row and three plates are backgrounds. Overlay the existing BEST/LAP and
MAX SPEED labels and the top-five heading. The ghost marker shows two offset traces.
Reuse existing option labels on the option row; the confirmation bank includes the
question panel, four Yes/No states composed from FINMENU, and the completion panel.
The HOST sheet uses sample values. Confirmation and erase semantics belong to the lane.
