/* Ride load (QUESTIONS Q58): normalised power, kJ and TSS, and what the .meta keeps of them. The
 * expected NP values were computed apart from the code, in Python:
 *   w = [sum(p[i-29:i+1])/30 for i in range(29, len(p))]; np = (sum(a**4 for a in w)/len(w))**0.25 */
#include <stdio.h>
#include <string.h>

#include "cc700/core.h"
#include "cc700/load.h"
#include "cc700/util.h"
#include "memfs.h"
#include "unity.h"

static hal_fs_t *fs;
static uint32_t now;

void setUp(void)
{
    fs = memfs_new();
    now = 1000000;
}
void tearDown(void) { memfs_free(fs); }

static int32_t blocks(int t) { return (t / 120) % 2 == 0 ? 150 : 300; } /* NP 252.03, 270 kJ in 1200 s */

static void test_np_needs_30_seconds(void)
{
    cc_load_t l;
    int32_t np;
    cc_load_reset(&l);
    for (int i = 0; i < 29; i++) cc_load_add(&l, 200);
    TEST_ASSERT_EQUAL_INT(0, cc_load_np(&l, &np));
    cc_load_add(&l, 200);
    TEST_ASSERT_EQUAL_INT(1, cc_load_np(&l, &np));
    TEST_ASSERT_EQUAL_INT(200, np);
    TEST_ASSERT_EQUAL_UINT(6, cc_load_kj(&l));
}

static void test_np_against_independent_values(void)
{
    cc_load_t l;
    int32_t np;
    cc_load_reset(&l);
    for (int t = 0; t < 1200; t++) cc_load_add(&l, (uint16_t)blocks(t));
    cc_load_np(&l, &np);
    TEST_ASSERT_EQUAL_INT(252, np);
    TEST_ASSERT_EQUAL_UINT(270, cc_load_kj(&l));
    cc_load_reset(&l);
    for (int t = 0; t < 3600; t++) cc_load_add(&l, (uint16_t)((t * 37) % 401 + 50));
    cc_load_np(&l, &np);
    TEST_ASSERT_EQUAL_INT(251, np);              /* 250.64 */
    TEST_ASSERT_EQUAL_UINT(900, cc_load_kj(&l)); /* 899 856 J */
    cc_load_reset(&l);
    for (int t = 0; t < 5000; t++) cc_load_add(&l, (uint16_t)((t * 7919) % 997));
    cc_load_np(&l, &np);
    TEST_ASSERT_EQUAL_INT(502, np); /* 501.89 */
}

static void test_no_overflow_at_2500_w_for_a_day(void)
{
    cc_load_t l;
    int32_t np;
    cc_load_reset(&l);
    for (int t = 0; t < 86400; t++) cc_load_add(&l, 2500);
    cc_load_np(&l, &np);
    TEST_ASSERT_EQUAL_INT(2500, np);
    TEST_ASSERT_EQUAL_UINT(216000, cc_load_kj(&l));
}

static void test_tss(void)
{
    TEST_ASSERT_EQUAL_INT(1000, cc_tss_x10(250, 3600, 250)); /* an hour at FTP */
    TEST_ASSERT_EQUAL_INT(339, cc_tss_x10(252, 1200, 250));  /* 338.69 */
    TEST_ASSERT_EQUAL_INT(0, cc_tss_x10(252, 1200, 0));
}

/* ------------------------------------------------------------------ through the core */
static void seconds(int n, int *t)
{
    for (int i = 0; i < n; i++, (*t)++) {
        if (*t % 7 != 3) /* some seconds without a new sample */
            cc_on_power_sample(now, blocks(*t), 0, 0, 0);
        for (int k = 0; k < 10; k++) {
            now += 100;
            cc_tick(now);
        }
    }
}

static void press(cc_btn_t b, uint32_t ms)
{
    cc_on_button(now, b, 1);
    for (uint32_t i = 0; i < ms / 100; i++) {
        now += 100;
        cc_tick(now);
    }
    cc_on_button(now, b, 0);
    cc_tick(now);
}

static void finish(void)
{
    press(CC_BTN_R, 1100); /* pause */
    press(CC_BTN_L, 100);  /* menu */
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    cc_tick(now);
}

static cc_ride_meta_t only_ride(void)
{
    uint32_t ids[4];
    cc_ride_meta_t m;
    TEST_ASSERT_EQUAL_INT(1, cc_rides_list(fs, ids, 4));
    TEST_ASSERT_EQUAL_INT(1, cc_ride_meta_read(fs, ids[0], &m));
    return m;
}

static void test_finish_and_recovery_agree(void)
{
    int t = 0;
    cc_init(fs, now);
    cc_cmd_set_ftp(250);
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_start(now));
    seconds(600, &t);
    TEST_ASSERT_EQUAL_INT(1, cc_view()->np_ok);
    int32_t live_np = cc_view()->np;
    uint32_t live_kj = cc_view()->work_kj;
    /* the power goes: the .part was flushed at the 600th second */
    cc_init(fs, now);
    cc_ride_meta_t rec = only_ride();
    TEST_ASSERT_TRUE(rec.flags & CC_RIDE_RECOVERED);
    TEST_ASSERT_EQUAL_INT(1, rec.sum.has_np);
    TEST_ASSERT_EQUAL_INT(live_np, rec.sum.np);
    TEST_ASSERT_EQUAL_INT((int)live_kj, rec.sum.work_kj);
    TEST_ASSERT_EQUAL_UINT(250, rec.ftp);
    TEST_ASSERT_EQUAL_INT(0, rec.has_score);

    /* the same ride finished normally */
    memfs_reset(fs);
    now = 1000000;
    t = 0;
    cc_init(fs, now);
    cc_cmd_set_ftp(250);
    cc_cmd_start(now);
    seconds(600, &t);
    finish();
    cc_ride_meta_t fin = only_ride();
    TEST_ASSERT_EQUAL_INT(1, fin.sum.has_np);
    TEST_ASSERT_EQUAL_INT(rec.sum.np, fin.sum.np);
    TEST_ASSERT_EQUAL_INT(rec.sum.work_kj, fin.sum.work_kj);
    TEST_ASSERT_EQUAL_UINT(250, fin.ftp);
    TEST_ASSERT_EQUAL_INT(0, fin.has_score); /* no workout */
    TEST_ASSERT_EQUAL_INT(fin.sum.np, cc_view()->summary.sum.np);
    TEST_ASSERT_EQUAL_INT(0, cc_view()->np_ok); /* no ride: no live load */
    TEST_ASSERT_EQUAL_UINT(0, cc_view()->work_kj);

    /* a .meta lost after the finish is rebuilt from the FIT file with the same load */
    char p[64];
    cc_ride_path(p, sizeof p, fin.ride_id, ".meta");
    fs->remove(fs, p);
    cc_init(fs, now);
    cc_ride_meta_t again = only_ride();
    TEST_ASSERT_EQUAL_INT(fin.sum.np, again.sum.np);
    TEST_ASSERT_EQUAL_INT(fin.sum.work_kj, again.sum.work_kj);
}

static void test_meta_round_trip_and_an_old_record(void)
{
    cc_ride_meta_t m, r;
    memset(&m, 0, sizeof m);
    fs->mkdir(fs, "rides");
    m.ride_id = 1793000000u;
    m.sum.has_power = 1;
    m.sum.avg_power = 200;
    m.sum.has_np = 1;
    m.sum.np = 231;
    m.sum.work_kj = 1234;
    m.ftp = 260;
    m.has_score = 1;
    m.score = 82;
    TEST_ASSERT_EQUAL_INT(0, cc_ride_meta_write(fs, &m));
    TEST_ASSERT_EQUAL_INT(1, cc_ride_meta_read(fs, m.ride_id, &r));
    TEST_ASSERT_EQUAL_INT(1, r.sum.has_np);
    TEST_ASSERT_EQUAL_INT(231, r.sum.np);
    TEST_ASSERT_EQUAL_INT(1234, r.sum.work_kj);
    TEST_ASSERT_EQUAL_INT(260, r.ftp);
    TEST_ASSERT_EQUAL_INT(1, r.has_score);
    TEST_ASSERT_EQUAL_INT(82, r.score);

    /* as the firmware before Q58 wrote it: zeros in 52..59 and in bits 4..7 of byte 36 */
    uint32_t len;
    const uint8_t *d = memfs_data(fs, "rides/1793000000.meta", &len);
    TEST_ASSERT_EQUAL_UINT(64, len);
    uint8_t b[64];
    memcpy(b, d, 64);
    memset(b + 52, 0, 8);
    b[36] &= 0x0F;
    cc_put_u32(b + 60, cc_crc32(b, 60));
    memfs_put(fs, "rides/1793000000.meta", b, 64);
    TEST_ASSERT_EQUAL_INT(1, cc_ride_meta_read(fs, m.ride_id, &r));
    TEST_ASSERT_EQUAL_INT(200, r.sum.avg_power);
    TEST_ASSERT_EQUAL_INT(0, r.sum.has_np);
    TEST_ASSERT_EQUAL_INT(0, r.sum.work_kj);
    TEST_ASSERT_EQUAL_INT(0, r.ftp);
    TEST_ASSERT_EQUAL_INT(0, r.has_score);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_np_needs_30_seconds);
    RUN_TEST(test_np_against_independent_values);
    RUN_TEST(test_no_overflow_at_2500_w_for_a_day);
    RUN_TEST(test_tss);
    RUN_TEST(test_finish_and_recovery_agree);
    RUN_TEST(test_meta_round_trip_and_an_old_record);
    return UNITY_END();
}
