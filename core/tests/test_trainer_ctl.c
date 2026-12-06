/* The smart trainer's controller (trainer_ctl.c) and its place in the ride (core.c), QUESTIONS Q57:
 * simulation through the virtual gear with urgent shifts, ERG from a workout step with the rider's
 * trim, and the trainer's power, cadence and speed feeding an indoor ride with no fix. */
#include <string.h>

#include "cc700/core.h"
#include "cc700/store.h"
#include "cc700/trainer_ctl.h"
#include "memfs.h"
#include "unity.h"

typedef struct { uint8_t buf[64][8]; size_t len[64]; int n; } wlog_t;
static wlog_t W;

static int wr(void *ctx, const uint8_t *b, size_t n)
{
    wlog_t *w = ctx;
    if (w->n < 64) { memcpy(w->buf[w->n], b, n); w->len[w->n] = n; }
    w->n++;
    return 0;
}

static uint8_t last_op(void) { return W.buf[W.n - 1][0]; }
static int16_t last_s16(int off) { return (int16_t)(W.buf[W.n - 1][off] | W.buf[W.n - 1][off + 1] << 8); }

static const cc_ftms_features_t VOLT = {0x00004487, 0x0000E00C}; /* the Volt's, bench 6 Dec 2026 */

/* Indoor Bike Data: instantaneous speed, cadence and power (flags 0x0044) */
static size_t ibd(uint8_t *b, unsigned kmh_x100, unsigned rpm, int watts)
{
    b[0] = 0x44; b[1] = 0x00;
    b[2] = (uint8_t)kmh_x100; b[3] = (uint8_t)(kmh_x100 >> 8);
    b[4] = (uint8_t)(rpm * 2); b[5] = (uint8_t)((rpm * 2) >> 8);
    b[6] = (uint8_t)watts; b[7] = (uint8_t)(watts >> 8);
    return 8;
}

static hal_fs_t *fs;
static uint32_t now;

void setUp(void)
{
    memset(&W, 0, sizeof W);
    fs = memfs_new();
    now = 1000000;
    cc_trainer_bind(wr, &W);
    cc_init(fs, now);
}
void tearDown(void) { memfs_free(fs); }

/* ------------------------------------------------------------------ the controller alone */
static cc_tctl_t C;
static const cc_tctl_in_t FREE = {0, 0, 0, 0, 0.0f};

static void resp(uint32_t t, uint8_t op, uint8_t res)
{
    uint8_t r[3] = {0x80, op, res};
    cc_tctl_on_cp(&C, t, r, 3);
}

static void ctl_ready(void)
{
    cc_tctl_init(&C, wr, &W);
    cc_tctl_on_ready(&C, 0, &VOLT, NULL);
    cc_tctl_tick(&C, 0, &FREE);
    TEST_ASSERT_EQUAL_HEX8(0x00, last_op());
    resp(10, 0x00, 1);
    TEST_ASSERT_EQUAL_HEX8(0x07, last_op());
    resp(20, 0x07, 1);
}

static void test_ctl_sim_then_urgent_shift(void)
{
    ctl_ready();
    TEST_ASSERT_EQUAL_HEX8(0x11, last_op()); /* simulation at once, in the gear nearest 50x17 */
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_MODE_SIM, C.t.mode);
    int16_t g0 = last_s16(3);
    TEST_ASSERT_INT_WITHIN(20, 0, g0); /* k ~ 1, flat: about 0 % */
    resp(30, 0x11, 1);
    int n = W.n;
    TEST_ASSERT_TRUE(cc_tctl_shift(&C, +1, 0));
    cc_tctl_tick(&C, 40, &FREE); /* 10 ms after the last write: only an urgent target goes */
    TEST_ASSERT_EQUAL_INT(n + 1, W.n);
    TEST_ASSERT_EQUAL_HEX8(0x11, last_op());
    TEST_ASSERT_TRUE(last_s16(3) > g0); /* harder gear, more grade */
    resp(50, 0x11, 1);
    cc_tctl_shift(&C, -1, 0);
    cc_tctl_shift(&C, -1, 0);
    cc_tctl_tick(&C, 60, &FREE);
    TEST_ASSERT_TRUE(last_s16(3) < g0); /* two down from there: easier than where it started */
}

static void test_ctl_gear_ends(void)
{
    cc_tctl_init(&C, wr, &W);
    C.vs.gear = 0;
    TEST_ASSERT_FALSE(cc_tctl_shift(&C, -1, 0));
    C.vs.gear = (uint8_t)(C.vs.n_gears - 1);
    TEST_ASSERT_FALSE(cc_tctl_shift(&C, +1, 0));
    TEST_ASSERT_FALSE(cc_tctl_shift(&C, 0, 0));
}

static void test_ctl_erg_and_trim(void)
{
    ctl_ready();
    resp(30, 0x11, 1);
    cc_tctl_in_t in = {1, 1, 180, 0, 0.0f};
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_MODE_ERG, cc_tctl_mode_for(&C, &in));
    cc_tctl_tick(&C, 40, &in);
    TEST_ASSERT_EQUAL_HEX8(0x05, last_op());
    TEST_ASSERT_EQUAL_INT16(180, last_s16(1));
    resp(50, 0x05, 1);
    TEST_ASSERT_TRUE(cc_tctl_shift(&C, +1, 1)); /* in ERG a shift trims the target */
    cc_tctl_tick(&C, 60, &in);
    TEST_ASSERT_EQUAL_INT16(185, last_s16(1));
    TEST_ASSERT_EQUAL_INT(185, C.erg_w);
    resp(70, 0x05, 1);
    /* paused (not recording): back to simulation in the same gear */
    cc_tctl_in_t paused = in;
    paused.recording = 0;
    cc_tctl_tick(&C, 80, &paused);
    TEST_ASSERT_EQUAL_HEX8(0x11, last_op());
}

static void test_ctl_no_features_offers_both(void)
{
    cc_tctl_init(&C, wr, &W);
    cc_ftms_features_t none = {0, 0};
    cc_tctl_on_ready(&C, 0, &none, NULL);
    TEST_ASSERT_TRUE(cc_trainer_supports_sim(&C.t));
    TEST_ASSERT_TRUE(cc_trainer_supports_erg(&C.t));
}

static void test_ctl_sim_only_trainer_never_erg(void)
{
    cc_tctl_init(&C, wr, &W);
    cc_ftms_features_t sim_only = {0, CC_FTMS_TS_SIM};
    cc_tctl_on_ready(&C, 0, &sim_only, NULL);
    cc_tctl_in_t in = {1, 1, 200, 0, 0.0f};
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_MODE_SIM, cc_tctl_mode_for(&C, &in));
}

static void test_ctl_ibd_fresh_and_lost(void)
{
    cc_tctl_init(&C, wr, &W);
    uint8_t b[8];
    TEST_ASSERT_TRUE(cc_tctl_on_ibd(&C, 100, b, ibd(b, 3000, 90, 200)));
    TEST_ASSERT_FALSE(cc_tctl_fresh(&C, 100)); /* not linked yet */
    cc_tctl_on_ready(&C, 100, &VOLT, NULL);
    TEST_ASSERT_TRUE(cc_tctl_fresh(&C, 3100));
    TEST_ASSERT_FALSE(cc_tctl_fresh(&C, 3101));
    TEST_ASSERT_FALSE(cc_tctl_on_ibd(&C, 200, b, 1)); /* too short */
    cc_tctl_on_lost(&C);
    TEST_ASSERT_FALSE(C.linked);
    cc_tctl_tick(&C, 5000, &FREE);
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_OFF, C.t.state);
}

/* ------------------------------------------------------------------ in the ride */
static void tick_to(uint32_t t)
{
    while (now < t) {
        now += 100;
        cc_tick(now);
    }
}

/* One Indoor Bike Data a second for s seconds, answering every control-point write. */
static void ride_s(int s, unsigned kmh_x100, unsigned rpm, int watts, int pm_watts)
{
    for (int i = 0; i < s; i++) {
        uint8_t b[8];
        cc_on_trainer_ibd(now, b, ibd(b, kmh_x100, rpm, watts));
        if (pm_watts >= 0) cc_on_power_sample(now, pm_watts, 0, 0, 0);
        for (int k = 0; k < 10; k++) {
            int before = W.n;
            tick_to(now + 100);
            if (W.n > before) {
                uint8_t r[3] = {0x80, last_op(), 1};
                cc_on_trainer_cp(now, r, 3);
            }
        }
    }
}

static void link_up(void)
{
    cc_on_sensor_state(3, CC_SENS_SEARCHING);
    cc_tick(now);
    TEST_ASSERT_EQUAL_INT(CC_SENS_SEARCHING, cc_view()->trainer.state);
    TEST_ASSERT_EQUAL_INT(CC_PAGE_TRAINER, cc_view()->ring[1]); /* Main, Trainer, Climb */
    cc_on_trainer_ready(now, &VOLT, NULL);
    TEST_ASSERT_EQUAL_HEX8(0x00, last_op());
    uint8_t r[3] = {0x80, 0x00, 1};
    cc_on_trainer_cp(now, r, 3);
    TEST_ASSERT_EQUAL_HEX8(0x07, last_op());
    r[1] = 0x07;
    cc_on_trainer_cp(now, r, 3);
    tick_to(now + 100); /* the core picks the target on its next tick */
    TEST_ASSERT_EQUAL_HEX8(0x11, last_op());
    r[1] = 0x11;
    cc_on_trainer_cp(now, r, 3);
}

static void test_ride_no_trainer_no_page(void)
{
    TEST_ASSERT_EQUAL_INT(CC_SENS_OFF, cc_view()->trainer.state);
    TEST_ASSERT_EQUAL_INT(2, cc_view()->ring_n); /* Main, Climb: as before */
    TEST_ASSERT_EQUAL_INT(0, W.n);
}

static void test_ride_indoors_from_the_trainer(void)
{
    link_up();
    cc_cmd_start(now);
    ride_s(30, 3000, 90, 200, -1); /* 30 km/h, 90 rpm, 200 W, no power meter, no fix */
    const cc_view_t *v = cc_view();
    TEST_ASSERT_EQUAL_INT(CC_RS_RECORDING, v->state);
    TEST_ASSERT_EQUAL_INT(CC_SENS_OK, v->trainer.state);
    TEST_ASSERT_TRUE(v->trainer.control);
    TEST_ASSERT_TRUE(v->power3_ok);
    TEST_ASSERT_EQUAL_INT32(200, v->power3);
    TEST_ASSERT_TRUE(v->cad_ok);
    TEST_ASSERT_EQUAL_INT32(90, v->cad);
    TEST_ASSERT_TRUE(v->speed_ok);
    TEST_ASSERT_UINT32_WITHIN(5, 8333, v->speed_mms);
    TEST_ASSERT_UINT32_WITHIN(20, 30 * 8333 / 1000, v->dist_m); /* about 250 m */
    TEST_ASSERT_NOT_EQUAL(CC_AL_GPSLOST, v->banner.id);
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_MODE_SIM, v->trainer.mode);
    TEST_ASSERT_EQUAL_INT(CC_PAGE_TRAINER, v->ring[1]);
    /* a shift from the Trainer page goes out at once */
    int gear = v->trainer.gear;
    TEST_ASSERT_TRUE(cc_cmd_trainer_shift(+1));
    int n = W.n;
    tick_to(now + 100);
    TEST_ASSERT_EQUAL_INT(n + 1, W.n);
    TEST_ASSERT_EQUAL_HEX8(0x11, last_op());
    TEST_ASSERT_EQUAL_INT(gear + 1, cc_view()->trainer.gear);
    TEST_ASSERT_TRUE(cc_view()->trainer.grade_x10 > 0);
}

static void test_ride_power_meter_wins(void)
{
    link_up();
    cc_cmd_start(now);
    ride_s(12, 3000, 90, 200, 150);
    TEST_ASSERT_EQUAL_INT32(150, cc_view()->power3);
    TEST_ASSERT_EQUAL_INT32(200, cc_view()->trainer.power); /* the Trainer page still shows its own */
}

static void test_ride_trainer_lost(void)
{
    link_up();
    cc_cmd_start(now);
    ride_s(5, 3000, 90, 200, -1);
    cc_on_trainer_lost();
    tick_to(now + 15000);
    const cc_view_t *v = cc_view();
    TEST_ASSERT_FALSE(v->trainer.linked);
    TEST_ASSERT_EQUAL_INT(CC_SENS_SEARCHING, v->trainer.state);
    TEST_ASSERT_FALSE(v->speed_ok);           /* no fix and no trainer: no speed */
    TEST_ASSERT_EQUAL_INT(CC_SENS_LOST, v->power_state);
}

/* W2 (test_alerts.c): first step Spin up, 60 s, with a power range at the default FTP */
static const uint8_t w2[] = {
    0x43, 0x57, 0x01, 0x00, 0x34, 0xa5, 0x60, 0x4c, 0x1d, 0x73, 0x98, 0x5e, 0x84, 0x03, 0x00, 0x00, 0x05, 0x11, 0x43,
    0x61, 0x64, 0x65, 0x6e, 0x63, 0x65, 0x20, 0x61, 0x6e, 0x64, 0x20, 0x74, 0x65, 0x6d, 0x70, 0x6f, 0x3c, 0x00, 0xc2,
    0x01, 0x26, 0x02, 0x00, 0x6e, 0x00, 0x00, 0x07, 0x53, 0x70, 0x69, 0x6e, 0x20, 0x75, 0x70, 0x2c, 0x01, 0xf8, 0x02,
    0x48, 0x03, 0x00, 0x55, 0x01, 0x02, 0x05, 0x54, 0x65, 0x6d, 0x70, 0x6f, 0x78, 0x00, 0xc2, 0x01, 0x26, 0x02, 0x00,
    0x00, 0x01, 0x02, 0x07, 0x52, 0x65, 0x63, 0x6f, 0x76, 0x65, 0x72, 0x2c, 0x01, 0xf8, 0x02, 0x48, 0x03, 0x00, 0x55,
    0x02, 0x02, 0x05, 0x54, 0x65, 0x6d, 0x70, 0x6f, 0x78, 0x00, 0xc2, 0x01, 0x26, 0x02, 0x00, 0x00, 0x02, 0x02, 0x07,
    0x52, 0x65, 0x63, 0x6f, 0x76, 0x65, 0x72};

static void test_ride_workout_runs_erg(void)
{
    char p[64];
    cc_object_path(p, sizeof p, w2 + 4, 1);
    memfs_put(fs, p, w2, sizeof w2);
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_load_workout(w2 + 4));
    link_up();
    TEST_ASSERT_EQUAL_INT(CC_PAGE_TRAINER, cc_view()->ring[1]); /* Main, Trainer, Workout, Plan, Climb */
    TEST_ASSERT_EQUAL_INT(5, cc_view()->ring_n);
    ride_s(3, 3000, 90, 120, -1);
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_MODE_SIM, cc_view()->trainer.mode); /* not recording yet */
    cc_cmd_start(now);
    ride_s(5, 3000, 90, 120, -1);
    const cc_view_t *v = cc_view();
    int32_t want = (v->wo.lo_w + v->wo.hi_w) / 2;
    TEST_ASSERT_TRUE(want > 0);
    TEST_ASSERT_EQUAL_INT(CC_TRAINER_MODE_ERG, v->trainer.mode);
    TEST_ASSERT_EQUAL_INT32(want, v->trainer.erg_w);
    TEST_ASSERT_EQUAL_HEX8(0x05, W.buf[W.n - 1][0]); /* the last write was a target power */
    TEST_ASSERT_TRUE(cc_cmd_trainer_shift(+1));
    ride_s(1, 3000, 90, 120, -1);
    TEST_ASSERT_EQUAL_INT32(want + 5, cc_view()->trainer.erg_w);
    TEST_ASSERT_EQUAL_INT32(5, cc_view()->trainer.erg_offset_w);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ctl_sim_then_urgent_shift);
    RUN_TEST(test_ctl_gear_ends);
    RUN_TEST(test_ctl_erg_and_trim);
    RUN_TEST(test_ctl_no_features_offers_both);
    RUN_TEST(test_ctl_sim_only_trainer_never_erg);
    RUN_TEST(test_ctl_ibd_fresh_and_lost);
    RUN_TEST(test_ride_no_trainer_no_page);
    RUN_TEST(test_ride_indoors_from_the_trainer);
    RUN_TEST(test_ride_power_meter_wins);
    RUN_TEST(test_ride_trainer_lost);
    RUN_TEST(test_ride_workout_runs_erg);
    return UNITY_END();
}
