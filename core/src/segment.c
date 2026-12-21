#include "cc700/segment.h"

#include <math.h>
#include <string.h>

#include "cc700/nav.h"
#include "cc700/util.h"
#include "cc700/workout.h" /* cc_object_id */

#define M_PER_E7 0.0111319491f /* metres per 1e-7 degree of latitude (PROTOCOL-EXT 3) */
#define HEAD 29                /* bytes before the name */

#define GATE_M 25.0f
#define GATE_COS 0.5f          /* within 60 degrees of the gate's direction */
#define GATE_AIM_M 20.0f
#define STEP_MAX_MS 3000u
#define LINE_M 40.0f
#define HEAD_M 15.0f           /* the heading is taken over at least this far */
#define JUMP_DIV 5.0f          /* a metre along the line counts as a fifth of one off it */
#define WRONG_WAY_M 20.0f
#define WINDOW_BACK_M 50.0f
#define WINDOW_AHEAD_M 150.0f
#define WINDOW_MPS 30.0f
#define END_MARGIN_M 60.0f
#define OFF_MS 10000u
#define TURNED_BACK_M 100.0f
#define GROW_M 20.0f
#define GROW_MS 600000u

/* ------------------------------------------------------------------ CG1 */
static void seg_point(void *ctx, int i, int32_t lat, int32_t lon)
{
    cc_segment_t *s = ctx;
    if (i == 0) {
        s->lat0 = lat;
        s->lon0 = lon;
        s->kx = (float)(0.0111319491 * cos((double)lat * 1e-7 * 3.14159265358979323846 / 180.0));
    }
    s->x[i] = (float)((int64_t)lon - s->lon0) * s->kx;
    s->y[i] = (float)((int64_t)lat - s->lat0) * M_PER_E7;
    s->cum[i] = i ? s->cum[i - 1] + hypotf(s->x[i] - s->x[i - 1], s->y[i] - s->y[i - 1]) : 0;
}

cc_cg1_err_t cc_cg1_decode(const uint8_t *b, size_t len, cc_segment_t *s)
{
    if (len > CC_SG_MAX_BYTES)
        return CC_CG1_TOO_BIG;
    if (len < HEAD)
        return CC_CG1_TRUNCATED;
    if (b[0] != 'C' || b[1] != 'G')
        return CC_CG1_MAGIC;
    if (b[2] != 1)
        return CC_CG1_VERSION;
    if (b[3] != 0)
        return CC_CG1_FLAGS;
    memcpy(s->id, b + 4, 8);
    s->kind = b[12];
    s->has = b[13];
    s->npts = cc_get_u16(b + 14);
    s->length_m = cc_get_u32(b + 16);
    s->ascent_m = cc_get_u16(b + 20);
    s->avg_x10 = cc_get_i16(b + 22);
    s->best_date = cc_get_u32(b + 24);
    size_t nl = b[28];
    if (s->kind != CC_SG_CLIMB && s->kind != CC_SG_SEGMENT)
        return CC_CG1_KIND;
    if (s->has & ~(CC_SG_HAS_ELE | CC_SG_HAS_BEST))
        return CC_CG1_HAS;
    if (s->npts < 2 || s->npts > CC_SG_MAX_PTS)
        return CC_CG1_COUNTS;
    if (s->length_m < 50 || s->length_m > 65535)
        return CC_CG1_LENGTH;
    if (nl < 1 || nl > CC_SG_MAX_NAME)
        return CC_CG1_NAME;
    size_t off = HEAD;
    if (off + nl > len)
        return CC_CG1_TRUNCATED;
    if (!cc_printable_ascii(b + off, nl))
        return CC_CG1_NAME;
    memcpy(s->name, b + off, nl);
    s->name[nl] = 0;
    off += nl;
    switch (cc_points_decode(b, len, &off, s->npts, seg_point, s)) {
    case CC_CR1_OK: break;
    case CC_CR1_COORD: return CC_CG1_COORD;
    case CC_CR1_VARINT: return CC_CG1_VARINT;
    default: return CC_CG1_TRUNCATED;
    }
    memset(s->ele, 0, sizeof s->ele);
    memset(s->best, 0, sizeof s->best);
    if (s->has & CC_SG_HAS_ELE) {
        if (off + 2u * s->npts > len)
            return CC_CG1_TRUNCATED;
        for (int i = 0; i < s->npts; i++)
            s->ele[i] = cc_get_i16(b + off + 2 * i);
        off += 2u * s->npts;
    }
    if (s->has & CC_SG_HAS_BEST) {
        if (off + 2u * s->npts > len)
            return CC_CG1_TRUNCATED;
        for (int i = 0; i < s->npts; i++) {
            s->best[i] = cc_get_u16(b + off + 2 * i);
            if (i ? s->best[i] < s->best[i - 1] : s->best[0] != 0)
                return CC_CG1_BEST;
        }
        if (s->best[s->npts - 1] == 0)
            return CC_CG1_BEST;
        off += 2u * s->npts;
    }
    if (off != len)
        return CC_CG1_TRAILING;
    uint8_t id[8];
    cc_object_id(b, len, id);
    if (memcmp(id, s->id, 8) != 0)
        return CC_CG1_ID;
    return CC_CG1_OK;
}

size_t cc_cg1_encode(const char *name, uint8_t kind, const int32_t *lat, const int32_t *lon, uint16_t npts,
                     uint32_t length_m, uint16_t ascent_m, int16_t avg_x10, uint32_t best_date, const int16_t *ele,
                     const uint16_t *best, uint8_t *b, size_t cap)
{
    size_t nl = strlen(name);
    if (HEAD + nl > cap)
        return 0;
    b[0] = 'C'; b[1] = 'G'; b[2] = 1; b[3] = 0;
    memset(b + 4, 0, 8);
    b[12] = kind;
    b[13] = (uint8_t)((ele ? CC_SG_HAS_ELE : 0) | (best ? CC_SG_HAS_BEST : 0));
    cc_put_u16(b + 14, npts);
    cc_put_u32(b + 16, length_m);
    cc_put_u16(b + 20, ascent_m);
    cc_put_u16(b + 22, (uint16_t)avg_x10);
    cc_put_u32(b + 24, best_date);
    b[28] = (uint8_t)nl;
    memcpy(b + HEAD, name, nl);
    size_t off = HEAD + nl;
    size_t pts = cc_points_encode(lat, lon, npts, b + off, cap - off);
    if (!pts)
        return 0;
    off += pts;
    const uint16_t *col[2] = {(const uint16_t *)ele, best};
    for (int c = 0; c < 2; c++) {
        if (!col[c])
            continue;
        if (off + 2u * npts > cap)
            return 0;
        for (int i = 0; i < npts; i++, off += 2)
            cc_put_u16(b + off, col[c][i]);
    }
    cc_object_id(b, off, b + 4);
    return off;
}

/* ------------------------------------------------------------------ library */
void cc_seglib_init(cc_seglib_t *l) { memset(l, 0, sizeof *l); }

static float length(const cc_segment_t *s) { return s->cum[s->npts - 1]; }

static void direction(const cc_segment_t *s, int a, int b, float d[2])
{
    float dx = s->x[b] - s->x[a], dy = s->y[b] - s->y[a];
    float n = hypotf(dx, dy);
    d[0] = n > 0 ? dx / n : 0;
    d[1] = n > 0 ? dy / n : 0;
}

int cc_seglib_add(cc_seglib_t *l, const uint8_t *obj, size_t len)
{
    cc_seg_slot_t *g = NULL;
    for (int i = 0; i < CC_MAX_SEGMENTS; i++) {
        if (l->slot[i].used) {
            if (len >= 12 && memcmp(l->slot[i].s.id, obj + 4, 8) == 0)
                return 0;
        } else if (!g) {
            g = &l->slot[i];
        }
    }
    if (!g)
        return -1;
    memset(g, 0, sizeof *g);
    if (cc_cg1_decode(obj, len, &g->s) != CC_CG1_OK)
        return -1;
    const cc_segment_t *s = &g->s;
    int i = 1;
    while (i < s->npts - 1 && s->cum[i] < GATE_AIM_M)
        i++;
    int j = s->npts - 2;
    while (j > 0 && length(s) - s->cum[j] < GATE_AIM_M)
        j--;
    direction(s, 0, i, g->ds);
    direction(s, j, s->npts - 1, g->de);
    g->used = 1;
    l->count++;
    return 0;
}

void cc_seglib_remove(cc_seglib_t *l, const uint8_t id[8])
{
    for (int i = 0; i < CC_MAX_SEGMENTS; i++)
        if (l->slot[i].used && memcmp(l->slot[i].s.id, id, 8) == 0) {
            l->slot[i].used = l->slot[i].active = 0;
            l->count--;
        }
}

void cc_seglib_reset(cc_seglib_t *l)
{
    for (int i = 0; i < CC_MAX_SEGMENTS; i++)
        l->slot[i].active = 0;
}

/* ------------------------------------------------------------------ matcher */
/* Is the gate at g, direction d, crossed between p0 and p1? f gets the fraction of the step. */
static int crossed(const float g[2], const float d[2], const float p0[2], const float p1[2], const float *move,
                   float *f)
{
    float a = (p0[0] - g[0]) * d[0] + (p0[1] - g[1]) * d[1];
    float b = (p1[0] - g[0]) * d[0] + (p1[1] - g[1]) * d[1];
    if (!(a < 0 && b >= 0))
        return 0;
    float t = -a / (b - a);
    float dx = p1[0] - p0[0], dy = p1[1] - p0[1];
    float cx = p0[0] + t * dx - g[0], cy = p0[1] + t * dy - g[1];
    if (cx * cx + cy * cy > GATE_M * GATE_M)
        return 0;
    /* going its way, by this step or by the heading: slowly, one step is mostly noise */
    if (b - a < GATE_COS * hypotf(dx, dy) &&
        (!move || move[0] * d[0] + move[1] * d[1] < GATE_COS * hypotf(move[0], move[1])))
        return 0;
    *f = t;
    return 1;
}

/* Cheap rejection, which is all most segments cost in a second: a crossing point within GATE_M of the
   gate on the step means the new fix is within GATE_M plus the step of it, along each axis. */
static int near_gate(float gx, float gy, const float p0[2], const float p1[2])
{
    return fabsf(p1[1] - gy) <= GATE_M + fabsf(p1[1] - p0[1]) && fabsf(p1[0] - gx) <= GATE_M + fabsf(p1[0] - p0[0]);
}

static void project(const cc_segment_t *s, int32_t lat, int32_t lon, float p[2])
{
    p[0] = (float)((int64_t)lon - s->lon0) * s->kx;
    p[1] = (float)((int64_t)lat - s->lat0) * M_PER_E7;
}

/* Where along the line the rider is now, given where they were. Each piece offers its nearest point;
   distance, how far that is from the last position, and running against the rider's way (move, NULL when
   not known) all count against it. On a road ridden out and back two places are near every fix, and this
   is what tells them apart. Returns 0 if nothing is within LINE_M. */
static int locate_rider(const cc_seg_slot_t *g, const float p[2], const float *move, uint32_t dt, float *pos)
{
    const cc_segment_t *s = &g->s;
    float lo = g->pos - WINDOW_BACK_M, hi = g->pos + WINDOW_AHEAD_M + WINDOW_MPS * (float)dt / 1000.0f;
    float best = 1e9f;
    for (int i = 0; i + 1 < s->npts; i++) {
        float c0 = s->cum[i], len = s->cum[i + 1] - c0;
        if (s->cum[i + 1] < lo || len <= 0)
            continue;
        if (c0 > hi)
            break;
        float dx = s->x[i + 1] - s->x[i], dy = s->y[i + 1] - s->y[i];
        float t = ((p[0] - s->x[i]) * dx + (p[1] - s->y[i]) * dy) / (len * len);
        float tlo = (lo - c0) / len, thi = (hi - c0) / len;
        if (t < 0) t = 0;
        if (t < tlo) t = tlo;
        if (t > 1) t = 1;
        if (t > thi) t = thi;
        float d = hypotf(s->x[i] + t * dx - p[0], s->y[i] + t * dy - p[1]);
        if (d > LINE_M)
            continue;
        float at = c0 + t * len;
        float score = d + fabsf(at - g->pos) / JUMP_DIV;
        if (move && dx * move[0] + dy * move[1] < 0)
            score += WRONG_WAY_M;
        if (score < best) {
            best = score;
            *pos = at;
        }
    }
    return best < 1e9f;
}

static uint16_t tenths(uint32_t ms)
{
    uint32_t v = (ms + 50u) / 100u;
    return (uint16_t)(v > 65535u ? 65535u : v);
}

/* The points passed going from (from_m, from_ms) to (to_m, to_ms) get their times. */
static void trace_to(cc_seg_slot_t *g, float from_m, uint32_t from_ms, float to_m, uint32_t to_ms)
{
    const cc_segment_t *s = &g->s;
    for (int i = 1; i < s->npts; i++) {
        if (s->cum[i] <= from_m)
            continue;
        if (s->cum[i] > to_m)
            break;
        float f = to_m > from_m ? (s->cum[i] - from_m) / (to_m - from_m) : 1.0f;
        g->trace[i] = tenths(from_ms + (uint32_t)lroundf(f * (float)(to_ms - from_ms)) - g->start_ms);
    }
}

static void emit(cc_seg_event_t *ev, int max, int *n, const cc_seg_event_t *e)
{
    if (*n < max)
        ev[(*n)++] = *e;
}

static void finish(cc_seg_slot_t *g, int slot, uint32_t end_ms, cc_seg_event_t *ev, int max, int *n)
{
    cc_segment_t *s = &g->s;
    uint32_t dur = end_ms - g->start_ms;
    cc_seg_event_t e = {CC_SEG_EV_FINISH, slot, g->start_ms, dur, 0, 0};
    uint32_t best_ds = s->has & CC_SG_HAS_BEST ? s->best[s->npts - 1] : 0;
    if (best_ds) {
        e.had_best = 1;
        e.delta_ms = (int32_t)dur - (int32_t)(best_ds * 100u);
    }
    /* A better time is kept in RAM until the phone sends a new object (PROTOCOL-EXT 2) */
    if (dur <= CC_SG_MAX_BEST_MS && tenths(dur) > 0 && (!best_ds || tenths(dur) < best_ds)) {
        for (int i = 1; i < s->npts; i++) /* the last metres, not reached before the gate */
            if (s->cum[i] > g->pos_max || i == s->npts - 1)
                g->trace[i] = tenths(dur);
        memcpy(s->best, g->trace, sizeof s->best);
        s->has |= CC_SG_HAS_BEST;
    }
    g->active = 0;
    emit(ev, max, n, &e);
}

static void follow(cc_seg_slot_t *g, int slot, uint32_t t, uint32_t t0, const float p0[2], const float p1[2],
                   const float *move, cc_seg_event_t *ev, int max, int *n)
{
    const cc_segment_t *s = &g->s;
    uint32_t dt = t - t0;
    float pos = 0;
    if (locate_rider(g, p1, move, dt, &pos)) {
        if (pos > g->pos_max) {
            trace_to(g, g->pos_max, g->on_ms, pos, t);
            g->pos_max = pos;
        }
        g->pos = pos;
        g->on_ms = t;
        if (g->pos_max >= g->grow_pos + GROW_M) {
            g->grow_pos = g->pos_max;
            g->grow_ms = t;
        }
    }
    float f;
    const float end[2] = {s->x[s->npts - 1], s->y[s->npts - 1]};
    if (dt <= STEP_MAX_MS && g->pos_max >= length(s) - END_MARGIN_M && near_gate(end[0], end[1], p0, p1) &&
        crossed(end, g->de, p0, p1, move, &f))
        finish(g, slot, t0 + (uint32_t)lroundf(f * (float)dt), ev, max, n);
    else if (t - g->on_ms >= OFF_MS || g->pos < g->pos_max - TURNED_BACK_M || t - g->grow_ms >= GROW_MS)
        g->active = 0;
}

int cc_seglib_step(cc_seglib_t *l, uint32_t t_ms, int fix_ok, int32_t lat_e7, int32_t lon_e7, int may_start,
                   cc_seg_event_t *ev, int max)
{
    int n = 0;
    if (!fix_ok) {
        for (int i = 0; i < CC_MAX_SEGMENTS; i++) {
            cc_seg_slot_t *g = &l->slot[i];
            if (g->active && cc_ms_since(t_ms, g->on_ms) >= (int64_t)OFF_MS)
                g->active = 0;
        }
        return 0;
    }
    if (!l->prev_have) {
        l->from_lat = lat_e7;
        l->from_lon = lon_e7;
        l->head_lat = l->head_lon = 0;
    }
    float dy = (float)((int64_t)lat_e7 - l->from_lat) * M_PER_E7;
    float dx = (float)((int64_t)lon_e7 - l->from_lon) * M_PER_E7 * cosf((float)lat_e7 * 1.7453293e-9f);
    if (hypotf(dx, dy) >= HEAD_M) {
        l->head_lat = (int32_t)((int64_t)lat_e7 - l->from_lat);
        l->head_lon = (int32_t)((int64_t)lon_e7 - l->from_lon);
        l->from_lat = lat_e7;
        l->from_lon = lon_e7;
    }
    for (int i = 0; l->prev_have && i < CC_MAX_SEGMENTS; i++) {
        cc_seg_slot_t *g = &l->slot[i];
        if (!g->used)
            continue;
        uint32_t t0 = l->prev_ms, dt = t_ms - t0;
        if (!g->active && (dt > STEP_MAX_MS || !may_start))
            continue;
        float p0[2], p1[2], f;
        project(&g->s, lat_e7, lon_e7, p1);
        project(&g->s, l->prev_lat, l->prev_lon, p0);
        const float move[2] = {(float)l->head_lon * g->s.kx, (float)l->head_lat * M_PER_E7};
        const float *way = l->head_lat || l->head_lon ? move : NULL;
        if (g->active)
            follow(g, i, t_ms, t0, p0, p1, way, ev, max, &n);
        /* point 0 is the origin; a finished or abandoned one can restart in the same step (a circuit) */
        const float origin[2] = {0, 0};
        if (!g->active && may_start && dt <= STEP_MAX_MS && near_gate(0, 0, p0, p1) &&
            crossed(origin, g->ds, p0, p1, way, &f)) {
            g->active = 1;
            g->start_ms = t0 + (uint32_t)lroundf(f * (float)dt);
            g->on_ms = g->grow_ms = t_ms;
            g->pos = g->pos_max = g->grow_pos = 0;
            memset(g->trace, 0, sizeof g->trace);
            cc_seg_event_t e = {CC_SEG_EV_START, i, g->start_ms, 0, 0, 0};
            emit(ev, max, &n, &e);
        }
    }
    l->prev_have = 1;
    l->prev_ms = t_ms;
    l->prev_lat = lat_e7;
    l->prev_lon = lon_e7;
    return n;
}

/* ------------------------------------------------------------------ what to show */
/* The point index and fraction at a distance along the line. */
static int locate(const cc_segment_t *s, float m, float *f)
{
    int i = 0;
    while (i + 2 < s->npts && s->cum[i + 1] < m)
        i++;
    float len = s->cum[i + 1] - s->cum[i];
    float v = len > 0 ? (m - s->cum[i]) / len : 0;
    *f = v < 0 ? 0 : v > 1 ? 1 : v;
    return i;
}

int cc_segment_profile(const cc_segment_t *s, float *out, int n)
{
    if (!(s->has & CC_SG_HAS_ELE))
        return 0;
    for (int k = 0; k < n; k++) {
        float f;
        int i = locate(s, length(s) * (float)k / (float)(n - 1), &f);
        out[k] = ((float)s->ele[i] + f * (float)(s->ele[i + 1] - s->ele[i])) / 10.0f;
    }
    return n;
}

static int shown(const cc_seglib_t *l)
{
    int last = -1;
    for (int i = 0; i < CC_MAX_SEGMENTS; i++)
        if (l->slot[i].active &&
            (last < 0 || (int32_t)(l->slot[i].start_ms - l->slot[last].start_ms) > 0))
            last = i;
    if (last < 0 || l->slot[last].s.kind == CC_SG_CLIMB)
        return last;
    int climb = -1;
    for (int i = 0; i < CC_MAX_SEGMENTS; i++)
        if (l->slot[i].active && l->slot[i].s.kind == CC_SG_CLIMB &&
            l->slot[last].start_ms - l->slot[i].start_ms < 1000u &&
            (climb < 0 || (int32_t)(l->slot[i].start_ms - l->slot[climb].start_ms) > 0))
            climb = i;
    return climb >= 0 ? climb : last;
}

int cc_seglib_status(const cc_seglib_t *l, uint32_t now_ms, cc_seg_status_t *o)
{
    int k = shown(l);
    if (k < 0)
        return 0;
    const cc_seg_slot_t *g = &l->slot[k];
    const cc_segment_t *s = &g->s;
    float total = length(s);
    float left = total - g->pos;
    memset(o, 0, sizeof *o);
    o->slot = k;
    o->pos_m = (uint32_t)lroundf(g->pos);
    o->dist_left_m = left > 0 ? (uint32_t)lroundf(left) : 0;
    o->frac = total > 0 ? g->pos / total : 0;
    if (o->frac > 1) o->frac = 1;
    int64_t el = cc_ms_since(now_ms, g->start_ms);
    o->elapsed_s = el > 0 ? (uint32_t)(el / 1000) : 0;
    float f;
    int i = locate(s, g->pos, &f);
    if (s->has & CC_SG_HAS_ELE) {
        /* The share of the climbing still to come, of the object's ascent: summing 20 m samples alone
           would count their noise and disagree with the figure shown before the start. */
        float all = 0, ahead = 0;
        for (int j = 0; j + 1 < s->npts; j++) {
            float up = (float)(s->ele[j + 1] - s->ele[j]);
            if (up <= 0)
                continue;
            all += up;
            ahead += j > i ? up : j == i ? up * (1 - f) : 0;
        }
        o->ascent_left_m = all > 0 ? (uint32_t)lroundf((float)s->ascent_m * ahead / all) : 0;
    }
    if (s->has & CC_SG_HAS_BEST) {
        /* at the last fix on the line: off it, or without one, the gap holds still */
        float best = (float)s->best[i] + f * (float)(s->best[i + 1] - s->best[i]);
        float gap = (float)(g->on_ms - g->start_ms) / 1000.0f - best / 10.0f;
        o->gap_ok = 1;
        o->gap_s = (int32_t)lroundf(gap);
    }
    return 1;
}
