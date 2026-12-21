/* The rider's climbs and segments (QUESTIONS Q61): the CG1 object and the matching rules of
 * docs/PROTOCOL-EXT.md 3, on synthetic tracks in metres and on the fixtures both ends read. */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cc700/nav.h"
#include "cc700/segment.h"
#include "cc700/util.h"
#include "cc700/workout.h"
#include "unity.h"

#define K_M 0.0111319491
#define LAT0 (-320000000)
#define LON0 1160000000
#define T0 1000370u

static cc_seglib_t *lib;
static cc_segment_t dec;
static uint8_t obj[CC_SG_MAX_BYTES + 64];

void setUp(void)
{
    lib = calloc(1, sizeof *lib);
    cc_seglib_init(lib);
}
void tearDown(void) { free(lib); }

/* ------------------------------------------------------------------ tracks: metres east and north */
typedef struct { float x, y; } pt_t;

static void geo(pt_t p, int32_t *lat, int32_t *lon)
{
    *lat = LAT0 + (int32_t)lround(p.y / K_M);
    *lon = LON0 + (int32_t)lround(p.x / K_M / cos(LAT0 / 1e7 * 3.14159265358979323846 / 180));
}

/* The point d metres along a polyline; returns 0 past its end. */
static int along(const pt_t *p, int n, double d, pt_t *out)
{
    for (int i = 0; i + 1 < n; i++) {
        double l = hypot(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y);
        if (d <= l && l > 0) {
            out->x = (float)(p[i].x + (p[i + 1].x - p[i].x) * d / l);
            out->y = (float)(p[i].y + (p[i + 1].y - p[i].y) * d / l);
            return 1;
        }
        d -= l;
    }
    *out = p[n - 1];
    return 0;
}

/* A CG1 object with points every 20 m along the path. best_ms: a best effort at a steady speed, 0 none. */
static size_t make_obj(const char *name, int kind, const pt_t *path, int n, uint32_t best_ms, int ele)
{
    static int32_t lat[CC_SG_MAX_PTS], lon[CC_SG_MAX_PTS];
    static int16_t e[CC_SG_MAX_PTS];
    static uint16_t best[CC_SG_MAX_PTS];
    int np = 0, more = 1;
    double total = 0;
    for (int i = 0; i + 1 < n; i++)
        total += hypot(path[i + 1].x - path[i].x, path[i + 1].y - path[i].y);
    for (double d = 0; more && np < CC_SG_MAX_PTS; d += 20) {
        pt_t p;
        more = along(path, n, d, &p) && d < total - 1;
        if (!more)
            p = path[n - 1];
        geo(p, &lat[np], &lon[np]);
        double done = more ? d : total;
        e[np] = (int16_t)(100 + done * 0.5); /* 5 % */
        best[np] = (uint16_t)lround(best_ms / 100.0 * done / total);
        np++;
    }
    return cc_cg1_encode(name, (uint8_t)kind, lat, lon, (uint16_t)np, (uint32_t)lround(total),
                         (uint16_t)lround(total * 0.05), 50, best_ms ? 1793000000u : 0, ele ? e : NULL,
                         best_ms ? best : NULL, obj, sizeof obj);
}

static void add(const char *name, int kind, const pt_t *path, int n, uint32_t best_ms)
{
    size_t len = make_obj(name, kind, path, n, best_ms, 1);
    TEST_ASSERT_GREATER_THAN(0, len);
    TEST_ASSERT_EQUAL_INT(0, cc_seglib_add(lib, obj, len));
}

/* ------------------------------------------------------------------ what happened */
typedef struct { int slot; uint32_t start_ms, dur_ms; int had_best; int32_t delta_ms; } effort_t;
static effort_t efforts[32];
static int n_efforts, n_starts;
static uint32_t t_now;
static int may_start;
static int32_t rec_gap[2000];
static int n_gap;

static void begin(void)
{
    n_efforts = n_starts = n_gap = 0;
    t_now = T0 - 1000;
    may_start = 1;
}

static void one(uint32_t t, int ok, int32_t lat, int32_t lon)
{
    cc_seg_event_t ev[8];
    int n = cc_seglib_step(lib, t, ok, lat, lon, may_start, ev, 8);
    for (int i = 0; i < n; i++) {
        if (ev[i].type == CC_SEG_EV_START)
            n_starts++;
        else if (n_efforts < 32)
            efforts[n_efforts++] = (effort_t){ev[i].slot, ev[i].start_ms, ev[i].duration_ms, ev[i].had_best, ev[i].delta_ms};
    }
    cc_seg_status_t st;
    if (cc_seglib_status(lib, t, &st) && st.gap_ok && n_gap < 2000)
        rec_gap[n_gap++] = st.gap_s;
}

static void fix_at(pt_t p)
{
    int32_t lat, lon;
    geo(p, &lat, &lon);
    t_now += 1000;
    one(t_now, 1, lat, lon);
}

/* Seconds without a fix, while the rider moves on unseen. */
static void lost(int secs)
{
    for (int i = 0; i < secs; i++) {
        t_now += 1000;
        one(t_now, 0, 0, 0);
    }
}

/* Rides the path at v m/s with a fix a second, fixes [lose_a, lose_b) missing; noise in metres. */
static void ride_gap(const pt_t *path, int n, double v, double noise, int lose_a, int lose_b)
{
    unsigned r = 1;
    int i = 0, more = 1;
    for (double d = 0; more; d += v, i++) {
        pt_t p;
        more = along(path, n, d, &p);
        if (i >= lose_a && i < lose_b) {
            lost(1);
            continue;
        }
        if (noise > 0) { /* uniform in +-noise on each axis */
            r = r * 1103515245u + 12345u;
            p.x += (float)(noise * ((double)((r >> 16) % 2001) - 1000) / 1000);
            r = r * 1103515245u + 12345u;
            p.y += (float)(noise * ((double)((r >> 16) % 2001) - 1000) / 1000);
        }
        fix_at(p);
    }
}

static void ride(const pt_t *path, int n, double v) { ride_gap(path, n, v, 0, 0, 0); }

static int active(void)
{
    cc_seg_status_t st;
    return cc_seglib_status(lib, t_now, &st);
}

#define N(a) ((int)(sizeof(a) / sizeof(a)[0]))
static const pt_t LINE[] = {{0, 0}, {0, 1200}};
static const pt_t THRU[] = {{0, -200}, {0, 1400}};

/* ------------------------------------------------------------------ codec */
static size_t good_len;
static uint8_t good[CC_SG_MAX_BYTES];

static cc_cg1_err_t mutated(int at, int val)
{
    static uint8_t b[CC_SG_MAX_BYTES];
    memcpy(b, good, good_len);
    b[at] = (uint8_t)val;
    cc_object_id(b, good_len, b + 4); /* so that the check meant to fail is the one that does */
    return cc_cg1_decode(b, good_len, &dec);
}

static void test_codec_round_trip(void)
{
    size_t len = make_obj("Zig Zag climb", CC_SG_CLIMB, LINE, 2, 150000, 1);
    TEST_ASSERT_EQUAL_INT(CC_CG1_OK, cc_cg1_decode(obj, len, &dec));
    TEST_ASSERT_EQUAL_STRING("Zig Zag climb", dec.name);
    TEST_ASSERT_EQUAL_INT(CC_SG_CLIMB, dec.kind);
    TEST_ASSERT_EQUAL_INT(CC_SG_HAS_ELE | CC_SG_HAS_BEST, dec.has);
    TEST_ASSERT_EQUAL_INT(61, dec.npts);
    TEST_ASSERT_EQUAL_UINT32(1200, dec.length_m);
    TEST_ASSERT_EQUAL_UINT16(60, dec.ascent_m);
    TEST_ASSERT_EQUAL_INT16(50, dec.avg_x10);
    TEST_ASSERT_EQUAL_UINT32(1793000000u, dec.best_date);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 1200, dec.cum[60]);
    TEST_ASSERT_EQUAL_UINT16(1500, dec.best[60]);
    TEST_ASSERT_EQUAL_INT16(700, dec.ele[60]);
    /* without the optional sections */
    len = make_obj("A", CC_SG_SEGMENT, LINE, 2, 0, 0);
    TEST_ASSERT_EQUAL_INT(CC_CG1_OK, cc_cg1_decode(obj, len, &dec));
    TEST_ASSERT_EQUAL_INT(0, dec.has);
    TEST_ASSERT_EQUAL_size_t(29 + 1 + len - 30, len);
    /* the largest: 256 points, 40 characters, both sections, well inside 4096 bytes */
    static const pt_t LONG[] = {{0, 0}, {0, 5100}};
    len = make_obj("0123456789012345678901234567890123456789", CC_SG_SEGMENT, LONG, 2, 600000, 1);
    TEST_ASSERT_EQUAL_INT(CC_CG1_OK, cc_cg1_decode(obj, len, &dec));
    TEST_ASSERT_EQUAL_INT(256, dec.npts);
    TEST_ASSERT_LESS_OR_EQUAL(CC_SG_MAX_BYTES, len);
}

static void test_codec_rejections(void)
{
    good_len = make_obj("Hill", CC_SG_SEGMENT, LINE, 2, 150000, 1);
    memcpy(good, obj, good_len);
    TEST_ASSERT_EQUAL_INT(CC_CG1_OK, cc_cg1_decode(good, good_len, &dec));
    TEST_ASSERT_EQUAL_INT(CC_CG1_TOO_BIG, cc_cg1_decode(good, CC_SG_MAX_BYTES + 1, &dec));
    for (size_t n = 0; n < good_len; n++) /* cut anywhere */
        TEST_ASSERT_NOT_EQUAL(CC_CG1_OK, cc_cg1_decode(good, n, &dec));
    TEST_ASSERT_EQUAL_INT(CC_CG1_MAGIC, mutated(0, 'X'));
    TEST_ASSERT_EQUAL_INT(CC_CG1_MAGIC, mutated(1, 'R'));
    TEST_ASSERT_EQUAL_INT(CC_CG1_VERSION, mutated(2, 2));
    TEST_ASSERT_EQUAL_INT(CC_CG1_FLAGS, mutated(3, 1));
    TEST_ASSERT_EQUAL_INT(CC_CG1_KIND, mutated(12, 0));
    TEST_ASSERT_EQUAL_INT(CC_CG1_KIND, mutated(12, 3));
    TEST_ASSERT_EQUAL_INT(CC_CG1_HAS, mutated(13, 7));
    TEST_ASSERT_EQUAL_INT(CC_CG1_COUNTS, mutated(14, 1));   /* npts 1 */
    TEST_ASSERT_EQUAL_INT(CC_CG1_COUNTS, mutated(15, 1));   /* npts 317 */
    TEST_ASSERT_EQUAL_INT(CC_CG1_LENGTH, mutated(18, 1));   /* length over 65535 */
    static uint8_t b[CC_SG_MAX_BYTES + 1];
    memcpy(b, good, good_len);
    cc_put_u32(b + 16, 49);
    cc_object_id(b, good_len, b + 4);
    TEST_ASSERT_EQUAL_INT(CC_CG1_LENGTH, cc_cg1_decode(b, good_len, &dec));
    TEST_ASSERT_EQUAL_INT(CC_CG1_NAME, mutated(28, 0));
    TEST_ASSERT_EQUAL_INT(CC_CG1_NAME, mutated(28, 41));
    TEST_ASSERT_EQUAL_INT(CC_CG1_NAME, mutated(29, 0x1F));
    TEST_ASSERT_EQUAL_INT(CC_CG1_NAME, mutated(29, 0x7F));
    TEST_ASSERT_EQUAL_INT(CC_CG1_COORD, mutated(29 + 4 + 3, 0x7F)); /* latitude of the first point */
    /* an overlong varint in the first delta */
    memcpy(b, good, good_len);
    memset(b + 29 + 4 + 8, 0x80, 10);
    cc_object_id(b, good_len, b + 4);
    TEST_ASSERT_EQUAL_INT(CC_CG1_VARINT, cc_cg1_decode(b, good_len, &dec));
    /* best times: the first not 0, going backwards, the last 0 */
    int best = (int)good_len - 2 * 61;
    TEST_ASSERT_EQUAL_INT(CC_CG1_BEST, mutated(best, 1));
    TEST_ASSERT_EQUAL_INT(CC_CG1_BEST, mutated(best + 2 * 30 + 1, 0));
    memcpy(b, good, good_len);
    memset(b + best, 0, 2 * 61);
    cc_object_id(b, good_len, b + 4);
    TEST_ASSERT_EQUAL_INT(CC_CG1_BEST, cc_cg1_decode(b, good_len, &dec));
    memcpy(b, good, good_len);
    b[good_len] = 0;
    cc_object_id(b, good_len + 1, b + 4);
    TEST_ASSERT_EQUAL_INT(CC_CG1_TRAILING, cc_cg1_decode(b, good_len + 1, &dec));
    memcpy(b, good, good_len);
    b[4] ^= 1;
    TEST_ASSERT_EQUAL_INT(CC_CG1_ID, cc_cg1_decode(b, good_len, &dec));
    TEST_ASSERT_EQUAL_INT(-1, cc_seglib_add(lib, b, good_len));
    TEST_ASSERT_EQUAL_INT(0, lib->count);
}

/* ------------------------------------------------------------------ matcher */
static void test_straight_times_between_fixes(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    begin();
    ride(THRU, 2, 7.3);
    TEST_ASSERT_EQUAL_INT(1, n_starts);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    TEST_ASSERT_UINT32_WITHIN(200, T0 + (uint32_t)lround(200 / 7.3 * 1000), efforts[0].start_ms);
    TEST_ASSERT_UINT32_WITHIN(200, (uint32_t)lround(1200 / 7.3 * 1000), efforts[0].dur_ms);
    TEST_ASSERT_FALSE(efforts[0].had_best);
    TEST_ASSERT_FALSE(active());
}

static const pt_t BEND[] = {{0, 0}, {0, 400}, {300, 700}, {300, 760}, {0, 1000}, {-50, 1500}};
static const pt_t BEND_RIDE[] = {{0, -200}, {0, 0}, {0, 400}, {300, 700}, {300, 760}, {0, 1000}, {-50, 1500}, {-80, 1800}};

static double path_len(const pt_t *p, int n)
{
    double t = 0;
    for (int i = 0; i + 1 < n; i++) t += hypot(p[i + 1].x - p[i].x, p[i + 1].y - p[i].y);
    return t;
}

static void test_curved_and_noisy(void)
{
    add("Bends", CC_SG_SEGMENT, BEND, N(BEND), 0);
    begin();
    ride(BEND_RIDE, N(BEND_RIDE), 8.1);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    TEST_ASSERT_UINT32_WITHIN(600, (uint32_t)lround(path_len(BEND, N(BEND)) / 8.1 * 1000), efforts[0].dur_ms);
    begin();
    cc_seglib_reset(lib);
    lib->prev_have = 0;
    ride_gap(BEND_RIDE, N(BEND_RIDE), 8.1, 4, 0, 0);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    TEST_ASSERT_UINT32_WITHIN(2000, (uint32_t)lround(path_len(BEND, N(BEND)) / 8.1 * 1000), efforts[0].dur_ms);
}

static void test_hill_repeats(void)
{
    static const pt_t laps[] = {{0, -200}, {0, 1400}, {0, -200}, {0, 1400}, {0, -200}, {0, 1400}};
    add("Line", CC_SG_CLIMB, LINE, 2, 0);
    begin();
    ride(laps, N(laps), 9);
    TEST_ASSERT_EQUAL_INT(3, n_efforts);
    TEST_ASSERT_TRUE(efforts[1].had_best); /* against the first, held in RAM */
    TEST_ASSERT_UINT32_WITHIN(200, 133333, efforts[2].dur_ms);
}

static void test_return_leg_does_not_start(void)
{
    static const pt_t back[] = {{0, 1400}, {0, -200}};
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    begin();
    ride(back, 2, 9);
    TEST_ASSERT_EQUAL_INT(0, n_starts);
    TEST_ASSERT_EQUAL_INT(0, n_efforts);
}

/* A line with a spur out and back along the same road: both legs are equally near every fix, so the
   way the rider is going says which one he is on. */
static void test_spur_on_the_same_road(void)
{
    static const pt_t spur[] = {{0, 0}, {0, 200}, {103, 200}, {0, 200}, {0, 500}};
    static const pt_t ride_[] = {{0, -100}, {0, 200}, {103, 200}, {0, 200}, {0, 700}};
    add("Spur", CC_SG_SEGMENT, spur, N(spur), 0);
    for (int noisy = 0; noisy < 2; noisy++)
        for (int v = 3; v <= 11; v += 2) {
            begin();
            cc_seglib_reset(lib);
            lib->prev_have = 0;
            ride_gap(ride_, N(ride_), v + 0.3, noisy ? 3 : 0, 0, 0);
            TEST_ASSERT_EQUAL_INT(1, n_efforts);
        }
}

static void test_gate_width_and_angle(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    static const pt_t beside40[] = {{40, -200}, {40, 1400}};
    begin();
    ride(beside40, 2, 8);
    TEST_ASSERT_EQUAL_INT(0, n_starts);
    static const pt_t beside20[] = {{20, -200}, {20, 1400}};
    lib->prev_have = 0;
    begin();
    ride(beside20, 2, 8);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    /* 75 degrees across the start: no. 40 degrees joining it: yes */
    static const pt_t cross[] = {{-290, -78}, {290, 78}};
    lib->prev_have = 0;
    begin();
    ride(cross, 2, 8);
    TEST_ASSERT_EQUAL_INT(0, n_starts);
    static const pt_t join[] = {{-129, -153}, {0, 0}, {0, 1400}};
    lib->prev_have = 0;
    cc_seglib_reset(lib);
    begin();
    ride(join, 3, 8);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
}

static void test_gps_gaps(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    begin(); /* the start is crossed at fix 25 */
    ride_gap(THRU, 2, 8, 0, 21, 29);
    TEST_ASSERT_EQUAL_INT(0, n_starts);
    begin();
    lib->prev_have = 0;
    ride_gap(THRU, 2, 8, 0, 80, 86); /* 6 s in the middle: still counts */
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    begin();
    lib->prev_have = 0;
    ride_gap(THRU, 2, 8, 0, 80, 92); /* 12 s: abandoned */
    TEST_ASSERT_EQUAL_INT(1, n_starts);
    TEST_ASSERT_EQUAL_INT(0, n_efforts);
}

static void test_stop_inside_counts(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    begin();
    static const pt_t a[] = {{0, -200}, {0, 600}}, b[] = {{0, 608}, {0, 1400}};
    ride(a, 2, 8);
    may_start = 0; /* auto-paused: still timed */
    for (int i = 0; i < 60; i++)
        fix_at((pt_t){0, 600});
    may_start = 1;
    ride(b, 2, 8);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    TEST_ASSERT_UINT32_WITHIN(400, 211000, efforts[0].dur_ms); /* the last fix of the first leg repeats */
}

static void test_leaving_the_line(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    static const pt_t brief[] = {{0, -200}, {0, 500}, {60, 520}, {60, 545}, {0, 565}, {0, 1400}};
    begin();
    ride(brief, N(brief), 8);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    static const pt_t away[] = {{0, -200}, {0, 500}, {60, 520}, {60, 620}, {0, 640}, {0, 1400}};
    lib->prev_have = 0;
    begin();
    ride(away, N(away), 8); /* over 10 s more than 40 m off */
    TEST_ASSERT_EQUAL_INT(1, n_starts);
    TEST_ASSERT_EQUAL_INT(0, n_efforts);
}

static void test_turning_back(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    static const pt_t out[] = {{0, -200}, {0, 700}, {0, 590}};
    begin();
    ride(out, 3, 8);
    TEST_ASSERT_FALSE(active()); /* 100 m back from the furthest point */
    static const pt_t again[] = {{0, 590}, {0, -200}, {0, 1400}};
    ride(again, 3, 8);
    TEST_ASSERT_EQUAL_INT(2, n_starts);
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
}

static void test_no_progress_for_ten_minutes(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    begin();
    static const pt_t a[] = {{0, -200}, {0, 600}};
    ride(a, 2, 8);
    for (int i = 0; i < 590; i++)
        fix_at((pt_t){0, 600});
    TEST_ASSERT_TRUE(active());
    for (int i = 0; i < 20; i++)
        fix_at((pt_t){0, 600});
    TEST_ASSERT_FALSE(active());
}

static void test_cut_short(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    static const pt_t off[] = {{0, -200}, {0, 1050}, {400, 1050}};
    begin();
    ride(off, 3, 8);
    TEST_ASSERT_EQUAL_INT(1, n_starts);
    TEST_ASSERT_EQUAL_INT(0, n_efforts);
    TEST_ASSERT_FALSE(active());
}

static void test_two_at_once(void)
{
    static const pt_t inner[] = {{0, 300}, {0, 800}};
    add("Long", CC_SG_SEGMENT, LINE, 2, 0);
    add("Inner", CC_SG_SEGMENT, inner, 2, 0);
    begin();
    static const pt_t a[] = {{0, -200}, {0, 200}}, b[] = {{0, 208}, {0, 500}}, c[] = {{0, 508}, {0, 1000}};
    cc_seg_status_t st;
    ride(a, 2, 8);
    TEST_ASSERT_TRUE(cc_seglib_status(lib, t_now, &st));
    TEST_ASSERT_EQUAL_STRING("Long", lib->slot[st.slot].s.name);
    ride(b, 2, 8);
    TEST_ASSERT_TRUE(cc_seglib_status(lib, t_now, &st));
    TEST_ASSERT_EQUAL_STRING("Inner", lib->slot[st.slot].s.name); /* the one that started last */
    ride(c, 2, 8);
    TEST_ASSERT_TRUE(cc_seglib_status(lib, t_now, &st));
    TEST_ASSERT_EQUAL_STRING("Long", lib->slot[st.slot].s.name);
    static const pt_t d[] = {{0, 1008}, {0, 1400}};
    ride(d, 2, 8);
    TEST_ASSERT_EQUAL_INT(2, n_efforts);
}

static void test_climb_wins_the_same_second(void)
{
    static const pt_t shorter[] = {{0, 0}, {0, 600}};
    add("A climb", CC_SG_CLIMB, LINE, 2, 0);
    add("A segment", CC_SG_SEGMENT, shorter, 2, 0);
    begin();
    static const pt_t a[] = {{0, -100}, {0, 100}};
    ride(a, 2, 8);
    cc_seg_status_t st;
    TEST_ASSERT_EQUAL_INT(2, n_starts);
    TEST_ASSERT_TRUE(cc_seglib_status(lib, t_now, &st));
    TEST_ASSERT_EQUAL_STRING("A climb", lib->slot[st.slot].s.name);
}

static void test_gap_sign_and_better_best(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 150000); /* 8 m/s */
    begin();
    ride(THRU, 2, 10); /* faster: ahead, negative, and growing */
    TEST_ASSERT_EQUAL_INT(1, n_efforts);
    TEST_ASSERT_TRUE(efforts[0].had_best);
    TEST_ASSERT_INT32_WITHIN(300, -30000, efforts[0].delta_ms);
    TEST_ASSERT_INT32_WITHIN(2, -30, rec_gap[n_gap - 1]);
    TEST_ASSERT_INT32_WITHIN(2, -15, rec_gap[n_gap / 2]);
    TEST_ASSERT_UINT16_WITHIN(3, 1200, lib->slot[0].s.best[60]);
    TEST_ASSERT_UINT16_WITHIN(12, 600, lib->slot[0].s.best[30]); /* the trace at half way */
    begin();
    lib->prev_have = 0;
    ride(THRU, 2, 8); /* slower than the new best: behind, and the best stays */
    TEST_ASSERT_INT32_WITHIN(400, 30000, efforts[0].delta_ms);
    TEST_ASSERT_INT32_WITHIN(2, 30, rec_gap[n_gap - 1]);
    TEST_ASSERT_UINT16_WITHIN(3, 1200, lib->slot[0].s.best[60]);
    /* adding the same object again keeps the RAM best; removing and adding the file's does not */
    size_t len = make_obj("Line", CC_SG_SEGMENT, LINE, 2, 150000, 1);
    TEST_ASSERT_EQUAL_INT(0, cc_seglib_add(lib, obj, len));
    TEST_ASSERT_EQUAL_INT(1, lib->count);
    TEST_ASSERT_UINT16_WITHIN(3, 1200, lib->slot[0].s.best[60]);
    uint8_t id[8];
    memcpy(id, obj + 4, 8);
    cc_seglib_remove(lib, id);
    TEST_ASSERT_EQUAL_INT(0, lib->count);
    TEST_ASSERT_EQUAL_INT(0, cc_seglib_add(lib, obj, len));
    TEST_ASSERT_EQUAL_UINT16(1500, lib->slot[0].s.best[60]);
}

static void test_no_start_unless_allowed_and_reset(void)
{
    add("Line", CC_SG_SEGMENT, LINE, 2, 0);
    begin();
    may_start = 0;
    ride(THRU, 2, 8);
    TEST_ASSERT_EQUAL_INT(0, n_starts);
    may_start = 1;
    lib->prev_have = 0;
    static const pt_t a[] = {{0, -200}, {0, 600}}, b[] = {{0, 608}, {0, 1400}};
    ride(a, 2, 8);
    TEST_ASSERT_TRUE(active());
    cc_seglib_reset(lib);
    ride(b, 2, 8);
    TEST_ASSERT_EQUAL_INT(0, n_efforts);
}

static void test_status_and_profile(void)
{
    add("Line", CC_SG_CLIMB, LINE, 2, 150000);
    begin();
    static const pt_t a[] = {{0, -200}, {0, 600}};
    ride(a, 2, 8);
    cc_seg_status_t st;
    TEST_ASSERT_TRUE(cc_seglib_status(lib, t_now, &st));
    TEST_ASSERT_UINT32_WITHIN(10, 600, st.pos_m);
    TEST_ASSERT_UINT32_WITHIN(10, 600, st.dist_left_m);
    TEST_ASSERT_UINT32_WITHIN(1, 30, st.ascent_left_m);
    TEST_ASSERT_UINT32_WITHIN(1, 75, st.elapsed_s);
    TEST_ASSERT_TRUE(st.gap_ok);
    TEST_ASSERT_INT32_WITHIN(1, 0, st.gap_s);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.5f, st.frac);
    float p[24];
    TEST_ASSERT_EQUAL_INT(24, cc_segment_profile(&lib->slot[st.slot].s, p, 24));
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 10, p[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 70, p[23]);
}

/* ------------------------------------------------------------------ the fixtures both ends read */
static void run_fixture(const char *path, const char *name)
{
    FILE *f = fopen(path, "r");
    TEST_ASSERT_NOT_NULL_MESSAGE(f, name);
    static int32_t lat[CC_SG_MAX_PTS], lon[CC_SG_MAX_PTS];
    int np = 0, built = 0, want = 0;
    unsigned ws[16], wd[16];
    cc_seglib_init(lib);
    begin();
    char line[96];
    while (fgets(line, sizeof line, f)) {
        unsigned t, a_, b_;
        int a, b;
        if (line[0] == 'P') {
            TEST_ASSERT_LESS_THAN_MESSAGE(CC_SG_MAX_PTS, np, name);
            TEST_ASSERT_EQUAL_INT(2, sscanf(line + 1, "%d %d", &a, &b));
            lat[np] = a;
            lon[np++] = b;
            continue;
        }
        if (line[0] == 'E') {
            TEST_ASSERT_EQUAL_INT(2, sscanf(line + 1, "%u %u", &a_, &b_));
            ws[want] = a_;
            wd[want++] = b_;
            continue;
        }
        if (line[0] != 'F' && line[0] != 'N')
            continue;
        if (!built) {
            size_t len = cc_cg1_encode(name, CC_SG_SEGMENT, lat, lon, (uint16_t)np, 1000, 0, 0, 0, NULL, NULL, obj,
                                       sizeof obj);
            TEST_ASSERT_EQUAL_INT_MESSAGE(0, cc_seglib_add(lib, obj, len), name);
            built = 1;
        }
        if (line[0] == 'F') {
            TEST_ASSERT_EQUAL_INT(3, sscanf(line + 1, "%u %d %d", &t, &a, &b));
            one(t, 1, a, b);
        } else {
            TEST_ASSERT_EQUAL_INT(1, sscanf(line + 1, "%u", &t));
            one(t, 0, 0, 0);
        }
    }
    fclose(f);
    TEST_ASSERT_TRUE_MESSAGE(built, name);
    TEST_ASSERT_EQUAL_INT_MESSAGE(want, n_efforts, name);
    for (int i = 0; i < want; i++) {
        TEST_ASSERT_UINT32_WITHIN_MESSAGE(200, ws[i], efforts[i].start_ms, name);
        TEST_ASSERT_UINT32_WITHIN_MESSAGE(200, wd[i], efforts[i].dur_ms, name);
    }
}

static void test_shared_fixtures(void)
{
    DIR *d = opendir("fixtures/segments");
    TEST_ASSERT_NOT_NULL_MESSAGE(d, "fixtures/segments is missing");
    int n = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (l < 4 || strcmp(e->d_name + l - 4, ".txt") != 0)
            continue;
        char path[320];
        snprintf(path, sizeof path, "fixtures/segments/%s", e->d_name);
        run_fixture(path, e->d_name);
        n++;
    }
    closedir(d);
    TEST_ASSERT_GREATER_THAN_MESSAGE(0, n, "no segment fixtures found");
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_codec_round_trip);
    RUN_TEST(test_codec_rejections);
    RUN_TEST(test_straight_times_between_fixes);
    RUN_TEST(test_curved_and_noisy);
    RUN_TEST(test_hill_repeats);
    RUN_TEST(test_return_leg_does_not_start);
    RUN_TEST(test_spur_on_the_same_road);
    RUN_TEST(test_gate_width_and_angle);
    RUN_TEST(test_gps_gaps);
    RUN_TEST(test_stop_inside_counts);
    RUN_TEST(test_leaving_the_line);
    RUN_TEST(test_turning_back);
    RUN_TEST(test_no_progress_for_ten_minutes);
    RUN_TEST(test_cut_short);
    RUN_TEST(test_two_at_once);
    RUN_TEST(test_climb_wins_the_same_second);
    RUN_TEST(test_gap_sign_and_better_best);
    RUN_TEST(test_no_start_unless_allowed_and_reset);
    RUN_TEST(test_status_and_profile);
    RUN_TEST(test_shared_fixtures);
    return UNITY_END();
}
