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
- **Cars.** Each view draws its own human and the other human as 3D poses (`fzx_closeup_draw_pose`, slots 3, 4, 5), each human from its own machine's
  pack (see "Gaps lane" below); the two COM are the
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

## Gaps lane (claude/vs-gaps; EMULATOR timing = MODELLED; limit critical p99 24.485 ms)
Measured first at 057854e (the three vs course rows, arm m0): critical p99 MC2 22.94, SO1 21.61, WL1 24.04, cadence 0 over two; cars job (3 poses) 3.1 ms per build on either
processor, built by the slave on 91 % / 99.9 % / 64 % of MC2 / SO1 / WL1 frames; second view prelude 7.1 / 7.3 / 6.8 ms on the master (floor 4.1, sky lines 1.7, skyline 0.5-0.8,
sources 0.6), its physics 1.4 / 1.4 / 2.6 ms, camera 0.16.
- **The second human's own machine.** A second pack is loaded beside the first one's (`engine_closeup.c`, `VS_P2`): slots 3 and 4 (the second human in the first view and
  its own car in the second view) draw from it, slots 0, 1, 2, 5 from the first human's pack (the session's machine, as before). The second human's machine is
  `fzx_vs_entry.player[1].machine_id`, read at LOAD (the front end publishes it before it requests LOAD, as the contract says); a guest (33, 34) works as any machine
  (look-locked art, untouched). The same machine as the first human, or a machine without a pack, shares the first pack (`fzx_vs_p2pack[0]` 0). The pack is read before the first
  one's into the same work RAM buffer, only its metadata (at most 22,088 B) is kept (low work RAM, cold section) and its texels go to VDP1 VRAM below the first pack's region.
  Memory cost (MODELLED build, MC2): **low work RAM +30,688 B** (metadata 22,528, work 5,824, draw state, palettes; 61 KB of the low block stay free), **VDP1 VRAM +23,264 B**
  (one pack's texel region, sized for the largest), HWRAM about 0.5 KB less master stack with the pack alone (28.76 KB unused against 29.24, floor 20.48; 31.1 KB at the final head). Time: none to speak of (an
  own-pack pose is the same work as before): p99 with the pack alone MC2 22.96, SO1 21.63, WL1 24.02. The guest case is gated by `vs-guests` (machine 33 twice: the second human loads the guest pack). The body colour of the
  second human is its machine's default (the session's skin applies to the first human only).
- **HUD.** While the race draws (`fzx_race_render_callback`), the HUD font's 4 bpp cells get a one-pixel black outline in their own clear pixels (`vs_hud_font`, engine_main.c; value 1,
  set to black in palette 63; idempotent); the plain font is reloaded when the race lets go, so no menu changes. It costs nothing per picture (NBG3 text), a few ms once at race
  start (not measured; it sits before the countdown). The text is inside the picture now (the second line starts at column 3 like the digits of the first, x = 16, instead of the black border at x = 8..12).
- **Grid.** The second human takes a grid place of its own (`grid2_place`, engine_drive.c): the field's grid is 146 + 100 p units behind the line, column p mod 4, columns 100
  apart, and the first human's start body is its place's (the tier grid puts it last, 30 on a full field). The second human takes the next place back, else the one ahead
  (here 29, one row ahead and one column to the left), moved along the first machine's forward and left rows. A gate poke `fzx_vs_cfg2[3]` (units to the left) still overrides.
- **Gate.** `vs` rows now also check the second human's own pack (`fzx_vs_p2pack`, the entry's machine), the HUD outline (written once per race, font restored after) and the grid
  place (`fzx_vs_grid2`); controls `ctl-vs-p2same`, `ctl-vs-nohudfont` (`fzx_vs_ctl` bit 2), `ctl-vs-grid` must fail them.
- **COM cars in the second view: measured, not landed** (branch claude/vs-gaps-com2, experiment only). Two more poses (slots 6, 7, LOD 5, sorted with the humans' cars) need
  `FZX_CLOSEUP_CARS` 8: +8 KB VDP1 VRAM, +28.6 KB low work RAM (the tables of the two slots), +6.5 KB of HWRAM (master stack unused 31.1 to 24.4 KB, floor 20.5) for the larger command
  buffer. In the scripted scenario the COM cars are in the second view on 1 to 10 % of the frames: p99 with them drawn within 300 units MC2 23.18, SO1 22.18, WL1 24.12 (margin 0.36),
  drawn within 3000 units MC2 23.69, SO1 22.83, WL1 **24.74** (over by 0.26). A pose costs 0.4 to 2 ms on the frame it is drawn, so an encounter with both COM in view puts WL1 over; it
  needs a matching cut of 0.3 to 0.8 ms (ENG_VS_CAP2 10 is about 0.6 on WL1) and the memory above. Not built on the engine line while it is off by default.
- **Human contact and attacks for the second human: effort only.** The attacks module and the field's external vehicle exist once, for the first player: a second
  `SH2Z_VEH_EXTERNAL` vehicle in the field (contact against the field's cars and the first human), the attack hooks (`engine_attacks.c`, input, damage, KO credit) for two bodies,
  and the HUD/results for the second human's energy and KOs. Human-human contact is the smaller piece (estimates, not measured) (a body-body test in `engine_drive.c` after both steps, a few hundred cycles
  a tick; about 2 to 3 days with the gate scenarios); attacks for two bodies are the larger (the module has first-player globals; about a week).

## Open
- **Per-machine models.** Done (gaps lane): one pack per human. A third pack (a COM with its own machine) is not needed; the COM are the field's.
- **Attacks and contact for the second human.** The attacks module and the field's external vehicle are the first player's only. A second
  external vehicle (`SH2Z_VEH_EXTERNAL`) and the attack hooks for two bodies are not done.
- **COM in view 2.** The two COM are drawn in view 1 only (the field's sprite and cell machinery is one camera). Measured as 3D poses in the gaps lane: see above.
- **Image selection.** VS needs `E1_FIELD=2`; the shipped race image has 29 rivals. A runtime field size or a second image is the
  coordinator's call.
- **Time.** See the numbers in the hand-back; 3D cars are the largest new master cost.
