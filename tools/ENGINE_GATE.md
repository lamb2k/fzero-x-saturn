# Engine gate

`tools/engine_gate.py` runs the gate matrix in AGENTS.md (Workflow) for one engine commit and writes a pass/fail
table and a JSON receipt. Every lane and the integrator run this script and its scorers. Nobody keeps a private
harness copy. Tiers: HOST (`fzx-phys`) and EMULATOR (Ymir). Every timing is MODELLED, and hardware is never run here.

## Commands

```sh
python tools/engine_gate.py --quick                       # a lane, before each report: about 10 minutes
python tools/engine_gate.py --full                        # the integrator, per merge: the whole matrix
python tools/engine_gate.py --full --controls             # plus every check's failing control
python tools/engine_gate.py --quick --rev HEAD --base origin/engine --identity-vars "ENG_MYSWITCH=0"
python tools/engine_gate.py --full --only loop,cancel --courses sand-ocean-1
```

- **`--rev`** is the commit gated (default `HEAD`). Commit first: the gate builds a `git archive` of that commit,
  so uncommitted work is not in it. The scripts and the matrix come from the checkout you run from.
- **`--base`** is the identity base (default `origin/engine`; `""` skips identity). The base's BIN hashes come from
  the shared cache `fzx-evidence/host/gate-receipts/<sha>.bins.json`. When an image is missing there, the gate
  builds it in your stage. `--rebuild-base` always rebuilds it, for example when your stage's generated assets differ.
- **`--identity-vars`** gives the make variables for the identity builds, so a lane whose switch defaults to on
  can show that the switch's off position keeps the base's images.
- **`--base-vars`** adds make variables to the base's identity builds as well, for a switch that already exists on
  the base with another default (`--identity-vars "ENG_LOW_COLD=0" --base-vars "ENG_LOW_COLD=0"`: both sides with it
  off). Those base images are always built in your stage and never read from or written to the shared cache.
- **`--expect image=prefix,...`** checks BINs that were already reported for the same code.
- **`--rescore`** scores an earlier run's evidence again (same `--label`) without building or running anything.
- **`--control-names`** limits `--controls` to the named controls.
- **`--keep`** keeps the discs, dumps and stills. By default they are deleted after scoring and listed in
  `cleanup-manifest.txt`.
- **Exit status:** 0 when every check passes and, with `--controls`, every control fails. Otherwise 1.

Output goes to `fzx-evidence/host/claude-gate/<label>/` (`--evidence`, `--label`):
- `summary.md`: the table;
- `receipt.json`: every check, the BIN hashes, run times and the verdict;
- `builds/`, `runs/` (`result.txt`, `fields.txt`, harness log) and `host/`.

A copy of the receipt also goes to `gate-receipts/`. A lane's report names its receipt. The integrator compares it
with the base's receipt.

## What it checks

| Check | Pass | Quick | Full |
| --- | --- | --- | --- |
| `build` | the image builds | field, scenes (driver) | 9 images |
| `identity` | each default BIN equals the base's | field, scenes (driver) | E0, field, field sound off, field as shipped (pad), drive, roster, scenes as shipped, scenes (driver) with sound on and off |
| `legacy` | recipe BIN `4b4cacb2`, OFF BIN `bb5f0fc5` | `--legacy` | yes |
| `cadence` | 0 intervals over two fields, from tick 420 (every row on E0) | field race; loop races | every race image, loops, six courses |
| `timing` | INFO: master, slave (with the slave's cloud share) and critical path mean / p99 / max; VDP1 p99 | same | same |
| `critmax` | no frame's critical path (master busy + wait for the track, the wait word read signed) passes two fields: critical max at most 33.4 ms (`critical_max_ms`) | field race | race images, courses |
| `margin` | unrounded critical-path p99 x 1.36 at most 33.3 ms (ENGINE_PLAN 5 gate 9; about 24.485 ms) | field race | race images, six courses |
| `host` | SH-2 checkpoints equal HOST's (`fzx-phys --checkpoints 256`, tubes build, the stage's packs; for an image built with `ENG_ATTACKS`, which is every image with the rival field, `fzx-atk --gate 1` from `tools/attacks_host`: the player with the racer-racer contact, the same checkpoints plus the attack and field words `fzx_atk_chk`); the finish ms equal, or a retirement where HOST retires; a whole race also matches HOST's final state hash | field race; loop's cold race | plus drive, roster, and each course |
| `determinism` | two runs give the same per-field ticks and pixel hashes, work RAM, VRAM and stills | field race | field race; loop |
| `loop` | cold and retry races give equal finish ms, checkpoints and tick-2000 stills | sound on | sound on and off |
| `countdown` | an image that carries the race countdown sign (`ENG_COUNTDOWN`) loaded it (status 1), built it for the whole start delay (first timer >= 458, last <= 3), drew it on at least 100 frames, never refused or dropped it, at most 30 commands a frame | every race on those images | every race on those images |
| `reboot` | the saved name survives a reboot (the loop script waits for it, and for the saved Mute City record, `RECORD_MS` in `loop.txt`: the image's own Mute City HOST finish from `fzx-phys`; an image built with `ENG_ATTACKS` waits for the finish of its own HOST, `fzx-atk`, instead) | yes | yes |
| `reset` | the soft reset returns to TITLE from title, select, records, a fade, load, race and results; the fire count rises each time | sound on | sound on and off |
| `cancel` | loads cancelled at 30, 100 and 180 fields return to TITLE (load state 3), and the next cold load races | sound on | sound on and off |
| `menus` | no menu frame over two fields: `fzx_scn_ctl[7]` is 0 and `[6]` is at most 2 at every mark | every scenes run | every scenes run |
| `memory` | master stack unused >= 20,480 B, slave stack >= 4,096 B, 0 guard trips | every race | every race |
| `fx` | an image built with the race effects (`fzx_fx_report` exists) emitted effect commands over the race (status 1, most commands in a frame > 0) and drew booster flames (most booster commands in a frame > 0, a separate `<run> boosters` row); every race and course row | yes | yes |
| `fxcolor` | the effects' colour (the `fxcolor` run: a cold race held at tick 2000): FX.PAK in VRAM at `fzx_fx_report[12]` equals the file on the image's disc (0 bytes differ), and at least 24 pixels of the player's booster box (x 112..208, y 160..224 of the 320x224 still, tolerance 12) are the idle colour ramp built from the source combiner (`tools/fx_assets.py` clut, ENV 0, 255, 255). The same VRAM comparison runs at `race_start` on every course run (`<course> race_start` rows). The countdown sign's art once loaded over the pack: the booster colour tables were the sign's texels and the flames drew flat grey with every other check green | yes | yes |
| `vram` | the VDP1 VRAM census (`tools/vram_map.py`, lane claude/vram-census): at `race_start` and `race_mid` of every course run (and `race1_start`, `race1_t2000` of the `fxcolor` run) every block the race load placed is listed with owner, base, size and ceiling, each pack loaded once equals its file on the image's disc (skyline `SKYL<n>`, road textures `RLTX<n>`, course decals `RGAD<n>`, the aligned lookup tables against `RLTX<n>`, vehicle texels against their `MACH3Dnn`, `COUNTDTX.PAK`, `FX.PAK`), no two blocks overlap and none ends past VRAM. The skyline, road textures, vehicle texels and slot pool blocks must be reported. The rows write `vram/<run>-<mark>.json` to the evidence directory; `python tools/vram_map.py --render <evidence dir>` makes `docs/VRAM_MAP.md` | yes | yes |
| `load` | INFO: the cold LOAD fields | | each course |
| `disc` | every sound-on image runs from the shipping mixed-mode disc: data track 1 plus all 21 CD audio tracks (`tools/disc_cdda.py --ids all`), validated: the image's compiled track table equals the music manifest, the CUE lists 22 tracks (MODE1/2352, then AUDIO), each file has its TOC length | every sound-on run | every sound-on run |
| `audio` | INFO: audio peak, non-zero samples and hash of each sound-on run | yes | yes |
| `receipts` | INFO: stale generated receipts; the regenerated ROM-free outputs and whether they moved | yes | yes |
| `cup` | a Grand Prix cup from the title to the ending, one run per cup (`cup-jack`, `cup-queen`, `cup-king`, `cup-joker`; image `scenes-gp`, scripts from `tools/gp_cups.py`). `tools/gp_order.py` reads every round's dumps: the cup, round and course in cup order (course 6 x cup + round, so Red Canyon 2 is King Cup round 4), the grid each round the previous finish reversed, the points per place (`gRacePositionPoints`) and the running totals, `last_place`, the scored record equal to the RESULTS record, the standings page on screen equal to the sorted cup record, FINAL after round 6; then the ending screen, the TITLE after it with the cup manager idle, and every round's cadence and memory rows. Round 1 of each cup is driven for real (the course's documented driver, `R01` gains or R03); every later round is ended by the gate-only finish poke (`fzx_gate_place`, `ENG_GATE_DRV_POKE` images only) with the player classified at a chosen place (`PLACES` in `tools/gp_cups.py`), so points, standings, the reversed grid and the ending are known and `gp_order --places` checks them; `cup-notfirst` is a Jack Cup the player does not win and `--clear no` checks no cup clear was marked (the winning cups check `--clear yes`, word `fzx_gate_cup`). A poked round's p99 margin is INFO (a few hundred ticks of start-grid crowd, not the 3600-interval window); its cadence and memory rows stay gated | full | full |
| `unlock` | the unlock flow on a fresh save (`gp-unlock`, image `scenes-fresh`): the Joker Cup, Joker courses and machines 6 and up are locked; clearing Jack, Queen and King twice (the 0x4000 probe) opens the Joker Cup (unlock level 1) and 18 machines, and the cup board then takes the Joker Cup | full | full |

**Practice (claude/modes, ENG_MODES on by default).** The `practice-*` rows (kind `practice`, `course_pr.txt`, the six Jack Cup courses; run
names `practice-<slug>`, so they never clash with the engine's 24-course `course-<slug>` rows) are Practice / Standard rows: a Time Attack race is solo and
lighter than a field, so each course is entered through SELECT as Practice (probe `0x451`, then the course probe `0x2nn`, the
order matters: a mode probe after the course probe can reset the course) and raced against the full 29-opponent field. The window is
the tick-420 window to an explicit end mark (`results`, drive tick 3780: the Practice race in the harness ends by itself between drive
tick 6126 and 7176 on the five courses measured, so the window stays well inside it); the matrix's `practice` section holds that end
tick and the checkpoint period (256) and the gate refuses a script whose hold tick differs. The `exit` check quits through the pause
menu (START, DOWN, DOWN, A) and requires RESULTS and unchanged record file generations: zero race-record writes.

*The fixture (C-169).* The expectation is frozen from the HOST reference alone: `tools/practice_expected.py REPORTS_DIR OUT.json` reads
the four `fzx-gp-ref --mode practice` reports per course (`tools/modes_practice_regen.sh` keeps them) and writes, per course and class,
the vehicle count, the seed, and per vehicle id the machine, grid place, energy ceiling and chase target. The file is ROM-derived: it
lives in the evidence folder (`--practice-expected`, default `host/practice-expected/practice-expected.json`), never in git. When the
gate builds an image with the live field identity it archives `practice-identity.json` beside the BIN (the BIN's hash, the expected rows
and their hash, the stage bundle's hashes, and whether the bundle's rows equal the expected ones), so a rescore needs neither the stage
nor the tree. At RACE entry `practice_fixture` reads the image's own state and compares it with the archived rows: the session (mode 5,
class 1, course and row, machine 0, skin 1, slider bits 0); `fzx_field_ident` (the vehicle count 30, the seed it was initialised with, the
row, class and mode it was built for); `fzx_field_live` (per vehicle: the machine of its row, its energy ceiling, its chase target and its
start position); the grid source, which must be 1 (the course header) with `fzx_field_grid` equal to the HOST grid in order; and the
rivals' start positions, which must order the vehicles by the HOST grid places. An image with the sprite roster (`E2_ROSTER`) is also
compared on each rival's bound sprites. It fails closed: no archive, no expected row, or no mark fails the row. The `host` check asks
for exactly the checkpoints the matrix's period and end tick give (256, 512 ... 3584), every one present in HOST's file and equal; a
missing HOST reference, a HOST file lacking one, or an image that captured a subset or stopped early fails.
Controls, all failing `fixture` or `host` as they must: `ctl-pr-course`, `ctl-pr-solo` (real runs); on a copy of the observed state
(the frozen rows are never touched) `ctl-pr-roster`, `-guest` (a guest family on the wrong rival), `-noguest` (the guests left out), `-entrants`, `-energy`, `-chase`, `-standing`, `-grid` (still places 1..30),
`-gridsrc` (the right grid from the wrong source), `-seed`, `-count`; `ctl-pr-bundle` (the archive says a linked row differs),
`ctl-pr-noarchive`; and for `host` `ctl-pr-nohost`, `-hostlack`, `-subset`, `-short`. The Practice bundle comes from
`tools/modes_practice_regen.sh` (run it in a clean stage after `tools/course_bundle.py`). Grand Prix cost is C-138's six live Jack
rounds; Time Attack cost is the standalone rows.

**24 courses (the `course-*` rows, kind `course`, `course.txt`, `courses: all`).** Every one of the 24 courses is raced from the shipped scenes
image (default modes on) against its own HOST reference, and the matrix still lists the six Practice rows under the distinct name `practice-*`.
The `memory` row's note prints `road arena peak`: the largest `fzx_road_stream_high_used` of the run, against the arena
`FZX_ROAD_STREAM_HIGH_BYTES` (114,688 B on the modes image; 131,072 B on the engine's: the 24-course image with the modes
needed 16,384 B of the gap, saturn/engine/MODES.md). A course whose peak passes the arena fails the run (TRACK LOAD).
A modes-versus-`ENG_MODES=0` comparison of the 24 rows is run with two matrix copies (the second adds `ENG_MODES=0` to the images'
`vars`, stage `claude-gate-modes7id`); the rule is that no course's critical p99 grows by more than 0.30 ms.

**Courses.** All six Jack Cup courses are raced from the shipped scenes image, chosen in SELECT with probe
`0x2nn`. Two are tube courses: Sand Ocean and Big Blue. Each course is judged against its own HOST reference, which
the gate makes from that course's physics pack in the stage. Port Town's R01 driver retires, as HOST's does.
A course entry may carry its own `row` name: `fire-field-h` is Fire Field raced under the human-line driver (kl 0.0044, kh 2.75, target 100: five 99-pass closest-point searches in a row at the jump; image `scenes-drv-ffh`, ff-gap lane), next to the R01-t row `fire-field`; its HOST reference is made with the same driver.

**Sound and the disc.** Sound moves the disc drive: music plays from CD audio tracks, so a sound-on run on a
data-only CUE never seeks data after real CD-DA playback (C-093). The gate therefore assembles the shipping
mixed-mode disc for every sound-on image (the music tracks are written once per gate run and hard-linked into each
image's disc) and fails any sound-on run that used a data-only CUE. The music is the local `bgm_cdda.py` output
(`--music`, `FZX_GATE_MUSIC`; ROM-derived, never committed). The scenes and field images ship with sound on. The full matrix runs the loop, reset and cancel with sound
on and off, and the field race both ways.

## Controls (`--controls`)

Each check has an input that must make it fail. The control passes when its check fails. If the run dies first, the
table says so.

| Control | Check | Input |
| --- | --- | --- |
| ctl-identity | identity | field BIN built with `E0_FOG_EARLY=0` |
| ctl-legacy | legacy | the OFF BIN against the recipe hash |
| ctl-cadence | cadence | field with `ENG_PACE_LEAD=2` |
| ctl-margin | margin | field with the balance and the physics look-ahead off |
| ctl-host | host | the field race against HOST driven at heading gain 2.6 |
| ctl-determinism | determinism | the field race against the balance-off race |
| ctl-stack | memory | a word written into the painted master stack 4 KB above its floor at tick 600 |
| ctl-fx | fx | the effects' status word cleared at tick 2 (a race with 0 effect commands) |
| ctl-fxcolor | fxcolor | `ENG_FX_CDN_OVERLAP=1`: the countdown sign's art loaded over FX.PAK again (the 2026-12-10 grey boosters) |
| ctl-vram | vram | `ENG_FX_CDN_OVERLAP=1`: the census reports the countdown art overlapping the effects art and 4,091 of FX.PAK's bytes changed |
| ctl-guard | memory | the slave stack's first guard word cleared at tick 600 |
| ctl-loop | loop | the retry race forced to retire |
| ctl-record | loop | the loop waits for a Mute City record 1 ms off the image's HOST finish (`RECORD_MS` + 1), so the wait times out; it counts only when the harness error is that record wait (`RECORD_MS` + 1) after mark `results1` and before `saved1` (`expect_error`, `expect_mark`, `expect_mark_not`) |
| ctl-smpc | loop | `ENG_SMPC_OVERLAP_CONTROL=1` (sound off): the backup library's SMPC commands without the quiet SMPC, each opened by a RESENAB whose SF stays set across a vertical blank before its command is written (the race's window held open: the handler's INTBACK issue waits on that SF); it counts only when the boot hangs before `title` with one quiet section open in the error dump (`fzx_smpc_quiet` begun = ended + 1, `expect_open`), from the control image's own symbols, and only when its pair `arm-smpc2` counted. The matrix check refuses `ctl-smpc` without `expect_error`, `expect_open`, `expect_mark_not` = `title` and `pair` |
| arm-smpc2 | loop | test arm paired with ctl-smpc, `ENG_SMPC_OVERLAP_CONTROL=2`: the same held window with the quiet SMPC kept; it counts when the loop passes and reaches `title` with `fzx_smpc_quiet` balanced and non-zero in the `title` dump (`expect_mark`, `expect_pass`) |
| ctl-reset | reset | the chord without B at SELECT |
| ctl-cancel | cancel | the chord without B during the load |
| ctl-menus | menus | `ENG_SCN_STALL_CONTROL=1`: one TITLE frame held for 3 fields |
| ctl-course | host | Silence judged against Mute City's reference |
| ctl-wait | critmax | 65431 written into a wait word of the Sand Ocean 1 course run: the unsigned reader fails, the signed reader passes |
| ctl-front-* (5), ctl-menu-* (4), ctl-race-* (3) | front, menu-audio, race-audio | see Front end and audio scorers |
| ctl-disc | disc | the sound-on cancel script on the data-only CUE: flagged non-shipping; its audio is compared with the mixed-disc run |

## The matrix file

`tools/engine_gate_matrix.json` holds:
- `limits`: the floors, agreed before measuring;
- `images`: the make variables of each image;
- `identity`: which images each mode builds for identity;
- `legacy`: the expected hashes;
- `courses`;
- `runs`: name, image, kind, script, course, modes, determinism;
- `controls`;
- `regenerate`: ROM-free generators the gate reruns when their receipt is stale.

Never change a limit after seeing a result. A change needs the integrator, and the owner for the floors.

## Adding a check

1. **A new run:** add a `runs` row. Kinds `race`, `loop`, `reset`, `cancel` and `course` already have scorers.
   A new scenes script goes in `tools/engine_gate/scripts/` (the harness's script language is in the harness source).
2. **A new kind or measure:** add a scorer method to `Gate` (`score_race` and `score_scenes` show the pattern). It
   calls `self.add(check, subject, ok, value, detail)`.
3. **Its control:** add a `controls` row with an input that must fail the check. Show the control failing in your
   report before using the check. A probe hook needed for a control goes behind a diagnostic switch that defaults to
   0, and the identity check must still pass.
4. **Push it** with your lane, and say so in your report. The integrator merges it like any tool change.

## Setup

- **Harness.** `ymir-gate.exe` links Ymir, which is GPL-3.0, while this repository is MIT. So its source stays
  outside git, in `<evidence>/host/tools/ymir-gate/` (`<evidence>` is `$FZX_EVIDENCE`, else `~/fzx-evidence`):
  `ymir-gate.cpp`, `build.cmd` and `compile.rsp`. Local paths (BIOS, music, SH2ZAM clone) come from the
  environment (`FZX_GATE_BIOS`, `FZX_GATE_MUSIC`, `FZX_GATE_SH2ZAM`, `FZX_GATE_HARNESS`) or from `local.json` in that
  folder; nothing machine-specific is in the repository. It builds against `Ymir-baseline-a9f0cdae` (`Full-x86-64-AVX2-MSVC-Release`), the same Ymir as
  every earlier lane harness. It is headless, with the software renderer unthreaded, the SH-2 cache on, the 4 MB
  DRAM cartridge and formatted internal backup RAM. It merges the race harness (`ymir-look`) and the scenes harness
  (`ymir-snd-scn`). The new parts are pokes by address or pointer (`*_sym+off`), per-field scene words and pixel
  hashes, and an `exit` line. Set its path with `FZX_GATE_HARNESS` and the BIOS with `FZX_GATE_BIOS`.
- **Stage.** WSL `yaul-image/claude-gate-*` in root's home (`FZX_YAUL_IMAGE`), driven by `tools/engine_gate/stage.sh`. Create one per lane
  with `--seed-stage <a stage with generated assets> --stage claude-gate-<lane>`.
  - **Never write through a hard link into another lane's stage.** The seed's `generated/` is copied (`cp -a`),
    never hard-linked, and every regeneration happens in your own stage. `upstream/` (read-only) is the only
    linked tree. Asset tools rewrite files in place, so a hard-linked `generated/` passes one lane's
    regeneration to every stage sharing the inode. On 2026-11-20 the uncommitted line-field-4 `course_bundle.py`
    rewrote the select bundle in three stages at once, and a clean `78e6a92` build there refused it as stale.
  - Each gated tree gets the SH2ZAM pin from `saturn/engine/sh2zam.pin` and the legacy submodule pin, both
    archived from `FZX_GATE_SH2ZAM`.
  - Builds in one stage run one after another. Harness runs run in parallel (`--jobs`).
- **ROM.** Nothing ROM-derived leaves the stage or the evidence folder. HOST references are made in the stage.
  Receipts hold hashes, counts and timings.

## Run time (measured 2026-11-20, 16-core host)

| Step | Time |
| --- | --- |
| One engine build | about 42 s |
| One legacy build | 30 to 40 s |
| Mute City race in the harness | about 2.7 min (9,465 fields; about 57 fields/s) |
| Loop (3 races, reboot) | about 7.5 min alone; up to 8 min with 12 parallel jobs |
| `--quick` (5 runs, base BINs cached) | 7.7 min (460 s) |
| `--full --controls` (9 images, legacy pair, 28 runs, 12 at a time) | about 22 min |

Ymir slows down with 12 or more parallel jobs: one Mute City race takes 2.7 min alone and about 5 min under load.
Lower `--jobs` when other lanes share the machine.

**Ghost storage (claude/modes C-169 item 3).** `ghost-f0`, `-f1`, `-f2` run `ghost_ta_f0/1/2.txt` (Time Attack, Mute City: race, new best, name entry,
soft reset, race again with the ghost read back): fault 0 none, 1 a wrong-CRC save, 2 a save stopped half way. The `ghost` check reads
`fzx_bup_log` (fields in and out, bytes and kind of each backup write), `fzx_ghost_store` and `fzx_rec_report` at `saved1`, and the reload at
`race2_start`: exactly one records commit and one ghost save begun; every ghost file at most one chunk (1 KB), consecutive ghost writes at least
two fields apart (one per manager frame), none holding the caller a whole field (FRT ticks); after the reset the whole new ghost (generation,
race ms equal the HOST finish) for fault 0, no ghost accepted and the records intact for faults 1 and 2; and `menus` 0 over two through the commit.
Controls `ctl-gh-frames`, `-commits`, `-readback`, `-ms`, `-big`, `-held`, `-nofault` alter the observed state of a run and must fail.

**Death Race natural end (claude/modes C-169 item 4).** `death-natural` runs `death_nat.txt` (mode probe `0x423`, no poke): the `death` check wants
29 retirements in the field's event log (`fzx_field_events`), end reason FINISH, one records commit, and the rivals' retirement ticks against the
original code's reference (`--death-ref`, `fzx-gp-ref --mode death`, seed 1; tools/modes_death_regen.sh) inside the qualification band of
tools/modes_dr_check.py (sorted ticks within 40, 24 of 29 by id within 60). Controls `ctl-dr-ticks`, `-short`, `-commits`, `-reason`, `-poke`,
`-noref`. Ticks are counted from the race start on both sides (the reference's sim ran 420 ticks of countdown first: its `ticks` 1255 = 420 + 834).

## Front end and audio scorers (rows of the matrix since integration lane 6, 2026-12-11)

The three scorers of lane 5 are gate rows now: the matrix `runs` list has their runs (full mode), `Gate.group_scores` calls the scorers' `score` functions
(`tools/front_modes_score.py`, `tools/menu_audio_score.py`, `tools/race_audio_score.py`; each still runs alone on an evidence folder) and the controls are
`controls` rows that call the same functions. No recipe is needed any more: `python tools/engine_gate.py --full --controls` runs and judges all of it, and
`--only front,maudio,raudio` runs just these (add `--control-names ctl-front-practice-as-death,...` for part of the controls). The runs share the gate's other
Ymir slots, one run at a time per slot.
- **`front` rows** (kind `front`, runs `front-practice`, `front-death`, `front-vs`, `front-practice-off`, `front-death-off`, scripts `front-*.txt`): Practice and
  Death Race entered from the original mode board reach the race with the right session, field and course row (the Death Race row is 24, its place in the
  select table, its course id 54); the VS Battle sign must refuse. Image `scenes-drv` (and `fe-off`, the same with `ENG_MODES=0`).
  Controls `ctl-front-practice-as-death`, `-death-as-practice`, `-vs-as-entered` (a route judged as another) and `-practice-off`, `-death-off` (the same scripts on the
  `fe-off` image: the confirm path must refuse).
- **`menu-audio` rows** (kind `maudio`, runs `maudio-a`, `-fx`, `-load`, `-cad-on`, `-cad-off`, `-fail-pack`, `-fail-toc`, and the control runs `-ctl-read`, `-ctl-stuck`,
  `-ctl-fx`, `-ctl-load`; scripts `menu-audio*.txt`; images `scenes-drv`, `nomenu` (`ENG_SND_MENU=0`), `menu-test` ... `menu-test4` (`ENG_SND_MENU_TEST` 1 to 4)). The harness keeps the
  SCSP output (`"audio": "wav"` in the run row). Controls `ctl-menu-disc`, `-resume`, `-effects`, `-load`.
- **`race-audio` rows** (kind `raudio`, runs `raudio-new-data`, `-new-ship`, `-base-data`, `-base-ship`, `-ctl2-ship`, `-ctl3-data`; script `race-start.txt`; images `scenes-drv`, `rt1` to `rt3`
  (`ENG_SND_RACE_TEST` 1 to 3)): the base arm is the same image with the cues switched off (`rt1`), so both arms have the same A.BIN size (a data track one sector shorter moves every file on the
  disc, the CD loads finish a field later and the row-by-row timing check fails on that, not on the sound). The `data` arms run on the data-only disc by design (their `disc` row is INFO). Controls
  `ctl-race-cue` (the base arm judged as the new one), `-late` (`rt3`), `-music` (`rt2` judged against itself: nothing is added at timer 1). The course music is the shipping run minus the `rt2` shipping run
  (the cues' sample-phase residual, up to about 1,200 rms after the GO cue on the attacks head, cancels there; against the data-only run it was as loud as the music's start and hid its onset).
- A fresh title takes Start from its 80th tick; scripts that press Start earlier get the idle demo instead (`menu-audio-fail.txt` waits 60 fields first).
- The original front end puts 386 files in the root directory with 24 decal packs, Death Race and the practice rows: the root list holds 416 entries
  (`FZX_TEXTURE_CD_ROOT_ENTRIES`, `ROOT_ENTRIES` in road_native.c, `root_entries` in the matrix). At 384 the list lost TITLE.PAK (TITLE PACK fault 62).

## Wait word and select bundle (integration lane 6, 2026-12-11)

- **Wait word.** The row's wait for the track (`row_t.wait_road_ticks`) is a 16-bit FRT difference that is negative when the wait ended before the clock it was measured from.
  `frame_rows` reads it signed (`wait_value`); read unsigned, a word of 65431 (-105 ticks) made a 93.77 ms critical maximum on Sand Ocean 1 (2026-12-10, vram-census gate;
  p99 and cadence were not touched). The `critmax` row (limit `critical_max_ms` 33.4, two fields, agreed before it was measured) fails a run whose critical path passes two fields in any one
  frame. `ctl-wait` (course run `course-sand-ocean-1`, needs the full matrix or `--only course --courses sand-ocean-1`) writes 65431 into one row of that run's results dump:
  the unsigned reader reports 93.77 ms and fails, the signed reader passes the same dump (both must hold).
- **Select bundle.** The regenerate entry of `generated/courses/select/course_ids.receipt` runs `tools/regen_course_bundle.sh` (every course of the tree's catalogue). It used to run
  `course_bundle.py` with no arguments, which bundles the six shipped courses, so a base switch (`--base` another commit, stale receipt) wrote a six-course bundle over the 25-course one.
  The gate also reads the bundle (`stage.sh selhash`: hash and course count) after the first tree is staged and after every base switch and back, stops the run (`SystemExit`) when it moved,
  and in a full run stops when the stage bundles fewer courses than the catalogue. Rebake with `host/int-prep5/bun5.sh` (local, ROM-derived) when that happens.

## Baseline

The baseline for `origin/engine` `78e6a92` is in `docs/ENGINE_GATE_BASELINE.md` and
`gate-receipts/78e6a92*`. It is the reference for every later merge.

**Player attacks (claude/player-attacks).** The `atkplay-*` rows (kind `course`, `course_play.txt`, matrix entries with `play` and `only_run`: `mute-city-1-aside`, `-aspin`, `sand-ocean-1-aside`, `-aspin`; Sand Ocean is a tube course) race the full field with the player's own side or spin attacks scripted by tick: the scripts poke `_fzx_atk_play_from` and `_fzx_atk_play_kind` (1 side, 2 spin), and `fzx_atk_play_buttons` (engine_attacks.c) adds the lean taps to the driver's buttons from race tick 500 on, one attack every 120 ticks, 16 in all. It is a function of the tick alone, so the physics look-ahead and the deferred contact order run as for a pad. HOST is `fzx-atk --play 500,KIND` (the course entry's `host_args`). Each row passes the `host` check (body checkpoints, attack and field words, finish) and a `playerattack` check: the kind poked equals the kind HOST attacked with, and the attacks touched a rival in the image (`fzx_atk_report[12]`) and in HOST. Controls `ctl-play-kind` (side race against HOST's spin), `ctl-play-off` (script left off) and `ctl-play-late` (taking over 60 ticks late) must fail `host`. The Saturn pad's own path (L/R as Z/R, double tap, hold one and tap the other) is checked on HOST by `tools/physics_host/pad_attack_main.c` (9 cases, 5 of them must not attack; run it with a third argument of 3 for its failing control).
