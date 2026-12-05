/* The metric graphs' 5-minute history (mhist.h): the ring (wrap-around, gaps, 0 as a value, clamping),
 * the stats, the axis rule, and the core pushing power, cadence and speed once a second. */
#include <string.h>

#include "cc700/core.h"
#include "cc700/mhist.h"
#include "memfs.h"
#include "unity.h"

static hal_fs_t *fs;
static uint32_t now;

void setUp(void)
{
    fs = memfs_new();
    now = 1000000;
    cc_init(fs, now);
}
void tearDown(void) { memfs_free(fs); }

static void test_ring(void)
{
    cc_mhist_t h;
    cc_mhist_reset(&h);
    TEST_ASSERT_EQUAL_INT32(-1, cc_mhist_at(&h, 0));
    cc_mhist_push(&h, 1, 0);          /* 0 is a reading (no pedalling) */
    cc_mhist_push(&h, 0, 250);        /* not ok: a gap */
    cc_mhist_push(&h, 1, -5);         /* negative: a gap */
    cc_mhist_push(&h, 1, 70000);      /* clamped */
    TEST_ASSERT_EQUAL_INT32((int32_t)CC_MHIST_MAX, cc_mhist_at(&h, 0));
    TEST_ASSERT_EQUAL_INT32(-1, cc_mhist_at(&h, 1));
    TEST_ASSERT_EQUAL_INT32(-1, cc_mhist_at(&h, 2));
    TEST_ASSERT_EQUAL_INT32(0, cc_mhist_at(&h, 3));
    TEST_ASSERT_EQUAL_INT32(-1, cc_mhist_at(&h, 4));
    TEST_ASSERT_EQUAL_INT32(-1, cc_mhist_at(&h, -1));
    for (int i = 0; i < CC_MHIST_N + 7; i++) cc_mhist_push(&h, 1, i);
    TEST_ASSERT_EQUAL_INT(CC_MHIST_N, h.n);
    TEST_ASSERT_EQUAL_INT32(CC_MHIST_N + 6, cc_mhist_at(&h, 0));
    TEST_ASSERT_EQUAL_INT32(7, cc_mhist_at(&h, CC_MHIST_N - 1));
    TEST_ASSERT_EQUAL_INT32(-1, cc_mhist_at(&h, CC_MHIST_N));
}

static void test_stats(void)
{
    cc_mhist_t h;
    cc_mhist_stats_t st;
    cc_mhist_reset(&h);
    TEST_ASSERT_EQUAL_INT(0, cc_mhist_stats(&h, &st));
    TEST_ASSERT_EQUAL_INT32(0, st.max);
    int32_t vals[] = {200, 0, 251, 249};
    for (int i = 0; i < 4; i++) cc_mhist_push(&h, 1, vals[i]);
    cc_mhist_push(&h, 0, 0);
    TEST_ASSERT_EQUAL_INT(4, cc_mhist_stats(&h, &st));
    TEST_ASSERT_EQUAL_INT32(0, st.min);
    TEST_ASSERT_EQUAL_INT32(251, st.max);
    TEST_ASSERT_EQUAL_INT32(175, st.avg); /* 700 / 4 */
}

static void axis_ok(int32_t mn, int32_t mx, int32_t span, int32_t mstep)
{
    int32_t lo, hi, st;
    cc_mhist_axis(mn, mx, span, mstep, &lo, &hi, &st);
    TEST_ASSERT_TRUE(st >= mstep);
    TEST_ASSERT_TRUE(lo >= 0);
    TEST_ASSERT_TRUE(lo < mn || (lo == 0 && mn == 0));
    TEST_ASSERT_TRUE(hi > mx);
    TEST_ASSERT_TRUE(hi - lo >= span);
    TEST_ASSERT_EQUAL_INT32(0, lo % st);
    TEST_ASSERT_EQUAL_INT32(0, hi % st);
    TEST_ASSERT_TRUE((hi - lo) / st + 1 <= 6);
}

static void test_axis(void)
{
    int32_t lo, hi, st;
    cc_mhist_axis(180, 320, 50, 10, &lo, &hi, &st);      /* power */
    TEST_ASSERT_EQUAL_INT32(150, lo); TEST_ASSERT_EQUAL_INT32(350, hi); TEST_ASSERT_EQUAL_INT32(50, st);
    cc_mhist_axis(85, 95, 20, 5, &lo, &hi, &st);         /* cadence, a narrow band */
    TEST_ASSERT_EQUAL_INT32(80, lo); TEST_ASSERT_EQUAL_INT32(100, hi); TEST_ASSERT_EQUAL_INT32(5, st);
    cc_mhist_axis(0, 0, 50, 10, &lo, &hi, &st);          /* coasting the whole window */
    TEST_ASSERT_EQUAL_INT32(0, lo); TEST_ASSERT_EQUAL_INT32(50, hi);
    cc_mhist_axis(0, 1100, 50, 10, &lo, &hi, &st);       /* a sprint */
    TEST_ASSERT_EQUAL_INT32(0, lo); TEST_ASSERT_EQUAL_INT32(1250, hi); TEST_ASSERT_EQUAL_INT32(250, st);
    for (int32_t mn = 0; mn < 600; mn += 37)
        for (int32_t d = 0; d < 900; d += 53) {
            axis_ok(mn, mn + d, 50, 10);
            axis_ok(mn, mn + d, 20, 5);
            axis_ok(mn, mn + d, 100, 10); /* speed in tenths: whole km/h lines */
        }
}

/* ------------------------------------------------------------------ the core */
static void tick_to(uint32_t t)
{
    while (now < t) {
        now += 100;
        cc_tick(now);
    }
}

/* One second: power (with crank data, so cadence follows) and a GNSS fix, half-way through it */
static uint16_t revs, rtime;
static void sec(int32_t w, float mps)
{
    tick_to(now + 500);
    revs++;
    rtime = (uint16_t)(rtime + 683); /* 1024/1.5 per rev: 90 rpm */
    cc_on_power_sample(now, w, 1, revs, rtime);
    hal_gnss_fix_t f;
    memset(&f, 0, sizeof f);
    f.valid = 1; f.lat_e7 = -319500000; f.lon_e7 = 1158600000; f.speed_mps = mps; f.sats = 9; f.hdop_x10 = 9;
    cc_on_gnss(now, &f);
    tick_to(now + 500);
}

static void test_core_records(void)
{
    const cc_view_t *v = cc_view();
    tick_to(now + 1000);
    for (int i = 0; i < 3; i++) sec(200, 8.0f);
    for (int c = 0; c < CC_MH_COUNT; c++) TEST_ASSERT_EQUAL_INT(0, v->m_hist[c].n); /* nothing before START */
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_start(now));
    cc_tick(now);
    for (int i = 0; i < 12; i++) sec(250, 9.0f);
    v = cc_view();
    for (int c = 0; c < CC_MH_COUNT; c++) TEST_ASSERT_TRUE(v->m_hist[c].n >= 11);
    /* The newest entries are what the ride pages show */
    TEST_ASSERT_TRUE(v->power3_ok);
    TEST_ASSERT_EQUAL_INT32(v->power3, cc_mhist_at(&v->m_hist[CC_MH_POWER], 0));
    TEST_ASSERT_EQUAL_INT32(250, cc_mhist_at(&v->m_hist[CC_MH_POWER], 0));
    TEST_ASSERT_TRUE(v->speed_ok);
    TEST_ASSERT_EQUAL_INT32((int32_t)((v->speed_mms * 36u + 500u) / 1000u), cc_mhist_at(&v->m_hist[CC_MH_SPEED], 0));
    TEST_ASSERT_EQUAL_INT32(324, cc_mhist_at(&v->m_hist[CC_MH_SPEED], 0)); /* 9 m/s = 32.4 km/h */
    if (v->cad_ok) TEST_ASSERT_EQUAL_INT32(v->cad, cc_mhist_at(&v->m_hist[CC_MH_CADENCE], 0));
    TEST_ASSERT_TRUE(cc_mhist_at(&v->m_hist[CC_MH_CADENCE], 0) >= 85);
    /* The next START begins empty windows */
    cc_on_button(now, CC_BTN_R, 1);
    tick_to(now + 1100);
    cc_on_button(now, CC_BTN_R, 0);
    cc_tick(now);
    TEST_ASSERT_EQUAL_INT(CC_RS_PAUSED, cc_view()->state);
    cc_on_button(now, CC_BTN_L, 1);
    tick_to(now + 100);
    cc_on_button(now, CC_BTN_L, 0);
    cc_tick(now);
    TEST_ASSERT_EQUAL_INT(CC_RS_PAUSE_MENU, cc_view()->state);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    cc_tick(now);
    cc_cmd_summary_done();
    cc_tick(now);
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_start(now));
    cc_tick(now);
    for (int c = 0; c < CC_MH_COUNT; c++) TEST_ASSERT_TRUE(cc_view()->m_hist[c].n <= 1);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ring);
    RUN_TEST(test_stats);
    RUN_TEST(test_axis);
    RUN_TEST(test_core_records);
    return UNITY_END();
}
