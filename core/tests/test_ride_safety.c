/* Rides survive what a real ride does to them: power cuts at every step of saving and recovery, disk
 * errors that stick to a file handle, a stalled main loop, and fixes that do not land on whole seconds. */
#include <stdio.h>
#include <string.h>

#include "cc700/altitude.h"
#include "cc700/core.h"
#include "cc700/util.h"
#include "memfs.h"
#include "unity.h"

#define U0 1793000000u

static hal_fs_t *fs;
static uint32_t now;

void setUp(void) { fs = memfs_new(); }
void tearDown(void) { memfs_free(fs); }

static const cc_view_t *V(void) { return cc_view(); }

static hal_gnss_fix_t fix_at(uint32_t utc)
{
    hal_gnss_fix_t f = {0};
    f.valid = 1;
    f.lat_e7 = -319500000;
    f.lon_e7 = 1158600000;
    f.speed_mps = 10;
    f.utc_seconds = utc;
    return f;
}

static void tick_to(uint32_t t)
{
    while (now < t) {
        now += 100;
        cc_tick(now);
    }
}

/* ------------------------------------------------------------------ the rides on the disk */
typedef struct { int n; uint32_t id, start, elapsed, records; uint8_t flags; } found_t;

static found_t rides(void)
{
    found_t r = {0};
    uint32_t ids[8];
    r.n = cc_rides_list(fs, ids, 8);
    if (r.n < 1)
        return r;
    char p[64];
    snprintf(p, sizeof p, "rides/%u.fit", ids[0]);
    uint32_t len = 0;
    const uint8_t *b = memfs_data(fs, p, &len);
    TEST_ASSERT_NOT_NULL(b);
    TEST_ASSERT_TRUE_MESSAGE(cc_fit_check(b, len), "the saved ride is not a valid FIT file");
    cc_fit_walk_t wk;
    cc_fit_walk(b, len - 2, 0, &wk);
    cc_ride_meta_t m;
    TEST_ASSERT_TRUE_MESSAGE(cc_ride_meta_read(fs, ids[0], &m), "no .meta");
    TEST_ASSERT_EQUAL_UINT32(len, m.size);
    TEST_ASSERT_EQUAL_HEX32(cc_crc32(b, len), m.crc32);
    r.id = ids[0];
    r.start = wk.session.start_ts;
    r.elapsed = wk.session.last_ts - wk.session.start_ts;
    r.records = wk.records;
    r.flags = m.flags;
    return r;
}

static void no_leftovers(void)
{
    uint32_t ids[8];
    char p[64];
    int n = cc_rides_list(fs, ids, 8);
    TEST_ASSERT_EQUAL_INT_MESSAGE(2 * n, memfs_count(fs, "rides/"), "files other than .fit and .meta left in rides/");
    for (int i = 0; i < n; i++) {
        snprintf(p, sizeof p, "rides/%u.meta", ids[i]);
        TEST_ASSERT_TRUE(memfs_exists(fs, p));
    }
}

/* ------------------------------------------------------------------ power cuts */
/* Records 40 s. unknown: started without UTC, which arrives from the phone 20 s in. */
static void record_ride(int unknown)
{
    memfs_reset(fs);
    now = 1000;
    cc_init(fs, now);
    if (!unknown)
        cc_set_utc(now, U0);
    cc_cmd_start(now);
    tick_to(21000);
    if (unknown)
        cc_set_utc(now, U0 + 20);
    tick_to(41000);
}

static void reboot(void)
{
    memfs_power_cycle(fs);
    now = 1000;
    cc_init(fs, now);
}

static void check_saved(const char *what, int k, int j)
{
    char msg[96];
    snprintf(msg, sizeof msg, "%s, cut at %d then %d", what, k, j);
    found_t r = rides();
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, r.n, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(U0, r.start, msg);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(U0, r.id, msg);
    /* 40 s, and up to 2 s more while the power button is held */
    TEST_ASSERT_TRUE_MESSAGE(r.elapsed >= 40 && r.elapsed <= 43, msg);
    TEST_ASSERT_TRUE_MESSAGE(r.records >= 40 && r.records <= 42, msg);
    no_leftovers();
}

/* The power goes at every change to the disk while the ride is saved, then at every change during the
 * recovery that follows, and the ride is always there, once, with its true times. */
static void cut_everywhere(int unknown)
{
    int done = 0;
    for (int k = 1; !done; k++) {
        int rdone = 0;
        for (int j = 1; !rdone; j++) {
            record_ride(unknown);
            memfs_cut_at_op(fs, k);
            int64_t before = memfs_ops(fs);
            cc_on_button(now, CC_BTN_PWR, 1); /* power off while recording saves the ride */
            tick_to(now + 2100);
            done = memfs_ops(fs) - before < k;
            memfs_power_cycle(fs);
            memfs_cut_at_op(fs, j);
            before = memfs_ops(fs);
            now = 1000;
            cc_init(fs, now);
            rdone = memfs_ops(fs) - before < j;
            reboot();
            check_saved(unknown ? "unknown time" : "known time", k, j);
        }
    }
}
static void test_cut_everywhere_known_time(void) { cut_everywhere(0); }
static void test_cut_everywhere_unknown_time(void) { cut_everywhere(1); }

/* A .fit.rec with no .part is what the first firmware left when the power went at the wrong moment. */
static void test_orphan_rec_is_adopted(void)
{
    record_ride(1);
    memfs_cut_after_bytes(fs, 0);
    memfs_power_cycle(fs);
    char part[64], work[64];
    cc_ride_path(part, sizeof part, 1, ".fit.part");
    cc_ride_path(work, sizeof work, 1, ".fit.rec");
    TEST_ASSERT_EQUAL_INT(0, fs->rename(fs, part, work));
    reboot();
    check_saved("orphan .fit.rec", 0, 0);
}

/* A read that fails once during recovery must not cost the ride or cut it short. */
static void test_recovery_read_error(void)
{
    for (int nth = 1; nth <= 12; nth++) {
        record_ride(0);
        memfs_cut_after_bytes(fs, 0);
        memfs_power_cycle(fs);
        memfs_fail_reads(fs, nth, 1);
        now = 1000;
        cc_init(fs, now);
        reboot();
        check_saved("read error", nth, 0);
    }
}

/* ------------------------------------------------------------------ disk errors */
/* One failed write mid-ride: the rest of the ride is still saved, nothing is missing. */
static void test_one_write_error_mid_ride(void)
{
    record_ride(0);
    memfs_fail_writes(fs, 1, 1);
    tick_to(121000);
    memfs_cut_after_bytes(fs, 0); /* never finished: only what reached the disk counts */
    reboot();
    found_t r = rides();
    TEST_ASSERT_EQUAL_INT(1, r.n);
    TEST_ASSERT_EQUAL_UINT32(120, r.records);
}

/* The disk fails while the ride is saved and works again later: it is saved then, without a reboot. */
static void test_failed_finish_is_retried(void)
{
    record_ride(1);
    uint32_t seq = V()->saved_seq;
    memfs_fail_writes(fs, 1, 3);
    cc_on_button(now, CC_BTN_R, 1);
    tick_to(now + 1100);
    cc_on_button(now, CC_BTN_R, 0);
    cc_on_button(now, CC_BTN_L, 1);
    cc_on_button(now, CC_BTN_L, 0);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    cc_tick(now);
    TEST_ASSERT_EQUAL_INT(CC_RS_SUMMARY, V()->state);
    TEST_ASSERT_EQUAL_UINT32(seq, V()->saved_seq);
    TEST_ASSERT_TRUE_MESSAGE(V()->storage_error, "a ride that was not saved must show as a storage error");
    tick_to(now + 60000);
    TEST_ASSERT_EQUAL_UINT32(seq + 1, V()->saved_seq);
    TEST_ASSERT_FALSE(V()->storage_error);
    TEST_ASSERT_EQUAL_UINT32(U0, V()->summary.ride_id);
    found_t r = rides();
    TEST_ASSERT_EQUAL_INT(1, r.n);
    TEST_ASSERT_EQUAL_UINT32(U0, r.start);
    TEST_ASSERT_EQUAL_UINT32(41, r.records);
    no_leftovers();
    TEST_ASSERT_EQUAL_INT(0, memfs_open_handles(fs));
}

/* START pressed before the retry: the finished ride is saved first, then the new one starts. */
static void test_start_after_failed_finish(void)
{
    record_ride(0);
    memfs_fail_writes(fs, 1, 1);
    cc_on_button(now, CC_BTN_R, 1);
    tick_to(now + 1100);
    cc_on_button(now, CC_BTN_R, 0);
    cc_on_button(now, CC_BTN_L, 1);
    cc_on_button(now, CC_BTN_L, 0);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    cc_cmd_summary_done();
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_start(now));
    found_t r = rides();
    TEST_ASSERT_EQUAL_INT(1, r.n);
    TEST_ASSERT_EQUAL_UINT32(41, r.records);
    TEST_ASSERT_EQUAL_INT_MESSAGE(1, memfs_open_handles(fs), "only the new ride's file is open");
}

/* ------------------------------------------------------------------ timing */
/* The main loop stops for 2.6 s, then a fix and a power sample arrive just before the tick. */
static void test_stall_keeps_time(void)
{
    now = 0;
    cc_init(fs, now);
    hal_gnss_fix_t f = fix_at(U0);
    cc_on_gnss(500, &f);
    now = 1000;
    cc_tick(now);
    cc_cmd_start(now);
    for (uint32_t t = 1100; t <= 40000; t += 100) {
        if (t > 20000 && t < 22600)
            continue;
        if (t % 1000 == 500 || t == 22600) {
            f = fix_at(U0 + (t - 500) / 1000);
            cc_on_gnss(t, &f);
            cc_on_power_sample(t, 200, 0, 0, 0);
            cc_on_hr_sample(t, 140);
        }
        cc_tick(t);
        TEST_ASSERT_NOT_EQUAL(CC_AL_POWERLOST, V()->banner.id);
    }
    now = 40000;
    cc_on_button(now, CC_BTN_PWR, 1);
    tick_to(now + 2100);
    found_t r = rides();
    TEST_ASSERT_EQUAL_INT(1, r.n);
    TEST_ASSERT_UINT32_WITHIN(2, 41, r.elapsed);
}

/* Fixes land just before and just after the second in turn: every second still has its distance. */
static void test_fix_jitter_keeps_distance(void)
{
    now = 500;
    cc_init(fs, now);
    hal_gnss_fix_t f = fix_at(U0);
    cc_on_gnss(now, &f);
    cc_cmd_start(now);
    uint32_t next = 950;
    int k = 1;
    for (uint32_t t = 510; t <= 600500; t += 10) {
        if (t >= next) {
            f = fix_at(U0 + (uint32_t)k);
            cc_on_gnss(t, &f);
            k++;
            next = (uint32_t)k * 1000u + ((k & 1) ? (uint32_t)-50 : 50u);
        }
        cc_tick(t);
    }
    TEST_ASSERT_UINT32_WITHIN(30, 6000, V()->dist_m);
}

/* A fix that stops arriving stops counting: at most one second more than the last fix. */
static void test_lost_fix_stops_distance(void)
{
    now = 500;
    cc_init(fs, now);
    hal_gnss_fix_t f = fix_at(U0);
    cc_on_gnss(now, &f);
    cc_cmd_start(now);
    for (uint32_t t = 600; t <= 30000; t += 100) {
        if (t % 1000 == 500 && t <= 10500) {
            f = fix_at(U0 + t / 1000);
            cc_on_gnss(t, &f);
        }
        cc_tick(t);
    }
    TEST_ASSERT_UINT32_WITHIN(10, 110, V()->dist_m);
}

/* ------------------------------------------------------------------ values */
/* A strap without skin contact sends 0: no reading, not a heart rate of 0. */
static void test_hr_zero_is_no_reading(void)
{
    record_ride(0);
    cc_on_hr_sample(now, 150);
    tick_to(now + 1000);
    TEST_ASSERT_TRUE(V()->hr_ok);
    for (int i = 0; i < 20; i++) {
        cc_on_hr_sample(now, 0);
        tick_to(now + 1000);
        if (V()->hr_ok)
            TEST_ASSERT_EQUAL_INT(150, V()->hr);
    }
    TEST_ASSERT_FALSE(V()->hr_ok);
    cc_on_button(now, CC_BTN_PWR, 1);
    tick_to(now + 2100);
    TEST_ASSERT_EQUAL_UINT8(150, V()->summary.sum.avg_hr);
}

/* A true 5 % road reads 5 % at any speed: the ring's entries are further apart than 10 m when fast. */
static void test_gradient_at_speed(void)
{
    for (int mps = 2; mps <= 20; mps++) {
        cc_alt_t a;
        cc_alt_init(&a);
        cc_alt_ride_start(&a);
        float h = 100;
        for (uint32_t s = 1; s <= 200; s++) {
            h += (float)mps * 0.05f;
            a.sum = h;
            a.n = 1;
            cc_alt_second(&a, 1, s * (uint32_t)mps * 100u, (uint32_t)mps * 1000u, 0, 0);
        }
        TEST_ASSERT_TRUE(a.grad_valid);
        TEST_ASSERT_INT_WITHIN(1, 50, a.grad_x10);
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_cut_everywhere_known_time);
    RUN_TEST(test_cut_everywhere_unknown_time);
    RUN_TEST(test_orphan_rec_is_adopted);
    RUN_TEST(test_recovery_read_error);
    RUN_TEST(test_one_write_error_mid_ride);
    RUN_TEST(test_failed_finish_is_retried);
    RUN_TEST(test_start_after_failed_finish);
    RUN_TEST(test_stall_keeps_time);
    RUN_TEST(test_fix_jitter_keeps_distance);
    RUN_TEST(test_lost_fix_stops_distance);
    RUN_TEST(test_hr_zero_is_no_reading);
    RUN_TEST(test_gradient_at_speed);
    return UNITY_END();
}
