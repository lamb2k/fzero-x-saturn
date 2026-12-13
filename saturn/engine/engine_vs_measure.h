/* ENG_VS_MEASURE (lane claude/vs-measure): GATE-ONLY measurement of a two-player split screen. Never shipped, not a VS mode.
 * A second scripted machine and a second view run next to the first every frame so the frame table shows what a second view
 * costs on both SH-2s (docs/VS_MEASURE.md). With ENG_VS_MEASURE 0 nothing in this file is compiled into an image. */
#ifndef FZX_ENGINE_VS_MEASURE_H
#define FZX_ENGINE_VS_MEASURE_H
#include <stdbool.h>
#include <stdint.h>
#include "engine_scene.h"
#if ENG_VS_LIVE
#include "sh2zam/vehicle_dynamics_experimental.h"
#endif

#ifndef ENG_VS_MEASURE
#define ENG_VS_MEASURE 0
#endif
#ifndef ENG_VS_HALF
#define ENG_VS_HALF 1
#endif
#ifndef ENG_VS_CLOUDS
#define ENG_VS_CLOUDS 1
#endif
#ifndef ENG_VS_SECOND
#define ENG_VS_SECOND 1
#endif
#ifndef ENG_VS_BAND
#define ENG_VS_BAND 0
#endif
#ifndef ENG_VS_DRAW
#define ENG_VS_DRAW 0
#endif
#ifndef ENG_VS_LIVE
#define ENG_VS_LIVE 0
#endif
#ifndef ENG_VS_DELAY
#define ENG_VS_DELAY 150
#endif

#if ENG_VS_MEASURE
#include <yaul.h>
#include "road_plan.h"

/* Accumulators, read from the RAM dump: [i][0] sum, [i][1] max, in master FRT units unless noted, over frames from tick 420.
 * 0 backdrop+skyline sources, 1 sky lines, 2 skyline commands, 3 floor prepare, 4 clouds prepare, 5 whole second prelude,
 * 6 second machine's physics (frame), 7 second camera and view, 8 floor polygons (count), 9 skyline commands (count),
 * 10 cloud polygons (count), 11 first view's prelude as the master timed it (copy of the frame's), 12 frames counted. */
extern volatile uint32_t fzx_vs_master[16][2];
/* Slave side, written by the slave through the uncached window: [0] second pick ticks (FRT/128), [1] second road ticks,
 * [2] second road commands, [3] second pick visible chunks, [4] second pick groups, [5] jobs, [6] sum pick, [7] sum road,
 * [8] max pick, [9] max road, [10] sum commands, [11] max commands, [12] second pick fault, [13] road fault, [14] sum chunks,
 * [15] max chunks. */
extern volatile uint32_t fzx_vs_slave[16];
extern volatile uint32_t fzx_vs_cfg[8]; /* half, clouds, delay, first view band rows, second view band rows, k2 clip y0, y1, tick */

typedef struct {
    const fzx_view_t *view; const fzx_engine_cam_t *cam; const void *plan;
    int32_t eye[3], pa, pb; vdp1_cmdt_t *commands; unsigned capacity; void *pixels, *shades;
    volatile uint32_t armed;
} fzx_vs_job_t;
extern fzx_vs_job_t fzx_vs_job;

/* Master: the lens for both views (vertical focal halved when ENG_VS_HALF); the first view's constants are narrowed to the top band. */
void fzx_vs_lens(fzx_engine_cam_t *out, const fzx_engine_cam_t *lens);
void fzx_vs_consts_first(fzx_engine_consts_t *k);
/* Master, every frame before the slave's kick: the second camera, view and job record. */
void fzx_vs_prepare(const fzx_engine_consts_t *k, const fzx_engine_cam_t *lens, void *pixels, void *shades, uint32_t tick, const fzx_engine_cam_t *cam1);
/* Master, while the slave builds the tracks: the second view's backdrop, sky lines, skyline, floor and clouds (cost only). */
void fzx_vs_master_view2(const fzx_engine_consts_t *k, uint32_t tick, const void *skyline_vram);
/* Slave: after the first view's track, the second view's pick and road (engine_main.c holds the pick). */
void fzx_vs_slave_run(void);
bool fzx_vs_pick2(const fzx_engine_cam_t *cam, const void *plan_out);
extern fzx_engine_cam_t fzx_vs_cam2;
extern fzx_engine_consts_t fzx_vs_k2;
extern fzx_view_t fzx_vs_view2;
#if ENG_VS_LIVE
/* Master, after fzx_vs_master_view2: view 2's floor rotation table and line window into the cloud stage (parameter B, W1). */
bool fzx_vs_floor2_stage(void *rp, void *window);
#endif
#if ENG_VS_LIVE
void fzx_vs_begin(uint32_t run_id);          /* every VS run's start (scenes: race begin), a retry included */
void fzx_vs_update(void);                    /* once a frame after both machines' steps */
void fzx_vs_quit(void);                      /* the scenes' quit */
bool fzx_vs_over(void);                      /* both humans have a terminal outcome */
unsigned fzx_vs_hud_place(unsigned human);
unsigned fzx_vs_entrants(void);
const sh2z_vd_body_t *fzx_vs_body2(void);
#endif
unsigned fzx_vs_append(vdp1_cmdt_t *out, unsigned capacity);
#if ENG_VS_LIVE
void fzx_vs_cars_arm(void);
void fzx_vs_com_pose(unsigned i, const int32_t pos[3], const int16_t basis[3][3]);   /* ENG_VS_COM2 */
void fzx_vs_cars_master(void);
void fzx_vs_cars_slave(void);
extern volatile uint32_t fzx_vs_cars_stat[16];
#endif
void fzx_vs_step2(uint32_t n);
void fzx_drive_camera2(fzx_engine_cam_t *cam, const fzx_engine_cam_t *lens);
void fzx_vs_p2_reset(void);
#endif
#endif
