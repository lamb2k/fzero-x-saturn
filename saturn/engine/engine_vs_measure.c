/* ENG_VS_MEASURE (lane claude/vs-measure): see engine_vs_measure.h. GATE-ONLY: the second view's work is done for its cost and
 * thrown away (scratch buffers); nothing here is drawn or shipped. */
#include "engine_vs_measure.h"
#if ENG_VS_MEASURE
#include <string.h>
#include "sky_native.h"
#include "skyline_native.h"
#include "floor_rbg_native.h"
#include "clouds_vdp2_native.h"
#if ENG_VS_LIVE
#include "engine_closeup.h"
#include "sh2zam/vdp1_banks_experimental.h"
#include "sh2zam/dual_claim_experimental.h"
#endif
#include "road_native.h"
#include "road_stream_native.h"
#include "slave_road.h"
#include "fzx_floor_rbg.h"
#include "fzx_clouds_rbg.h"
#include "floor_rbg_native.h"
#include "clouds_vdp2_native.h"

extern fzx_view_t fzx_native_view;
#define NEAR_TICK 420u /* frames from this logic tick on are counted (the gate's race window) */

volatile uint32_t fzx_vs_master[16][2];
volatile uint32_t fzx_vs_slave[16];
volatile uint32_t fzx_vs_cfg[8];
fzx_vs_job_t fzx_vs_job;
fzx_engine_cam_t fzx_vs_cam2;
fzx_view_t fzx_vs_view2;

static RefBackdrop bd2 __attribute__((section(".bss.lowcold.vs_bd2")));
static RefSkyline sk2 __attribute__((section(".bss.lowcold.vs_sk2")));
static RefRoadPlan plan2 __attribute__((section(".bss.lowcold.vs_plan2")));
fzx_engine_consts_t fzx_vs_k2; /* the second view's constants (center and clip of its band); the second pick reads them */
#define k2 fzx_vs_k2
static vdp1_cmdt_t cmds2[FZX_ROAD_STREAM_MAX_DRAWS + 8u] __attribute__((section(".bss.lowcold.vs_cmds2")));
static vdp1_cmdt_t pre2[FZX_SLAVE_ROAD_RESERVE] __attribute__((section(".bss.lowcold.vs_pre2")));
static fzx_floor_rbg_t floor2 __attribute__((section(".bss.lowcold.vs_floor2")));
static fzx_clouds_rbg_t clouds2 __attribute__((section(".bss.lowcold.vs_clouds2")));
static uint32_t pre2_n;
#if ENG_VS_LIVE
static void vs_cars_build(void);
#endif
static const fzx_engine_cam_t *vs_cam1;
#if ENG_VS_LIVE
static bool floor2_ok;
bool fzx_vs_floor2_stage(void *rp, void *window) {
    if (!floor2_ok) return false;
    memcpy(rp, &floor2.rp, sizeof(floor2.rp));
    memcpy(window, floor2.window, sizeof(floor2.window));
    return true;
}
#endif
static int16_t orig_clip[4];
static int32_t orig_center_y;

void fzx_vs_lens(fzx_engine_cam_t *out, const fzx_engine_cam_t *lens) {
    *out = *lens;
#if ENG_VS_HALF == 1
    out->focal[1] = lens->focal[1] / 2; /* the same frustum squashed into a band half as tall, as the original's two-player viewports */
#endif  /* ENG_VS_HALF 2: the focal length stays and the viewport scale halves (below): half the vertical field of view, a crop */
}

void fzx_vs_consts_first(fzx_engine_consts_t *k) {
    memset((void *)fzx_vs_master, 0, sizeof(fzx_vs_master));
    memset((void *)fzx_vs_slave, 0, sizeof(fzx_vs_slave));
    memcpy(orig_clip, k->clip, sizeof(orig_clip));
    orig_center_y = k->center[1];
#if ENG_VS_HALF
    const int mid = (orig_clip[1] + orig_clip[3]) / 2;
    k->viewport[1] /= 2;
#if ENG_VS_BAND
    k->center[1] = orig_center_y / 2 + (int32_t)((orig_clip[3] - mid) << 16);
    k->clip[1] = (int16_t)mid;
#else
    k->center[1] = orig_center_y / 2;
    k->clip[3] = (int16_t)mid;
#endif
    fzx_vs_cfg[3] = (uint32_t)(mid - orig_clip[1]); fzx_vs_cfg[4] = (uint32_t)(orig_clip[3] - mid);
    fzx_vs_cfg[5] = (uint32_t)mid; fzx_vs_cfg[6] = (uint32_t)orig_clip[3];
#else
    fzx_vs_cfg[3] = (uint32_t)(orig_clip[3] - orig_clip[1]); fzx_vs_cfg[4] = fzx_vs_cfg[3];
#endif
    fzx_vs_cfg[0] = ENG_VS_HALF; fzx_vs_cfg[1] = ENG_VS_CLOUDS; fzx_vs_cfg[2] = ENG_VS_DELAY;
    fzx_vs_p2_reset();
}

void fzx_vs_prepare(const fzx_engine_consts_t *k, const fzx_engine_cam_t *lens, void *pixels, void *shades, uint32_t tick, const fzx_engine_cam_t *cam1) {
    vs_cam1 = cam1;
    fzx_vs_cfg[7] = tick;
#if ENG_VS_LIVE
    fzx_vs_cars_arm();
#endif
    if (!ENG_VS_SECOND) return;
    const uint16_t t0 = cpu_frt_count_get();
    fzx_drive_camera2(&fzx_vs_cam2, lens);
    k2 = *k;
#if ENG_VS_HALF
    {
        const int mid = (orig_clip[1] + orig_clip[3]) / 2;
        k2.clip[1] = (int16_t)mid; k2.clip[3] = orig_clip[3];
        k2.center[1] = k->center[1] + (int32_t)((orig_clip[3] - mid) << 16);
    }
#endif
    fzx_engine_view(&fzx_vs_view2, &fzx_vs_cam2, &k2);
    fzx_vs_job.view = &fzx_vs_view2; fzx_vs_job.cam = &fzx_vs_cam2; fzx_vs_job.plan = &plan2;
    for (unsigned i = 0; i < 3u; ++i) fzx_vs_job.eye[i] = fzx_vs_cam2.eye[i];
    fzx_vs_job.pa = k->pa; fzx_vs_job.pb = k->pb;
    fzx_vs_job.commands = cmds2; fzx_vs_job.capacity = (unsigned)(sizeof(cmds2) / sizeof(cmds2[0]));
    fzx_vs_job.pixels = pixels; fzx_vs_job.shades = shades;
    fzx_vs_job.armed = 1u;
    if (tick >= NEAR_TICK) {
        const uint32_t d = (uint16_t)(cpu_frt_count_get() - t0);
        fzx_vs_master[7][0] += d; if (d > fzx_vs_master[7][1]) fzx_vs_master[7][1] = d;
        fzx_vs_master[12][0] += 1u;
    }
}

static bool count_emit(void *context, const fzx_floor_polygon_t *q) { (void)q; ++*(uint32_t *)context; return true; }

#define ACC(i, v) do { if (counting) { const uint32_t d_ = (v); fzx_vs_master[i][0] += d_; if (d_ > fzx_vs_master[i][1]) fzx_vs_master[i][1] = d_; } } while (0)

void fzx_vs_master_view2(const fzx_engine_consts_t *k, uint32_t tick, const void *skyline_vram) {
    (void)k;
    if (!ENG_VS_SECOND) return;
    const bool counting = tick >= NEAR_TICK;
    const uint16_t s0 = cpu_frt_count_get();
    uint16_t m = s0, now;
#define LAP(i) do { now = cpu_frt_count_get(); ACC(i, (uint16_t)(now - m)); m = now; } while (0)
    (void)fzx_engine_backdrop(&bd2, &fzx_vs_cam2, &k2, tick);
    (void)fzx_engine_skyline(&sk2, &fzx_vs_cam2);
    LAP(0);
#if ENG_VS_LIVE
    {   /* the live second view: sky lines into the bank, skyline and floor polygons into the view's list block (slot 0: its clip) */
        (void)fzx_clouds_sky_lines2(&fzx_vs_view2, &bd2);
        LAP(1);
        uint32_t n = 0, f = 0;
        RefSkyline keep = fzx_source_skyline;
        fzx_source_skyline = sk2;
        const bool sk_ok = fzx_skyline_native(pre2 + 1, FZX_SLAVE_ROAD_RESERVE - 2u, &fzx_vs_view2, skyline_vram, &n);
        fzx_source_skyline = keep;
        LAP(2);
        memset(&pre2[0], 0, sizeof(pre2[0]));
        vdp1_cmdt_user_clip_coord_set(&pre2[0]);
        pre2[0].cmd_xa = fzx_vs_view2.clip[0]; pre2[0].cmd_ya = fzx_vs_view2.clip[1];
        pre2[0].cmd_xc = fzx_vs_view2.clip[2] - 1; pre2[0].cmd_yc = fzx_vs_view2.clip[3] - 1;
        struct { vdp1_cmdt_t *commands; unsigned capacity, count; } sub = { pre2 + 1 + n, FZX_SLAVE_ROAD_RESERVE - 2u - n, 0 };
        floor2_ok = sk_ok && fzx_floor_rbg_prepare(&fzx_vs_view2, &bd2, &floor2, fzx_floor_emit_vdp1, &sub);
        f = sub.count;
        pre2_n = 1u + n + f;
        if (counting) { fzx_vs_master[9][0] += n; fzx_vs_master[8][0] += f; }
        LAP(3);
        if (counting) {
            const uint32_t d = (uint16_t)(cpu_frt_count_get() - s0);
            fzx_vs_master[5][0] += d; if (d > fzx_vs_master[5][1]) fzx_vs_master[5][1] = d;
        }
        return;
    }
#endif
    /* The sky lines are re-run on the first view's own inputs: the same computation at the same size, and the staged lines come out
     * unchanged (a second view would write its band; this stand-in keeps the first view's picture whole). */
    (void)fzx_clouds_sky_lines(&fzx_native_view, &fzx_source_backdrop);
    LAP(1);
    {
        uint32_t n = 0;
        RefSkyline keep = fzx_source_skyline;
        fzx_source_skyline = sk2;
        (void)fzx_skyline_native(pre2, FZX_SLAVE_ROAD_RESERVE - 1u, &fzx_vs_view2, skyline_vram, &n);
        fzx_source_skyline = keep;
        pre2_n = n;
        if (counting) fzx_vs_master[9][0] += n;
    }
    LAP(2);
    {
        uint32_t n = 0;
        (void)fzx_floor_rbg_prepare(&fzx_vs_view2, &bd2, &floor2, count_emit, &n);
        if (counting) fzx_vs_master[8][0] += n;
    }
    LAP(3);
#if ENG_VS_CLOUDS
    {
        uint32_t n = 0;
        (void)fzx_clouds_rbg_prepare(&fzx_vs_view2, &bd2, &clouds2, count_emit, &n);
        if (counting) fzx_vs_master[10][0] += n;
    }
    LAP(4);
#endif
    if (counting) {
        const uint32_t d = (uint16_t)(cpu_frt_count_get() - s0);
        fzx_vs_master[5][0] += d; if (d > fzx_vs_master[5][1]) fzx_vs_master[5][1] = d;
    }
#undef LAP
}


#if ENG_VS_LIVE
/* The two humans as 3D cars in both views (the closeup pose draw; the other human in each view and the second view's own car).
 * Slots: the first view's field cars take 1.., so the second machine in the first view is slot 3, its own car in the second view 4, the
 * first machine in the second view 5 (a slot's shade tables are written per car, so no two cars share one in a frame). The 3D model is
 * the resident pack's (the first player's machine) for both humans in this draft. */
extern sh2z_vdp1_banks_t fzx_dbank_banks;
extern const sh2z_vd_body_t *fzx_drive_body(void);
extern const sh2z_vd_body_t *fzx_vs_body2(void);
enum { VS_CAR_CMDS = 96u };
#ifndef ENG_VS_LOD_OWN
#define ENG_VS_LOD_OWN 1u    /* source LOD numbers (1..5) of the second view's own car and of the other human's car in either view */
#endif
#ifndef ENG_VS_LOD_OTHER
#define ENG_VS_LOD_OTHER 5u
#endif
#ifndef ENG_VS_COM2
#define ENG_VS_COM2 0       /* experiment (lane vs-gaps): the two COM cars in the second view as 3D poses, slots 6 and 7 (needs FZX_CLOSEUP_CARS 8) */
#endif
#ifndef ENG_VS_COM2_RANGE
#define ENG_VS_COM2_RANGE 300   /* whole units from the second view's eye */
#endif
enum { VS_VIEW2_CARS = ENG_VS_COM2 ? 4u : 2u };
static vdp1_cmdt_t vs_car1[VS_CAR_CMDS], vs_car2[VS_VIEW2_CARS * VS_CAR_CMDS], vs_clip1;
#if ENG_VS_COM2
#include "engine_vs.h"
static int32_t vs_com_pos[FZX_VS_COM_COUNT][3];
static int16_t vs_com_basis[FZX_VS_COM_COUNT][3][3];
static volatile uint32_t vs_com_seen;
/* The master, with the field's cars of this frame (before the slave's kick): the COM cars' poses for the second view. */
void fzx_vs_com_pose(unsigned i, const int32_t pos[3], const int16_t basis[3][3]) {
    if (i >= FZX_VS_COM_COUNT) return;
    memcpy(vs_com_pos[i], pos, sizeof(vs_com_pos[i])); memcpy(vs_com_basis[i], basis, sizeof(vs_com_basis[i]));
    vs_com_seen |= 1u << i;
}
#endif
static volatile unsigned vs_car1_n __uncached, vs_car2_n __uncached;
/* The cars' job is shared as the effects' jobs are (dual-claim-1): the slave takes it after its track when it is idle first, else the
 * master at the point it would otherwise wait for the track. [0] built by the master, [1] by the slave, [2] master ticks, [3] slave ticks
 * (the slave's own FRT), [4] master waits for the slave's result (master ticks). Gate-only counters, from NEAR_TICK. */
static sh2z_claim_t vs_claim __uncached;
static volatile uint32_t vs_tag __uncached, vs_done __uncached, vs_bank __uncached;
static bool vs_mine;
volatile uint32_t fzx_vs_cars_stat[16]; /* [5] other human in view 1, [6] own car in view 2, [7] other human in view 2 (ticks of whichever FRT ran it), [8..10] their drawn counts, [11] frames */
static void pose_of(const sh2z_vd_body_t *b, int32_t pos[3], int16_t basis[3][3]) {
    for (unsigned c = 0; c < 3u; ++c) {
        pos[c] = b->pos[c];
        for (unsigned r = 0; r < 3u; ++r) basis[r][c] = (int16_t)((b->body[r][c] + (1 << 15)) >> 16);
    }
}
static int64_t dist2(const int32_t a[3], const int32_t b[3]) {
    int64_t s = 0;
    for (unsigned c = 0; c < 3u; ++c) { const int64_t d = ((int64_t)a[c] - b[c]) >> 8; s += d * d; }
    return s;
}
static void vs_cars_build(void) {
    const uint32_t bank = vs_bank;
    int32_t p1[3], p2[3]; int16_t b1[3][3], b2[3][3];
    pose_of(fzx_drive_body(), p1, b1); pose_of(fzx_vs_body2(), p2, b2);
    fzx_closeup_lod = ENG_VS_LOD_OTHER;   /* the other human in the first view */
    const bool cnt = fzx_vs_cfg[7] >= NEAR_TICK;
    uint16_t q = cpu_frt_count_get();
    const unsigned c1 = fzx_closeup_draw_pose(vs_car1, VS_CAR_CMDS, &fzx_native_view, vs_cam1, bank, 3u, p2, b2);
    vs_car1_n = c1;
    if (cnt) { fzx_vs_cars_stat[5] += (uint16_t)(cpu_frt_count_get() - q); fzx_vs_cars_stat[8] += c1 ? 1u : 0u; ++fzx_vs_cars_stat[11]; }
#if ENG_VS_COM2
    /* the second view: every car in range, the farthest first (painter's order from this view's eye) */
    unsigned n = 0;
    {
        const int32_t *ps[4] = { p1, p2, vs_com_pos[0], vs_com_pos[1] };
        const int16_t (*bs[4])[3] = { b1, b2, vs_com_basis[0], vs_com_basis[1] };
        const unsigned slot_of[4] = { 5u, 4u, 6u, 7u };
        int64_t d[4]; unsigned order[4], cnt = 0;
        const int64_t range = (int64_t)ENG_VS_COM2_RANGE * 256, range2 = range * range;
        for (unsigned i = 0; i < 4u; ++i) {
            d[i] = dist2(ps[i], fzx_vs_cam2.eye);
            if (i >= 2u && (!(vs_com_seen & (1u << (i - 2u))) || d[i] > range2)) continue;
            order[cnt++] = i;
        }
        for (unsigned a = 1; a < cnt; ++a) { const unsigned v = order[a]; unsigned b = a; while (b && d[order[b - 1]] < d[v]) { order[b] = order[b - 1]; --b; } order[b] = v; }
        for (unsigned k = 0; k < cnt; ++k) {
            const unsigned i = order[k];
            fzx_closeup_lod = i == 1u ? ENG_VS_LOD_OWN : ENG_VS_LOD_OTHER;
            q = cpu_frt_count_get();
            const unsigned dn = fzx_closeup_draw_pose(vs_car2 + n, VS_CAR_CMDS, &fzx_vs_view2, &fzx_vs_cam2, bank, slot_of[i], ps[i], bs[i]);
            if (fzx_vs_cfg[7] >= NEAR_TICK && i >= 2u) { fzx_vs_cars_stat[12] += (uint16_t)(cpu_frt_count_get() - q); fzx_vs_cars_stat[13] += dn ? 1u : 0u; }
            n += dn;
        }
    }
#else
    /* the second view: the farther machine first (painter's order from this view's eye) */
    const bool own_far = dist2(p2, fzx_vs_cam2.eye) > dist2(p1, fzx_vs_cam2.eye);
    unsigned n = 0;
    for (unsigned k = 0; k < 2u; ++k) {
        const bool own = (k == 0) == own_far;
        fzx_closeup_lod = own ? ENG_VS_LOD_OWN : ENG_VS_LOD_OTHER;
        q = cpu_frt_count_get();
        const unsigned dn = fzx_closeup_draw_pose(vs_car2 + n, VS_CAR_CMDS, &fzx_vs_view2, &fzx_vs_cam2, bank, own ? 4u : 5u, own ? p2 : p1, own ? b2 : b1);
        if (cnt) { fzx_vs_cars_stat[own ? 6 : 7] += (uint16_t)(cpu_frt_count_get() - q); fzx_vs_cars_stat[own ? 9 : 10] += dn ? 1u : 0u; }
        n += dn;
    }
#endif
    vs_car2_n = n;
    memset(&vs_clip1, 0, sizeof(vs_clip1)); vdp1_cmdt_user_clip_coord_set(&vs_clip1);
    vs_clip1.cmd_xa = fzx_native_view.clip[0]; vs_clip1.cmd_ya = fzx_native_view.clip[1];
    vs_clip1.cmd_xc = fzx_native_view.clip[2] - 1; vs_clip1.cmd_yc = fzx_native_view.clip[3] - 1;
}
#endif

/* Before the slave's kick: a new job tag and the bank the cars draw into. */
void fzx_vs_cars_arm(void) {
#if ENG_VS_LIVE
    uint32_t t = (vs_tag + 1u) & SH2Z_CLAIM_TAG_MAX;
    vs_bank = sh2z_vdp1_banks_bank(&fzx_dbank_banks);
    vs_tag = t ? t : 1u;
#endif
}
/* Master, in its own time (the effects' claim point): takes the job if the slave has not. */
void fzx_vs_cars_master(void) {
#if ENG_VS_LIVE
    vs_mine = sh2z_claim_a(&vs_claim, vs_tag);
    if (vs_mine) {
        const uint16_t t0 = cpu_frt_count_get();
        vs_cars_build();
        if (fzx_vs_cfg[7] >= NEAR_TICK) { ++fzx_vs_cars_stat[0]; fzx_vs_cars_stat[2] += (uint16_t)(cpu_frt_count_get() - t0); }
        vs_done = vs_tag;
    }
#endif
}
/* Slave, after its track: the job when the master has not claimed it. */
void fzx_vs_cars_slave(void) {
#if ENG_VS_LIVE
    const uint32_t tag = vs_tag;
    if (!tag || !sh2z_claim_b(&vs_claim, tag)) return;
    const uint16_t t0 = cpu_frt_count_get();
    cpu_cache_purge(); /* the bodies, views and closeup state the master wrote */
    vs_cars_build();
    if (fzx_vs_cfg[7] >= NEAR_TICK) { ++fzx_vs_cars_stat[1]; fzx_vs_cars_stat[3] += (uint16_t)(cpu_frt_count_get() - t0); }
    vs_done = tag;
#endif
}
/* Master, before it reads the cars' commands: waits for the slave's job; its closeup state is stale after one. */
static void vs_cars_wait(void) {
#if ENG_VS_LIVE
    if (vs_mine) return;
    const uint16_t t0 = cpu_frt_count_get();
    while (vs_done != vs_tag) {}
    cpu_cache_purge(); /* the closeup's tables, work and report the slave wrote */
    if (fzx_vs_cfg[7] >= NEAR_TICK) fzx_vs_cars_stat[4] += (uint16_t)(cpu_frt_count_get() - t0);
#endif
}

/* Master, after the slave's job is done: the second view's skyline and road commands for the list (ENG_VS_DRAW). */
unsigned fzx_vs_append(vdp1_cmdt_t *out, unsigned capacity) {
    const uint32_t raw2 = *(volatile uint32_t *)((uintptr_t)&fzx_vs_slave[2] | 0x20000000u); /* the slave wrote it: through the cache-through window */
    const unsigned n2 = raw2 > FZX_ROAD_STREAM_MAX_DRAWS + 8u ? 0u : raw2;
#if ENG_VS_LIVE
    /* [first view: its clip, the second machine's car] [second view: clip, skyline, floor polygons, road, cars] */
    vs_cars_wait();
    const unsigned c1n = vs_car1_n, c2n = vs_car2_n;
    const unsigned need_fixed = 1u + c1n + pre2_n + c2n;
    if (need_fixed >= capacity) { ++fzx_vs_cfg[6]; return 0u; }
    const unsigned take = n2 > capacity - need_fixed ? capacity - need_fixed : n2;
    if (take < n2) fzx_vs_cfg[6] += 1u;
    unsigned at = 0;
    out[at++] = vs_clip1;
    memcpy(out + at, (const void *)((uintptr_t)vs_car1 | 0x20000000u), c1n * sizeof(vdp1_cmdt_t)); at += c1n;
    memcpy(out + at, pre2, pre2_n * sizeof(vdp1_cmdt_t)); at += pre2_n;
    memcpy(out + at, (const void *)((uintptr_t)cmds2 | 0x20000000u), take * sizeof(vdp1_cmdt_t)); at += take;
    memcpy(out + at, (const void *)((uintptr_t)vs_car2 | 0x20000000u), c2n * sizeof(vdp1_cmdt_t)); at += c2n;
    return at;
#else
    if (pre2_n >= capacity) return 0u;
    const unsigned take = n2 > capacity - pre2_n ? capacity - pre2_n : n2; /* a longer road is cut at the list's room (the farthest pieces are first in the list, so the nearest are lost: a measurement of command time, not a picture) */
    if (take < n2) fzx_vs_cfg[6] += 1u;
    memcpy(out, pre2, pre2_n * sizeof(vdp1_cmdt_t));
    memcpy(out + pre2_n, (const void *)((uintptr_t)cmds2 | 0x20000000u), take * sizeof(vdp1_cmdt_t));
#endif
#ifdef ENG_VS_DBG
    if (pre2_n + take + 2u <= capacity) {   /* debug: flat boxes: red after the block, green inside the block's start */
        static const int16_t box[2][4] = { { 20, 150, 120, 190 }, { 130, 150, 230, 190 } };
        for (unsigned i = 0; i < 2u; ++i) {
            vdp1_cmdt_t *c = &out[pre2_n + take + i]; memset(c, 0, sizeof(*c)); vdp1_cmdt_polygon_set(c);
            const vdp1_cmdt_draw_mode_t mode = { .end_code_disable = 1, .trans_pixel_disable = 1, .user_clipping_mode = 2 };
            vdp1_cmdt_draw_mode_set(c, mode); c->cmd_colr = i ? 0x83e0u : 0xfc00u;
            c->cmd_xa = box[i][0]; c->cmd_ya = box[i][1]; c->cmd_xb = box[i][2]; c->cmd_yb = box[i][1];
            c->cmd_xc = box[i][2]; c->cmd_yc = box[i][3]; c->cmd_xd = box[i][0]; c->cmd_yd = box[i][3];
        }
        return pre2_n + take + 2u;
    }
#endif
    return pre2_n + take;
}

/* Slave: the second view's pick and road after the first view's, inside the same job. */
void fzx_vs_slave_run(void) {
    if (!fzx_vs_job.armed) return;
    const uint16_t t0 = cpu_frt_count_get();
    const bool pk = fzx_vs_pick2(fzx_vs_job.cam, fzx_vs_job.plan);
    const uint16_t t1 = cpu_frt_count_get();
    uint32_t n = 0;
    bool rd = false;
    if (pk) rd = fzx_road_stream_native(fzx_vs_job.commands, fzx_vs_job.capacity, fzx_vs_job.view, fzx_vs_job.eye,
                                        (const RefRoadPlan *)fzx_vs_job.plan, fzx_vs_job.pa, fzx_vs_job.pb, fzx_vs_job.pixels,
                                        fzx_vs_job.shades, &n);
    const uint16_t t2 = cpu_frt_count_get();
    const uint32_t pt = (uint16_t)(t1 - t0), rt = (uint16_t)(t2 - t1);
    fzx_vs_slave[0] = pt; fzx_vs_slave[1] = rt; fzx_vs_slave[2] = n;
    fzx_vs_slave[3] = ((const RefRoadPlan *)fzx_vs_job.plan)->visible_chunks;
    fzx_vs_slave[4] = ((const RefRoadPlan *)fzx_vs_job.plan)->count;
    fzx_vs_slave[12] += pk ? 0u : 1u; fzx_vs_slave[13] += rd ? 0u : 1u;
    ++fzx_vs_slave[5];
    if (fzx_vs_cfg[7] >= NEAR_TICK) {
        fzx_vs_slave[6] += pt; fzx_vs_slave[7] += rt; fzx_vs_slave[10] += n; fzx_vs_slave[14] += fzx_vs_slave[3];
        if (pt > fzx_vs_slave[8]) fzx_vs_slave[8] = pt;
        if (rt > fzx_vs_slave[9]) fzx_vs_slave[9] = rt;
        if (n > fzx_vs_slave[11]) fzx_vs_slave[11] = n;
        if (fzx_vs_slave[3] > fzx_vs_slave[15]) fzx_vs_slave[15] = fzx_vs_slave[3];
    }
    fzx_vs_job.armed = 0u;
}
#endif
