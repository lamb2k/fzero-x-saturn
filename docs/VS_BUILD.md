# VS Battle, race side (lane claude/vs-build) - DRAFT

Owner decision 2026-12-12: VS Battle is two humans and two COM with a cropped split (each half a slice of the full view, not the
original's squash), no clouds in view 2 (in this build: in neither view), chunk cap 18. The look is approved by the owner from stills
before anything ships. Everything here is behind `ENG_VS_LIVE=1` (default 0: no image changes). Timing tier: EMULATOR (Ymir), i.e.
MODELLED. Nothing here is hardware.

## What is built (`ENG_VS_LIVE=1`, implies `ENG_VS_MEASURE=1 ENG_VS_HALF=2 ENG_VS_DRAW=1 ENG_VS_CLOUDS=0`, `ENG_BAL_CLOUDS=0`)
- **Two live views in one picture.** View 1 is the top band (rows 8..111), view 2 the bottom band (112..215), each the same projection
  with its band's centre (a crop: focal kept, vertical extent halved). One VDP1 list: first view prelude, road, cars; then
  `[clip 1][second human's car][clip 2][view 2 skyline, floor polygons][view 2 road][view 2 cars]` (engine_vs_measure.c `fzx_vs_append`).
- **VDP2 floor per view on one RBG0.** Parameter A (W0 line window) is view 1's floor, parameter B (W1 line window) is view 2's floor; the
  clouds' parameter-B machinery is reused (`clouds_vdp2_native.c` under `ENG_VS_LIVE`): B maps the floor's own characters and map and the
  same coefficient table, the staged table and window come from view 2's `fzx_floor_rbg_prepare`, queued in the clouds bank so both views'
  tables change at the same frame change. Rows outside both windows show the back screen.
- **Band-correct sky.** The per-line back-screen colours of view 2 are written into the same bank after view 1's
  (`fzx_clouds_sky_lines2`), rows outside a view's band stay black. Skyline sprites per view.
- **Second human.** `body2` in engine_drive.c: pad 2 (`smpc_peripheral_digital_port(2)`) through `fzx_phys_pad` and `fzx_phys_step`, no contact
  or attacks yet (see Open). No pad 2 connected: the gate's scripted driver (cfg words below).
- **Cars.** Each view draws its own human and the other human as 3D poses (`fzx_closeup_draw_pose`, slots 3, 4, 5); the two COM are the
  field's cars of view 1 only so far. All 3D cars use the resident pack (the first player's machine): see Open.
- **HUD per view.** Speed, lap, time, `POS n/N`, energy %, and FINISH or the start count, in each band (engine_drive.c `vs_hud_view`).
  Places are live ranks over the humans and the COM along the field's line.
- **Finish handling and result** (engine_vs.c, engine_vs.h): each human is FINISHED, RETIRED (spinning, crashed, falling) or QUIT. The
  snapshot `fzx_vs_result` is cleared (`published = 0`) at every run's start (hook `fzx_vs_begin` at the scenes' race begin, a retry
  included) and published once, `published` set last, when both humans have a terminal outcome (`fzx_vs_over` ends the race in the scenes)
  or at the quit. Place is overall, 1..entrant_count including COM (a COM that crossed first counts, one that has not is behind); equal
  times between the humans go to the first port; an unclassified human has place 0 and race_ms 0.
- **Entry.** `fzx_vs_entry` is gate-only until the front end defines its own (`ENG_VS_ENTRY_EXTERNAL`): two distinct machines, COM on.
  `fzx_vs_entry.com_enabled == 0` builds the field solo (the humans alone).

## Integration points in files Codex owns (6 lines in engine_scenes.c, all `#if ENG_VS_LIVE`)
`fzx_vs_begin(race_run_id)` after `race_run_id` is set; the race-end test uses `fzx_vs_over()` instead of the first human's flags;
`fzx_vs_quit()` in `race_quit`. The mode table has no VS row: with ENG_VS_LIVE the field follows the entry, not the mode.

## Gate-only pokes (engine_drive.c / engine_vs.c)
`fzx_vs_pad2_override` (bit 16 set: a pad word for human 2), `fzx_vs_cfg2[0]` scripted start delay, `[1]` scripted boost period, `[2]` retire
tick, `[3]` grid offset; `fzx_vs_ctl` bit 0 never publishes (control), bit 1 publishes the previous run's id (control).

## Gate rows (tools/engine_gate_matrix.json, engine_gate.py `vs_check`)
Image `scenes-vs` (and `scenes-vs-r03` for White Land 1): scenes-drv plus `ENG_VS_LIVE=1 E1_FIELD=2 E0_CHUNK_CAP=18`. Course rows `vs-mute-city-2`
(with a determinism pair), `vs-sand-ocean-1`, `vs-white-land-1` carry the margin, cadence and memory rows; the scenario rows `vs-p2ahead`,
`vs-retire`, `vs-guests` (machine 33 twice), `vs-comoff` carry the `vs` check (published, run id, statuses, places, times). Controls
`ctl-vs-unpublished` and `ctl-vs-stale` must fail the `vs` check. The `host` row of a VS row is INFO by design (one player against 29
rivals in the references; the VS race has 2 rivals and a second human).

## Open
- **Per-machine models.** One 3D pack is resident (machine of the first player). The second human's 3D car and the first human in view 2
  use it. Two packs, or roster sprites for the other human, is a memory and time decision.
- **Attacks and contact for the second human.** The attacks module and the field's external vehicle are the first player's only. A second
  external vehicle (`SH2Z_VEH_EXTERNAL`) and the attack hooks for two bodies are not done.
- **COM in view 2.** The two COM are drawn in view 1 only.
- **Image selection.** VS needs `E1_FIELD=2`; the shipped race image has 29 rivals. A runtime field size or a second image is the
  coordinator's call.
- **Time.** See the numbers in the hand-back; 3D cars are the largest new master cost.
