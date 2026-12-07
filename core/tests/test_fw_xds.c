/* test_fw_xds.c: the XDS AD350 power meter's radio-free pieces (fw/main/ble_parse.c, sens_logic.c):
 * payload decode, detection from advertising, the profile decision, the 0x81 start-write decision, the
 * start sequence timing and the rpm to crank counter conversion the core's cadence arithmetic needs.
 * The payload layout comes from one 415-packet capture of one unit (Unverified for other batches). */
#include <string.h>

#include "../../fw/main/ble_parse.c"
#include "../../fw/main/sens_logic.c"
#include "cc700/sensors.h"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

static void pkt(uint8_t b[11], unsigned total, int left, int right, int rpm, unsigned angle, unsigned status)
{
    b[0] = (uint8_t)total; b[1] = (uint8_t)(total >> 8);
    b[2] = (uint8_t)left;  b[3] = (uint8_t)((unsigned)left >> 8);
    b[4] = (uint8_t)right; b[5] = (uint8_t)((unsigned)right >> 8);
    b[6] = (uint8_t)rpm;   b[7] = (uint8_t)((unsigned)rpm >> 8);
    b[8] = (uint8_t)angle; b[9] = (uint8_t)(angle >> 8);
    b[10] = (uint8_t)status;
}

static void test_decode(void)
{
    uint8_t b[11];
    fw_xds_meas_t m;
    pkt(b, 250, 120, 130, 90, 0x0123, 0);
    TEST_ASSERT_EQUAL(0, fw_parse_xds_measurement(b, sizeof b, &m));
    TEST_ASSERT_EQUAL(250, m.total_w);
    TEST_ASSERT_EQUAL(120, m.left);
    TEST_ASSERT_EQUAL(130, m.right);
    TEST_ASSERT_EQUAL(90, m.cadence_rpm);
    TEST_ASSERT_EQUAL_HEX16(0x0123, m.crank_angle);
    TEST_ASSERT_EQUAL(250, m.watts);
    TEST_ASSERT_EQUAL(90, m.rpm);
    /* a byte-exact little-endian check: 0x0102 W is above the limit, 0x0BB8 = 3000 is the limit */
    const uint8_t edge[] = {0xB8, 0x0B, 0x00, 0x00, 0x00, 0x00, 0xFA, 0x00, 0x00, 0x00, 0x00};
    TEST_ASSERT_EQUAL(0, fw_parse_xds_measurement(edge, sizeof edge, &m));
    TEST_ASSERT_EQUAL(3000, m.watts);
    TEST_ASSERT_EQUAL(250, m.rpm);
    /* negative left or right (derived values) decode as signed and do not drop the packet */
    pkt(b, 100, -20, 120, 60, 0, 0);
    TEST_ASSERT_EQUAL(0, fw_parse_xds_measurement(b, sizeof b, &m));
    TEST_ASSERT_EQUAL(-20, m.left);
    TEST_ASSERT_EQUAL(100, m.watts);
    /* a longer packet is accepted, the tail ignored */
    uint8_t lng[14];
    pkt(lng, 77, 30, 47, 70, 0, 0);
    TEST_ASSERT_EQUAL(0, fw_parse_xds_measurement(lng, sizeof lng, &m));
    TEST_ASSERT_EQUAL(77, m.watts);
}

static void test_bounds_status_short(void)
{
    uint8_t b[11];
    fw_xds_meas_t m;
    pkt(b, 3001, 0, 3001, 80, 0, 0);
    TEST_ASSERT_EQUAL(-2, fw_parse_xds_measurement(b, sizeof b, &m));
    TEST_ASSERT_EQUAL(0, m.watts); /* nothing usable from a dropped packet */
    pkt(b, 65535, 0, 0, 80, 0, 0);
    TEST_ASSERT_EQUAL(-2, fw_parse_xds_measurement(b, sizeof b, &m));
    pkt(b, 200, 100, 100, 251, 0, 0);
    TEST_ASSERT_EQUAL(-2, fw_parse_xds_measurement(b, sizeof b, &m));
    pkt(b, 200, 100, 100, -1, 0, 0); /* negative cadence */
    TEST_ASSERT_EQUAL(-2, fw_parse_xds_measurement(b, sizeof b, &m));
    pkt(b, 200, 100, 100, 32767, 0, 0);
    TEST_ASSERT_EQUAL(-2, fw_parse_xds_measurement(b, sizeof b, &m));
    /* status nonzero: pause or idle, 0 W and 0 rpm whatever the other fields say */
    pkt(b, 180, 90, 90, 85, 0, 1);
    TEST_ASSERT_EQUAL(0, fw_parse_xds_measurement(b, sizeof b, &m));
    TEST_ASSERT_EQUAL(0, m.watts);
    TEST_ASSERT_EQUAL(0, m.rpm);
    TEST_ASSERT_EQUAL(1, m.status);
    pkt(b, 180, 90, 90, 85, 0, 0xFF);
    TEST_ASSERT_EQUAL(0, fw_parse_xds_measurement(b, sizeof b, &m));
    TEST_ASSERT_EQUAL(0, m.watts);
    /* too short */
    pkt(b, 180, 90, 90, 85, 0, 0);
    TEST_ASSERT_EQUAL(-1, fw_parse_xds_measurement(b, 10, &m));
    TEST_ASSERT_EQUAL(-1, fw_parse_xds_measurement(b, 0, &m));
}

static void test_detection_from_advertising(void)
{
    fw_adv_t a;
    /* 0x1828 in a complete UUID list with a name: a power meter, XDS profile hint */
    const uint8_t xds[] = {2, 0x01, 0x06, 3, 0x03, 0x28, 0x18, 6, 0x09, 'A', 'D', '3', '5', '0'};
    TEST_ASSERT_EQUAL(0, fw_adv_parse(xds, sizeof xds, &a));
    TEST_ASSERT_EQUAL_HEX8(FW_KIND_BIT(FW_KIND_POWER), a.kinds);
    TEST_ASSERT_TRUE(a.xds);
    TEST_ASSERT_FALSE(a.std_power);
    TEST_ASSERT_EQUAL(FW_PWR_XDS, fw_pwr_profile_hint(a.std_power, a.xds));
    TEST_ASSERT_EQUAL(1, a.n_uuids);
    TEST_ASSERT_EQUAL_HEX16(0x1828, a.uuids[0]);
    TEST_ASSERT_TRUE(fw_name_interesting(a.name));
    /* the same in an incomplete list */
    const uint8_t inc[] = {3, 0x02, 0x28, 0x18};
    TEST_ASSERT_EQUAL(0, fw_adv_parse(inc, sizeof inc, &a));
    TEST_ASSERT_TRUE(a.xds);
    /* a meter that lists 0x1818 too stays on the standard path */
    const uint8_t both[] = {5, 0x03, 0x18, 0x18, 0x28, 0x18};
    TEST_ASSERT_EQUAL(0, fw_adv_parse(both, sizeof both, &a));
    TEST_ASSERT_TRUE(a.std_power);
    TEST_ASSERT_EQUAL(FW_PWR_STANDARD, fw_pwr_profile_hint(a.std_power, a.xds));
    TEST_ASSERT_EQUAL_HEX8(FW_KIND_BIT(FW_KIND_POWER), a.kinds);
    /* a Bluetooth Mesh proxy node (0x1828 as service data too) is not offered as a power meter */
    const uint8_t mesh[] = {3, 0x03, 0x28, 0x18, 6, 0x16, 0x28, 0x18, 1, 2, 3};
    TEST_ASSERT_EQUAL(0, fw_adv_parse(mesh, sizeof mesh, &a));
    TEST_ASSERT_FALSE(a.xds);
    TEST_ASSERT_EQUAL_HEX8(0, a.kinds);
    /* a standard meter is unchanged: no xds flag, same kinds */
    const uint8_t std[] = {3, 0x03, 0x18, 0x18};
    TEST_ASSERT_EQUAL(0, fw_adv_parse(std, sizeof std, &a));
    TEST_ASSERT_FALSE(a.xds);
    TEST_ASSERT_TRUE(a.std_power);
    TEST_ASSERT_EQUAL_HEX8(FW_KIND_BIT(FW_KIND_POWER), a.kinds);
    TEST_ASSERT_EQUAL(FW_PWR_NONE, fw_pwr_profile_hint(0, 0));
    /* the scan list merges the flags and offers it as a power meter */
    fw_scan_list_t l;
    fw_scan_clear(&l);
    int ann;
    const uint8_t addr[6] = {1, 2, 3, 4, 5, 6};
    TEST_ASSERT_EQUAL(0, fw_adv_parse(xds, sizeof xds, &a));
    fw_scan_ent_t *e = fw_scan_report(&l, addr, 0, -60, &a, 100, &ann);
    TEST_ASSERT_TRUE(ann);
    TEST_ASSERT_TRUE(e->xds);
    int idx[4];
    TEST_ASSERT_EQUAL(1, fw_scan_visible(&l, FW_KIND_ALL, idx, 4));
    TEST_ASSERT_EQUAL(FW_KIND_POWER, fw_scan_kind(e->kinds, FW_KIND_ALL));
}

static void test_profile_decision(void)
{
    TEST_ASSERT_EQUAL(FW_PWR_STANDARD, fw_pwr_profile(1, 0, 0));
    TEST_ASSERT_EQUAL(FW_PWR_STANDARD, fw_pwr_profile(1, 1, 1)); /* 0x1818 wins */
    TEST_ASSERT_EQUAL(FW_PWR_XDS, fw_pwr_profile(0, 1, 1));
    TEST_ASSERT_EQUAL(FW_PWR_NONE, fw_pwr_profile(0, 1, 0));     /* 0x1828 without 0x2A55: not ours */
    TEST_ASSERT_EQUAL(FW_PWR_NONE, fw_pwr_profile(0, 0, 0));
}

static void test_write_status(void)
{
    TEST_ASSERT_TRUE(fw_xds_write_ok(0));
    TEST_ASSERT_TRUE(fw_xds_write_ok(0x81));
    TEST_ASSERT_TRUE(fw_xds_write_ok(0x181)); /* NimBLE reports ATT errors as 0x100 | code */
    TEST_ASSERT_FALSE(fw_xds_write_ok(0x103)); /* write not permitted */
    TEST_ASSERT_FALSE(fw_xds_write_ok(7));
    const uint8_t cmd[] = {0x02, 0x16, 0xAA, 0x10};
    TEST_ASSERT_EQUAL_MEMORY(cmd, FW_XDS_START_CMD, 4);
}

static void test_start_sequence(void)
{
    fw_xds_start_t s;
    fw_xds_start_reset(&s);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 5000)); /* idle: nothing */
    /* data arrives after the first write: no retry */
    fw_xds_start_begin(&s, 1000);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 1799));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_WRITE, fw_xds_start_tick(&s, 1800));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 1801));
    fw_xds_start_data(&s);
    TEST_ASSERT_EQUAL(FW_XDS_STREAMING, s.state);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 60000));
    /* no data: retry once after 3 s, then give up after 3 s more */
    fw_xds_start_begin(&s, 10000);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_WRITE, fw_xds_start_tick(&s, 10800));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 13799));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_RETRY, fw_xds_start_tick(&s, 13800));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 16799));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_GIVE_UP, fw_xds_start_tick(&s, 16800));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 40000));
    /* data after the retry still ends the sequence */
    fw_xds_start_begin(&s, 0);
    fw_xds_start_tick(&s, 800);
    fw_xds_start_tick(&s, 3800);
    fw_xds_start_data(&s);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 7000));
    /* data that arrives early (before the 800 ms are over) also counts */
    fw_xds_start_begin(&s, 0);
    fw_xds_start_data(&s);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 900));
    /* tick wraparound of the millisecond clock */
    fw_xds_start_begin(&s, 0xFFFFFF00u);
    TEST_ASSERT_EQUAL(FW_XDS_ACT_NONE, fw_xds_start_tick(&s, 0xFFFFFF10u));
    TEST_ASSERT_EQUAL(FW_XDS_ACT_WRITE, fw_xds_start_tick(&s, 0x00000230u));
    fw_xds_start_reset(&s);
    TEST_ASSERT_EQUAL(FW_XDS_IDLE, s.state);
}

/* Feed the converter at a steady rate through the core's own power-meter arithmetic and read back
 * the cadence the ride would show. */
static void run(fw_xds_crank_t *c, cc_sensors_t *cs, uint32_t t0, uint32_t t1, uint32_t step, int rpm)
{
    for (uint32_t t = t0; t <= t1; t += step) {
        uint16_t revs, ct;
        fw_xds_crank_feed(c, t, rpm, &revs, &ct);
        cc_sensors_power(cs, t, 200, 1, revs, ct);
    }
}

static void test_cadence_through_core(void)
{
    static const int RPMS[] = {40, 60, 90, 117, 180};
    static const uint32_t STEPS[] = {250, 500, 1000};
    for (unsigned r = 0; r < sizeof RPMS / sizeof RPMS[0]; r++)
        for (unsigned s = 0; s < sizeof STEPS / sizeof STEPS[0]; s++) {
            fw_xds_crank_t c;
            cc_sensors_t cs;
            memset(&c, 0, sizeof c);
            cc_sensors_init(&cs);
            run(&c, &cs, 1000, 20000, STEPS[s], RPMS[r]);
            int32_t rpm = -1;
            TEST_ASSERT_TRUE(cc_sensors_cadence(&cs, 20000, &rpm));
            TEST_ASSERT_INT32_WITHIN(2, RPMS[r], rpm);
        }
}

static void test_cadence_stop_resume_and_stale(void)
{
    fw_xds_crank_t c;
    cc_sensors_t cs;
    memset(&c, 0, sizeof c);
    cc_sensors_init(&cs);
    run(&c, &cs, 1000, 10000, 500, 90);
    /* pedalling stops (status pause or 0 rpm): power keeps arriving, cadence reads 0 after 3 s */
    run(&c, &cs, 10500, 16000, 500, 0);
    int32_t rpm = -1;
    TEST_ASSERT_TRUE(cc_sensors_cadence(&cs, 16000, &rpm));
    TEST_ASSERT_EQUAL(0, rpm);
    /* a long silence (link lost, reconnect) then pedalling: no one-revolution-over-the-gap artefact */
    run(&c, &cs, 60000, 70000, 500, 75);
    TEST_ASSERT_TRUE(cc_sensors_cadence(&cs, 70000, &rpm));
    TEST_ASSERT_INT32_WITHIN(2, 75, rpm);
    /* pedalling again after a pause with power still streaming */
    run(&c, &cs, 70500, 73000, 500, 0);
    run(&c, &cs, 73500, 82000, 500, 100);
    TEST_ASSERT_TRUE(cc_sensors_cadence(&cs, 82000, &rpm));
    TEST_ASSERT_INT32_WITHIN(2, 100, rpm);
    /* no packets at all: power lost after 3 s, so no cadence */
    TEST_ASSERT_FALSE(cc_sensors_cadence(&cs, 82000 + 3500, &rpm));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_decode);
    RUN_TEST(test_bounds_status_short);
    RUN_TEST(test_detection_from_advertising);
    RUN_TEST(test_profile_decision);
    RUN_TEST(test_write_status);
    RUN_TEST(test_start_sequence);
    RUN_TEST(test_cadence_through_core);
    RUN_TEST(test_cadence_stop_resume_and_stale);
    return UNITY_END();
}
