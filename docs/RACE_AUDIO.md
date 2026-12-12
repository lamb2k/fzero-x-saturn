# Race audio: the countdown and the race-start music (engine side)

Lane: claude/race-audio. Tiers: every number is EMULATOR (Ymir, MODELLED timing) or read from the code and the decomp; nothing has run on a Saturn.
This page extends the countdown notes of [MENU_AUDIO.md](MENU_AUDIO.md) ("Race-side countdown sounds"), which costed the work.

## What the original does (racer.c, `Racer_Draw` and the race-intro block of `Racer_Update`)

`gRaceIntroTimer` counts down from 460 at 60 ticks a second. The engine's `body->intro` is the same counter on the same real-time tick.

| Intro timer | Original | Engine |
| --- | --- | --- |
| 460 | `Audio_StartDemo()`: music id `BGM_DEMO`, a 5.4 s one-shot fanfare | CD track of music id 23, started at race frame 8 (see below) |
| 220 | `Audio_TriggerSystemSE(NA_SE_47)`: instrument 28, one note | event `count_3` |
| 160 | `NA_SE_9`: instrument 29 | event `count_2` |
| 100 | `NA_SE_10`: instrument 30 | event `count_1` |
| 40 | `NA_SE_11`: instrument 31, two notes (middle C and a fifth below it) of 160 sequence ticks, looping sample | event `count_go`, two parts, gated loop |
| 1 | `func_8007E0AC(course bgm)`: the course music | CD play of the course track, asked for by the first build after the timer reaches 1 |

Beeps and music are skipped by the original while paused and in title-demo races; the engine has neither.

## Music numbering (a correction to MENU_AUDIO.md)

The US ROM is the plain build of the decomp (`EXPANSION_KIT` 0). Its `BgmId` is the enum of `include/sfx.h` without the expansion-kit rows, and its
music table (the 16-bit dyn table of the sound-effect sequence, channel 0) has exactly 25 rows, ids 0 to 24:

| Id | Piece | Id | Piece |
| --- | --- | --- | --- |
| 0 to 12 | the 13 course pieces | 20 | `BGM_GAMEOVER` |
| 13 | `BGM_TITLE` | 21 | `BGM_END_CS` |
| 14 | `BGM_SELECT` | 22 | `BGM_CREDITS` (162 s, no loop) |
| 15 | `BGM_OPTION` | 23 | `BGM_DEMO` (5.4 s, no loop): the countdown fanfare |
| 16 to 19 | `BGM_21` to `BGM_24` | 24 | `BGM_DEATHRACE2` |

So the fanfare is **id 23 and already one of the disc's 21 CD tracks** (407 sectors, track 21 of the disc); ids 25 to 29 belong to the expansion kit's
enum and are not in this ROM's sequence. No new CD track and no change to the disc layout or the music receipts were needed.

Open for the owner and the front end (not changed by this lane): `engine_snd.h` still names `ENG_SND_BGM_TITLE 14`, `SELECT 15` and `OPTION 16`
(the expansion-kit numbers). In this ROM those ids are the select, option and `BGM_21` pieces; the title is 13, select 14, option 15.
`tools/bgm_cdda.py` also lists ids 0 to 13 as course pieces (`course_ids`), which makes the title (13) a long course-style track.

## What the engine does

- `tools/sfx_pack.py`: `EVENTS` gains `count_3`, `count_2`, `count_1`, `count_go` (channel 1, io 47, 9, 10, 11), after the old rows so their numbers stay.
  The clips (instruments 28 to 31) were already in the race pack: `SNDRACE.PAK` is byte-identical, and sound RAM does not change.
- `engine_snd_tick` (per physics tick, reads `body->intro`): a changed timer value of 220, 160, 100 or 40 posts the cue through the epoch queue;
  1 asks for the course music. A timer that holds its value posts nothing twice. The cues are delivered at the frame's present like every other event.
- The GO cue loops its instrument-31 clip, so `engine_snd_vblank` keys both voices off after `GO_GATE_FIELDS` = 100 fields
  (160 sequence ticks at 120 BPM = 160 * 60 / 96 s). The envelope of instruments 28 to 31 is flat (full level at once, release 250), so a gated loop is the note.
- Music: the race start still sends its first CD command at race frame 8 (the first frames carry no sound work), now Play of the fanfare track with no
  loop (the disc's own track, found in the TOC read early in the race load). The course music is played by the first build after the timer reaches 1, as the original does
  (before: frame 8). A disc without the fanfare track starts the course music at frame 8 as before.
- `engine_snd_start_report[8]` holds the counters a capture reads (cues posted, the timer and tick of the last, fanfare and course commands, GO gates ended).

Cost: the scenes sound image grows by 1,152 B of BIN (947,548 to 948,700 B) and the sound-on field image by about the same. The master stack unused
is in the gate report's memory row (floor 20,480 B). Race timing is unchanged: the per-field scene, phase, physics ticks and pixel hashes of the start match the
base image field for field.

**The timing row and layout luck (2026-12-12, lane ra-determinism).** The row compares the cue arm with the no-cue arm on the shipping disc, field by field, and failed on a few
builds of the same game while passing on others. Not the sound, not the roster fill budget (the first differing field is in the LOAD scene, before any race). The CD block's sector
clock against a play command a few cycles apart moves a stream by one sector (6.7 ms), and anything sampled from it lands a field-pair apart in one build: on b772b36 the loading
card's progress bar (12 pixels, one cell, 12 fields); on the next layout the machine-grid preload of the menus finished a manager frame later (68 rows). Two changes: (1) the bar is a
function of the card's own VBlank count (hooks since the load began over the previous cold load's hooks, one short of full until the load is done); (2) the controls
`ENG_SND_RACE_TEST` are a data word, not compiled out, so the arms have the same code and addresses and the same timing until the cues differ. Neither adds a wait: the race-start
script has 2,585 fields before and after. A drive timeline sampled by anything else the picture shows would have the same edge.

## How it is checked

`tools/race_audio_score.py` scores Ymir runs of `tools/engine_gate/scripts/race-start.txt` (EMULATOR tier, timing MODELLED). The cues are the difference of the new run
and the base run on data-only discs (one sample aligned, exactly zero before the first cue); the music is the shipping run minus the same image's data-only run.
Measured on the lane head: the four cues start 2 to 3 fields after the tick of timers 220, 160, 100 and 40 (41, 41, 32 and 99 fields long, the last the gated GO loop),
the fanfare starts at race frame +16 fields and the course music at +463 fields (timer 1 at +458). Three capture-only controls (`ENG_SND_RACE_TEST` 1 no cue,
2 no course music, 3 cues 20 timer values late) each fail their check. The control builds are never shipped (default 0).

The residual of about -32 dB that appears in a difference of two runs after the last cue is emulator sample-phase, not a behaviour change: it appears with the cues disabled too.
