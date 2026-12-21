/* Alert beeps (QUESTIONS Q59) and the eat and drink reminders (Q60), through the core. */
#include <stdio.h>
#include <string.h>

#include "cc700/core.h"
#include "cc700/provisional.h"
#include "memfs.h"
#include "unity.h"

static hal_fs_t *fs;
static uint32_t now;
static uint32_t seen_seq, last_beep_ms, min_gap;
static int beeps;                  /* since the last take() */
static int power = 200;            /* W sent each second; < 0 none */
static int fuel_banners;
static int fuel_up;
static char fuel_title[32], fuel_sub[48];

void setUp(void)
{
    fs = memfs_new();
    now = 1000000;
    seen_seq = 0;
    last_beep_ms = 0;
    min_gap = 0xFFFFFFFFu;
    beeps = fuel_banners = fuel_up = 0;
    power = 200;
    cc_init(fs, now);
}
void tearDown(void) { memfs_free(fs); }

static void tick(void)
{
    now += 100;
    cc_tick(now);
    const cc_view_t *v = cc_view();
    if (v->beep_seq != seen_seq) {
        TEST_ASSERT_EQUAL_UINT(seen_seq + 1, v->beep_seq); /* one at a time */
        seen_seq = v->beep_seq;
        if (last_beep_ms && now - last_beep_ms < min_gap) min_gap = now - last_beep_ms;
        last_beep_ms = now;
        beeps++;
    }
    int up = v->banner.id == CC_AL_FUEL;
    if (up && !fuel_up) {
        fuel_banners++;
        snprintf(fuel_title, sizeof fuel_title, "%s", v->banner.title);
        snprintf(fuel_sub, sizeof fuel_sub, "%s", v->banner.sub);
    }
    fuel_up = up;
}

static void run(int secs)
{
    for (int i = 0; i < secs; i++) {
        if (power >= 0) cc_on_power_sample(now, power, 0, 0, 0);
        for (int k = 0; k < 10; k++) tick();
    }
}

static int take(void)
{
    int n = beeps;
    beeps = 0;
    return n;
}

static void cfg(int sounds, int drink, int eat)
{
    cc_alertcfg_t c = {(uint8_t)sounds, (uint8_t)drink, (uint16_t)eat};
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_alert_cfg(&c));
}

static void press(cc_btn_t b, uint32_t ms)
{
    cc_on_button(now, b, 1);
    for (uint32_t i = 0; i < ms / 100; i++) tick();
    cc_on_button(now, b, 0);
    cc_tick(now);
}

/* Start, and let the GPS-lost alert (there is no GPS here) come and go. */
static void start(void)
{
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_start(now));
    run(20);
}

static void test_defaults(void)
{
    TEST_ASSERT_EQUAL_INT(1, cc_view()->alert_cfg.sounds);
    TEST_ASSERT_EQUAL_INT(15, cc_view()->alert_cfg.drink_min);
    TEST_ASSERT_EQUAL_INT(300, cc_view()->alert_cfg.eat_kj);
    cc_alertcfg_t bad = {1, 7, 300};
    TEST_ASSERT_EQUAL_INT(-2, cc_cmd_alert_cfg(&bad));
}

static void test_warning_beeps_three_times_apart(void)
{
    start(); /* GPS lost at 10 s */
    TEST_ASSERT_EQUAL_INT(3, take());
    TEST_ASSERT_TRUE(min_gap >= CC_BEEP_GAP_MS);
    cc_on_battery(14, 0);
    run(10);
    TEST_ASSERT_EQUAL_INT(3, take());
    press(CC_BTN_R, 100); /* a lap is silent */
    run(10);
    TEST_ASSERT_EQUAL_INT(0, take());
}

static void test_pending_beeps_do_not_add_up(void)
{
    cc_cmd_start(now);
    run(9);
    take();
    cc_on_battery(4, 0); /* in the same second as GPS lost: two warnings, three beeps */
    run(10);
    TEST_ASSERT_EQUAL_INT(3, take());
}

static void test_sounds_off_clears_pending(void)
{
    start();
    take();
    cc_on_battery(14, 0);
    run(1);
    int first = take();
    TEST_ASSERT_TRUE(first < 3);
    cfg(0, 15, 300);
    run(10);
    TEST_ASSERT_EQUAL_INT(0, take());
    cc_on_battery(4, 0);
    run(10);
    TEST_ASSERT_EQUAL_INT(0, take());
}

static void test_nothing_pending_after_finish(void)
{
    start();
    take();
    /* Finish with beeps still to come: the low-battery warning falls in the second the pause hold
       fires, and the menu is used with no time passing. */
    cc_on_button(now, CC_BTN_R, 1);
    for (int i = 0; i < 9; i++) tick();
    cc_on_battery(14, 0);
    tick();
    TEST_ASSERT_EQUAL_INT(CC_RS_PAUSED, cc_view()->state);
    TEST_ASSERT_EQUAL_INT(1, take()); /* two more are pending */
    cc_on_button(now, CC_BTN_R, 0);
    cc_on_button(now, CC_BTN_L, 1);
    cc_on_button(now, CC_BTN_L, 0);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    for (int i = 0; i < 50; i++) tick();
    TEST_ASSERT_EQUAL_INT(0, take());
    cc_cmd_summary_done();
    cc_on_battery(90, 0);
    cc_cmd_start(now);
    for (int i = 0; i < 9; i++) tick(); /* before the new ride's first second */
    TEST_ASSERT_EQUAL_INT(0, take());
}

static void test_step_changes_and_complete(void)
{
    static cc_workout_t wo;
    memset(&wo, 0, sizeof wo);
    snprintf(wo.name, sizeof wo.name, "Beeps");
    wo.nsteps = 3;
    static const uint16_t secs[3] = {30, 10, 20};
    for (int i = 0; i < 3; i++) {
        wo.steps[i].secs = secs[i];
        wo.steps[i].p0 = 500;
        wo.steps[i].p1 = 600;
        snprintf(wo.steps[i].label, sizeof wo.steps[i].label, "S");
    }
    uint8_t obj[512], id[8];
    size_t n = cc_cw1_encode(&wo, obj, sizeof obj);
    memcpy(id, obj + 4, 8);
    char p[64];
    cc_object_path(p, sizeof p, id, 1);
    memfs_put(fs, p, obj, (uint32_t)n);
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_load_workout(id));
    start();
    take();
    run(15); /* 35 s: the first change */
    TEST_ASSERT_EQUAL_INT(1, take());
    run(10); /* 45 s: out of the short step */
    TEST_ASSERT_EQUAL_INT(1, take());
    run(20); /* complete */
    TEST_ASSERT_EQUAL_INT(1, take());
}

static void test_drink_on_the_timer_not_while_paused(void)
{
    cfg(1, 10, 0);
    start();
    take();
    run(400);
    press(CC_BTN_R, 1100); /* pause */
    run(900);
    press(CC_BTN_R, 100);
    run(170);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
    run(20);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    TEST_ASSERT_EQUAL_STRING("DRINK", fuel_title);
    TEST_ASSERT_EQUAL_STRING("10 min since the last one", fuel_sub);
    TEST_ASSERT_EQUAL_INT(2, take());
    run(600);
    TEST_ASSERT_EQUAL_INT(2, fuel_banners);
}

static void test_eat_on_work_with_and_without_power(void)
{
    cfg(1, 0, 200);
    power = 250; /* 200 kJ in 800 s */
    start();
    run(770);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
    run(20);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    TEST_ASSERT_EQUAL_STRING("EAT", fuel_title);
    TEST_ASSERT_EQUAL_STRING("200 kJ since the last one", fuel_sub);
}

static void test_eat_without_a_power_meter(void)
{
    cfg(1, 0, 200);
    power = -1; /* 60 % of 200 W: 120 J a second, 200 kJ after 1667 s */
    start();
    run(1630);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
    run(30);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
}

static void test_both_share_a_banner(void)
{
    cfg(1, 10, 200);
    power = 334; /* 200 kJ at 599 s, so both fall due close together */
    start();
    run(375);
    press(CC_BTN_R, 100); /* a lap banner over the moment they are due */
    run(200);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
    run(3);
    press(CC_BTN_R, 100);
    run(10);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    TEST_ASSERT_EQUAL_STRING("EAT AND DRINK", fuel_title);
    TEST_ASSERT_EQUAL_STRING("200 kJ \xC2\xB7 10 min", fuel_sub);
}

static void test_delayed_not_dropped_and_counts_from_when_due(void)
{
    cfg(1, 10, 0);
    start(); /* 20 s ridden */
    run(578);
    press(CC_BTN_R, 100); /* a lap at about 599 s: its banner is up when the drink falls due */
    take();
    run(2);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
    run(6);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    TEST_ASSERT_TRUE(cc_view()->timer_s >= 603);
    run(1199 - (int)cc_view()->timer_s);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    run(2); /* 1200 s: ten minutes after it was due, not after it was shown */
    TEST_ASSERT_EQUAL_INT(2, fuel_banners);
}

static void test_option_changed_mid_ride(void)
{
    cfg(1, 30, 0);
    start();
    run(1500);
    cfg(1, 10, 0);
    run(590);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
    run(20);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    cfg(1, 0, 0);
    run(1200);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    cfg(1, 0, 200); /* a lot of work already done: still 200 kJ from now */
    run(990);
    TEST_ASSERT_EQUAL_INT(1, fuel_banners);
    run(20);
    TEST_ASSERT_EQUAL_INT(2, fuel_banners);
}

static void test_reset_at_start(void)
{
    cfg(1, 10, 0);
    start();
    run(500);
    press(CC_BTN_R, 1100);
    press(CC_BTN_L, 100);
    cc_cmd_pause_menu_select(now, CC_PM_FINISH);
    cc_cmd_summary_done();
    cc_tick(now);
    start();
    run(560);
    TEST_ASSERT_EQUAL_INT(0, fuel_banners);
}

/* A route north up a meridian: a left turn at 300 m, a "continue" at 600 m, a right turn at 900 m. */
static void test_turn_beeps_once(void)
{
    enum { N = 151 };
    static int32_t lat[N], lon[N];
    for (int i = 0; i < N; i++) {
        lat[i] = -339000000 + i * 899; /* about 10 m */
        lon[i] = 1512000000;
    }
    static cc_turn_t tn[3];
    memset(tn, 0, sizeof tn);
    tn[0].dist_m = 300; tn[0].type = CC_TURN_LEFT;
    tn[1].dist_m = 600; tn[1].type = CC_TURN_CONTINUE;
    tn[2].dist_m = 900; tn[2].type = CC_TURN_RIGHT;
    static uint8_t obj[8192];
    size_t n = cc_cr1_encode("Turns", lat, lon, N, 1500, 0, NULL, 0, 0, tn, 3, NULL, 0, obj, sizeof obj);
    TEST_ASSERT_TRUE(n > 0);
    uint8_t id[8];
    memcpy(id, obj + 4, 8);
    char p[64];
    cc_object_path(p, sizeof p, id, 2);
    memfs_put(fs, p, obj, (uint32_t)n);
    TEST_ASSERT_EQUAL_INT(0, cc_cmd_load_route(id));
    cfg(1, 0, 0);
    cc_cmd_start(now);
    int at[8], nat = 0;
    for (int i = 0; i < 100; i++) { /* 10 m/s */
        hal_gnss_fix_t f;
        memset(&f, 0, sizeof f);
        f.valid = 1;
        f.lat_e7 = lat[i];
        f.lon_e7 = lon[i];
        f.speed_mps = 10.0f;
        cc_on_gnss(now, &f);
        take();
        run(1);
        if (take() && nat < 8) at[nat++] = i * 10;
    }
    TEST_ASSERT_EQUAL_INT(2, nat);
    TEST_ASSERT_INT_WITHIN(15, 200, at[0]);
    TEST_ASSERT_INT_WITHIN(15, 800, at[1]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_defaults);
    RUN_TEST(test_warning_beeps_three_times_apart);
    RUN_TEST(test_pending_beeps_do_not_add_up);
    RUN_TEST(test_sounds_off_clears_pending);
    RUN_TEST(test_nothing_pending_after_finish);
    RUN_TEST(test_step_changes_and_complete);
    RUN_TEST(test_drink_on_the_timer_not_while_paused);
    RUN_TEST(test_eat_on_work_with_and_without_power);
    RUN_TEST(test_eat_without_a_power_meter);
    RUN_TEST(test_both_share_a_banner);
    RUN_TEST(test_delayed_not_dropped_and_counts_from_when_due);
    RUN_TEST(test_option_changed_mid_ride);
    RUN_TEST(test_reset_at_start);
    RUN_TEST(test_turn_beeps_once);
    return UNITY_END();
}
