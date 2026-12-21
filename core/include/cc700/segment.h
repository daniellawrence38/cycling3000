/* segment.h: the rider's own climbs and segments (QUESTIONS Q61): the CG1 object, a library of up to
 * CC_MAX_SEGMENTS of them and the matcher of docs/PROTOCOL-EXT.md 3. It knows nothing of the core: the
 * core feeds it fixes and turns its events into banners, and the tests feed it fixes directly.
 * float32 is used for the projection, as for routes. */
#ifndef CC700_SEGMENT_H
#define CC700_SEGMENT_H

#include <stddef.h>
#include <stdint.h>

#include "cc700/provisional.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CC_SG_MAX_PTS 256
#define CC_SG_MAX_BYTES 4096
#define CC_SG_MAX_NAME 40
#define CC_SG_MAX_BEST_MS 6500000u /* a longer effort is not kept as a best: it does not fit a u16 */

enum { CC_SG_CLIMB = 1, CC_SG_SEGMENT = 2 };
enum { CC_SG_HAS_ELE = 1, CC_SG_HAS_BEST = 2 };

/* A decoded object. The points are kept projected to metres about the first one; the unit never needs
 * their coordinates again. */
typedef struct {
    uint8_t id[8];
    uint8_t kind, has;
    uint16_t npts;
    uint32_t length_m;
    uint16_t ascent_m;
    int16_t avg_x10;
    uint32_t best_date;
    char name[CC_SG_MAX_NAME + 1];
    int32_t lat0, lon0;
    float kx;                        /* metres per 1e-7 degree of longitude at lat0 */
    float x[CC_SG_MAX_PTS], y[CC_SG_MAX_PTS], cum[CC_SG_MAX_PTS];
    int16_t ele[CC_SG_MAX_PTS];      /* decimetres, with CC_SG_HAS_ELE */
    uint16_t best[CC_SG_MAX_PTS];    /* 0.1 s from the start, with CC_SG_HAS_BEST */
} cc_segment_t;

typedef enum {
    CC_CG1_OK = 0, CC_CG1_TRUNCATED, CC_CG1_MAGIC, CC_CG1_VERSION, CC_CG1_FLAGS, CC_CG1_KIND, CC_CG1_HAS,
    CC_CG1_COUNTS, CC_CG1_LENGTH, CC_CG1_NAME, CC_CG1_COORD, CC_CG1_VARINT, CC_CG1_BEST, CC_CG1_TRAILING,
    CC_CG1_ID, CC_CG1_TOO_BIG,
} cc_cg1_err_t;

cc_cg1_err_t cc_cg1_decode(const uint8_t *obj, size_t len, cc_segment_t *out);

/* Test and tool helper, as cc_cr1_encode: ele and best may be NULL. Returns the length or 0. */
size_t cc_cg1_encode(const char *name, uint8_t kind, const int32_t *lat, const int32_t *lon, uint16_t npts,
                     uint32_t length_m, uint16_t ascent_m, int16_t avg_x10, uint32_t best_date, const int16_t *ele,
                     const uint16_t *best, uint8_t *out, size_t cap);

/* ------------------------------------------------------------------ library and matcher */
typedef struct {
    cc_segment_t s;
    int used;
    float ds[2], de[2];              /* gate directions; (0, 0) if the points give none */
    int active;
    uint32_t start_ms;
    uint32_t on_ms;                  /* the last fix on the line */
    uint32_t grow_ms;                /* when pos_max last grew by 20 m */
    float pos, pos_max, grow_pos;    /* metres along the line */
    uint16_t trace[CC_SG_MAX_PTS];   /* this effort's time at each point, as best[] */
} cc_seg_slot_t;

/* About 190 KB: the caller allocates it (the unit: PSRAM), never on a stack or in .bss. */
typedef struct {
    cc_seg_slot_t slot[CC_MAX_SEGMENTS];
    int count;
    int prev_have;                   /* the previous usable fix */
    uint32_t prev_ms;
    int32_t prev_lat, prev_lon;
    int32_t from_lat, from_lon;      /* a fix 15 m or more back ... */
    int32_t head_lat, head_lon;      /* ... and the way the rider came from it: GNSS noise does not turn it */
} cc_seglib_t;

void cc_seglib_init(cc_seglib_t *l);
/* Adds one object. Returns 0, or -1 if it does not decode or there is no room. One with an ID already
 * held is left as it is, so its better best from this power-up survives. */
int cc_seglib_add(cc_seglib_t *l, const uint8_t *obj, size_t len);
void cc_seglib_remove(cc_seglib_t *l, const uint8_t id[8]);
/* Discards every effort in progress (START and the end of a ride). */
void cc_seglib_reset(cc_seglib_t *l);

enum { CC_SEG_EV_START = 1, CC_SEG_EV_FINISH };
typedef struct {
    int type, slot;
    uint32_t start_ms;
    uint32_t duration_ms;            /* FINISH only */
    int had_best;                    /* FINISH: there was a best to beat ... */
    int32_t delta_ms;                /* ... and this much slower than it (negative: faster) */
} cc_seg_event_t;

/* One usable fix (fix_ok) with its arrival time, or one second without one. may_start: efforts may begin
 * (the ride is recording). Writes up to max events and returns how many. */
int cc_seglib_step(cc_seglib_t *l, uint32_t t_ms, int fix_ok, int32_t lat_e7, int32_t lon_e7, int may_start,
                   cc_seg_event_t *ev, int max);

/* The effort to show: the one that started last; a climb wins over a segment that started in the same
 * second. */
typedef struct {
    int slot;
    uint32_t pos_m, dist_left_m;
    uint32_t ascent_left_m;          /* with elevation */
    uint32_t elapsed_s;
    int gap_ok;
    int32_t gap_s;                   /* negative: ahead of the best */
    float frac;                      /* 0..1 along the line */
} cc_seg_status_t;
/* Returns 0 if no effort is in progress. */
int cc_seglib_status(const cc_seglib_t *l, uint32_t now_ms, cc_seg_status_t *out);
/* n elevations (m) evenly along the segment. Returns n, or 0 without elevation. n >= 2. */
int cc_segment_profile(const cc_segment_t *s, float *out, int n);

#ifdef __cplusplus
}
#endif
#endif
