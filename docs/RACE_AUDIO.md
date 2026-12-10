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

Cost: about 1.3 KB of code and 0.3 KB of data in high work RAM and 0.3 KB of state; see the memory row of the gate report for the master stack's unused bytes.
Race timing is unchanged: the per-field pixel hashes and physics ticks of the start match the base image field for field.
