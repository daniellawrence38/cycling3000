#include "unity.h"
#include "cc700/ftms.h"

void setUp(void) {}
void tearDown(void) {}

static void test_encoders(void)
{
    uint8_t b[8];
    TEST_ASSERT_EQUAL(1, cc_ftms_enc_request_control(b)); TEST_ASSERT_EQUAL_HEX8(0x00, b[0]);
    TEST_ASSERT_EQUAL(1, cc_ftms_enc_start(b));           TEST_ASSERT_EQUAL_HEX8(0x07, b[0]);
    TEST_ASSERT_EQUAL(2, cc_ftms_enc_stop(b, true));
    TEST_ASSERT_EQUAL_HEX8(0x08, b[0]); TEST_ASSERT_EQUAL_HEX8(0x02, b[1]);

    uint8_t p[] = {0x05, 0xFA, 0x00};                     /* 250 W */
    TEST_ASSERT_EQUAL(3, cc_ftms_enc_set_power(b, 250));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(p, b, 3);

    cc_ftms_sim_t s = {0, 350, 40, 51};                   /* 3.50 %, Crr .004, Cw .51 */
    uint8_t e[] = {0x11, 0x00, 0x00, 0x5E, 0x01, 0x28, 0x33};
    TEST_ASSERT_EQUAL(7, cc_ftms_enc_set_sim(b, &s));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(e, b, 7);

    cc_ftms_sim_t neg = {-1500, -250, 0, 0};              /* -1.5 m/s, -2.50 % */
    uint8_t n[] = {0x11, 0x24, 0xFA, 0x06, 0xFF, 0x00, 0x00};
    cc_ftms_enc_set_sim(b, &neg);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(n, b, 7);
}

static void test_ibd_full(void)
{
    /* flags 0x0244: speed present (bit0 clear), cadence, power, HR */
    uint8_t d[] = {0x44, 0x02, 0xB8, 0x0B, 0xB4, 0x00, 0xFA, 0x00, 0x8C};
    cc_ftms_ibd_t o;
    TEST_ASSERT_TRUE(cc_ftms_parse_ibd(d, sizeof d, &o));
    TEST_ASSERT_TRUE(o.has_speed);   TEST_ASSERT_EQUAL_UINT16(3000, o.speed_x100_kmh);
    TEST_ASSERT_TRUE(o.has_cadence); TEST_ASSERT_EQUAL_UINT16(180, o.cadence_x2);
    TEST_ASSERT_TRUE(o.has_power);   TEST_ASSERT_EQUAL_INT16(250, o.power_w);
    TEST_ASSERT_TRUE(o.has_hr);      TEST_ASSERT_EQUAL_UINT8(140, o.hr_bpm);
    TEST_ASSERT_FALSE(o.has_resistance);
}

static void test_ibd_skips_and_split(void)
{
    /* part 1: more data set (no speed), avg speed, distance, resistance, avg power, energy, elapsed */
    uint8_t a[] = {0xB3, 0x09,               /* 0x09B3 = bits 0,1,4,5,7,8,11 */
                   0x10, 0x27,               /* avg speed */
                   0x01, 0x02, 0x03,         /* distance 0x030201 */
                   0x0A, 0x00,               /* resistance 10 */
                   0x2C, 0x01,               /* avg power */
                   0x01, 0x00, 0x02, 0x00, 0x03, /* energy */
                   0x3C, 0x00};              /* elapsed */
    cc_ftms_ibd_t p1, p2, acc = {0};
    TEST_ASSERT_TRUE(cc_ftms_parse_ibd(a, sizeof a, &p1));
    TEST_ASSERT_FALSE(p1.has_speed);
    TEST_ASSERT_TRUE(p1.has_distance); TEST_ASSERT_EQUAL_UINT32(0x030201, p1.distance_m);
    TEST_ASSERT_TRUE(p1.has_resistance); TEST_ASSERT_EQUAL_INT16(10, p1.resistance);
    TEST_ASSERT_FALSE(p1.has_power);
    uint8_t b[] = {0x40, 0x00, 0x10, 0x27, 0xC8, 0x00};  /* speed 100.00, power 200 */
    TEST_ASSERT_TRUE(cc_ftms_parse_ibd(b, sizeof b, &p2));
    cc_ftms_ibd_merge(&acc, &p1);
    cc_ftms_ibd_merge(&acc, &p2);
    TEST_ASSERT_TRUE(acc.has_speed && acc.has_power && acc.has_resistance);
    TEST_ASSERT_EQUAL_INT16(200, acc.power_w);
}

static void test_ibd_short(void)
{
    uint8_t d[] = {0x44, 0x00, 0xB8, 0x0B, 0xB4};        /* truncated */
    cc_ftms_ibd_t o;
    TEST_ASSERT_FALSE(cc_ftms_parse_ibd(d, sizeof d, &o));
    TEST_ASSERT_FALSE(cc_ftms_parse_ibd(d, 1, &o));
}

static void test_features_range_response(void)
{
    uint8_t f[] = {0x86, 0x44, 0x00, 0x00, 0x0C, 0x20, 0x00, 0x00};
    cc_ftms_features_t ft;
    TEST_ASSERT_TRUE(cc_ftms_parse_features(f, 8, &ft));
    TEST_ASSERT_TRUE(ft.target & CC_FTMS_TS_POWER);
    TEST_ASSERT_TRUE(ft.target & CC_FTMS_TS_SIM);
    TEST_ASSERT_TRUE(ft.machine & CC_FTMS_FM_POWER);

    uint8_t r[] = {0x00, 0x00, 0x08, 0x07, 0x01, 0x00};  /* 0..1800 W step 1 */
    cc_ftms_range_t rg;
    TEST_ASSERT_TRUE(cc_ftms_parse_range(r, 6, &rg));
    TEST_ASSERT_EQUAL_INT16(1800, rg.max);

    uint8_t ok[] = {0x80, 0x05, 0x01};
    cc_ftms_response_t rs;
    TEST_ASSERT_TRUE(cc_ftms_parse_response(ok, 3, &rs));
    TEST_ASSERT_EQUAL_HEX8(0x05, rs.request_op);
    TEST_ASSERT_EQUAL_HEX8(CC_FTMS_RES_SUCCESS, rs.result);
    uint8_t bad[] = {0x81, 0x05, 0x01};
    TEST_ASSERT_FALSE(cc_ftms_parse_response(bad, 3, &rs));
    uint8_t st[] = {0xFF};
    TEST_ASSERT_EQUAL(CC_FTMS_ST_CONTROL_LOST, cc_ftms_parse_status(st, 1));
    TEST_ASSERT_EQUAL(-1, cc_ftms_parse_status(st, 0));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_encoders);
    RUN_TEST(test_ibd_full);
    RUN_TEST(test_ibd_skips_and_split);
    RUN_TEST(test_ibd_short);
    RUN_TEST(test_features_range_response);
    return UNITY_END();
}
