/* The workout score (QUESTIONS Q58). FTP 200 throughout, so 80 to 90 % is 160 to 180 W: the middle is
 * 170 W and the credit runs out 25.5 W outside the range. */
#include <stdio.h>
#include <string.h>

#include "cc700/core.h"
#include "memfs.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static cc_workout_t wo;
static cc_wo_engine_t e;

static void step(int secs, int p0, int p1)
{
    cc_step_t *s = &wo.steps[wo.nsteps++];
    memset(s, 0, sizeof *s);
    s->secs = (uint16_t)secs;
    s->p0 = (uint16_t)(p0 * 10);
    s->p1 = (uint16_t)(p1 * 10);
    snprintf(s->label, sizeof s->label, "S");
}

static void begin(void)
{
    memset(&wo, 0, sizeof wo);
    snprintf(wo.name, sizeof wo.name, "Test");
}

static void load(void)
{
    cc_wo_engine_load(&e, &wo, 200);
    cc_wo_engine_second(&e, 0, 0, 0);
}

/* seconds from..to at w watts (w < 0: no power) */
static void ride(uint32_t from, uint32_t to, int w)
{
    for (uint32_t t = from; t <= to; t++) {
        cc_wo_score_feed(&e, t, w >= 0, w, w >= 0, w);
        cc_wo_engine_second(&e, t, w >= 0, w);
    }
}

static int score(int final)
{
    int32_t s;
    return cc_wo_score(&e, final, &s) ? (int)s : -1;
}

static void one_step(void)
{
    begin();
    step(100, 80, 90);
    load();
}

static void test_in_range_and_falloff(void)
{
    one_step();
    TEST_ASSERT_EQUAL_INT(-1, score(0));
    ride(1, 100, 170);
    TEST_ASSERT_EQUAL_INT(100, score(0));
    TEST_ASSERT_EQUAL_INT(100, score(1));
    one_step();
    ride(1, 100, 193); /* 13 W over: 1 - 13 / 25.5 */
    TEST_ASSERT_EQUAL_INT(49, score(1));
    one_step();
    ride(1, 100, 134); /* 26 W under: nothing */
    TEST_ASSERT_EQUAL_INT(0, score(1));
}

static void test_settle_seconds_do_not_count(void)
{
    one_step();
    ride(1, 5, 50);
    TEST_ASSERT_EQUAL_INT(-1, score(0));
    ride(6, 100, 170);
    TEST_ASSERT_EQUAL_INT(100, score(1));
}

static void test_missing_power(void)
{
    one_step();
    ride(1, 50, 170);
    ride(51, 100, -1); /* exactly half: still a score, and the gap costs nothing */
    TEST_ASSERT_EQUAL_INT(100, score(1));
    one_step();
    ride(1, 49, 170);
    ride(50, 100, -1);
    TEST_ASSERT_EQUAL_INT(-1, score(0));
    TEST_ASSERT_EQUAL_INT(-1, score(1));
}

static void test_stopping_early(void)
{
    one_step();
    ride(1, 50, 170);
    TEST_ASSERT_EQUAL_INT(100, score(0)); /* live: what has been ridden */
    TEST_ASSERT_EQUAL_INT(47, score(1));  /* 45 of 95 */
}

static void test_easy_steps_count_a_quarter(void)
{
    begin();
    step(100, 40, 50);   /* Z1 */
    step(100, 100, 105); /* Z4 */
    load();
    ride(1, 100, 90);
    ride(101, 200, 50);
    TEST_ASSERT_EQUAL_INT(20, score(1)); /* 25 / (25 + 100) */
}

static void test_short_step_is_judged_on_its_mean(void)
{
    begin();
    step(30, 120, 130); /* 240 to 260 W */
    load();
    for (uint32_t t = 1; t <= 30; t++) { /* nowhere near on any one second, 250 W on the mean */
        cc_wo_score_feed(&e, t, 1, t % 2 ? 150 : 350, 1, 100);
        TEST_ASSERT_EQUAL_INT(t < 30 ? -1 : 100, score(0));
        cc_wo_engine_second(&e, t, 1, 100);
    }
    TEST_ASSERT_EQUAL_INT(100, score(1));
    begin();
    step(30, 120, 130);
    load();
    ride(1, 30, 270); /* 10 W over, the fall-off is 37.5 W */
    TEST_ASSERT_EQUAL_INT(73, score(1));
    begin();
    step(30, 120, 130);
    load();
    ride(1, 15, 250); /* half of it ridden */
    TEST_ASSERT_EQUAL_INT(-1, score(0));
    TEST_ASSERT_EQUAL_INT(50, score(1));
}

static void test_ramp_uses_the_current_range(void)
{
    begin();
    cc_step_t *s = &wo.steps[0];
    step(200, 80, 90);
    s->p0 = 500;
    s->p1 = 1100;
    s->ramp = 1;
    load();
    for (uint32_t t = 1; t <= 200; t++) {
        int32_t lo, hi;
        cc_step_range(s, 200, (int32_t)t, &lo, &hi);
        cc_wo_score_feed(&e, t, 1, lo, 1, lo);
        cc_wo_engine_second(&e, t, 1, lo);
    }
    TEST_ASSERT_EQUAL_INT(100, score(1));
}

static void test_frozen_once_complete_and_no_second_twice(void)
{
    one_step();
    ride(1, 100, 170);
    TEST_ASSERT_EQUAL_INT(1, e.view.complete);
    ride(101, 300, 50);
    TEST_ASSERT_EQUAL_INT(100, score(0));
    one_step();
    ride(1, 50, 170);
    for (int i = 0; i < 100; i++) cc_wo_score_feed(&e, 50, 1, 50, 1, 50);
    TEST_ASSERT_EQUAL_INT(100, score(0));
}

/* Through the core: the pause adds and loses nothing, and the score is saved with the ride. */
static uint32_t now = 1000000;

static void run(int secs, int w)
{
    for (int i = 0; i < secs; i++) {
        if (w >= 0) cc_on_power_sample(now, w, 0, 0, 0);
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

static void test_score_in_the_ride_and_the_meta(void)
{
    hal_fs_t *fs = memfs_new();
    begin();
    step(100, 80, 90);
    uint8_t obj[512], id[8];
    size_t n = cc_cw1_encode(&wo, obj, sizeof obj);
    memcpy(id, obj + 4, 8);
    fs->mkdir(fs, "objects");
    char p[64];
    cc_object_path(p, sizeof p, id, 1);
    memfs_put(fs, p, obj, (uint32_t)n);
    cc_init(fs, now);
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_load_workout(id));
    cc_cmd_start(now);
    run(40, 170);
    TEST_ASSERT_EQUAL_INT(1, cc_view()->score_ok);
    TEST_ASSERT_EQUAL_INT(100, cc_view()->score);
    press(CC_BTN_R, 1100); /* pause */
    run(120, 170);
    press(CC_BTN_R, 100);
    run(20, 170); /* about 60 s of the 100 ridden */
    press(CC_BTN_R, 1100);
    uint32_t timer = cc_view()->timer_s; /* the score's seconds are the ride timer's */
    press(CC_BTN_L, 100);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    cc_tick(now);
    TEST_ASSERT_EQUAL_INT(1, cc_view()->summary.has_score);
    uint32_t ids[2];
    cc_ride_meta_t m;
    TEST_ASSERT_EQUAL_INT(1, cc_rides_list(fs, ids, 2));
    cc_ride_meta_read(fs, ids[0], &m);
    TEST_ASSERT_EQUAL_INT(1, m.has_score);
    /* (timer - 5 settle) of 95 scorable seconds */
    TEST_ASSERT_INT_WITHIN(5, 60, timer); /* the 120 s pause added nothing */
    TEST_ASSERT_EQUAL_INT(((timer - 5) * 1000 + 475) / 950, m.score);
    TEST_ASSERT_EQUAL_INT(m.score, cc_view()->summary.score);
    memfs_free(fs);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_in_range_and_falloff);
    RUN_TEST(test_settle_seconds_do_not_count);
    RUN_TEST(test_missing_power);
    RUN_TEST(test_stopping_early);
    RUN_TEST(test_easy_steps_count_a_quarter);
    RUN_TEST(test_short_step_is_judged_on_its_mean);
    RUN_TEST(test_ramp_uses_the_current_range);
    RUN_TEST(test_frozen_once_complete_and_no_second_twice);
    RUN_TEST(test_score_in_the_ride_and_the_meta);
    return UNITY_END();
}
