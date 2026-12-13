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

## Budget fit (lane vs-build-2; EMULATOR timing = MODELLED; limit critical p99 24.485 ms)
Measured first (mean ms per frame, MC2, from the run counters): a 3D pose costs about 0.8-1.0 ms even at the smallest LOD (setup dominates, so
the LOD barely matters: all five LOD 5 3.0 vs 4/5 3.1), the first human's own car at LOD 1 in view 1 costs 3.5 ms on the master, the second view's
prelude 7.1 ms (floor 4.1, sky lines 1.7, skyline 0.8, sources 0.6), its physics 1.4 ms, the six HUD strings through `snprintf` about 0.4 ms.
The p99 frames load both processors, so moving whole jobs only helps a little; the fit needed less work. What was done:
- **The humans' extra 3D cars are a claimed job** (engine_vs_measure.c, dual-claim-1 as the effects' jobs): the slave takes them after its track,
  else the master at its claim point. In the final build the slave takes it on 91 % of MC2 frames, 99.9 % of SO1 and 44 % of WL1 (counters `fzx_vs_cars_stat`). Alone worth
  about 2 ms of critical p99 on MC2 against the master doing them. The closeup state is shared, so a whole job moves, and each side purges.
- **Own cars at LOD 4** (`ENG_VS_LOD_OWN` second view, `ENG_VS_LOD_OWN1` the first view's, default 4). The first human's own car at LOD 1 was 3.5 ms
  on the master; at LOD 4 about 1.2. This is the visible cut: the car seen from behind is 3D but coarser than in 1P. The other human stays LOD 5.
- **Second view's chunk cap 12** (`ENG_VS_CAP2`, default 12 in a VS build; the first view keeps 18): the band is half a screen. Saves the slave 1.1 ms on WL1.
- **HUD text without `snprintf`** (engine_drive.c `vs_hud_view`): the same bytes (compared with `snprintf` over 2 million random values on the host), 0.4 ms of master.
- Counted honestly now: the list copy and the wait for the cars job are in the critical path (`wait_road_ticks`), which earlier numbers left out.
Numbers (critical mean / p99 / max, master p99, slave p99, `over2` 0 on every row):

| arm | MC2 | SO1 | WL1 |
|---|---|---|---|
| no cars, no HUD (earlier lane) | 20.7 / 22.14 | 20.9 / 21.93 | 21.0 / 25.57 |
| own LOD 4 + other LOD 5, master builds the cars (earlier lane) | 25.3 / 27.17 | n/a | 24.1 / 27.13 |
| + claimed job, cap2 18, own 4 (l7) | 22.5 / 25.23 | 22.5 / 23.71 | 22.1 / 25.46 |
| + cap2 12/10 (l10, l11) | 24.97 / 24.56 | 23.8 | 24.88 / 24.84 |
| + HUD without snprintf (l13, own 5, cap2 10) | 24.48 | 23.43 | 24.58 |
| + own cars of both views at LOD 4, cap2 12 (final, l16) | 20.3 / **22.94** | 20.0 / **21.61** | 19.9 / **23.41** |
| final, gate rows after the scripted second human drives R03 on WL1 (it retired before and drew less) | **22.95** | **21.61** | **24.04** |

Final margins against 24.485: MC2 1.5, SO1 2.9, WL1 0.44 ms (the WL1 gate row now has both humans racing the whole course; WL1 is slave bound, slave p99 about 22.8). WL1 is the tight one: any added work there needs a matching cut.

## Open
- **Per-machine models.** One 3D pack is resident (machine of the first player). The second human's 3D car and the first human in view 2
  use it. Two packs, or roster sprites for the other human, is a memory and time decision.
- **Attacks and contact for the second human.** The attacks module and the field's external vehicle are the first player's only. A second
  external vehicle (`SH2Z_VEH_EXTERNAL`) and the attack hooks for two bodies are not done.
- **COM in view 2.** The two COM are drawn in view 1 only (the field's sprite and cell machinery is one camera; a second pass would cost more than the margin).
- **Image selection.** VS needs `E1_FIELD=2`; the shipped race image has 29 rivals. A runtime field size or a second image is the
  coordinator's call.
- **Time.** See the numbers in the hand-back; 3D cars are the largest new master cost.
