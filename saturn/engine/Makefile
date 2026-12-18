# Engine image (docs/ENGINE_PLAN.md), milestone E0: track flythrough.
# A separate Saturn program with its own main loop. It links no original game
# code: no reference closure, no stand-ins, no race bridge. The legacy image is
# built by ../Makefile and is not touched by anything here.
#
#   make -C saturn/engine SH2ZAM_ROOT=<checkout of the engine pin> [FZX_VDP1_DBANK=0|1]
#
# The SH2ZAM pin is saturn/engine/sh2zam.pin: SH2ZAM main 63449de, merge train 9 (PR #61: rotation-sprites-4 with
# emit_cell refusing a misaligned lookup-table COLR, body-contact-1, vehicle-dynamics-3, effect-pool-1), after train 8
# (PR #58: line-field-4). Before it, main accd505, merge train 7 (PR #56: vehicle-dynamics-2,
# pipes and cylinders), after train 6 (PR #55: line-field-3, the first-lap chase cap). Before it, branch
# claude/jack-train 8449e35 (the same library sources). Before that, main 5a94dbe, merge train 5 (PR #51: dual-claim-1,
# compiled only with ENG_BAL_CLOUDS=2, and line-field-2, whose second-lap re-target is off while a brain's
# finish_ticks is 0). Before it, main 93b3774 (train 4, PR #48): rotation-sprites-2/-3, line-follower-1,
# line-field-1, segmesh-2, vehicle-dynamics-1, sprite-cache-1, scene-1, snd-1 and dsp-1; before that the
# integration branch claude/emit-train-2 ba7c237 (differs from main only in comments and sh2z_rspr_pose).
# Assets come from ../../generated (owning generators, receipts checked here).
ifeq ($(strip $(YAUL_INSTALL_ROOT)),)
$(error Undefined YAUL_INSTALL_ROOT (install root directory))
endif

SH_PROGRAM := fzs-engine
FZX_VDP1_DBANK ?= 1
FZX_VDP1_DBANK_STALE ?= 0
# VDP1 lookup tables at 32-byte addresses (VDP1 ignores CMDCOLR's two low bits): the track's
# tables are copied to aligned VRAM at load, the shadow's table is placed aligned. 0 is the
# control (the road and shadow read the 16 bytes before their tables: wrong colours on Mednafen
# and, by the VDP1 manual, on hardware; Ymir does not mask the bits).
ENG_CLUT_ALIGN ?= 1
ENG_CLUT_RACE_CONTROL ?= 0
# Road lines start on the visible side (mirrored commands; same texels per corner). See fzx_road_stream_draw.c.
E0_LINE_START ?= 0
# Floor band 0 (exact): the unfogged floor polygon covers only the near strip (fractions 0..1/14 of
# both halves) instead of the whole floor quad, which bands 1-7 overdraw. 0 draws the whole quad.
E0_FLOOR_NEAR0 ?= 1
# Road guard band: pieces reaching more than this many pixels past the view
# are clipped on the CPU instead of rasterised off screen by VDP1.
E0_GUARD_MARGIN ?= 256
# Diagnostic: per-phase totals of the track build (changes timing; never measured for the floor).
E0_PHASES ?= 0
# Whole-quad winding cull without a clip when no corner is behind the near plane.
E0_FAST_CULL ?= 1
# Coarse road tiers reach 2^N times nearer (0 = as legacy). Owner 2026-11-19: "go with shift 2".
E0_LOD_SHIFT ?= 2
# 1: VBlank callbacks keep MACH/MACL (the BIOS dispatcher does not); 0 is the control.
E0_ISR_MAC_SAVE ?= 1
# Diagnostic: per-frame check for multiply registers changed under the VBlank interrupt.
E0_MAC_PROBE ?= 0
# 1: the floor/cloud bank queues are pushed with interrupts masked (the VBlank-In
# present pops them); 0 is the control that loses updates (fault 25/23).
E0_QUEUE_ATOMIC ?= 1
# Control (diagnostic only): no track job, so frames take one field back to back and
# every VBlank-In presents; with E0_QUEUE_ATOMIC=0 the queue race faults within seconds.
E0_QUEUE_STRESS ?= 0
# Control (diagnostic only): spins inside the queue push between reading and storing the count.
E0_QUEUE_WIDEN ?= 0
# E1 drive slice (engine_drive.c): native physics, chase camera, sprite player, HUD.
# Needs generated/physics (tools/engine_drive_assets.py, local only) and
# generated/racer_sprites (tools/racer_sprites.py), and an SH2ZAM pin with
# vehicle-dynamics-1 and rotation-sprites-1 (claude/e1-train).
FZX_E1_DRIVE ?= 0
# 1: the R01 test driver steers from boot (captures); 2: R03, the look-ahead driver (drive_ahead.h, GP cup
# tests: it finishes all six Jack courses); 0: the pad (owner).
E1_DRIVER ?= 0
# Test driver boost period in ticks (0 = R01; 240 = R02).
E1_DRIVER_BOOST ?= 0
# E1 player (generated/CLOSEUP-AB.md). Default with FZX_E1_DRIVE=1: 1, the owner's pick (arm AE,
# with E1_CLOSEUP_EARLY=1). 0 the sprite player (sprite-cache-1 slot pool, the switch); 1 the player as the 3D model (engine_closeup.c: the prepared vehicle
# pack, vehicle-kernels-1 and pose-1); 2 the high-quality near sprite set
# (generated/racer_sprites_hq: tools/racer_sprites.py --views tools/racer_sprites_hq.json).
E1_CLOSEUP ?= $(if $(filter 1,$(FZX_E1_DRIVE)),1,0)
# Arm A only: 1 builds the vehicle's commands while the slave builds the track (staged,
# copied after the shadow); 0 builds them after the track, as the sprite.
E1_CLOSEUP_EARLY ?= $(if $(filter 1,$(E1_CLOSEUP)),1,0)
# Scenes (SCENES.md): the boot-to-reset loop around the E1 drive with the 3D player
# (needs FZX_E1_DRIVE=1, E1_CLOSEUP=1, E1_CLOSEUP_EARLY=1 and the per-family packs
# generated/mach3d/MACH3D<ff>.PAK + mach3d_identity.h). 0 builds the E1 image unchanged.
ENG_SCENES ?= 0
# Set to 0 to build the pre-P3 scenes and original disc contents.
ENG_P3_UI ?= $(ENG_SCENES)
# Roster LOAD phase (scenes, with E2_ROSTER): the field's sets from ROSTERZ.PAK, compressed and read
# selectively (tools/racer_stream.py pack + tools/roster_select_identity.py into generated/roster, local only).
ENG_ROSTER ?= $(if $(filter 1,$(ENG_SCENES)),$(E2_ROSTER),0)
# ENG_ROSTER_CHECK (needs ENG_ROSTER=1): 1 keeps the LOAD-time self-check (the first loaded set inflated back and hashed against its pack
# checksum; its 60 KiB buffer is low work RAM); 0 (shipping) drops the check and its buffer. The check-on image is the diagnostic.
ENG_ROSTER_CHECK ?= 0
# ENG_ROSTER_LOOKUP_CHECK (diagnostic image only): 1 runs every roster slot lookup through the library's search on a copy of the pool and counts differences
# (fzx_e2_lookup); 2 is its control (a changed tie rule). 0 for every shipping image.
ENG_ROSTER_LOOKUP_CHECK ?= 0
# ENG_CELL4Z_FAST: 1 (default) fills roster slots with the pair-table cell4z decoder (cell4z_fast.c, same pixels as sh2z_cell4z_decode, fewer cycles);
# 0 is the control (the library decoder), kept to measure the gain.
ENG_CELL4Z_FAST ?= 1
# Original front-end test mode. Release defaults to fresh-save access.
FZX_MENU_UNLOCK_ALL ?= 0
# Guest pack bits 33 (Robotnik) and 34 (Metal Sonic).
ifeq ($(ENG_P3_UI),1)
FZX_GUEST_MASK ?= $(if $(filter 1,$(FZX_MENU_UNLOCK_ALL)),25769803776,0)
else
# 33 Robotnik, 34 Metal Sonic). Owner 2026-11-19 (O-078): both locked in the test build.
FZX_GUEST_MASK ?= 0
endif
# ENG_GUEST_RIVAL (needs ENG_ROSTER=1): Dr. Robotnik and Metal Sonic race as rivals, each when its FZX_GUEST_MASK bit (33, 34) is set: their roster
# sets (families 33, 34: keys grobos0, gmetals0) are drawn for rival ids ENG_GUEST_R (Robotnik, 14) and ENG_GUEST_M (Metal Sonic, 6): the two rivals
# that start directly ahead of the player in the Standard grid. Looks only: the row's machine, physics and attacks are unchanged.
# 0 (and any image whose mask has no guest bit) leaves the image as it was.
ENG_GUEST_RIVAL ?= $(if $(filter 1,$(ENG_ROSTER)),$(if $(filter-out 0,$(FZX_GUEST_MASK)),1,0),0)
ENG_GUEST_R ?= 14
ENG_GUEST_M ?= 6
# Diagnostic class selection. The player catalog admits Standard Jack GP (C-104).
FZX_CUP_DIAG_CATALOG ?= 0
# Engine gate control (tools/engine_gate.py ctl-menus): 1 links a probe that holds one menu frame for 3 fields
# when fzx_scn_stall_ctl is written. Diagnostic only; 0 (default) compiles nothing.
ENG_SCN_STALL_CONTROL ?= 0
# ENG_GATE_COURSE (engine gate and test builds only; claude/attacks-6): 1 links a probe word (fzx_scn_gp_course, 0x100 | course) that sets the
# course LOAD takes in a Grand Prix, so any course runs as a GP race with rivals (the cup decides the course otherwise). Needs ENG_SCENES=1
# and ENG_ATTACKS=1 (the attacks gate is its only user); 0 (default) compiles nothing, and ENG_ATTACKS=0 forces it off.
ENG_GATE_COURSE ?= 0
# ENG_GATE_DRV_POKE (gate and test builds only; claude/gp-cups): 1 makes the R01 test driver's gains and lateral target run-time words (fzx_gate_drv),
# so one image races a whole cup with each round's documented driver. 0 (default) compiles nothing.
ENG_GATE_DRV_POKE ?= 0
ifeq ($(filter 0 1,$(ENG_GATE_COURSE)),)
$(error ENG_GATE_COURSE must be 0 or 1)
endif
# ENG_MODES (scenes image; claude/modes, plan P3 item 3): the race modes (engine_modes.c): Time Attack alone, Practice and
# Death Race without a lap-count finish, Death Race's rivals at half energy, Grand Prix and Practice keeping no times, and
# the SELECT placeholder's mode walk (C) and the harness probe 0x400. On by default in every scenes image (the owner's mode
# set ships; no landed-off switch); ENG_MODES=0 is the identity arm: every BIN then equals the engine's from before the modes.
ENG_MODES ?= $(if $(filter 1,$(ENG_SCENES)),1,0)
ifeq ($(filter 0 1,$(ENG_MODES)),)
$(error ENG_MODES must be 0 or 1)
endif
# ENG_GHOST (needs ENG_MODES=1; claude/modes step F): the Time Attack ghost (engine_ghost.c, engine_ghost_race.c): the best run is
# recorded as a compact stream, kept in backup RAM (one slot, two files) and played back as a position in the next Time Attack.
# On by default with ENG_MODES (ENG_GHOST=0 is the identity arm: the BINs without it).
ENG_GHOST ?= $(ENG_MODES)
ifeq ($(filter 0 1,$(ENG_GHOST)),)
$(error ENG_GHOST must be 0 or 1)
endif
ifeq ($(ENG_GHOST):$(ENG_MODES),1:0)
$(error ENG_GHOST=1 needs ENG_MODES=1)
endif
# Engine gate control (ctl-smpc): 1 builds the scenes image's backup-library calls without the quiet SMPC
# (engine_smpc_quiet, engine_main.c) and opens each with a RESENAB whose SF stays set across a vertical blank
# before its command is written, so the handler's INTBACK issue waits on it for good (the hang memory lane part 4
# found). 2 does the same but keeps the quiet SMPC (the fix from its worst starting point). Control and test arms
# only; 0 (default).
ENG_SMPC_OVERLAP_CONTROL ?= 0
# Census control (claude-mem4 lowpcs): 1 links fzx_race_frame into .low (ldctl/hot/engine_low_hot.ld), so the
# check that no low work RAM code runs in a race frame must fail. Control only; 0 (default).
ENG_LOW_HOT_CONTROL ?= 0
# Diagnostic (scenes CD stream, saturn/road_cd.c): 1 records every sector read (FAD, first words, FNV) in
# fzx_cd_trace; 2 also reads the CD block's FAD of the buffered sector before each transfer. 0 compiles nothing.
FZX_CD_TRACE ?= 0
# Control (scenes CD stream, saturn/road_cd.c): 1 waits after each stream start's selector reset until the
# previous play delivers a stale sector, so the read must drop it (fzx_cd_seek_stats[1]). 0 compiles nothing.
FZX_CD_STALE_CONTROL ?= 0
# Private F Zero S main title. ENG_TITLE_ART=title selects the original atlas.
ENG_TITLE_ART ?= title_guest
ifeq ($(ENG_P3_UI),1)
# SELECT addresses each stock family's pack by its two-digit identity.
ENG_ENTRANT_PACKS := 00 01 02 03 04 05 06 07 08 09 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29
else
# The 3D player packs on the disc: the select screen's entrants (C-069: Blue Falcon 0,
# Golden Fox 1, Fire Stingray 3). The CD loader reads at most 32 root entries.
ENG_ENTRANT_PACKS ?= 00 01 03
endif
# The 3D vehicle's generated folders (stills of other machines: machine_rebake_fNN / closeup_fNN).
E1_REBAKE ?= machine_rebake
E1_VEHICLE ?= closeup
# Close-up 3D-N (generated/CLOSEUP-3DN.md): N rivals (1..29) on the SH2ZAM line field, the
# nearest K cars within D drawn in 3D (K, D: run-time words fzx_field_k, fzx_field_d).
# Needs E1_CLOSEUP=1 E1_CLOSEUP_EARLY=1 and an SH2ZAM pin with line-field-1.
# Default with the drive (3D player, early): the field of 29 rivals (E2 field lane, owner 2026-11-19 merge step).
E1_FIELD ?= $(if $(filter 1:1,$(E1_CLOSEUP):$(E1_CLOSEUP_EARLY)),29,0)
# E2 field lane (generated/E2-FIELD.md), with E1_FIELD only; each 0 = the 3D-N field as it was.
# E2_PACK: the E2 rival line (RIVALS.PAK: CPU line laterals, speed caps, widths) and the reference
#   GP field config (generated/rivals: tools/rivals_assets.py, ref/rivals_main.c, tools/rivals_field_header.py).
# E2_FASTPOSE: rival poses from the stations' rows interpolated (no renormalisation, no square roots).
# E2_CULL: cheap reject before any sprite work (behind, past the draw distance, off screen);
#   shadows only for near cars.
# E2_LOD: the field's distance level of detail at E2_LOD_NEAR (units: full rate, 1/2, 1/4; else 1/8).
# E2_EARLY: every car (3D and sprites; without the field, the 3D player) is built after the slave's
#   kick and before the master's field wait (staged), so after the VBlank the master only runs the
#   prelude and the copies.
E2_FIELD_ON := $(if $(filter-out 0,$(E1_FIELD)),1,0)
E2_PACK ?= $(E2_FIELD_ON)
E2_FASTPOSE ?= $(E2_FIELD_ON)
E2_CULL ?= $(E2_FIELD_ON)
E2_LOD ?= $(E2_FIELD_ON)
E2_LOD_NEAR ?= 1000,3000,8000
# E2_EARLY default with the 3D player built early (with or without the field).
E2_EARLY ?= $(if $(filter 1:1,$(E1_CLOSEUP):$(E1_CLOSEUP_EARLY)),1,0)
# Diagnostic: per-frame master phase times (fzx_e2_prof); changes timing slightly, never a floor measurement.
E2_PROF ?= 0
# ENG_FX (lane claude/fx-boost): the race effects the source draws without its attack code, from the source art:
#   every racer's boost flame (idle, boost, dash plate, tail), the wall sparks, the player's white flash and
#   low-energy flicker, as at most FZX_FX_SLOTS (96, nearest kept) VDP1 commands after the cars (engine_fx.c,
#   SH2ZAM effect-pool-1; the emit on either SH-2 by dual-claim-1). Render only: the race is unchanged. On in
#   the field images (E1_FIELD with E2_PACK and E2_EARLY); ENG_FX=0 is the identity control, not a product arm.
#   Needs the effect art (tools/fx_assets.py, local) and an SH2ZAM checkout with effect-pool-1.
ENG_FX_PROF ?= 0
# Diagnostics for the effect colour check's controls (default off, never a product arm; see engine_fx.c): ENG_FX_ENV=0/1/2 draws every
# booster with that colour table; ENG_FX_SPARK_TEST=N spawns the player's wall spark every N ticks.
ENG_FX_ENV ?= -1
ENG_FX_SPARK_TEST ?= 0
ENG_FX_CDN_OVERLAP ?= 0
ENG_FX ?= $(if $(and $(filter-out 0,$(E1_FIELD)),$(filter 1,$(E2_PACK)),$(filter 1,$(E2_EARLY))),1,0)
ifeq ($(filter 0 1,$(ENG_FX)),)
$(error ENG_FX must be 0 or 1)
endif
ifeq ($(ENG_FX),1)
ifneq ($(if $(filter-out 0,$(E1_FIELD)),1,0):$(E2_PACK):$(E2_EARLY),1:1:1)
$(error ENG_FX=1 needs E1_FIELD with E2_PACK=1 E2_EARLY=1)
endif
endif
# E2_FASTSPRITE (needs E2_CULL): rival sprite poses reuse the cull's camera-space terms; one division for the up vector.
# On in the scenes image with the field (lane speed-6: each rival drawn from its own machine's sprite set).
E2_FASTSPRITE ?= $(if $(filter 1,$(ENG_SCENES)),$(E2_FIELD_ON),0)
# E2_ROSTER (needs E2_PACK, E2_CULL, E2_FASTSPRITE, E2_EARLY): each rival drawn from its own machine's
#   near/far rotation-sprite sets in the private roster pack (generated/roster/ROSTER.PAK and
#   roster_identity.h from tools/roster_identity.py, which refuses a pack with the wrong SHA-256).
E2_ROSTER ?= $(if $(filter 1,$(ENG_SCENES)),$(E2_FIELD_ON),0)
# Sprite emit lane (claude/e2-emit, generated/E2-EMIT.md), field images; each 0 = the emit as it was.
# E2_EMIT_EXACT: every exact switch below that the image allows (HINT CMD SHADOW POSE SETUP LINK CULL YAW).
# Default 1 (coordinator 2026-11-19, generated/E2-EMIT.md); E2_EMIT_EXACT=0 is the emit as it was.
# CMD, POSE and YAW call SH2ZAM rotation-sprites-3 (sh2zam_rotation_sprite3.c).
E2_EMIT_EXACT ?= 1
# E2_EMIT_PROF: diagnostic, per-call emit sub-step times (fzx_emit_prof); changes timing slightly.
E2_EMIT_PROF ?= 0
# E2_EMIT_HINT (exact): cache lookups probe each car's last slot before the pool scan.
E2_EMIT_HINT ?= $(E2_EMIT_EXACT)
# E2_EMIT_CMD (exact): the sprite and shadow commands written in one pass, corners in 32-bit products.
E2_EMIT_CMD ?= $(E2_EMIT_EXACT)
# E2_EMIT_SHADOW (exact): shadows posed without the one-cell selection, with the car's own exact screen-up vector.
E2_EMIT_SHADOW ?= $(E2_EMIT_EXACT)
# E2_EMIT_POSE (exact; needs E2_CULL=1): rival poses from the cull's terms (sh2z_rspr_pose_terms; with
#   E2_FASTSPRITE, the same fast pose), divisions overlapped.
E2_EMIT_POSE ?= $(if $(filter 1,$(E2_CULL)),$(E2_EMIT_EXACT),0)
# E2_EMIT_SETUP (exact): the sprite camera's scale numerators kept while the focal length is unchanged.
E2_EMIT_SETUP ?= $(E2_EMIT_EXACT)
# E2_EMIT_LINK (exact; needs E2_EARLY=1): the 3D cars' staged commands copied once, after the track.
E2_EMIT_LINK ?= $(if $(filter 1,$(E2_EARLY)),$(E2_EMIT_EXACT),0)
# E2_EMIT_CULL (exact; needs E2_CULL=1): the cull's far depth kept, its edge tests in 32-bit products.
E2_EMIT_CULL ?= $(if $(filter 1,$(E2_CULL)),$(E2_EMIT_EXACT),0)
# E2_EMIT_YAW (exact; needs E2_EMIT_POSE=1): the yaw bin climbed from each car's last bin (convex bins only).
E2_EMIT_YAW ?= $(if $(filter 1,$(E2_EMIT_POSE)),$(E2_EMIT_EXACT),0)
# ENG_ATTACKS (lane claude/attacks, generated/ATTACKS-PLAN.md): racer-racer contact, side and spin attacks,
#   damage, spin-out, retirement and KO credit for the player and the field (engine_attacks.c, SH2ZAM
#   body-contact-1 and vehicle-dynamics-3). Needs E1_FIELD with E2_PACK and E2_FASTPOSE, the attack
#   tables (tools/attacks_tables.py, local) and an SH2ZAM checkout with body-contact-1. Default 1 on every image that has
#   the field (owner, 2026-11-22: "close enough"); 0 is the identity arm (the images without attacks, as before this switch).
ENG_ATK_DEFER ?= 1
# ENG_ATK_LAG (approximation P1, lane claude/attacks-cost-3; needs ENG_ATTACKS=1, ENG_ATK_DEFER=1 and ENG_BAL_EARLY=1, the field queue it uses): a second tick whose contact is not provably clear
#   waits behind the field tick too, and the player's share of it (push, damage, regain, hit) reaches the player one tick later. Rivals exact.
#   0 default: P1 FAILED the powered outcome check (tools/attacks_lag_freeze2.md: 10 of 30 rows break, player damage and the place statistic); 1 builds the lagged arm (HOST: fzx-atk --order lag).
ENG_ATK_LAG ?= 0
# ENG_PIECE_CULL (lane claude/speed-6): the road's fan pieces wholly outside the picture are not emitted (src/fzx_road_stream_draw.c,
# FZX_ROAD_STREAM_PIECE_CULL; same commands for every other piece, so the picture is the same). It costs the slave a test per piece
# and saves VDP1 time (up to 2.6 ms of draw at Devil's Forest 1), which only matters where VDP1 is the long pole. 2 (default): on while
# the last VDP1 draw ran past ENG_PIECE_CULL_ON percent of a field, off below ENG_PIECE_CULL_OFF percent (needs ENG_PACE); 1 always on
# (the 2026-12-10 behaviour of the attacks images); 0 never (measurement and identity control).
ENG_PIECE_CULL ?= $(if $(filter 1,$(ENG_ATTACKS)),$(if $(filter 1,$(ENG_SCENES)),$(ENG_PIECE_CULL_SCENES),1),0)
# The default is what each image had before the flag: the attacks images always on and compiled unconditionally (1), the others none (0);
# the scenes images with the field take ENG_PIECE_CULL_SCENES (2 adaptive; 1 is the identity control for the gate).
ENG_PIECE_CULL_SCENES ?= 2
ENG_PIECE_CULL_ON ?= 85
ENG_PIECE_CULL_OFF ?= 70
ifeq ($(filter 0 1 2,$(ENG_PIECE_CULL)),)
$(error ENG_PIECE_CULL must be 0, 1 or 2)
endif
ifeq ($(filter 1 2,$(ENG_PIECE_CULL_SCENES)),)
$(error ENG_PIECE_CULL_SCENES must be 1 or 2)
endif
ENG_ATTACKS ?= $(if $(filter-out 0,$(E1_FIELD)),$(if $(and $(filter 1,$(E2_PACK)),$(filter 1,$(E2_FASTPOSE))),1,0),0)
# ENG_PACE: frame pacing. 0 as built (a frame as soon as it is ready); 1 adaptive (a two-field gap
#   after a VDP1 draw longer than a field); 2 the 30 fps lock (presents never one field apart);
#   3 probe (Yaul's fixed interval ENG_VDP1_INTERVAL); 4 the pipelined 30 fps lock (frame N+1 is
#   built while VDP1 draws N; the swap and the VDP2 present every two fields; needs FZX_VDP1_DBANK=1).
# ENG_PACE_LEAD (ENG_PACE=4): fields after the present two frames back at which a build starts
#   (1: at the previous submit; 2: one field later, one field less latency and build time).
# Default (claude/pace-pipeline, owner 2026-11-19 "Lock 30"): 4 with the banks, else 0.
# ENG_DSP_BANDS (DSP lane, src/fzx_band_corners.h): the floor's and clouds' fog-band corners.
#   0 the original 64-bit loops; 1 (default, coordinator 2026-11-19) the same values on the SH-2 from
#   32-bit deltas, per-band corners only when band_shared fails; 2 their products on the SCU DSP
#   (SH2ZAM dsp-1 scale16, pin claude/dsp-engine-train-2). Every arm bit-identical.
ENG_DSP_BANDS ?= 1
# Diagnostics with ENG_DSP_BANDS=2: CHECK counts DSP corners that differ from the SH-2 form
# (fzx_band_stats[7]); CORRUPT is the control (one kernel word altered after load).
ENG_DSP_BANDS_CHECK ?= 0
ENG_DSP_BANDS_CORRUPT ?= 0
ENG_PACE ?= $(if $(filter 1,$(FZX_VDP1_DBANK)),4,0)
ENG_VDP1_INTERVAL ?= 1
ENG_PACE_LEAD ?= 1
# Control (diagnostic only, ENG_PACE=4): 1 presents VDP2 a field before the framebuffer change
#   on short draws; the submit's mirror check must stop the image (status 45).
ENG_PACE_EARLY_CONTROL ?= 0
ENG_CADENCE_STALL_CONTROL ?= 0
# Control (diagnostic only, ENG_PACE=4): 1 keeps the old HUD path (text flushed right after the
#   build, a frame ahead of its picture); 0 flushes each frame's HUD text in the blank of its present.
ENG_PACE_HUD_LEAD ?= 0
# Skip zero-area fan pieces of clipped road polygons (the tick-3000 seam).
E0_FAN_FIX ?= 1
# Floor/cloud fog bands: near/far 3D clip + 2D clip at the view, no diagnostic hash.
E0_RBG_LEAN ?= 1
# Baked cluster bounds (ROADCL.PAK, SH2ZAM segmesh-2): skip quads of culled facing classes.
E0_CLUSTERS ?= 0
# Track build tables (work, projected vertices, native layout) in high work RAM.
E0_WORK_HIGH ?= 1
# Visible chunk cap N (0 = off). Owner 2026-11-19: "Yes stable cap 26 should be the default" (was "cap 32").
E0_CHUNK_CAP ?= 26
# Road piece clip: near plane in 3D, then the guard rectangle in 2D.
E0_LEAN_CLIP ?= 1
# Exact fog early-out: pieces wholly before the first fog threshold reuse one shading result per image.
E0_FOG_EARLY ?= 1
# Road-slave cuts (claude/road-cuts), exact and on by default; 0 is the identity control (the BIN equals engine's before the cuts).
# E0_FASTTEST 1: a quad's winding as the diagonals' cross product and the classify tests unrolled (same integers, same decisions);
# E0_EMIT32 1: each road command and its Gouraud words in long stores (same bytes).
# E0_ROAD_HASH 1 (verification builds only): hashes each frame's road commands and Gouraud words into fzx_e0_rhash.
E0_FASTTEST ?= 1
E0_EMIT32 ?= 1
E0_ROAD_HASH ?= 0
# Hardware disc only: on-screen presented-frame counters, looping flythrough.
E0_HW_COUNTER ?= 0
# Diagnostics: VDP2 register/CRAM capture for the map; low-RAM sentinel overwrite control.
E0_VDP2_MAP ?= 0
E0_SENTINEL_CONTROL ?= 0
# Diagnostic: per-frame marked and drawn chunk maps (pop counting).
E0_POP_LOG ?= 0
# Stable chunk cap: rank by depth, keep the nearest E0_CHUNK_CAP with hysteresis.
E0_CAP_STABLE ?= 1
# Diagnostic (needs E0_PHASES=1): draw skipped quads anyway and count any that would draw.
E0_CLUSTER_AUDIT ?= 0
# Music as CD audio (generated/SOUND-PLAN.md): play music id ENG_CDDA_MUSIC from its disc track while
# the image runs. Needs generated/cdda/cdda_tracks.h (tools/disc_cdda.py, local) and a multi-track disc.
ENG_CDDA ?= 0
ENG_CDDA_MUSIC ?= 0
# Diagnostic: start this many sectors before the track end, so the loop-back happens within the run.
ENG_CDDA_LOOPTEST ?= 0
# Race sound (generated/SOUND-PLAN.md, SH2ZAM snd-1): race events to SCSP clips, engine pitch from
# speed, the two nearest rivals' engines, and the course music ENG_SND_MUSIC from its CD track.
# Needs generated/snd (tools/sfx_pack.py), generated/cdda (tools/disc_cdda.py), both local, an
# SH2ZAM checkout with snd-1 and a multi-track disc. ENG_SND_FADETEST=N: leave (fade the music,
# close the event epoch) at tick N, the LOAD hook's control.
# On by default for the drive images (scenes and the plain drive); ENG_SND=0 is the control.
ENG_SND ?= $(if $(filter 1,$(FZX_E1_DRIVE)),$(if $(filter 1,$(ENG_CDDA)),0,1),0)
# Menu audio (docs/MENU_AUDIO.md, claude/menu-audio): menu music (title and select tracks), the front end's
# system effects (generated/snd_menu, tools/sfx_menu_pack.py, local) and the disc hold around menu disc reads.
# Only the scenes image has menus: On by default there with sound; ENG_SND_MENU=0 is the control (the image as it was).
ENG_SND_MENU ?= $(if $(filter 1,$(ENG_SCENES)),$(filter 1,$(ENG_SND)),0)
ENG_SND_MENU := $(if $(filter 1,$(ENG_SND_MENU)),1,0)
# ENG_SND_MENU_TEST=1: capture-only test hooks (a disc read under a hold on the title screen, probe words), never shipped;
# 2: the same with engine_snd_leave stopping the menu effects too (the control of the effects-through-LOAD check).
ENG_SND_MENU_TEST ?= 0
# ENG_SND_RACE_TEST (docs/RACE_AUDIO.md), capture-only controls of the race-start audio check, never shipped: 1 posts no countdown cue,
# 2 never asks for the course music at timer 1, 3 posts each cue 20 timer values late.
ENG_SND_RACE_TEST ?= 0
# Course (tools/course_catalog.py): its asset set comes from generated/ for the first course and
# from generated/courses/<ENG_COURSE> for the others; the music defaults to the course's own
# (race.c D_i2_80106F14). ENG_COURSE=mute-city-1 builds the images it always did.
ENG_COURSE ?= mute-city-1
ENG_COURSES := mute-city-1 silence-1 sand-ocean-1 devils-forest-1 big-blue-1 port-town-1 \n               sector-alpha red-canyon-1 devils-forest-2 mute-city-2 big-blue-2 white-land-1
COURSE_MUSIC_mute-city-1 := 0
COURSE_MUSIC_silence-1 := 1
COURSE_MUSIC_sand-ocean-1 := 2
COURSE_MUSIC_devils-forest-1 := 5
COURSE_MUSIC_big-blue-1 := 4
COURSE_MUSIC_port-town-1 := 3
COURSE_MUSIC_sector-alpha := 7
COURSE_MUSIC_red-canyon-1 := 6
COURSE_MUSIC_devils-forest-2 := 5
COURSE_MUSIC_mute-city-2 := 0
COURSE_MUSIC_big-blue-2 := 4
COURSE_MUSIC_white-land-1 := 8
ifeq ($(filter $(ENG_COURSE),$(ENG_COURSES)),)
$(error ENG_COURSE must be one of $(ENG_COURSES))
endif
ENG_SND_MUSIC ?= $(COURSE_MUSIC_$(ENG_COURSE))
COURSE_INDEX_mute-city-1 := 0
COURSE_INDEX_silence-1 := 1
COURSE_INDEX_sand-ocean-1 := 2
COURSE_INDEX_devils-forest-1 := 3
COURSE_INDEX_big-blue-1 := 4
COURSE_INDEX_port-town-1 := 5
COURSE_INDEX_sector-alpha := 6
COURSE_INDEX_red-canyon-1 := 7
COURSE_INDEX_devils-forest-2 := 8
COURSE_INDEX_mute-city-2 := 9
COURSE_INDEX_big-blue-2 := 10
COURSE_INDEX_white-land-1 := 11
# ENG_COURSE_SELECT=1 (scenes images): one disc carries every bundled course's packs (tools/course_bundle.py,
# generated/courses/select; the Jack Cup bundles all six) and LOAD takes the set of the course to race
# (the cup catalog, engine_cup.c, opens the bundled rows), with that course's music (engine_courses.c).
# The default for scenes images with the default ENG_COURSE (claude/jack, 2026-11-20: all six courses
# race exact from one image); 0 builds the single-course scenes image as before.
ENG_COURSE_SELECT ?= $(if $(and $(filter 1,$(ENG_SCENES)),$(filter mute-city-1,$(ENG_COURSE))),1,0)
# Tubes (lane claude-tub, saturn/engine/COURSES.md 6): pipes and cylinders in the player's physics
# (SH2ZAM vehicle-dynamics-2, physics pack v3 with joins). On by default for the Jack Cup's two tube
# courses; ENG_TUBES=0 builds them with vehicle-dynamics-1, which refuses their v3 packs (the
# control). The road courses take 0 and build as before. The one-disc image (ENG_COURSE_SELECT=1) takes 1:
# vehicle-dynamics-2 gives road shapes the same bits as vehicle-dynamics-1 and accepts v2 and v3 packs.
ENG_TUBES ?= $(if $(filter sand-ocean-1 big-blue-1,$(ENG_COURSE)),1,$(if $(filter 1,$(ENG_COURSE_SELECT)),1,0))
ifeq ($(filter 0 1,$(ENG_TUBES)),)
$(error ENG_TUBES must be 0 or 1)
endif
# ENG_LOCATE_FAR / ENG_LOCATE_FAR_RUN (E1 drive images; SH2ZAM vehicle-dynamics-6, SH2Z_VD_LOCATE_FAR): the
# closest-point search of the player's physics stops when its residual stays above FAR units for RUN passes in
# a row. A body over a gap (Fire Field's big jump, 380 units off the line) has no closest point and the search ran
# all 99 passes every tick (about 20 ms on the master). On for every course; the default 128 units and 8 passes
# stop no search on the other 23 courses (host counter 0). ENG_LOCATE_FAR=0 builds the earlier search (the
# control that shows the cost), ENG_LOCATE_FAR=3 with ENG_LOCATE_FAR_RUN=1 the stop that changes a normal course.
ENG_LOCATE_FAR ?= 128
ENG_LOCATE_FAR_RUN ?= 8
# ENG_LOCATE_DAMP / ENG_LOCATE_FLIP (SH2ZAM vehicle-dynamics-7, SH2Z_VD_LOCATE_DAMP / SH2Z_VD_LOCATE_FLIP; ff-gap lane): the
# other two ways a search over a gap runs its 99 passes. A residual that swings from side to side (the step is twice
# the Newton step where the body sits near the line's centre of curvature) takes the secant step after DAMP passes;
# a search that flips between two nodes (the closest point is the join) ends after FLIP flips on the side the 99th
# pass would have been. 0 builds the earlier search for either.
ENG_LOCATE_DAMP ?= 8
ENG_LOCATE_FLIP ?= 3

# ENG_RIVAL_SURFACE (field images with the rival pack, E2_PACK=1): the rivals meet the course's surface
# (SH2ZAM line-field-4): its zones (plates, low grip, rough ground, recharge strips), its pipes and cylinders
# as tubes (no edge, the lateral wraps round; the cars drawn round the tube), and the final dash on the
# last lap (cpu.c). The zones come from generated/.../rivals/rivals_zones.h (tools/rivals_zones_header.py).
# Default 1 (claude/jack, 2026-11-20: E2 bands 14/14 on all six Jack courses); 0 is line-field-3's field.
ENG_RIVAL_SURFACE ?= 1
ifeq ($(filter 0 1,$(ENG_RIVAL_SURFACE)),)
$(error ENG_RIVAL_SURFACE must be 0 or 1)
endif
# ENG_RIVAL_BEHAVE (field images with ENG_RIVAL_SURFACE=1; SH2ZAM line-field-5, claude/line-field-5): the rivals'
# tube roll, lateral inertia, air and falls with a knock-out credit, the near-focus knock-out gate and the free CPU
# boost (boost_energy 0), and drops and launches on the drop nodes (generated/.../rivals/drops.txt from tools/rivals_drops.py;
# the one-disc image takes tools/course_drops_bundle.py), with the values HOST checked them with (ref/rivals_gp_main.c --behave 1). Fall, retirement
# and KO-credit events go to fzx_field_events (engine_field.h). Default 1 (the shipping arm); 0 is line-field-4's field
# step for step (the switch-off identity build).
ENG_RIVAL_BEHAVE ?= 1
ifeq ($(filter 0 1,$(ENG_RIVAL_BEHAVE)),)
$(error ENG_RIVAL_BEHAVE must be 0 or 1)
endif
# ENG_RIVAL_RECHARGE (field images with ENG_RIVAL_SURFACE=1; SH2ZAM line-field-15): a rival on a recharge strip refills by 0.008 of its own
# maximum energy a tick (racer.c 5458-5467, energyIncrease), not while in the air, falling, crashed or spinning out; a rival driven by the
# attacks takes the same rule (sh2z_field_recharge). The pit matters once the attacks hurt the rivals. Default: on when the pin has
# line-field-15, off before it (the field's one flat rate, as before); only with ENG_ATTACKS=1 (an image without the attacks is the base).
ENG_RIVAL_RECHARGE ?= $(if $(and $(filter-out 0,$(E1_FIELD)),$(filter 1,$(ENG_ATTACKS)),$(filter 1,$(E2_PACK)),$(filter 1,$(ENG_RIVAL_SURFACE)),$(shell grep -l 'line-field-15' $(SH2ZAM_ROOT)/saturn/include/sh2zam/line_field_experimental.h 2>/dev/null)),1,0)
ifeq ($(filter 0 1,$(ENG_RIVAL_RECHARGE)),)
$(error ENG_RIVAL_RECHARGE must be 0 or 1)
endif
# ENG_RIVAL_CLASS (field images, E2_PACK=1; line-field-5 (d)): the rivals race the class's own rows (C-097: the
# source's target tables are course * 4 + difficulty): generated/.../rivals/rivals_field_class.h (tools/rivals_field_header.py
# --classes, four reference GP reports) and, in the one-disc image, generated/courses/select/course_class.c
# (tools/course_class_bundle.py). Scenes images race fzx_session.difficulty, others fzx_field_class (default 1).
# Default 0: every class races the Standard rows (rivals_field.h).
# Parked at 0 (coordinator 2026-11-21): class pace is not measured or judged in any line-field-5 gate; the rival-class
# lane (claude/rival-class, SH2ZAM line-field-6) owns C-097's class-pace judge, turns it on and gates it.
ENG_RIVAL_CLASS ?= 0
ifeq ($(filter 0 1,$(ENG_RIVAL_CLASS)),)
$(error ENG_RIVAL_CLASS must be 0 or 1)
endif
ENG_SND_FADETEST ?= 0
ifeq ($(filter 0 1 2,$(ENG_DSP_BANDS)),)
$(error ENG_DSP_BANDS must be 0, 1 or 2)
endif
# Prelude (E0_PRELUDE_*; generated/E0-PRELUDE.md). The exact three are the default (2026-11-19: identical pixels in every field).
# E0_PRELUDE_SHARE (exact): floor and cloud fog bands project each shared boundary line once.
E0_PRELUDE_SHARE ?= 1
# E0_PRELUDE_WINDOW (exact): line windows only on the lines the polygon reaches; 32-bit edge steps.
E0_PRELUDE_WINDOW ?= 1
# E0_PRELUDE_DIV (exact): floor/cloud mapping with shifts, the SH-2 divider and one division per q24.
E0_PRELUDE_DIV ?= 1
ifeq ($(filter 0 1,$(FZX_VDP1_DBANK)),)
$(error FZX_VDP1_DBANK must be 0 or 1)
endif
ifeq ($(filter 0 1 2 3 4,$(ENG_PACE)),)
$(error ENG_PACE must be 0..4)
endif
ifeq ($(ENG_PACE):$(FZX_VDP1_DBANK),4:0)
$(error ENG_PACE=4 needs FZX_VDP1_DBANK=1)
endif
ifeq ($(filter 0 1 2,$(E1_CLOSEUP)),)
$(error E1_CLOSEUP must be 0, 1 or 2)
endif
ifneq ($(E1_CLOSEUP),0)
ifneq ($(FZX_E1_DRIVE),1)
$(error E1_CLOSEUP needs FZX_E1_DRIVE=1)
endif
endif
ifneq ($(E1_CLOSEUP_EARLY),0)
ifneq ($(E1_CLOSEUP_EARLY):$(E1_CLOSEUP),1:1)
$(error E1_CLOSEUP_EARLY=1 needs E1_CLOSEUP=1)
endif
endif
ifneq ($(ENG_SCENES),0)
ifneq ($(FZX_E1_DRIVE):$(E1_CLOSEUP):$(E1_CLOSEUP_EARLY),1:1:1)
$(error ENG_SCENES=1 needs FZX_E1_DRIVE=1 E1_CLOSEUP=1 E1_CLOSEUP_EARLY=1)
endif
endif
ifneq ($(ENG_ROSTER),0)
ifneq ($(ENG_SCENES):$(E2_ROSTER),1:1)
$(error ENG_ROSTER=1 needs ENG_SCENES=1 E2_ROSTER=1)
endif
endif
ifneq ($(E1_FIELD),0)
ifneq ($(E1_CLOSEUP):$(E1_CLOSEUP_EARLY),1:1)
$(error E1_FIELD needs E1_CLOSEUP=1 E1_CLOSEUP_EARLY=1)
endif
endif
ifeq ($(filter 0 1,$(ENG_ATTACKS)),)
$(error ENG_ATTACKS must be 0 or 1)
endif
ifeq ($(ENG_ATTACKS),1)
ifneq ($(if $(filter-out 0,$(E1_FIELD)),1,0):$(E2_PACK):$(E2_FASTPOSE),1:1:1)
$(error ENG_ATTACKS=1 needs E1_FIELD with E2_PACK=1 E2_FASTPOSE=1)
endif
endif
# The racer sprite set the player is drawn from.
E1_SPRITES := $(if $(filter 2,$(E1_CLOSEUP)),racer_sprites_hq,racer_sprites)
comma := ,
# Output directory name: one component per line, appended in this fixed order. A lane that adds a build variable adds its
# own line here (never edits another line), so concurrent additions merge. Do not reorder: directory names are compared by the gate.
SH_OUTPUT_DIR := build-
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 1,$(ENG_DSP_BANDS)),dspb$(ENG_DSP_BANDS)$(if $(filter 1,$(ENG_DSP_BANDS_CHECK)),c,)$(if $(filter 1,$(ENG_DSP_BANDS_CORRUPT)),x,)-,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 4,$(ENG_PACE)),pace$(ENG_PACE)$(if $(filter 3,$(ENG_PACE)),i$(ENG_VDP1_INTERVAL),)-,$(if $(filter-out 1,$(ENG_PACE_LEAD)),pace4w$(ENG_PACE_LEAD)-,)$(if $(filter 1,$(ENG_PACE_EARLY_CONTROL)),pace4early-,)$(if $(filter 1,$(ENG_PACE_HUD_LEAD)),pace4hudlead-,))
OUTDIR_E1FIELD := -f$(E1_FIELD)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_PACK)),p,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_FASTPOSE)),q,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_CULL)),c,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_LOD)),l$(subst $(comma),_,$(E2_LOD_NEAR)),)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_EARLY)),e,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_FASTSPRITE)),f,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_ROSTER)),r,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(E2_PROF)),P,)
OUTDIR_E1FIELD := $(OUTDIR_E1FIELD)$(if $(filter 1,$(ENG_FX)),-fx$(if $(filter-out 0,$(ENG_FX_PROF)),p$(ENG_FX_PROF),)$(if $(filter-out -1,$(ENG_FX_ENV)),e$(ENG_FX_ENV),)$(if $(filter-out 0,$(ENG_FX_SPARK_TEST)),s$(ENG_FX_SPARK_TEST),)$(if $(filter-out 0,$(ENG_FX_CDN_OVERLAP)),o,),)
OUTDIR_E1SCN := -scn$(if $(filter 1,$(FZX_CUP_DIAG_CATALOG)),-gpdiag,)
OUTDIR_E1SCN := $(OUTDIR_E1SCN)$(if $(filter 1,$(FZX_MENU_UNLOCK_ALL)),-open,)
OUTDIR_E1SCN := $(OUTDIR_E1SCN)$(if $(filter-out 0,$(FZX_GUEST_MASK)),-gm$(FZX_GUEST_MASK),)
OUTDIR_E1SCN := $(OUTDIR_E1SCN)$(if $(filter 1,$(ENG_ROSTER)),-ro$(if $(filter-out 0,$(ENG_ROSTER_CHECK)),c$(ENG_ROSTER_CHECK),)$(if $(filter-out 0,$(ENG_ROSTER_LOOKUP_CHECK)),l$(ENG_ROSTER_LOOKUP_CHECK),)$(if $(filter 0,$(ENG_CELL4Z_FAST)),f0,)$(if $(filter 1,$(ENG_GUEST_RIVAL)),g$(ENG_GUEST_R)x$(ENG_GUEST_M),),)
OUTDIR_E1CLOSE := -ab$(E1_CLOSEUP)
OUTDIR_E1CLOSE := $(OUTDIR_E1CLOSE)$(if $(filter 1,$(E1_CLOSEUP_EARLY)),e,)
OUTDIR_E1CLOSE := $(OUTDIR_E1CLOSE)$(if $(filter-out 0,$(E1_FIELD)),$(OUTDIR_E1FIELD),)
OUTDIR_E1CLOSE := $(OUTDIR_E1CLOSE)$(if $(filter 1,$(ENG_SCENES)),$(OUTDIR_E1SCN),)
OUTDIR_E1CLOSE := $(OUTDIR_E1CLOSE)$(if $(filter 0,$(E1_FIELD)),$(if $(filter 1,$(E2_EARLY)),E,),)
OUTDIR_E1 := e1-d$(E1_DRIVER)
OUTDIR_E1 := $(OUTDIR_E1)$(if $(filter-out 0,$(E1_DRIVER_BOOST)),-b$(E1_DRIVER_BOOST),)
OUTDIR_E1 := $(OUTDIR_E1)$(if $(filter-out 0,$(E1_CLOSEUP)),$(OUTDIR_E1CLOSE),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(FZX_E1_DRIVE)),$(OUTDIR_E1)-,e0-)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)bank$(FZX_VDP1_DBANK)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(FZX_VDP1_DBANK_STALE)),-stale,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-g$(E0_GUARD_MARGIN)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-c$(E0_FAST_CULL)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-l$(E0_LOD_SHIFT)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-f$(E0_FAN_FIX)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-r$(E0_RBG_LEAN)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-k$(E0_CLUSTERS)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-w$(E0_WORK_HIGH)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(E0_CHUNK_CAP)),-cap$(E0_CHUNK_CAP),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-n$(E0_LEAN_CLIP)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-e$(E0_FOG_EARLY)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_HW_COUNTER)),-hw,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_VDP2_MAP)),-map,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_SENTINEL_CONTROL)),-sentinel,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_POP_LOG)),-pop,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_CAP_STABLE)),-stable,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_CLUSTER_AUDIT)),-audit,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_ISR_MAC_SAVE)),-nomac,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_MAC_PROBE)),-macprobe,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_QUEUE_ATOMIC)),-qrace,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_QUEUE_STRESS)),-qstress,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(E0_QUEUE_WIDEN)),-qw$(E0_QUEUE_WIDEN),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_PHASES)),-phases,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_FASTTEST)),-noft,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_EMIT32)),-noe32,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(E0_ROAD_HASH)),-rh,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_PRELUDE_SHARE)),-ps0,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_PRELUDE_WINDOW)),-pw0,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_PRELUDE_DIV)),-pd0,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_CDDA)),-cdda$(ENG_CDDA_MUSIC)$(if $(filter-out 0,$(ENG_CDDA_LOOPTEST)),-lt$(ENG_CDDA_LOOPTEST),),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_SND)),-snd$(ENG_SND_MUSIC)$(if $(filter-out 0,$(ENG_SND_FADETEST)),-ft$(ENG_SND_FADETEST),),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter command line environment,$(origin ENG_PIECE_CULL)),-pc$(ENG_PIECE_CULL),)$(if $(filter command line environment,$(origin ENG_PIECE_CULL_SCENES)),-pcs$(ENG_PIECE_CULL_SCENES),)$(if $(filter-out 85:70,$(ENG_PIECE_CULL_ON):$(ENG_PIECE_CULL_OFF)),-pco$(ENG_PIECE_CULL_ON)-$(ENG_PIECE_CULL_OFF),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_ATTACKS)),-atk$(if $(filter 0,$(ENG_ATK_DEFER)),0,),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(and $(filter 1,$(ENG_ATTACKS)),$(filter 0,$(ENG_ATK_LAG))),-lag0,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_RIVAL_RECHARGE)),-rch,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_SND_MENU_TEST)),-smt$(ENG_SND_MENU_TEST),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_SND)),$(if $(filter-out 0,$(ENG_SND_RACE_TEST)),-srt$(ENG_SND_RACE_TEST),),)
# ENG_VS_LIVE (lane claude/vs-build, draft): the VS Battle race, two live views in one picture (engine_vs.c, docs/VS_BUILD.md).
# Implies ENG_VS_MEASURE=1 with the cropped bands, the second view drawn and no clouds (parameter B carries view 2's floor), and the
# unbalanced prelude (ENG_BAL_CLOUDS=0). 0: nothing is built.
ENG_VS_LIVE ?= 0
ifneq ($(ENG_VS_LIVE),0)
ENG_VS_MEASURE := 1
ENG_VS_HALF := 2
ENG_VS_CLOUDS := 0
ENG_VS_DRAW := 1
ENG_BAL_CLOUDS := 0
ENG_BAL_SPLIT := 0
endif
# Master/slave balance (claude/balance); each 0 = the frame split as it was.
# ENG_BAL_CLOUDS: the cloud prepare on either SH-2 (drive images, banks, ENG_PACE=4): 1 always on the
#   slave after its track; 2 the slave takes it when its track ends before the master reaches it
#   (try-claim). Identical output on either CPU.
# ENG_BAL_EARLY (needs E2_EARLY=1): the rival field steps after the slave's kick, on the player's
#   per-tick states (the field never writes the player).
# ENG_BAL_FORCE (control, with ENG_BAL_CLOUDS=2): 1 the master always prepares, 2 the slave always.
# ENG_BAL_HASH (diagnostic): a chain hash of every frame's cloud output (fzx_bal_report[6]).
# ENG_BAL_PREWARM (drive images with the 3D player): the 3D cars' native tables and templates
#   for both banks are built at load, not in the first race frame of each bank (start pacing).
# Defaults (coordinator 2026-11-19, arm (b): critical path p99 26.05 -> 24.87 ms on the field,
# identical behaviour): CLOUDS=2 and EARLY=1 on the field images (field, roster, scenes) with the
# pipelined lock; PREWARM=1 with the 3D player. Each =0 is the control.
BAL_FIELD_ON := $(if $(and $(filter-out 0,$(E1_FIELD)),$(filter 4,$(ENG_PACE)),$(filter 1,$(E2_EARLY))),1,0)
ENG_BAL_CLOUDS ?= $(if $(filter 1,$(BAL_FIELD_ON)),2,0)
ENG_BAL_EARLY ?= $(BAL_FIELD_ON)
ENG_BAL_FORCE ?= 0
ENG_BAL_HASH ?= 0
ENG_BAL_PREWARM ?= $(if $(filter 1,$(E1_CLOSEUP)),1,0)
# ENG_BAL_SPLIT (needs ENG_BAL_CLOUDS=2; claude/speed-2): the cloud prepare in three parts (setup, the first
#   half of the fade bands, the second half). The CPU that wins the job's claim runs the setup and the first half
#   and then claims the second half; the other CPU (the slave once its track and fills are done, the master at
#   its clouds step) waits for the setup and claims it first when it has the time. A try-claim each (the master
#   wins a tie); on a frame where the other CPU arrives late the holder already took it. The output is the same on
#   either CPU (the stage is copied behind the first half). =0 is the whole-job claim as before; =2 (control) the
#   slave always runs the second half, =3 (control) the master always.
ENG_BAL_SPLIT ?= $(if $(filter 2,$(ENG_BAL_CLOUDS)),1,0)
ifneq ($(ENG_BAL_SPLIT),0)
ifneq ($(ENG_BAL_CLOUDS),2)
$(error ENG_BAL_SPLIT needs ENG_BAL_CLOUDS=2)
endif
endif
# ENG_BAL_LEAVE_B (claude/practice-wl1; needs ENG_BAL_SPLIT=1): when the master holds the cloud job it leaves the second half of the fade bands to the
#   slave unless the master waited for the track on the last picture; the value is that wait in master FRT units (170 = 0.2 ms), 0 is the master's try-claim as before (the control).
ENG_BAL_LEAVE_B ?= $(if $(filter 1,$(ENG_BAL_SPLIT)),170,0)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_BAL_LEAVE_B)),-lvb$(ENG_BAL_LEAVE_B),)
# ENG_BAL_H0 (claude/practice-wl1; needs ENG_BAL_SPLIT=1 and ENG_BAL_LEAVE_B): the first half of the fade bands is a part of its own that the slave claims too (the same commands in the same order, on either CPU).
ENG_BAL_H0 ?= $(if $(filter-out 0,$(ENG_BAL_LEAVE_B)),1,0)
# ENG_BAL_LONG (claude/practice-wl1; needs ENG_BAL_H0): the master keeps the first cloud half when the last picture's slave road job was longer than this many master FRT units (0 = never).
ENG_BAL_LONG ?= $(if $(filter-out 0,$(ENG_BAL_H0)),16500,0)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_BAL_LONG)),-lg$(ENG_BAL_LONG),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_BAL_H0)),h0,)
BAL_SWITCHES := $(ENG_BAL_CLOUDS)$(ENG_BAL_EARLY)$(ENG_BAL_FORCE)$(ENG_BAL_HASH)$(ENG_BAL_PREWARM)
EMIT_SWITCHES := $(E2_EMIT_PROF)$(E2_EMIT_HINT)$(E2_EMIT_CMD)$(E2_EMIT_SHADOW)$(E2_EMIT_POSE)$(E2_EMIT_SETUP)$(E2_EMIT_LINK)$(E2_EMIT_CULL)$(E2_EMIT_YAW)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(subst 0,,$(EMIT_SWITCHES))),-em$(EMIT_SWITCHES),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 00000,$(BAL_SWITCHES)),-bal$(BAL_SWITCHES),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_BAL_SPLIT)),s$(ENG_BAL_SPLIT),)
# ENG_PHYS_AHEAD (claude/speed-5): the next frame's physics ticks are computed in the master's idle time at the end of the
# frame (engine_drive.c); the step takes them when the tick count, the start and the pad word agree. 0: steps in the frame.
ENG_PHYS_AHEAD ?= 1
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_PHYS_AHEAD)),-ahd,)
# ENG_PICK_AHEAD (claude/speed-6): the slave picks the next frame's track in the master's idle time as well, from the camera of the
# state the physics prediction ends in; the road job then skips its pick when the step took the prediction (engine_pick_body.h).
# Drive images with ENG_PHYS_AHEAD only; 0 (or an image without the drive) builds the code as it was.
ENG_PICK_AHEAD ?= $(if $(filter 1,$(ENG_PHYS_AHEAD)),$(if $(filter 1,$(FZX_E1_DRIVE)),1,0),0)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_PICK_AHEAD)),-pka,)
# Controls (diagnostic only): 1 declares every third early pick unused (the undo path; the picture must equal the default's), 2 gives
# the early pick the camera of the state before the prediction (a stale view; the picture must differ).
ENG_PICK_AHEAD_CONTROL ?= 0
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_PICK_AHEAD_CONTROL)),-pkc$(ENG_PICK_AHEAD_CONTROL),)
# ENG_VS_MEASURE (lane claude/vs-measure, GATE-ONLY, never shipped): a second view and a second scripted machine for the VS split-screen
# cost measurement (engine_vs_measure.c, docs/VS_MEASURE.md). 1: the second view's work runs every frame into scratch buffers (cost only);
# 0 builds the code as it was (every BIN equals the base's). Needs the drive with ENG_PHYS_AHEAD and ENG_PICK_AHEAD.
#   ENG_VS_HALF=1  both views are half-height bands (top, bottom; vertical focal and viewport halved, same frustum), 0: both full height
#   ENG_VS_CLOUDS=1 the second view also prepares its cloud plane (0: the VS arm without clouds; the cost is read from the timer either way)
#   ENG_VS_DELAY=N the second machine starts N ticks after the first
ENG_VS_MEASURE ?= 0
ENG_VS_HALF ?= 1
ENG_VS_CLOUDS ?= 1
ENG_VS_DELAY ?= 150
#   ENG_VS_SECOND=0 the first view alone in its band (isolates the band's own effect); ENG_VS_HALF=2 the band is a vertical crop (focal kept, frustum halved), 1 a squash (frustum kept)
ENG_VS_SECOND ?= 1
#   ENG_VS_CAP2=N the second view's chunk cap (default E0_CHUNK_CAP)
#   a VS Battle build (ENG_VS_LIVE): 12, the band is half a screen
ENG_VS_CAP2 ?= $(if $(filter-out 0,$(ENG_VS_LIVE)),12,$(E0_CHUNK_CAP))
#   ENG_VS_LOD_OWN / ENG_VS_LOD_OTHER (ENG_VS_LIVE): the 3D LOD (source numbers 1..5) of the second view's own car / of the other human's car in either view
ENG_VS_LOD_OWN ?= 4
ENG_VS_LOD_OTHER ?= 5
#   ENG_VS_LOD_OWN1: the same for the first human's own car in the first view (the 1P draw is the default 1)
#   (a VS Battle build only: other builds keep the 1P draw)
ENG_VS_LOD_OWN1 ?= 4
#   ENG_VS_BAND=1 the first view takes the bottom band (stills: the two bands come from two runs)
ENG_VS_BAND ?= 0
#   ENG_VS_DRAW=1 the second view's skyline and road commands are appended to the list (VDP1 draw time of two views; its VDP2 floor, clouds and cars are not drawn)
ENG_VS_DRAW ?= 0
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_VS_MEASURE)),-vsm$(ENG_VS_MEASURE)h$(ENG_VS_HALF)c$(ENG_VS_CLOUDS)d$(ENG_VS_DELAY)s$(ENG_VS_SECOND)$(if $(filter 1,$(ENG_VS_BAND)),b,)$(if $(filter 1,$(ENG_VS_DRAW)),D,),)$(if $(filter-out 0,$(ENG_VS_LIVE)),-vsL$(if $(filter 1,$(ENG_VS_DBG)),dbg,),)
# ENG_COUNTDOWN (claude/countdown): the original 3, 2, 1, GO sign on the drive images (engine_countdown.c, docs/COUNTDOWN.md). Its
# charts (COUNTDN.PAK, COUNTDTX.PAK from generated/countdown_engine) go to VDP1 VRAM below the 3D player's region, its work and
# metadata to low work RAM ahead of the frame rows; the pose comes from the body and the camera, the panels from body.intro.
# 0 builds the code as it was.
ENG_COUNTDOWN ?= $(if $(filter 1,$(FZX_E1_DRIVE)),$(if $(filter 1,$(E1_CLOSEUP)),1,0),0)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_COUNTDOWN)),-cdn,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(E0_FLOOR_NEAR0)),-fn0,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out mute-city-1,$(ENG_COURSE)),-$(ENG_COURSE),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(E1_DRIVER_KH),-kh$(E1_DRIVER_KH),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(E1_DRIVER_KL),-kl$(E1_DRIVER_KL),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(E1_RACE_TICKS),-rt$(E1_RACE_TICKS),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(E1_DRIVER_TARGET),-tg$(E1_DRIVER_TARGET),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_COURSE_SELECT)),-sel,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_TUBES)),-tubes,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 128,$(ENG_LOCATE_FAR)),-lf$(ENG_LOCATE_FAR),)$(if $(filter-out 8,$(ENG_LOCATE_FAR_RUN)),-lr$(ENG_LOCATE_FAR_RUN),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 8,$(ENG_LOCATE_DAMP)),-ld$(ENG_LOCATE_DAMP),)$(if $(filter-out 3,$(ENG_LOCATE_FLIP)),-lx$(ENG_LOCATE_FLIP),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 0,$(ENG_RIVAL_SURFACE)),-rs0,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_RIVAL_BEHAVE)),-beh,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_RIVAL_CLASS)),-cls,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_MODES)),-modes,)$(if $(filter 1,$(ENG_GHOST)),-ghost,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_CADENCE_STALL_CONTROL)),-cadstall,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_SCN_STALL_CONTROL)),-stallctl,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_GATE_DRV_POKE)),-gdp,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(and $(filter 1,$(ENG_GATE_COURSE)),$(filter 1,$(ENG_ATTACKS)),$(filter 1,$(ENG_SCENES))),-gatecourse,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(ENG_SMPC_OVERLAP_CONTROL)),-smpcctl$(ENG_SMPC_OVERLAP_CONTROL),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(ENG_LOW_HOT_CONTROL)),-hotctl,)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter-out 0,$(FZX_CD_TRACE)),-cdtrace$(FZX_CD_TRACE),)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(filter 1,$(FZX_CD_STALE_CONTROL)),-stalectl,)
ifeq ($(ENG_SCENES)$(ENG_P3_UI),10)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-p3off
endif
ifeq ($(ENG_SCENES),1)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-$(ENG_TITLE_ART)
endif
# Cold code and data in low work RAM (scenes image; the switch is described at the linker flags below).
ENG_LOW_COLD ?= $(ENG_SCENES)
ifeq ($(ENG_SCENES):$(ENG_LOW_COLD),1:0)
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)-low0
endif
# Course gadget decals (claude/gadgets, ENG_GADGETS below): the scenes images that carry them get their own directory.
ENG_GADGETS ?= 1
SH_OUTPUT_DIR := $(SH_OUTPUT_DIR)$(if $(and $(filter 1,$(ENG_GADGETS)),$(filter 1,$(ENG_SCENES))),-gad,)
SH_BUILD_DIR := $(SH_OUTPUT_DIR)/yaul
IMAGE_DIRECTORY := $(SH_OUTPUT_DIR)/cd
IMAGE_1ST_READ_BIN := A.BIN

include $(YAUL_INSTALL_ROOT)/share/build.pre.mk
SH_CFLAGS += -DFZX_ROAD_STREAM_PIECE_CULL=$(ENG_PIECE_CULL) -DENG_PIECE_CULL=$(ENG_PIECE_CULL) -DENG_PIECE_CULL_ON=$(ENG_PIECE_CULL_ON) -DENG_PIECE_CULL_OFF=$(ENG_PIECE_CULL_OFF)

ifneq ($(FZX_CD_TRACE),0)
SH_CFLAGS += -DFZX_CD_TRACE=$(FZX_CD_TRACE)
endif
ifneq ($(FZX_CD_STALE_CONTROL),0)
SH_CFLAGS += -DFZX_CD_STALE_CONTROL=$(FZX_CD_STALE_CONTROL)
endif

ifeq ($(ENG_P3_UI),0)
SH_CFLAGS += -DFZX_P3_BASELINE=1
endif


SH2ZAM_ROOT ?=
ifeq ($(wildcard $(SH2ZAM_ROOT)/saturn/include/sh2zam/segmesh_experimental.h),)
$(error Set SH2ZAM_ROOT to a checkout of the engine pin (saturn/engine/sh2zam.pin))
endif
ifeq ($(ENG_RIVAL_BEHAVE),1)
ifeq ($(shell grep -l sh2z_field_behave $(SH2ZAM_ROOT)/saturn/include/sh2zam/line_field_experimental.h 2>/dev/null),)
$(error ENG_RIVAL_BEHAVE=1 needs an SH2ZAM pin with line-field-5 (claude/line-field-5))
endif
endif

G := ../../generated
GCREL := $(if $(filter mute-city-1,$(ENG_COURSE)),,courses/$(ENG_COURSE)/)
GC := $(G)$(if $(GCREL),/$(GCREL:%/=%),)
E0_RECEIPTS := engine_path/engine_path.receipt road_pack/road_pack.receipt road_bake/road_bake.receipt \
               skyline/skyline.receipt sky/sky.receipt planes_cloud/planes.receipt floor_rbg/floor_rbg.receipt \
               $(if $(filter 1,$(E0_CLUSTERS)),road_cluster/road_cluster.receipt,)
E0_RECEIPT_CHECK := $(foreach R,$(E0_RECEIPTS),$(shell sh ../../tools/check_receipt.sh $(GC)/$(R) >/dev/null 2>&1 || echo $(R)))
ifeq ($(FZX_E1_DRIVE),1)
# The scenes image takes the 3D player from generated/mach3d (tools/mach3d_packs.py) and its own
# offline bakes (road_prep, engine_path_ranges).
ifeq ($(ENG_P3_UI),1)
E1_CLOSEUP_RECEIPTS := $(if $(filter 1,$(ENG_SCENES)),mach3d/mach3d.receipt machine_tuning/machine_tuning.receipt $(GCREL)road_prep/road_prep.receipt $(GCREL)engine_path_ranges/engine_path_ranges.receipt,$(E1_REBAKE)/machine_rebake.receipt $(E1_VEHICLE)/closeup.receipt)
ifeq ($(ENG_SCENES),1)
ifneq ($(FZX_GUEST_MASK),0)
E1_CLOSEUP_RECEIPTS += guest_mach3d/guest_machines.receipt
GUEST_PLAYER_PACKS := $(G)/guest_mach3d/MACH3D33.PAK $(G)/guest_mach3d/MACH3D34.PAK
endif
endif
else
E1_CLOSEUP_RECEIPTS := $(if $(filter 1,$(ENG_SCENES)),mach3d_scn/mach3d.receipt $(GCREL)road_prep/road_prep.receipt $(GCREL)engine_path_ranges/engine_path_ranges.receipt,$(E1_REBAKE)/machine_rebake.receipt $(E1_VEHICLE)/closeup.receipt)
endif
E1_RECEIPT_CHECK := $(foreach R,$(GCREL)physics/physics.receipt $(E1_SPRITES)/racer_sprites.receipt $(if $(filter 1,$(E1_CLOSEUP)),$(E1_CLOSEUP_RECEIPTS),),$(shell sh ../../tools/check_receipt.sh $(G)/$(R) >/dev/null 2>&1 || echo $(R)))
ifneq ($(strip $(E1_RECEIPT_CHECK)),)
$(error Missing or stale E1 assets; run their generators: $(E1_RECEIPT_CHECK))
endif
ifeq ($(wildcard $(SH2ZAM_ROOT)/saturn/include/sh2zam/vehicle_dynamics_experimental.h),)
$(error FZX_E1_DRIVE=1 needs an SH2ZAM pin with vehicle-dynamics-1 (claude/e1-train))
endif
endif
ifneq ($(strip $(E0_RECEIPT_CHECK)),)
$(error Missing or stale assets; run their generators: $(E0_RECEIPT_CHECK))
endif

SH2ZAM_UNITS := sh2zam.c sh2zam_angles.c sh2zam_batch_sh2.c sh2zam_box2.c sh2zam_cell16.c sh2zam_divu.c \
    sh2zam_geometry.c sh2zam_m68k.c sh2zam_prepared.c sh2zam_reuse.c sh2zam_rotation_batch.c sh2zam_shade.c \
    sh2zam_spatial.c sh2zam_transform.c sh2zam_trig.c sh2zam_view.c sh2zam_view_center.c \
    sh2zam_view_guard_src.c sh2zam_view_guard_src_center.c sh2zam_view_round.c \
    sh2zam_view_merge_tier.c sh2zam_shade_fused.c sh2zam_view_rails.c sh2zam_segmesh.c sh2zam_segmesh_cull.c sh2zam_vdp1_banks.c \
    $(if $(filter 1,$(FZX_E1_DRIVE)),sh2zam_vehicle_dynamics.c sh2zam_unit30.c sh2zam_rotation_sprite.c sh2zam_sprite_cache.c sh2zam_vlc2.c,)     $(if $(filter 1,$(FZX_E1_DRIVE)),$(if $(filter 1,$(ENG_TUBES)),sh2zam_vehicle_dynamics2.c,),) \
    $(if $(filter-out 0,$(E1_FIELD)),$(if $(filter 1,$(E2_EMIT_CMD) $(E2_EMIT_POSE) $(E2_EMIT_YAW)),sh2zam_rotation_sprite3.c,),) \
    $(if $(filter 1,$(E1_CLOSEUP)),sh2zam_vehicle.c sh2zam_view_indexed.c sh2zam_pose.c,) \
    $(if $(filter-out 0,$(E1_FIELD)),sh2zam_line_follower.c sh2zam_line_field.c $(if $(filter 1,$(E2_PACK)),$(if $(filter 1,$(ENG_RIVAL_SURFACE)),sh2zam_trig12.c,),),) \
    $(if $(filter 1,$(ENG_ATTACKS)),sh2zam_body_contact.c sh2zam_vehicle_contact.c $(if $(filter 1,$(ENG_TUBES)),sh2zam_vehicle_contact2.c,),) \
    $(if $(filter 1,$(ENG_SCENES)),sh2zam_scene.c,)     $(if $(filter 2,$(ENG_BAL_CLOUDS)),sh2zam_dual_claim.c,) \
    $(if $(filter 1,$(ENG_FX)),sh2zam_effect_pool.c $(if $(filter 2,$(ENG_BAL_CLOUDS)),,sh2zam_dual_claim.c),)

SH_SRCS := engine_main.c engine_scene.c engine_path.c \
    ../sky_native.c ../skyline_native.c ../planes_native.c ../floor_rbg_native.c ../clouds_vdp2_native.c \
    ../road_native.c ../road_cd.c ../road_stream_native.c ../road_stream_commands.c ../slave_road.c ../texture_cd.c \
    ../../src/fzx_view.c ../../src/fzx_view16.c ../../src/fzx_view16_center.c ../../src/fzx_sky.c ../../src/fzx_skyline.c ../../src/fzx_planes.c \
    ../../src/fzx_floor_rbg.c ../../src/fzx_clouds_rbg.c ../../src/fzx_rbg_fast.c \
    ../../src/fzx_road_pack.c ../../src/fzx_road_stream.c ../../src/fzx_road_stream_draw.c \
    $(GC)/course_record.c \
    $(if $(filter 1,$(FZX_E1_DRIVE)),engine_drive.c ../physics_native.c,) \
    $(if $(filter 1,$(E1_CLOSEUP)),engine_closeup.c ../../src/fzx_vehicle.c ../../src/fzx_vehicle_draw.c,) \
    $(if $(filter-out 0,$(E1_FIELD)),engine_field.c,) $(if $(filter 1,$(ENG_ATTACKS)),engine_attacks.c,) $(if $(filter 1,$(ENG_FX)),engine_fx.c,) \
    $(if $(filter 1,$(ENG_SCENES)),engine_scenes.c engine_records.c engine_load_fast.c engine_cup.c $(if $(filter 1,$(ENG_MODES)),engine_modes.c engine_mode_entry.c,) $(if $(filter 1,$(ENG_GHOST)),engine_ghost.c engine_ghost_race.c,),) $(if $(filter 1,$(ENG_ROSTER)),engine_roster.c cell4z_fast.c,) \
    $(addprefix $(SH2ZAM_ROOT)/saturn/src/,$(sort $(SH2ZAM_UNITS)))
ifeq ($(ENG_COUNTDOWN),1)
ifneq ($(FZX_E1_DRIVE):$(E1_CLOSEUP),1:1)
$(error ENG_COUNTDOWN=1 needs FZX_E1_DRIVE=1 and E1_CLOSEUP=1)
endif
COUNTDOWN_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/countdown_engine/countdown_pack.receipt >/dev/null 2>&1 || echo stale)
ifneq ($(strip $(COUNTDOWN_RECEIPT_CHECK)),)
$(error Missing or stale engine countdown pack: tools/countdown_assets.py, tools/countdown_pack.py then tools/countdown_engine_pack.py (local, from the ROM))
endif
SH_SRCS += engine_countdown.c ../countdown_draw_native.c ../../src/fzx_countdown.c ../../src/fzx_countdown_pack.c ../../src/fzx_countdown_draw.c
SH_CFLAGS += -DENG_COUNTDOWN=1 -I$(G)/countdown_engine
else
SH_CFLAGS += -DENG_COUNTDOWN=0
endif
ifneq ($(ENG_DSP_BANDS),0)
SH_SRCS += ../../src/fzx_band_corners.c
ifeq ($(ENG_DSP_BANDS),2)
ifeq ($(wildcard $(SH2ZAM_ROOT)/saturn/include/sh2zam/dsp_experimental.h),)
$(error ENG_DSP_BANDS=2 needs an SH2ZAM pin with dsp-1 (claude/dsp-engine-train-2))
endif
SH_SRCS += $(SH2ZAM_ROOT)/saturn/src/sh2zam_dsp.c
endif
SH_CFLAGS += -DENG_DSP_BANDS=$(ENG_DSP_BANDS) -DENG_DSP_BANDS_CHECK=$(ENG_DSP_BANDS_CHECK) -DENG_DSP_BANDS_CORRUPT=$(ENG_DSP_BANDS_CORRUPT)
endif

# ENG_ATK_PROF (diagnostic, drive images; changes timing slightly): attack and contact sub-steps per
# frame row in fzx_atk_prof (engine_atk_prof.h). Default 0.
ENG_ATK_PROF ?= 0
ifeq ($(ENG_ATK_PROF),1)
SH_CFLAGS += -DENG_ATK_PROF=1
endif
# ENG_ATK_DEFER (with ENG_ATTACKS=1; lane claude/attacks-5): a tick's contact that provably cannot reach
# the player waits, with the field tick before it, until after the slave's kick (same results). 1 default;
# 0 is the control (contact before every step, as attacks-4).
ifeq ($(ENG_ATTACKS),1)
SH_CFLAGS += -DENG_ATK_DEFER=$(ENG_ATK_DEFER)
SH_CFLAGS += -DENG_ATK_LAG=$(ENG_ATK_LAG)
endif
SH_CFLAGS += -DENG_BAL_CLOUDS=$(ENG_BAL_CLOUDS) -DENG_BAL_EARLY=$(ENG_BAL_EARLY) -DENG_BAL_FORCE=$(ENG_BAL_FORCE) -DENG_BAL_HASH=$(ENG_BAL_HASH) -DENG_BAL_PREWARM=$(ENG_BAL_PREWARM) -DENG_BAL_SPLIT=$(ENG_BAL_SPLIT) -DENG_BAL_LEAVE_B=$(ENG_BAL_LEAVE_B) -DENG_BAL_H0=$(ENG_BAL_H0) -DENG_BAL_LONG=$(ENG_BAL_LONG) -DENG_PHYS_AHEAD=$(ENG_PHYS_AHEAD) -DENG_PICK_AHEAD=$(ENG_PICK_AHEAD) -DENG_PICK_AHEAD_CONTROL=$(ENG_PICK_AHEAD_CONTROL)
SH_CFLAGS += -DENG_CADENCE_STALL_CONTROL=$(ENG_CADENCE_STALL_CONTROL)
ifneq ($(ENG_VS_MEASURE),0)
SH_SRCS += engine_vs_measure.c$(if $(filter-out 0,$(ENG_VS_LIVE)), engine_vs.c,)
SH_CFLAGS += -DENG_VS_MEASURE=$(ENG_VS_MEASURE) -DENG_VS_HALF=$(ENG_VS_HALF) -DENG_VS_CLOUDS=$(ENG_VS_CLOUDS) -DENG_VS_DELAY=$(ENG_VS_DELAY) -DENG_VS_SECOND=$(ENG_VS_SECOND) -DENG_VS_BAND=$(ENG_VS_BAND) -DENG_VS_DRAW=$(ENG_VS_DRAW) -DENG_VS_LIVE=$(ENG_VS_LIVE) -DENG_VS_CAP2=$(ENG_VS_CAP2) -DENG_VS_LOD_OWN=$(ENG_VS_LOD_OWN) -DENG_VS_LOD_OTHER=$(ENG_VS_LOD_OTHER) -DENG_VS_LOD_OWN1=$(ENG_VS_LOD_OWN1)$(if $(filter 1,$(ENG_VS_DBG)), -DENG_VS_DBG,)
endif
SH_CFLAGS += -DENG_PACE=$(ENG_PACE) $(if $(filter 3,$(ENG_PACE)),-DENG_VDP1_INTERVAL=$(ENG_VDP1_INTERVAL),) $(if $(filter 4,$(ENG_PACE)),-DENG_PACE_LEAD=$(ENG_PACE_LEAD) -DENG_PACE_EARLY_CONTROL=$(ENG_PACE_EARLY_CONTROL) -DENG_PACE_HUD_LEAD=$(ENG_PACE_HUD_LEAD),) -DFZX_ENGINE=1 -DFZX_FRAME_PROFILE=1 -DFZX_VDP1_DBANK=$(FZX_VDP1_DBANK) \
    -DFZX_VDP1_DBANK_STALE=$(FZX_VDP1_DBANK_STALE) -DFZX_ROAD_STREAM_CLUT_ALIGN=$(ENG_CLUT_ALIGN) -DENG_CLUT_ALIGN=$(ENG_CLUT_ALIGN) -DENG_CLUT_RACE_CONTROL=$(ENG_CLUT_RACE_CONTROL) -DFZX_ROAD_STREAM_GUARD_MARGIN=$(E0_GUARD_MARGIN) -DFZX_ROAD_STREAM_LINE_START=$(E0_LINE_START) -DFZX_RBG_NEAR0=$(E0_FLOOR_NEAR0) \
    -DFZX_ROAD_STREAM_PHASES=$(E0_PHASES) -DFZX_ROAD_STREAM_FASTTEST=$(E0_FASTTEST) -DFZX_ROAD_STREAM_EMIT32=$(E0_EMIT32) -DE0_ROAD_HASH=$(E0_ROAD_HASH) -DFZX_SCENE_PHASES=$(E0_PHASES) -DFZX_ROAD_STREAM_FAST_CULL=$(E0_FAST_CULL) -DFZX_ROAD_STREAM_LOD_SHIFT=$(E0_LOD_SHIFT) -DFZX_ROAD_STREAM_FAN_FIX=$(E0_FAN_FIX) -DFZX_RBG_LEAN=$(E0_RBG_LEAN) -DFZX_RBG_SHARE=$(E0_PRELUDE_SHARE) -DFZX_RBG_WINDOW=$(E0_PRELUDE_WINDOW) -DFZX_RBG_DIV=$(E0_PRELUDE_DIV) \
    -DFZX_ROAD_STREAM_CLUSTERS=$(E0_CLUSTERS) -DFZX_ROAD_STREAM_CLUSTER_AUDIT=$(E0_CLUSTER_AUDIT) -I$(GC)/road_cluster -DFZX_ROAD_STREAM_WORK_HIGH=$(E0_WORK_HIGH) -DE0_CHUNK_CAP=$(E0_CHUNK_CAP) -DFZX_ROAD_STREAM_LEAN_CLIP=$(E0_LEAN_CLIP) -DFZX_ROAD_STREAM_FOG_EARLY=$(E0_FOG_EARLY) -DE0_HW_COUNTER=$(E0_HW_COUNTER) -DE0_VDP2_MAP=$(E0_VDP2_MAP) -DE0_SENTINEL_CONTROL=$(E0_SENTINEL_CONTROL) -DE0_POP_LOG=$(E0_POP_LOG) -DE0_CAP_STABLE=$(E0_CAP_STABLE) \
    -DFZX_SOURCE_SKY=1 -I$(GC)/sky -DFZX_SKY_SIMPLIFY=1 -DFZX_SOURCE_SKYLINE=1 -I$(GC)/skyline -DFZX_SKYLINE_CD=1 \
    -DFZX_SOURCE_PLANES=1 -I$(GC)/planes_cloud -DFZX_PLANE_CLOUD_ONLY=1 -DFZX_PLANES_DEGENERATE_UV=1 \
    -DFZX_SOURCE_FLOOR_RBG=1 -I$(GC)/floor_rbg -DFZX_CLOUDS_VDP2=1 \
    -DFZX_SOURCE_ROAD=1 -I$(GC)/road_pack -DFZX_SOURCE_ROAD_TILES=1 -DFZX_SOURCE_ROAD_STREAM=1 -I$(GC)/road_bake \
    -DFZX_ROAD_STREAM_NATIVE_LAYOUT=1 -DFZX_RS_PACK_PATH=0 -DFZX_ROAD_STREAM_EMIT=1 -DFZX_RS_PACKET_PATH=0 \
    -DFZX_ROAD_STREAM_BUDGET=1 -DFZX_RBG_FAST=1 -DFZX_SLAVE_ROAD=1 -DFZX_ROAD_LOD=1 \
    -I$(GC)/engine_path -DFZX_SH2_DIVU=1 -O2 -std=c11 -Wall -Wextra \
    -I. -I.. -I../../include -I../../ref -I$(SH2ZAM_ROOT)/saturn/include -DSH2Z_REQUIRE_SH2=1 \
    -ffunction-sections -fdata-sections \
    -DE0_ISR_MAC_SAVE=$(E0_ISR_MAC_SAVE) -DE0_MAC_PROBE=$(E0_MAC_PROBE) -DFZX_DBANK_QUEUE_ATOMIC=$(E0_QUEUE_ATOMIC) -DE0_QUEUE_STRESS=$(E0_QUEUE_STRESS) -DFZX_DBANK_QUEUE_WIDEN=$(E0_QUEUE_WIDEN) -DFZX_E1_DRIVE=$(FZX_E1_DRIVE) -DE1_DRIVER=$(E1_DRIVER) -DENG_GATE_DRV_POKE=$(ENG_GATE_DRV_POKE) -DE1_DRIVER_BOOST=$(E1_DRIVER_BOOST) $(if $(E1_DRIVER_KH),-DE1_DRIVER_KH=$(E1_DRIVER_KH)f,) $(if $(E1_DRIVER_KL),-DE1_DRIVER_KL=$(E1_DRIVER_KL)f,) $(if $(E1_RACE_TICKS),-DE1_RACE_TICKS=$(E1_RACE_TICKS)u,) $(if $(E1_DRIVER_TARGET),-DE1_DRIVER_TARGET=$(E1_DRIVER_TARGET)f,) \
    $(if $(filter 1,$(FZX_E1_DRIVE)),-I$(GC)/physics -I$(G)/$(E1_SPRITES),)
ifeq ($(ENG_CDDA),1)
ifeq ($(wildcard $(G)/cdda/cdda_tracks.h),)
$(error ENG_CDDA=1 needs $(G)/cdda/cdda_tracks.h: run tools/disc_cdda.py --header)
endif
SH_SRCS += engine_cdda.c
SH_CFLAGS += -DENG_CDDA=1 -DENG_CDDA_MUSIC=$(ENG_CDDA_MUSIC) -DENG_CDDA_LOOPTEST=$(ENG_CDDA_LOOPTEST) -I$(G)/cdda
endif
ifeq ($(ENG_SND),1)
ifeq ($(ENG_CDDA),1)
$(error ENG_SND plays the music itself: build it without ENG_CDDA)
endif
ifneq ($(FZX_E1_DRIVE),1)
$(error ENG_SND needs FZX_E1_DRIVE=1)
endif
SND_RECEIPT_CHECK := $(foreach R,snd/snd.receipt cdda/cdda.receipt,$(shell sh ../../tools/check_receipt.sh $(G)/$(R) >/dev/null 2>&1 || echo $(R)))
ifneq ($(strip $(SND_RECEIPT_CHECK)),)
$(error Missing or stale sound assets ($(SND_RECEIPT_CHECK)): run tools/sfx_pack.py --output generated/snd and tools/disc_cdda.py --music <bgm_cdda.py output> --ids all --header-only --header generated/cdda/cdda_tracks.h (local, from the ROM); or build with ENG_SND=0)
endif
ifeq ($(wildcard $(SH2ZAM_ROOT)/saturn/include/sh2zam/snd_experimental.h),)
$(error ENG_SND=1 needs the SH2ZAM pin (saturn/engine/sh2zam.pin, with snd-1))
endif
SH_SRCS += engine_snd.c $(SH2ZAM_ROOT)/saturn/src/sh2zam_snd.c
SH_CFLAGS += -DENG_SND=1 -DENG_SND_MUSIC=$(ENG_SND_MUSIC) -DENG_SND_FADETEST=$(ENG_SND_FADETEST) -DENG_SND_RACE_TEST=$(ENG_SND_RACE_TEST) -I$(G)/snd -I$(G)/cdda
ifeq ($(ENG_SND_MENU),1)
ifneq ($(ENG_SCENES),1)
$(error ENG_SND_MENU needs ENG_SCENES=1)
endif
MENU_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/snd_menu/snd_menu.receipt >/dev/null 2>&1 || echo snd_menu/snd_menu.receipt)
ifneq ($(strip $(MENU_RECEIPT_CHECK)),)
$(error Missing or stale menu sound assets ($(MENU_RECEIPT_CHECK)): run tools/sfx_menu_pack.py --output generated/snd_menu (local, from the ROM); or build with ENG_SND_MENU=0)
endif
SH_CFLAGS += -DENG_SND_MENU=1 -DENG_SND_MENU_TEST=$(ENG_SND_MENU_TEST) -I$(G)/snd_menu
endif
endif
# As ../Makefile: these SH2ZAM units carry same-named assembler macros.
SH_CFLAGS += $$(if $$(filter %/sh2zam_view.c %/sh2zam_view_center.c,$$<),-fno-lto,)
ifneq ($(E1_CLOSEUP),0)
SH_CFLAGS += -DE1_CLOSEUP=$(E1_CLOSEUP) -DE1_CLOSEUP_EARLY=$(E1_CLOSEUP_EARLY)
ifeq ($(E1_FIELD),0)
SH_CFLAGS += -DE2_EARLY=$(E2_EARLY)
endif
ifneq ($(E1_FIELD),0)
# FZX_CLOSEUP_CARS: 3D slots (engine_field.h FZX_FIELD_K_MAX).
SH_CFLAGS += -DE1_FIELD=$(E1_FIELD) -DFZX_CLOSEUP_CARS=6
SH_CFLAGS += -DENG_RIVAL_SURFACE=$(ENG_RIVAL_SURFACE) -DENG_RIVAL_BEHAVE=$(ENG_RIVAL_BEHAVE) -DENG_RIVAL_RECHARGE=$(ENG_RIVAL_RECHARGE) -DENG_RIVAL_CLASS=$(ENG_RIVAL_CLASS) -DE2_PACK=$(E2_PACK) -DE2_FASTPOSE=$(E2_FASTPOSE) -DE2_CULL=$(E2_CULL) -DE2_LOD=$(E2_LOD) -DE2_LOD_NEAR=$(E2_LOD_NEAR) -DE2_EARLY=$(E2_EARLY) -DE2_PROF=$(E2_PROF) -DE2_FASTSPRITE=$(E2_FASTSPRITE) -DE2_ROSTER=$(E2_ROSTER)
SH_CFLAGS += -DE2_EMIT_PROF=$(E2_EMIT_PROF) -DE2_EMIT_HINT=$(E2_EMIT_HINT) -DE2_EMIT_CMD=$(E2_EMIT_CMD) -DE2_EMIT_SHADOW=$(E2_EMIT_SHADOW) -DE2_EMIT_POSE=$(E2_EMIT_POSE) -DE2_EMIT_SETUP=$(E2_EMIT_SETUP) -DE2_EMIT_LINK=$(E2_EMIT_LINK) -DE2_EMIT_CULL=$(E2_EMIT_CULL) -DE2_EMIT_YAW=$(E2_EMIT_YAW)
ifeq ($(E2_EMIT_YAW):$(E2_EMIT_POSE),1:0)
$(error E2_EMIT_YAW needs E2_EMIT_POSE=1)
endif
ifeq ($(E2_EMIT_CULL):$(E2_CULL),1:0)
$(error E2_EMIT_CULL needs E2_CULL=1)
endif
ifeq ($(E2_EMIT_LINK):$(E2_EARLY),1:0)
$(error E2_EMIT_LINK needs E2_EARLY=1)
endif
ifeq ($(E2_EMIT_POSE):$(E2_CULL),1:0)
$(error E2_EMIT_POSE needs E2_CULL=1)
endif
ifeq ($(E2_PACK),1)
SH_CFLAGS += -I$(GC)/rivals
ifeq ($(ENG_ATTACKS),1)
ifeq ($(wildcard $(SH2ZAM_ROOT)/saturn/include/sh2zam/body_contact_experimental.h),)
$(error ENG_ATTACKS=1 needs an SH2ZAM checkout with body-contact-1 (claude/body-contact))
endif
ifeq ($(shell grep -l 'body-contact-2' $(SH2ZAM_ROOT)/saturn/include/sh2zam/body_contact_experimental.h 2>/dev/null),)
$(error ENG_ATTACKS=1 needs an SH2ZAM checkout with body-contact-2 (the sorted sweep and the pair list))
endif
ATK_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/attacks/attacks.receipt >/dev/null 2>&1 || echo attacks)
ifneq ($(strip $(ATK_RECEIPT_CHECK)),)
$(error Missing or stale attack tables; run tools/attacks_tables.py DECOMP generated/attacks)
endif
SH_CFLAGS += -DENG_ATTACKS=1 -I$(G)/attacks
ifeq ($(ENG_GATE_COURSE),1)
SH_CFLAGS += -DENG_GATE_COURSE=1   # gate and test builds only: the GP course probe word (engine_scenes.c)
endif
endif
ifeq ($(ENG_FX),1)
ifeq ($(wildcard $(SH2ZAM_ROOT)/saturn/include/sh2zam/effect_pool_experimental.h),)
$(error ENG_FX=1 needs an SH2ZAM checkout with effect-pool-1)
endif
FX_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/fx/fx.receipt >/dev/null 2>&1 || echo fx)
ifneq ($(strip $(FX_RECEIPT_CHECK)),)
$(error Missing or stale effect art; run tools/fx_assets.py (FZX_TEST_ROM set))
endif
SH_CFLAGS += -DENG_FX=1 -I$(G)/fx
ifneq ($(filter-out 0,$(ENG_FX_PROF)),)
SH_CFLAGS += -DENG_FX_PROF=$(ENG_FX_PROF)
endif
# Diagnostics for the colour check's controls (default off, never a product arm; see engine_fx.c).
ifneq ($(ENG_FX_ENV),-1)
SH_CFLAGS += -DENG_FX_ENV=$(ENG_FX_ENV)
endif
ifneq ($(ENG_FX_SPARK_TEST),0)
SH_CFLAGS += -DENG_FX_SPARK_TEST=$(ENG_FX_SPARK_TEST)
endif
ifneq ($(ENG_FX_CDN_OVERLAP),0)
SH_CFLAGS += -DENG_FX_CDN_OVERLAP=$(ENG_FX_CDN_OVERLAP)
endif
endif
endif
ifeq ($(E2_ROSTER),1)
ifneq ($(E2_PACK):$(E2_CULL):$(E2_FASTSPRITE):$(E2_EARLY),1:1:1:1)
$(error E2_ROSTER needs E2_PACK=1 E2_CULL=1 E2_FASTSPRITE=1 E2_EARLY=1)
endif
ifeq ($(wildcard $(G)/roster/roster_identity.h),)
$(error E2_ROSTER needs generated/roster/roster_identity.h (tools/roster_identity.py ROSTER.PAK SHA256 OUT))
endif
SH_CFLAGS += -I$(G)/roster
endif
endif
endif
ifeq ($(E1_CLOSEUP),1)
# Arm A: the legacy native vehicle path (FZX_VEHICLE_NATIVE + FZX_VEHICLE_POSE1) for
# the vehicle files only. RefMachine and RefCamera are only the draw's input layouts;
# no original code is linked (engine_closeup.c fills them from the native physics).
# As ../Makefile: view_indexed shares assembler names with view_rails, and pose-1's
# assembly reads a file-static table, so both stay out of LTO.
ifeq ($(ENG_SCENES),1)
ifeq ($(ENG_P3_UI),1)
C8_ART_CHECK := $(foreach R,$(ENG_TITLE_ART)/title.receipt c8_cards/cards.receipt menu_pages/menu_pages.receipt cup_ui/cup_ui.receipt machine_grid/machine_grid.receipt machine_settings/machine_settings.receipt select_art/select_art.receipt,$(shell sh ../../tools/check_receipt.sh $(G)/$(R) >/dev/null 2>&1 || echo $(R)))
ifneq ($(strip $(C8_ART_CHECK)),)
$(error Missing or stale C8 title/course art: $(C8_ART_CHECK))
endif
SH_CFLAGS += -I$(G)/$(ENG_TITLE_ART) -I$(G)/c8_cards -I$(G)/menu_pages -I$(G)/cup_ui -I$(G)/machine_grid -I$(G)/machine_settings -I$(G)/guest_mach3d
SH_SRCS += machine_tuning.c
SH_CFLAGS += -DFZX_MENU_UNLOCK_ALL=$(FZX_MENU_UNLOCK_ALL) -DENG_SCENES=1 -DFZX_CUP_DIAG_CATALOG=$(FZX_CUP_DIAG_CATALOG) -DFZX_GUEST_MASK=$(FZX_GUEST_MASK)ull -I$(G)/mach3d -I$(G)/machine_tuning -I$(G)/select_art -DFZX_CD_STREAM=1 -DFZX_LOAD_VERIFIED=1 -DENG_ROSTER=$(ENG_ROSTER) -DENG_GUEST_RIVAL=$(ENG_GUEST_RIVAL) -DENG_GUEST_R=$(ENG_GUEST_R) -DENG_GUEST_M=$(ENG_GUEST_M) -DENG_ROSTER_CHECK=$(ENG_ROSTER_CHECK) -DENG_ROSTER_LOOKUP_CHECK=$(ENG_ROSTER_LOOKUP_CHECK) -DENG_SCN_STALL_CONTROL=$(ENG_SCN_STALL_CONTROL) -DENG_MODES=$(ENG_MODES) -DENG_GHOST=$(ENG_GHOST) -I$(G)/roster -DFZX_ROAD_PREP_BAKED=1 -I$(GC)/road_prep -I$(GC)/engine_path_ranges
else
SH_CFLAGS += -DENG_SCENES=1 -DFZX_CUP_DIAG_CATALOG=$(FZX_CUP_DIAG_CATALOG) -DFZX_GUEST_MASK=$(FZX_GUEST_MASK)ull -I$(G)/mach3d_scn -DFZX_CD_STREAM=1 -DFZX_LOAD_VERIFIED=1 -DENG_ROSTER=$(ENG_ROSTER) -DENG_GUEST_RIVAL=$(ENG_GUEST_RIVAL) -DENG_GUEST_R=$(ENG_GUEST_R) -DENG_GUEST_M=$(ENG_GUEST_M) -DENG_ROSTER_CHECK=$(ENG_ROSTER_CHECK) -DENG_ROSTER_LOOKUP_CHECK=$(ENG_ROSTER_LOOKUP_CHECK) -DENG_SCN_STALL_CONTROL=$(ENG_SCN_STALL_CONTROL) -DENG_MODES=$(ENG_MODES) -DENG_GHOST=$(ENG_GHOST) -I$(G)/roster -DFZX_ROAD_PREP_BAKED=1 -I$(GC)/road_prep -I$(GC)/engine_path_ranges
endif
else
SH_CFLAGS += -I$(G)/$(E1_REBAKE) -I$(G)/$(E1_VEHICLE)
endif
SH_CFLAGS += -DENG_CELL4Z_FAST=$(ENG_CELL4Z_FAST)
# 16 root files plus MACHAB.PAK: the CD loader reads up to 32 root entries (default 16).
ifeq ($(ENG_P3_UI),1)
SH_CFLAGS += $$(if $$(filter %/texture_cd.c,$$<),-DFZX_TEXTURE_CD_ROOT_ENTRIES=$(if $(filter 1,$(ENG_SCENES)),416,32),)
else
SH_CFLAGS += $$(if $$(filter %/texture_cd.c,$$<),-DFZX_TEXTURE_CD_ROOT_ENTRIES=$(if $(filter 1,$(ENG_COURSE_SELECT)),96,32),)
endif
SH_CFLAGS += $$(if $$(filter engine_closeup.c %/fzx_vehicle.c %/fzx_vehicle_draw.c,$$<),-DFZX_SOURCE_CAMERA=1 -DFZX_SOURCE_MACHINE=1 -DFZX_VEHICLE_NATIVE=1 -DFZX_VEHICLE_FAST=1 -DFZX_VEHICLE_POSE1=1,)
SH_CFLAGS += $$(if $$(filter %/sh2zam_view_indexed.c %/sh2zam_pose.c,$$<),-fno-lto,)
endif

# Low work RAM layout of this image: the path pack at 0x00200000 (0x8C000
# reserved), then the CD scratch (4,096 B), then a 12,288-word block the track
# workspace's loader expects ahead of it. The reused loaders find these through
# the two symbols below.
# A course after the first carries its own skyline layout (skyline_ring.h, tools/skyline_assets.py) and
# may use a larger track texture budget (tools/road_bake.py --texture-limit; placement checked at load); its
# sky gradient need not be monotonic in brightness (a sunset), so sky bands pick their colour by distance.
SH_CFLAGS += $(if $(filter 1,$(FZX_E1_DRIVE)),$(if $(filter 1,$(ENG_TUBES)),-DFZX_PHYS_TUBES=1,),)
SH_CFLAGS += $(if $(filter 1,$(FZX_E1_DRIVE)),$(if $(filter-out 0,$(ENG_LOCATE_FAR)),-DSH2Z_VD_LOCATE_FAR=$(ENG_LOCATE_FAR) -DSH2Z_VD_LOCATE_FAR_RUN=$(ENG_LOCATE_FAR_RUN),),)
SH_CFLAGS += $(if $(filter 1,$(FZX_E1_DRIVE)),$(if $(filter-out 0,$(ENG_LOCATE_DAMP)),-DSH2Z_VD_LOCATE_DAMP=$(ENG_LOCATE_DAMP) ,)$(if $(filter-out 0,$(ENG_LOCATE_FLIP)),-DSH2Z_VD_LOCATE_FLIP=$(ENG_LOCATE_FLIP),),)
SH_CFLAGS += $(if $(E4_PROW_ROWS),-DE0_PROW_ROWS=$(E4_PROW_ROWS)u,)$(if $(E4_PROW_TICK0), -DE0_PROW_TICK0=$(E4_PROW_TICK0)u,)
SH_CFLAGS += $(if $(GCREL),-DENG_COURSE_SKYLINE=1 -DFZX_ROAD_STREAM_TEXTURE_LIMIT=240000u -DFZX_ROAD_STREAM_PACK_LIMIT=240000u -DFZX_SKY_LINEAR_PICK=1 -DENG_COURSE_INDEX=$(COURSE_INDEX_$(ENG_COURSE)),)
ifeq ($(ENG_COURSE_SELECT),1)
ifneq ($(ENG_SCENES),1)
$(error ENG_COURSE_SELECT=1 needs ENG_SCENES=1)
endif
ifneq ($(ENG_COURSE),mute-city-1)
$(error ENG_COURSE_SELECT=1 bundles the courses itself: leave ENG_COURSE at mute-city-1)
endif
SELECT_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/courses/select/course_ids.receipt >/dev/null 2>&1 || echo stale)
ifneq ($(strip $(SELECT_RECEIPT_CHECK)),)
$(error Missing or stale course bundle: run tools/course_bundle.py <courses>)
endif
SH_SRCS += engine_courses.c $(G)/courses/select/course_ids.c
ifeq ($(ENG_RIVAL_BEHAVE),1)
DROPS_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/courses/select/course_drops.receipt >/dev/null 2>&1 || echo stale)
ifneq ($(strip $(DROPS_RECEIPT_CHECK)),)
$(error Missing or stale drops bundle: run tools/course_drops_bundle.py <courses>)
endif
SH_SRCS += $(G)/courses/select/course_drops.c
endif
ifeq ($(ENG_RIVAL_CLASS),1)
CLASS_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/courses/select/course_class.receipt >/dev/null 2>&1 || echo stale)
ifneq ($(strip $(CLASS_RECEIPT_CHECK)),)
$(error Missing or stale class bundle: run tools/course_class_bundle.py <courses>)
endif
SH_SRCS += $(G)/courses/select/course_class.c
endif
ifeq ($(ENG_MODES),1)
# Practice's own rival rows per course and class (tools/course_practice_bundle.py, from fzx-gp-ref --mode practice).
PRACTICE_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/courses/select/course_practice.receipt >/dev/null 2>&1 || echo stale)
ifneq ($(strip $(PRACTICE_RECEIPT_CHECK)),)
$(error Missing or stale practice bundle: run tools/course_practice_bundle.py <courses>)
endif
# The rows themselves are disc files (PRnn.BIN, read at LOAD); the image links only their hashes.
SH_SRCS += $(G)/courses/select/course_practice_index.c
endif
# The road work arena (FZX_ROAD_STREAM_HIGH_BYTES) is 114,688 B on the one-disc image with the race modes (ENG_MODES=1; it was 131,072, and stays so
# with ENG_MODES=0, the identity arm): the 24-course image with the race modes
# (ENG_MODES, ghost, Practice rows) left 24.8 KB between the end of .bss and the master stack, so the arena gave 16 KB back. The largest peak
# over the 24 courses is Big Hand's 109,072 B (COURSES.md section 12; the gate's memory row prints the peak), a course that needs more stops
# the load with TRACK LOAD 35.
SH_CFLAGS += -DENG_COURSE_SELECT=1 -I$(G)/courses/select -DFZX_ROAD_STREAM_HIGH_BYTES=$(if $(filter 1,$(ENG_MODES)),114688u,131072u) -DFZX_ROAD_STREAM_TEXTURE_LIMIT=262144u -DFZX_ROAD_STREAM_PACK_LIMIT=240000u
endif

# Course gadget decals (claude/gadgets): the dash plates and the pit, dirt and ice strips the original draws on the road,
# baked per course (tools/gadget_bake.py -> ROADGAD.PAK) and drawn through the road's VDP1 path after their chunk's road
# quads. On by default; the scenes images carry the decals (the E0, drive and field images have no course pack to load). 0 is the identity
# control only (byte-identical to an engine without the decals). The one-disc image needs its bundle made
# with tools/course_gadget_bundle.py (a separate bundle next to course_ids; course_bundle.py is untouched).
# (ENG_GADGETS ?= 1 is set with the output directory name, above.)
# Smallest decal quad drawn: a quad whose screen area is 64 pixels or less (this value is twice that) is left out. Measured on Devil's Forest
# (the 111-quad course): 128 takes the critical path p99 cost from +0.38 to +0.21 ms with no visible change; 0 draws every non-empty quad.
ENG_GADGET_MIN_AREA ?= 128
ifeq ($(and $(filter 1,$(ENG_GADGETS)),$(filter 1,$(ENG_SCENES))),1)
GADGET_RECEIPT_CHECK := $(foreach R,$(GCREL)road_gadget/road_gadget.receipt,$(shell sh ../../tools/check_receipt.sh $(G)/$(R) >/dev/null 2>&1 || echo $(R)))
ifneq ($(strip $(GADGET_RECEIPT_CHECK)),)
$(error Missing or stale decal pack: $(GADGET_RECEIPT_CHECK) (tools/gadget_bake.py --course $(ENG_COURSE)))
endif
SH_CFLAGS += -DFZX_ROAD_GADGETS=1 -DFZX_ROAD_GADGET_MIN_AREA=$(ENG_GADGET_MIN_AREA) -I$(GC)/road_gadget
ifeq ($(ENG_COURSE_SELECT),1)
GADGETS_RECEIPT_CHECK := $(shell sh ../../tools/check_receipt.sh $(G)/courses/select/course_gadgets.receipt >/dev/null 2>&1 || echo stale)
ifneq ($(strip $(GADGETS_RECEIPT_CHECK)),)
$(error Missing or stale decal bundle: run tools/course_gadget_bundle.py <courses>)
endif
SH_SRCS += $(G)/courses/select/course_gadgets.c
endif
endif

SH_LDFLAGS += -Wl,--defsym=_sat_stub_data_end=0x0028C000 -Wl,--defsym=_fzx_input_log=0x0028D000
# Unused functions and data are dropped at link time (SH2ZAM sections-1).
ifeq ($(ENG_SCENES),1)
SH_LDFLAGS += -lfiber
endif
SH_LDFLAGS += -Wl,--gc-sections
# ENG_LOW_COLD (memory lane, 2026-11-21; default 1 on the scenes image, which needs ENG_SCENES=1): functions,
# read-only data and buffers that never run or are read during a race are linked into low work RAM at 0x00240000
# (engine_low.x, a copy of Yaul's yaul.x with two sections added). The scenes image loads only the path pack's
# header (about 2 KB) at 0x00200000, so the rest of the pack's reservation is free there. The function list
# engine_low_text.ld is made by tools/engine_low_cold.py from an executed-PC census of the scenes loop and all six
# courses; engine_low_rodata.ld and engine_low_bss.ld list read-only data and buffers checked by hand (each with
# its reason). engine_low_init() copies .low in at the start of main. 0 is the image as before (Yaul's script).
ifneq ($(ENG_LOW_COLD),0)
ifneq ($(ENG_SCENES),1)
$(error ENG_LOW_COLD=1 needs ENG_SCENES=1: the block is the scenes image's unused path-pack space)
endif
# engine_low_hot.ld (included after the cold list) comes from the specs' -L: ldctl/off (no section), or with
# ENG_LOW_HOT_CONTROL=1 (census control only) ldctl/hot, a function every race frame runs, so the census check must fail.
LOW_HOT := $(if $(filter 1,$(ENG_LOW_HOT_CONTROL)),hot,off)
SH_SPECS := $(if $(filter 1,$(ENG_LOW_HOT_CONTROL)),engine_low_hotctl.specs,engine_low.specs) yaul-main.specs
SH_CFLAGS += -DENG_LOW_COLD=1
$(SH_BUILD_PATH)/$(SH_PROGRAM).elf: engine_low.x engine_low_text.ld engine_low_rodata.ld engine_low_bss.ld engine_low.specs engine_low_hotctl.specs ldctl/$(LOW_HOT)/engine_low_hot.ld
endif

ifeq ($(ENG_SCENES),1)
SH_CFLAGS += -DENG_SMPC_OVERLAP_CONTROL=$(ENG_SMPC_OVERLAP_CONTROL)
endif

IP_VERSION := V0.001
IP_RELEASE_DATE := 20261119
IP_AREAS := JTUBKAEL
IP_PERIPHERALS := J
IP_TITLE := $(if $(filter 1,$(ENG_SCENES)),Engine scenes loop,$(if $(filter 1,$(FZX_E1_DRIVE)),Engine E1 drive,Engine E0 track flythrough))
IP_MASTER_STACK_ADDR := 0x06100000
# Slave stack: the 8 KB IP.BIN area 0x06002000..0x06004000, guarded (../slave_road.c).
IP_SLAVE_STACK_ADDR := 0x06004000
IP_1ST_READ_ADDR := 0x06004000
IP_1ST_READ_SIZE := 0

include $(YAUL_INSTALL_ROOT)/share/build.post.iso-cue.mk

$(SH_OUTPUT_PATH)/$(SH_PROGRAM).iso: $(GC)/engine_path/ENGPATH.PAK
ifeq ($(ENG_P3_UI),1)
ifeq ($(ENG_SCENES),1)
$(filter %engine_scenes.o,$(SH_OBJS_UNIQ)): $(G)/c8_cards/cards.h $(G)/menu_pages/menu_pages.h $(G)/cup_ui/cup_ui.h $(G)/machine_grid/machine_grid.h $(G)/machine_settings/machine_settings.h $(G)/select_art/select_art.h
$(SH_OUTPUT_PATH)/$(SH_PROGRAM).iso: $(G)/$(ENG_TITLE_ART)/TITLE.PAK $(G)/select_art/SELECT.PAK $(G)/c8_cards/CARDS.PAK $(G)/menu_pages/PAGESUI.PAK $(G)/menu_pages/ENDINGS.PAK $(G)/cup_ui/CUPUI.PAK $(G)/machine_grid/MACHGRID.PAK $(G)/machine_settings/SETTINGS.PAK
$(SH_OUTPUT_PATH)/$(SH_PROGRAM).iso: $(GUEST_PLAYER_PACKS)
endif
endif
pre-build-iso: stage-e0-packs
.PHONY: stage-e0-packs
stage-e0-packs:
	mkdir -p "$(IMAGE_DIRECTORY)"
	cp $(GC)/engine_path/ENGPATH.PAK $(GC)/road_pack/ROAD.PAK $(GC)/road_bake/ROADLOD.PAK $(GC)/road_bake/ROADLTX.PAK \
	   $(GC)/skyline/SKYLINE.PAK $(GC)/planes_cloud/PLANES.PAK \
	   $(GC)/floor_rbg/FLOORCHR.BIN $(GC)/floor_rbg/FLOORMAP.BIN $(GC)/floor_rbg/FLOORKOF.BIN "$(IMAGE_DIRECTORY)/"
	$(if $(filter 1,$(E0_CLUSTERS)),cp $(GC)/road_cluster/ROADCL.PAK "$(IMAGE_DIRECTORY)/",)
	$(if $(filter 1,$(ENG_SND)),cp $(G)/snd/SNDRACE.PAK "$(IMAGE_DIRECTORY)/",)
	$(if $(filter 1,$(ENG_SND_MENU)),cp $(G)/snd_menu/SNDMENU.PAK "$(IMAGE_DIRECTORY)/",)
	$(if $(filter 1,$(ENG_COUNTDOWN)),cp $(G)/countdown_engine/COUNTDN.PAK $(G)/countdown_engine/COUNTDTX.PAK "$(IMAGE_DIRECTORY)/",)
ifeq ($(FZX_E1_DRIVE),1)
	cp $(GC)/physics/PHYS.PAK $(G)/$(E1_SPRITES)/RSPRITE.PAK "$(IMAGE_DIRECTORY)/"
endif
ifeq ($(ENG_SCENES),1)
ifeq ($(ENG_P3_UI),1)
	cp $(G)/$(ENG_TITLE_ART)/TITLE.PAK $(G)/select_art/SELECT.PAK $(G)/c8_cards/CARDS.PAK $(G)/menu_pages/PAGESUI.PAK $(G)/menu_pages/ENDINGS.PAK $(G)/cup_ui/CUPUI.PAK $(G)/machine_grid/MACHGRID.PAK $(G)/machine_settings/SETTINGS.PAK "$(IMAGE_DIRECTORY)/"
	rm -f "$(IMAGE_DIRECTORY)"/MACH3D*.PAK
	cp $(foreach F,$(ENG_ENTRANT_PACKS),$(G)/mach3d/MACH3D$(F).PAK) "$(IMAGE_DIRECTORY)/"
	$(if $(GUEST_PLAYER_PACKS),cp $(GUEST_PLAYER_PACKS) "$(IMAGE_DIRECTORY)/",)
else
	rm -f "$(IMAGE_DIRECTORY)"/MACH3D*.PAK
	cp $(foreach F,$(ENG_ENTRANT_PACKS),$(G)/mach3d_scn/MACH3D$(F).PAK) "$(IMAGE_DIRECTORY)/"
endif
	$(if $(filter 1,$(ENG_ROSTER)),cp $(G)/roster/ROSTERZ.PAK "$(IMAGE_DIRECTORY)/",rm -f "$(IMAGE_DIRECTORY)/ROSTERZ.PAK")
	cp $(GC)/road_prep/ROADPREP.PAK "$(IMAGE_DIRECTORY)/"
	$(if $(and $(filter 1,$(ENG_GADGETS)),$(filter-out 1,$(ENG_COURSE_SELECT))),cp $(GC)/road_gadget/ROADGAD.PAK "$(IMAGE_DIRECTORY)/",)
else ifeq ($(E1_CLOSEUP),1)
	cp $(G)/$(E1_VEHICLE)/MACHAB.PAK "$(IMAGE_DIRECTORY)/"
endif
ifeq ($(E2_PACK),1)
	cp $(GC)/rivals/RIVALS.PAK "$(IMAGE_DIRECTORY)/"
	$(if $(filter 1,$(ENG_FX)),cp $(G)/fx/FX.PAK "$(IMAGE_DIRECTORY)/",rm -f "$(IMAGE_DIRECTORY)/FX.PAK")
endif
ifeq ($(ENG_COURSE_SELECT),1)
	while read -r src name; do cp "$(G)/$$src" "$(IMAGE_DIRECTORY)/$$name"; done < $(G)/courses/select/files.txt
ifeq ($(ENG_MODES),1)
	while read -r src name; do cp "$(G)/$$src" "$(IMAGE_DIRECTORY)/$$name"; done < $(G)/courses/select/files_practice.txt
endif
	$(if $(filter 1,$(ENG_GADGETS)),while read -r src name; do cp "$(G)/$$src" "$(IMAGE_DIRECTORY)/$$name"; done < $(G)/courses/select/gadget_files.txt,)
endif
ifeq ($(E2_ROSTER),1)
	cp $(G)/roster/ROSTER.PAK "$(IMAGE_DIRECTORY)/"
endif
