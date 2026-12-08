/* test_ant_pages.c: the ANT+ heart rate and bicycle power page decoders (fw/main/ant_pages.c), on the
 * host. The pages are built by hand from the public device profiles' field layouts (QUESTIONS Q61); none
 * was captured from our unit. */
#include <string.h>

#include "../../fw/main/ant_pages.c"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void test_hr_page_fields(void)
{
    /* page 4 with the toggle bit set: previous beat time in bytes 2-3, beat time 0x1240, count 0x21, 72 bpm */
    const uint8_t p[8] = {0x84, 0x00, 0x30, 0x12, 0x40, 0x12, 0x21, 72};
    ant_hr_t h;
    TEST_ASSERT_EQUAL(1, ant_hr_decode(p, &h));
    TEST_ASSERT_EQUAL(72, h.bpm);
    TEST_ASSERT_EQUAL_UINT16(0x1240, h.beat_time);
    TEST_ASSERT_EQUAL(0x21, h.beat_count);
    TEST_ASSERT_EQUAL(4, h.page); /* the toggle bit is not part of the page number */
    /* the same page without the toggle bit decodes the same */
    uint8_t q[8];
    memcpy(q, p, 8);
    q[0] = 0x04;
    ant_hr_t h2;
    TEST_ASSERT_EQUAL(1, ant_hr_decode(q, &h2));
    TEST_ASSERT_EQUAL(h.bpm, h2.bpm);
    TEST_ASSERT_EQUAL(h.page, h2.page);
    /* any page number carries the same tail: page 0, 1, 2, 3 */
    for (uint8_t pg = 0; pg < 4; pg++) {
        q[0] = (uint8_t)(pg | (pg & 1 ? 0x80 : 0));
        TEST_ASSERT_EQUAL(1, ant_hr_decode(q, &h2));
        TEST_ASSERT_EQUAL(72, h2.bpm);
        TEST_ASSERT_EQUAL(pg, h2.page);
    }
    /* a computed heart rate of 0 is "not valid yet" */
    q[7] = 0;
    TEST_ASSERT_EQUAL(0, ant_hr_decode(q, &h2));
    /* the extremes */
    q[7] = 255;
    TEST_ASSERT_EQUAL(1, ant_hr_decode(q, &h2));
    TEST_ASSERT_EQUAL(255, h2.bpm);
    q[7] = 1;
    TEST_ASSERT_EQUAL(1, ant_hr_decode(q, &h2));
    TEST_ASSERT_EQUAL(1, h2.bpm);
}

static void pg10(uint8_t *p, uint8_t ev, uint8_t pedal, uint8_t cad, uint16_t acc, uint16_t pw)
{
    p[0] = 0x10;
    p[1] = ev;
    p[2] = pedal;
    p[3] = cad;
    p[4] = (uint8_t)acc;
    p[5] = (uint8_t)(acc >> 8);
    p[6] = (uint8_t)pw;
    p[7] = (uint8_t)(pw >> 8);
}

static void test_power_page_10_fields(void)
{
    ant_pwr_t s;
    ant_pwr_reset(&s);
    ant_pwr_sample_t o;
    uint8_t p[8];
    pg10(p, 7, 0x80 | 55, 90, 1000, 210);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 100, p, &o));
    TEST_ASSERT_EQUAL(0x10, o.page);
    TEST_ASSERT_EQUAL(210, o.watts);
    TEST_ASSERT_EQUAL(1, o.has_cadence);
    TEST_ASSERT_EQUAL(90, o.cadence_rpm);
    TEST_ASSERT_EQUAL(1, o.has_balance);
    TEST_ASSERT_EQUAL(55, o.balance_pct);
    TEST_ASSERT_EQUAL(1, o.balance_right);
    TEST_ASSERT_EQUAL(0, o.has_avg); /* the first page has nothing to difference against */
    TEST_ASSERT_EQUAL(1, o.events);
    /* next event: average power from the accumulated power (two events, 420 W accumulated: 210 W) */
    pg10(p, 9, 0xFF, 0xFF, 1420, 200);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 600, p, &o));
    TEST_ASSERT_EQUAL(200, o.watts);
    TEST_ASSERT_EQUAL(2, o.events);
    TEST_ASSERT_EQUAL(1, o.has_avg);
    TEST_ASSERT_EQUAL(210, o.avg_watts);
    TEST_ASSERT_EQUAL(0, o.has_cadence); /* 0xFF is invalid */
    TEST_ASSERT_EQUAL(0, o.has_balance); /* 0xFF is not used */
}

static void test_power_repeated_event_count_is_no_new_data(void)
{
    ant_pwr_t s;
    ant_pwr_reset(&s);
    ant_pwr_sample_t o;
    uint8_t p[8];
    pg10(p, 40, 0xFF, 80, 5000, 150);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 0, p, &o));
    for (int i = 1; i <= 8; i++) /* the meter repeats the page at 4 Hz while the rider freewheels */
        TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, (uint32_t)i * 250, p, &o));
    pg10(p, 41, 0xFF, 80, 5150, 150);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 2250, p, &o));
    TEST_ASSERT_EQUAL(1, o.events);
    TEST_ASSERT_EQUAL(150, o.avg_watts);
}

static void test_power_event_count_rollover(void)
{
    ant_pwr_t s;
    ant_pwr_reset(&s);
    ant_pwr_sample_t o;
    uint8_t p[8];
    pg10(p, 254, 0xFF, 70, 65500, 100);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 0, p, &o));
    pg10(p, 255, 0xFF, 70, 65600 - 65536 + 0, 100); /* accumulated power wraps too: 65500 + 100 = 64 mod 65536 */
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 800, p, &o));
    TEST_ASSERT_EQUAL(1, o.events);
    TEST_ASSERT_EQUAL(100, o.avg_watts);
    pg10(p, 0, 0xFF, 70, 164, 100); /* 255 -> 0 */
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 1600, p, &o));
    TEST_ASSERT_EQUAL(1, o.events);
    TEST_ASSERT_EQUAL(100, o.avg_watts);
    pg10(p, 0, 0xFF, 70, 164, 100); /* and the repeat of the wrapped count is still a repeat */
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 1850, p, &o));
    pg10(p, 3, 0xFF, 70, 464, 100); /* 0 -> 3: three events */
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 3000, p, &o));
    TEST_ASSERT_EQUAL(3, o.events);
    TEST_ASSERT_EQUAL(100, o.avg_watts);
}

static void test_power_invalid_and_unknown_pages(void)
{
    ant_pwr_t s;
    ant_pwr_reset(&s);
    ant_pwr_sample_t o;
    uint8_t p[8];
    pg10(p, 1, 0xFF, 80, 10, 0xFFFF);
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 0, p, &o)); /* 65535 W is not a reading */
    pg10(p, 1, 0x80 | 120, 80, 10, 0); /* a pedal percentage above 100 is not used, but 0 W is a reading */
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 0, p, &o));
    TEST_ASSERT_EQUAL(0, o.watts);
    TEST_ASSERT_EQUAL(0, o.has_balance);
    /* calibration (0x01), wheel torque (0x11), crank torque frequency (0x20), manufacturer (0x50/0x51) */
    const uint8_t pages[] = {0x01, 0x11, 0x20, 0x50, 0x51, 0x00, 0xFF};
    for (unsigned i = 0; i < sizeof pages; i++) {
        memset(p, 0x55, 8);
        p[0] = pages[i];
        TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 10, p, &o));
    }
    /* a meter that has gone silent for a while and comes back at the same count: one page is dropped, the
       next real event is taken (reset on a reopened channel starts afresh) */
    ant_pwr_reset(&s);
    pg10(p, 1, 0xFF, 80, 10, 5);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 20, p, &o));
}

static void pg12(uint8_t *p, uint8_t ev, uint8_t ticks, uint8_t cad, uint16_t period, uint16_t torque)
{
    p[0] = 0x12;
    p[1] = ev;
    p[2] = ticks;
    p[3] = cad;
    p[4] = (uint8_t)period;
    p[5] = (uint8_t)(period >> 8);
    p[6] = (uint8_t)torque;
    p[7] = (uint8_t)(torque >> 8);
}

static void test_power_page_12_crank_torque(void)
{
    ant_pwr_t s;
    ant_pwr_reset(&s);
    ant_pwr_sample_t o;
    uint8_t p[8];
    /* 90 rpm is 1365.33 ticks of 1/2048 s a revolution; 20 Nm is 640 in 1/32 Nm: 128*pi*640/1365 = 188.5 W */
    pg12(p, 10, 10, 90, 20000, 5000);
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 0, p, &o)); /* a power needs two pages */
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 100, p, &o)); /* and a repeat is no event */
    pg12(p, 11, 11, 90, 21365, 5640);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 800, p, &o));
    TEST_ASSERT_EQUAL(0x12, o.page);
    TEST_ASSERT_EQUAL(189, o.watts);
    TEST_ASSERT_EQUAL(1, o.events);
    TEST_ASSERT_EQUAL(1, o.has_cadence);
    TEST_ASSERT_EQUAL(90, o.cadence_rpm);
    /* two events at once: 1280 / 2731 */
    pg12(p, 13, 13, 0xFF, 24096, 6920);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 2200, p, &o));
    TEST_ASSERT_EQUAL(188, o.watts);
    TEST_ASSERT_EQUAL(2, o.events);
    TEST_ASSERT_EQUAL(0, o.has_cadence);
    /* the accumulated period and torque wrap at 16 bits, and so does the event count */
    ant_pwr_reset(&s);
    pg12(p, 255, 255, 90, 65000, 65200);
    ant_pwr_feed(&s, 0, p, &o);
    pg12(p, 0, 0, 90, (uint16_t)(65000 + 1365), (uint16_t)(65200 + 640));
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 700, p, &o));
    TEST_ASSERT_EQUAL(189, o.watts);
    TEST_ASSERT_EQUAL(1, o.events);
    /* no change in the period is skipped (it would divide by zero) */
    pg12(p, 1, 1, 90, (uint16_t)(65000 + 1365), (uint16_t)(65200 + 700));
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 1400, p, &o));
}

static void test_page_12_yields_to_page_10(void)
{
    ant_pwr_t s;
    ant_pwr_reset(&s);
    ant_pwr_sample_t o;
    uint8_t p[8];
    pg10(p, 1, 0xFF, 80, 100, 150);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 1000, p, &o));
    pg12(p, 5, 5, 80, 1000, 100);
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 1100, p, &o)); /* a meter sending both is read from 0x10 */
    pg12(p, 6, 6, 80, 2500, 400);
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 1900, p, &o));
    /* once 0x10 has been quiet for 5 s the torque page is used (the first one only primes it) */
    pg12(p, 7, 7, 80, 4000, 700);
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 6200, p, &o));
    pg12(p, 8, 8, 80, 5500, 1100);
    TEST_ASSERT_EQUAL(1, ant_pwr_feed(&s, 6900, p, &o));
}

static void test_calibration_page_01(void)
{
    ant_cal_t c;
    const uint8_t ok[8] = {0x01, 0xAC, 0x01, 0xFF, 0xFF, 0xFF, 0x85, 0xFF}; /* offset -123 */
    TEST_ASSERT_EQUAL(1, ant_cal_decode(ok, &c));
    TEST_ASSERT_EQUAL(1, c.success);
    TEST_ASSERT_EQUAL_UINT8(1, c.autozero);
    TEST_ASSERT_EQUAL_INT16(-123, c.offset);
    const uint8_t bad[8] = {0x01, 0xAF, 0x00, 0xFF, 0xFF, 0xFF, 0x34, 0x12};
    TEST_ASSERT_EQUAL(1, ant_cal_decode(bad, &c));
    TEST_ASSERT_EQUAL(0, c.success);
    TEST_ASSERT_EQUAL_INT16(0x1234, c.offset);
    /* other calibration IDs and other pages are not an answer */
    for (int id = 0; id < 256; id++) {
        uint8_t p[8] = {0x01, (uint8_t)id, 0, 0xFF, 0xFF, 0xFF, 0, 0};
        TEST_ASSERT_EQUAL(id == 0xAC || id == 0xAF, ant_cal_decode(p, &c));
    }
    const uint8_t other[8] = {0x10, 0xAC, 0, 0, 0, 0, 0, 0};
    TEST_ASSERT_EQUAL(0, ant_cal_decode(other, &c));
    /* page 0x01 is never power data */
    ant_pwr_t s;
    ant_pwr_sample_t o;
    ant_pwr_reset(&s);
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 1000, ok, &o));
    TEST_ASSERT_EQUAL(0, ant_pwr_feed(&s, 2000, bad, &o));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_hr_page_fields);
    RUN_TEST(test_power_page_10_fields);
    RUN_TEST(test_power_repeated_event_count_is_no_new_data);
    RUN_TEST(test_power_event_count_rollover);
    RUN_TEST(test_power_invalid_and_unknown_pages);
    RUN_TEST(test_power_page_12_crank_torque);
    RUN_TEST(test_page_12_yields_to_page_10);
    RUN_TEST(test_calibration_page_01);
    return UNITY_END();
}
