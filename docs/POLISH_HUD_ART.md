# Results-independent HUD art

Run `python tools/hud_polish_art.py` from the worktree root. The local files are in
`generated/hud/`. The HOST sheet shows the new art at native size. Keep HUD.PAK and
the countdown packs for the existing readouts and cues.

Load hud_palette.bin as 16 big-endian RGB1555 words in one aligned CRAM palette bank,
with entry zero transparent. Each .bin texture file is a sequence of 32-byte cells.
Use art.receipt for each sprite's first cell, width and height. Cells within a sprite
are contiguous, left to right, then top to bottom. Upload the banks once.

The gauge has 12 fill cells. For fill amount 0..96, cell i uses step
clamp(amount - 8*i, 0, 8), in either normal or low colours. The outline is 12 by 3
cells. Write the fill cells to its middle row. For the rank append ST, ND, RD
or TH (11..13 use TH), then /30 as appropriate. The LAP tag precedes the existing
timer digits. Swap the banner tiles for FINAL LAP or GOAL.

296 cells occupy 9,472 pattern bytes. The palette adds 32 bytes. The count excludes
the existing HUD, countdown, name table and any engine-side alignment between banks.
