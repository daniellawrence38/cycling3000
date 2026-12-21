/* The core with a stored segment and a forecast: two passes of the segment on a ride (banners, the gap to
 * the best), loading and unloading over the link, and the wind in the view (QUESTIONS Q61, Q62). */
#include <math.h>
#include <string.h>

#include "cc700/core.h"
#include "cc700/link.h"
#include "cc700/segment.h"
#include "cc700/util.h"
#include "memfs.h"
#include "unity.h"

#define U0 1793000000u
#define LAT0 (-320000000)
#define LON0 1160000000

static hal_fs_t *fs;
static uint32_t now;
static cc_link_host_t host;
static uint8_t obj[CC_SG_MAX_BYTES];
static size_t obj_len;

static double south_m;          /* the rider's distance north of the segment's start */
static float course;

void setUp(void)
{
    fs = memfs_new();
    now = 1000;
    south_m = -100;
    course = 0;
}
void tearDown(void) { memfs_free(fs); }

static const cc_view_t *V(void) { return cc_view(); }
static int32_t lat_of(double m) { return LAT0 + (int32_t)lround(m / 0.0111319491); }

/* A 400 m climb due north, 20 m of ascent. */
static void make(const char *name, int kind)
{
    static int32_t lat[21], lon[21];
    static int16_t ele[21];
    for (int i = 0; i < 21; i++) {
        lat[i] = lat_of(20.0 * i);
        lon[i] = LON0;
        ele[i] = (int16_t)(1000 + 10 * i);
    }
    obj_len = cc_cg1_encode(name, (uint8_t)kind, lat, lon, 21, 400, 20, 50, 0, ele, NULL, obj, sizeof obj);
    TEST_ASSERT_GREATER_THAN(0, obj_len);
}

static void store(void)
{
    char p[64];
    cc_object_path(p, sizeof p, obj + 4, 3);
    memfs_put(fs, p, obj, (uint32_t)obj_len);
}

/* One second: a fix at the arrival time, moving north (or south) at v m/s. */
static void second_at(double v)
{
    south_m += v;
    hal_gnss_fix_t f = {0};
    f.valid = 1;
    f.lat_e7 = lat_of(south_m);
    f.lon_e7 = LON0;
    f.speed_mps = (float)fabs(v);
    f.course_deg = course;
    now += 1000;
    cc_on_gnss(now, &f);
    for (int i = 0; i < 10; i++)
        cc_tick(now + 100u * (uint32_t)i);
}

static void start(void)
{
    cc_init(fs, now);
    cc_link_host_bind(&host);
    cc_set_utc(now, U0);
}

/* Rides north until the banner changes to one of the segment ones; returns it. */
static const cc_banner_t *until(cc_alert_id_t id, double v)
{
    for (int i = 0; i < 400; i++) {
        second_at(v);
        if (V()->banner.id == id)
            return &V()->banner;
    }
    TEST_FAIL_MESSAGE("the banner never came");
    return NULL;
}

static void test_two_passes(void)
{
    make("Old Mill Rd", CC_SG_CLIMB);
    store();
    start();
    TEST_ASSERT_EQUAL_INT(1, V()->seg.count);
    cc_cmd_start(now);
    const cc_banner_t *b = until(CC_AL_SEGSTART, 8);
    TEST_ASSERT_EQUAL_STRING("OLD MILL RD", b->title);
    TEST_ASSERT_EQUAL_STRING("0.4 km \xC2\xB7 20 m \xC2\xB7 5.0 %", b->sub);
    TEST_ASSERT_EQUAL_STRING("", b->right);
    TEST_ASSERT_EQUAL_UINT32(6000, b->duration_ms);
    for (int i = 0; i < 24; i++)
        second_at(8);
    TEST_ASSERT_TRUE(V()->seg.active);
    TEST_ASSERT_EQUAL_STRING("Old Mill Rd", V()->seg.name);
    TEST_ASSERT_EQUAL_INT(CC_SG_CLIMB, V()->seg.kind);
    TEST_ASSERT_UINT32_WITHIN(10, 200, V()->seg.pos_m);
    TEST_ASSERT_UINT32_WITHIN(10, 200, V()->seg.dist_left_m);
    TEST_ASSERT_TRUE(V()->seg.ele_ok);
    TEST_ASSERT_EQUAL_UINT32(20, V()->seg.ascent_m);
    TEST_ASSERT_UINT32_WITHIN(1, 10, V()->seg.ascent_left_m);
    TEST_ASSERT_EQUAL_INT(24, V()->seg.prof_n);
    TEST_ASSERT_FALSE(V()->seg.gap_ok);
    TEST_ASSERT_FALSE(V()->seg.best_ok);
    b = until(CC_AL_SEGDONE, 8);
    TEST_ASSERT_EQUAL_STRING("0:50", b->title);
    TEST_ASSERT_EQUAL_STRING("First time \xC2\xB7 OLD MILL RD", b->sub);
    TEST_ASSERT_EQUAL_INT(CC_AL_STYLE_PANEL, b->style);
    TEST_ASSERT_EQUAL_UINT32(8000, b->duration_ms);
    TEST_ASSERT_FALSE(V()->seg.active);

    /* back to the bottom, and faster */
    course = 180;
    while (south_m > -100)
        second_at(-12);
    TEST_ASSERT_FALSE(V()->seg.active); /* the way down starts nothing */
    course = 0;
    b = until(CC_AL_SEGSTART, 10);
    TEST_ASSERT_EQUAL_STRING("0:50", b->right);
    for (int i = 0; i < 20; i++)
        second_at(10);
    TEST_ASSERT_TRUE(V()->seg.best_ok);
    TEST_ASSERT_EQUAL_UINT32(50, V()->seg.best_s);
    TEST_ASSERT_TRUE(V()->seg.gap_ok);
    TEST_ASSERT_INT32_WITHIN(1, -5, V()->seg.gap_s);
    b = until(CC_AL_SEGDONE, 10);
    TEST_ASSERT_EQUAL_STRING("0:40", b->title);
    TEST_ASSERT_EQUAL_STRING("10 s faster \xC2\xB7 OLD MILL RD", b->sub);
    TEST_ASSERT_EQUAL_INT(CC_AL_STYLE_GREEN, b->style);

    /* and slower: the better time of this ride is the best */
    course = 180;
    while (south_m > -100)
        second_at(-12);
    course = 0;
    b = until(CC_AL_SEGSTART, 8);
    TEST_ASSERT_EQUAL_STRING("0:40", b->right);
    b = until(CC_AL_SEGDONE, 8);
    TEST_ASSERT_EQUAL_STRING("10 s slower \xC2\xB7 OLD MILL RD", b->sub);
    TEST_ASSERT_EQUAL_INT(CC_AL_STYLE_PANEL, b->style);
}

static void test_only_while_recording(void)
{
    make("Flat", CC_SG_SEGMENT);
    store();
    start();
    for (int i = 0; i < 30; i++) /* across the start while Ready */
        second_at(8);
    TEST_ASSERT_FALSE(V()->seg.active);
    south_m = -20;
    second_at(1); /* a jump back is not a crossing */
    cc_cmd_start(now);
    const cc_banner_t *b = until(CC_AL_SEGSTART, 8);
    TEST_ASSERT_EQUAL_STRING("0.4 km", b->sub);
    TEST_ASSERT_TRUE(V()->seg.active);
    /* the end of the ride discards the effort */
    cc_on_button(now, CC_BTN_R, 1);
    cc_tick(now + 1100);
    cc_on_button(now + 1100, CC_BTN_R, 0);
    cc_cmd_pause_menu_select(now, 0);
    cc_on_button(now, CC_BTN_L, 1);
    cc_on_button(now, CC_BTN_L, 0);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    second_at(8);
    TEST_ASSERT_EQUAL_INT(CC_RS_SUMMARY, V()->state);
    TEST_ASSERT_FALSE(V()->seg.active);
}

static void test_stored_and_deleted_over_the_link(void)
{
    start();
    TEST_ASSERT_EQUAL_INT(0, V()->seg.count);
    make("New", CC_SG_SEGMENT);
    store();
    host.object_stored(host.ctx, 3, obj + 4);
    cc_tick(now + 100);
    TEST_ASSERT_EQUAL_INT(1, V()->seg.count);
    cc_cmd_start(now);
    until(CC_AL_SEGSTART, 8);
    cc_init(fs, now); /* a reboot loads it from the store */
    TEST_ASSERT_EQUAL_INT(1, V()->seg.count);
    char p[64];
    cc_object_path(p, sizeof p, obj + 4, 3);
    fs->remove(fs, p);
    host.object_deleted(host.ctx, 3, obj + 4);
    cc_tick(now + 200);
    TEST_ASSERT_EQUAL_INT(0, V()->seg.count);
}

static void test_wind_in_the_view(void)
{
    start();
    const cc_wind_entry_t e = {0, 200, 300}; /* from the north */
    host.set_wind(host.ctx, U0, 60, 1, &e);
    cc_tick(now + 100);
    TEST_ASSERT_TRUE(V()->wind.ok);
    TEST_ASSERT_FALSE(V()->wind.rel_ok); /* no fix */
    TEST_ASSERT_EQUAL_INT32(200, V()->wind.speed_x10);
    TEST_ASSERT_EQUAL_INT32(300, V()->wind.gust_x10);
    for (int i = 0; i < 5; i++)
        second_at(8);
    TEST_ASSERT_TRUE(V()->wind.rel_ok);
    TEST_ASSERT_EQUAL_INT32(200, V()->wind.head_x10);
    TEST_ASSERT_EQUAL_INT(0, V()->wind.rel_deg);
    /* the course swings through north: 350 and 10 average to north, not south */
    for (int i = 0; i < 6; i++) {
        course = i & 1 ? 350 : 10;
        second_at(8);
        TEST_ASSERT_GREATER_THAN_INT32(195, V()->wind.head_x10);
    }
    /* one wild course moves the arrow only part of the way */
    course = 0;
    for (int i = 0; i < 6; i++)
        second_at(8);
    course = 180;
    second_at(8);
    TEST_ASSERT_GREATER_THAN_INT32(0, V()->wind.head_x10);
    for (int i = 0; i < 8; i++)
        second_at(8);
    TEST_ASSERT_INT32_WITHIN(3, -200, V()->wind.head_x10);
    TEST_ASSERT_INT_WITHIN(3, 180, V()->wind.rel_deg);
    second_at(1.4); /* too slow for a course */
    TEST_ASSERT_FALSE(V()->wind.rel_ok);
    TEST_ASSERT_TRUE(V()->wind.ok);
}

static void test_no_wind_without_utc(void)
{
    cc_init(fs, now);
    cc_link_host_bind(&host);
    const cc_wind_entry_t e = {0, 200, 300};
    host.set_wind(host.ctx, U0, 60, 1, &e);
    second_at(8);
    TEST_ASSERT_FALSE(V()->wind.ok);
    TEST_ASSERT_FALSE(V()->wind.rel_ok);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_two_passes);
    RUN_TEST(test_only_while_recording);
    RUN_TEST(test_stored_and_deleted_over_the_link);
    RUN_TEST(test_wind_in_the_view);
    RUN_TEST(test_no_wind_without_utc);
    return UNITY_END();
}
