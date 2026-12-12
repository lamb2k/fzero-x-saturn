# VS measurement (lane claude/vs-measure) - GATE-ONLY

Question: can a two-player split screen fit critical p99 x 1.36 <= 33.3 ms (p99 <= 24.485 ms)? Tier: all timing is
EMULATOR (Ymir) cycles, i.e. MODELLED. Nothing here is hardware. Nothing here is shipped.

## What the original does (decomp b944a41)
- GAMEMODE_VS_2P/3P/4P (0x3..0x5, include/fzx_game.h) use the GP Race_Init/Update/Draw (game.c 222, 258, 294).
- racer.c:383 gSettingVsCom = 1 (COM on by default). racer.c:2126-2131: 2+ players with COM on gives gTotalRacers = 4
  (2 humans + 2 COM); COM off gives 2 racers. VS is never a 30-car race. ovl_i6/options_menu.c:340 toggles COM.
- camera.c:2242 one camera per player. camera.c:2883-2900: 2P views are stacked top/bottom, scissor 8..231, each view's
  viewport Y scale halved (a squash of the same projection, not a crop); 3P/4P are 160x120 quadrants. 2P frustumCenterY -15.
- course.c:3046: 3+ players lower the course detail tier; 2P keeps the 1P tier.
- This repo: MODES.md "VS not run"; RETRO_PLAN line 156 "unlikely to hold 30 fps as drawn".

## Method
`ENG_VS_MEASURE=1` (default 0, default images unchanged; a2 builds reproduced the base e0, field, field-snd0, field-pad,
drive, roster, scenes BINs) adds a second scripted machine (body2, 150 ticks behind) and a second camera and view in a
half-height band. Per frame the master re-runs the prelude pieces for view 2 into scratch buffers (sources, sky lines, skyline,
floor, clouds) and the slave runs a second pick and road after the first. Costs are timed by the FRT and added to the frame
rows, so critical-path, master and slave columns are the two-view cost. View 2 is NOT drawn by VDP2/VDP1 except with
`ENG_VS_DRAW=1` (commands appended to the list, VDP1 time measured). Cars, effects and HUD of view 2 are not run.
Squash = `ENG_VS_HALF=1` (original's look, pick frustum unchanged). Crop = `ENG_VS_HALF=2` (half vertical FOV, pick shrinks).
Gate-only extras: 4 KB per extra view taken from the texture partition for a second shade table; scratch buffers in low
work RAM; `tools/engine_gate/scripts/vs-ta.txt` (Time Attack solo).
Courses: Mute City 2, White Land 1, Sand Ocean 1; gate race window from tick 420.

## Numbers (critical mean / **p99** ms; master p99, slave p99; over2 = frames over two fields)
| arm | MC2 crit mean/p99 (master p99, slave p99) | SO1 | WL1 |
|---|---|---|---|
| base1 (1P, 29 rivals, full screen; run before the VS code) | n/a | n/a | n/a |
| p0 (1P, 29 rivals, E2_PROF) | 19.4 / **24.4** (23.4, 22.5) | 18.7 / **23.9** (23.8, 20.4) | 17.8 / **24.3** (24.1, 20.3) |
| 1P, solo (0 rivals) | 15.4 / **23.0** (16.8, 22.5) | 15.0 / **20.5** (17.0, 20.0) | 14.4 / **20.4** (16.9, 19.9) |
| 1P, 2 rivals | 15.3 / **22.9** (16.8, 22.5) | 15.0 / **20.4** (17.0, 20.0) | 14.4 / **20.4** (16.8, 20.0) |
| 1 view in a squashed half band, 29 rivals | 18.3 / **23.5** (22.8, 21.8) | 17.7 / **23.0** (22.9, 19.9) | 16.9 / **23.4** (23.1, 19.5) |
| 2P squash, 29 rivals | 36.9 / **48.0** (42.8, 40.2) over2 533 | 35.3 / **44.0** (43.9, 33.6) over2 550 | 37.0 / **51.1** (44.1, 40.2) over2 889 |
| 2P full height x2, 29 rivals | 38.7 / **50.2** (44.3, 41.3) over2 729 | 37.5 / **46.1** (46.0, 34.5) over2 831 | 38.7 / **53.0** (46.0, 41.5) over2 1115 |
| 2P crop, 29 rivals | 27.1 / **33.9** (33.8, 20.6) over2 6 | 26.7 / **33.1** (33.1, 17.8) over2 3 | 28.4 / **39.3** (38.4, 30.6) over2 108 |
| 2P squash, 0 rivals | 30.9 / **44.9** (31.0, 40.3) over2 236 | 28.4 / **37.3** (29.8, 33.4) over2 43 | 31.3 / **46.6** (32.7, 40.2) over2 401 |
| 2P crop, 0 rivals | 22.0 / **25.4** (25.4, 21.4) | 22.3 / **25.1** (25.1, 17.2) | 24.0 / **34.5** (27.4, 30.3) over2 8 |
| 2P squash, 2 rivals | 30.8 / **44.9** (31.1, 40.1) over2 233 | 28.4 / **37.2** (29.7, 33.4) over2 43 | 31.3 / **46.4** (32.6, 40.3) over2 399 |
| 2P crop, 2 rivals | 22.0 / **25.4** (25.3, 21.4) | 22.3 / **25.1** (25.0, 17.2) | 24.0 / **34.6** (27.3, 30.3) over2 7 |
| 2P crop, 2 rivals, view 2 drawn | 22.0 / **25.4** (25.3, 21.4) | 22.3 / **25.1** (25.0, 17.2) | 24.0 / **34.6** (27.3, 30.3) over2 8 |
| 2P crop, 2 rivals, chunk cap 18 | 21.9 / **25.4** (25.3, 18.9) | 22.3 / **25.1** (25.0, 17.1) | 22.4 / **26.9** (26.8, 23.9) |
| 2P crop, 2 rivals, LOD shift 3 | 21.9 / **25.3** (25.2, 21.1) | 22.2 / **25.1** (25.0, 16.6) | 23.2 / **28.7** (26.8, 26.7) |
| 2P crop, 2 rivals, view 2 without clouds | 21.2 / **24.7** (24.6, 21.4) | 21.3 / **24.0** (23.9, 17.2) | 23.4 / **34.5** (24.9, 30.3) over2 7 |

Budget p99 24.485. 1P baseline (29 rivals): MC2 24.41, SO1 23.86, WL1 24.34. Time Attack 1P arms use the Time Attack gate
script (different race from the GP arms: not comparable to 1P-29-rival rows beyond the field-size effect).
Field size is nearly free: 1P with 0 or 2 rivals is 20.4-23.0 p99 vs 23.9-24.4 with 29.

## Second-view cost per frame (MODELLED, MC2, mean ms)
- Squash: prelude 10.4 (sources 0.62, sky lines 1.86, skyline 0.89, floor 3.94, clouds 3.13), camera 0.16, P2 physics 1.5;
  slave pick 1.7, road 11.5 (95 commands).
- Crop: prelude 7.6 (floor 3.96, clouds 0.78), P2 road 6.3 (20 commands), pick 1.4.
- 1P master phases (E2_PROF): floor 4.8, sky lines 1.9, skyline 0.8, sources 0.55, cars 3.7, sprites 2.0.
- ENG_VS_DRAW: view 2 commands add ~3.6-4.0 ms to VDP1 p99 (12.2 -> 16.0 MC2) but VDP1 stays off the critical path.

## Options, measured (2 rivals, crop unless noted; MC2 / SO1 / WL1 p99, target 24.49)
| Option | MC2 | SO1 | WL1 | Note |
|---|---|---|---|---|
| Naive 2 full views, 29 rivals | 50.1 | 46.4 | 52.7 | 25 fps |
| Squash (original look) | 44.9 | 37.2 | 46.4 | slave road dominates |
| Crop | 25.4 | 25.1 | 34.6 | master 25.3 |
| + chunk cap 18 | 25.4 | 25.1 | 26.9 | fixes WL1 slave |
| + LOD shift 3 | 25.3 | 25.1 | 28.7 | |
| + no clouds in view 2 | 24.7 | 24.0 | 34.5 | saves 0.8-1.1 ms master |
| crop + cap 18 + no clouds (f1) | 24.6 | 24.0 | 25.6 | closest; MC2 +0.1, WL1 +1.1 over |
Field size, draw distance and rivals: rivals matter little (0 vs 2 vs 29 rivals is under 1 ms of p99 at crop); the
second view's master prelude (floor 4 ms, sky lines 1.5-1.9, skyline) is the floor of the cost.
Not measured (derived only): sharing road prep across views is not possible (different eye); far roster cells in view 2.

## Hardware constraint (stated, not exercised)
RBG0 has two rotation parameter sets (A floor, B clouds with a line window). Two floors need A and B, so view 2 needs
clouds dropped (the "no clouds" row) and a second map copy. Not verified on hardware or in a two-view layout.

## Recommendation
2P at 2 racers + 2 COM, cropped vertical FOV (half-height band, not the original's squash), clouds dropped in both views,
chunk cap 18: p99 about 24.0-25.6 ms, i.e. at the budget, short by ~1 ms on White Land 1 and 0.1 on MC2. Needs a further
~1 ms of master work (cheaper view-2 sky lines or floor at half resolution) to clear all three courses. Squash as the
original draws is not feasible (37-47 ms). 3P/4P not measured.

## Not run
Hardware; a real two-view VDP2 layout; cars, effects, HUD in view 2; 3P/4P; sound; full-field GP in 2P beyond the a-arms.
Stills (evidence folder, not committed): composites of two single-band engine captures, not a live two-view frame.
