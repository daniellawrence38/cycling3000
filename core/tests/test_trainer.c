#include <string.h>

#include "unity.h"
#include "cc700/trainer.h"

typedef struct { uint8_t buf[16][8]; size_t len[16]; int n; } wlog_t;
static wlog_t W;
static cc_trainer_t T;

static int wr(void *ctx, const uint8_t *b, size_t n)
{
    wlog_t *w = ctx;
    if (w->n < 16) { memcpy(w->buf[w->n], b, n); w->len[w->n] = n; }
    w->n++;
    return 0;
}

static uint8_t last_op(void) { return W.buf[W.n - 1][0]; }
static void resp(uint32_t now, uint8_t op, uint8_t res)
{
    uint8_t r[3] = {0x80, op, res};
    cc_trainer_on_cp_indication(&T, now, r, 3);
}

static const cc_ftms_features_t FEAT = {0x4486, CC_FTMS_TS_POWER | CC_FTMS_TS_SIM};

void setUp(void)
{
    memset(&W, 0, sizeof W);
    cc_trainer_init(&T, NULL, wr, &W);
}
void tearDown(void) {}

/* Bring the trainer to READY at t=0..2 */
static void ready(void)
{
    cc_trainer_on_ready(&T, 0, &FEAT, NULL);
    resp(1, 0x00, 1);
    resp(2, 0x07, 1);
}

static void test_handshake(void)
{
    cc_trainer_on_ready(&T, 0, &FEAT, NULL);
    TEST_ASSERT_EQUAL(1, W.n); TEST_ASSERT_EQUAL_HEX8(0x00, last_op());
    TEST_ASSERT_EQUAL(CC_TRAINER_REQ_CONTROL, T.state);
    resp(10, 0x00, 1);
    TEST_ASSERT_EQUAL(2, W.n); TEST_ASSERT_EQUAL_HEX8(0x07, last_op());
    resp(20, 0x07, 1);
    TEST_ASSERT_EQUAL(CC_TRAINER_READY, T.state);
    TEST_ASSERT_EQUAL(2, W.n);              /* no target yet, nothing sent */
    TEST_ASSERT_TRUE(cc_trainer_supports_erg(&T));
    TEST_ASSERT_TRUE(cc_trainer_supports_sim(&T));
}

static void test_target_before_ready_is_applied(void)
{
    cc_trainer_set_erg(&T, 180);
    ready();
    TEST_ASSERT_EQUAL(3, W.n);
    uint8_t e[] = {0x05, 0xB4, 0x00};
    TEST_ASSERT_EQUAL_HEX8_ARRAY(e, W.buf[2], 3);
}

static void test_single_outstanding_and_coalesce(void)
{
    ready();
    cc_trainer_set_erg(&T, 200); cc_trainer_tick(&T, 100);
    TEST_ASSERT_EQUAL(3, W.n);
    cc_trainer_set_erg(&T, 210); cc_trainer_tick(&T, 150);
    cc_trainer_set_erg(&T, 220); cc_trainer_tick(&T, 200);
    TEST_ASSERT_EQUAL(3, W.n);              /* still waiting on the 200 W write */
    resp(250, 0x05, 1);                     /* response triggers the next write */
    TEST_ASSERT_EQUAL(4, W.n);
    uint8_t e[] = {0x05, 0xDC, 0x00};       /* only the latest, 220 W */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(e, W.buf[3], 3);
}

static void test_sim_rate_limit_and_urgent(void)
{
    ready();
    cc_ftms_sim_t s = {0, 100, 40, 51};
    cc_trainer_set_sim(&T, &s, false); cc_trainer_tick(&T, 1000);
    TEST_ASSERT_EQUAL(3, W.n);
    resp(1010, 0x11, 1);
    s.grade_x100 = 120; cc_trainer_set_sim(&T, &s, false);
    cc_trainer_tick(&T, 1200);
    TEST_ASSERT_EQUAL(3, W.n);              /* < 500 ms since last: held */
    cc_trainer_tick(&T, 1500);
    TEST_ASSERT_EQUAL(4, W.n);              /* interval passed */
    resp(1510, 0x11, 1);
    s.grade_x100 = 300; cc_trainer_set_sim(&T, &s, true);   /* a shift */
    cc_trainer_tick(&T, 1520);
    TEST_ASSERT_EQUAL(5, W.n);              /* urgent: not held */
}

static void test_timeout_retry_then_rerequest(void)
{
    ready();
    cc_trainer_set_erg(&T, 200); cc_trainer_tick(&T, 100);
    int base = W.n;
    cc_trainer_tick(&T, 2099); TEST_ASSERT_EQUAL(base, W.n);
    cc_trainer_tick(&T, 2100); TEST_ASSERT_EQUAL(base + 1, W.n);   /* retry 1, same bytes */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(W.buf[base - 1], W.buf[base], 3);
    cc_trainer_tick(&T, 4100); cc_trainer_tick(&T, 6100);
    TEST_ASSERT_EQUAL(base + 3, W.n);
    cc_trainer_tick(&T, 8100);              /* retries exhausted */
    TEST_ASSERT_EQUAL(CC_TRAINER_REQ_CONTROL, T.state);
    cc_trainer_tick(&T, 8500); TEST_ASSERT_EQUAL(base + 3, W.n);  /* backoff */
    cc_trainer_tick(&T, 9100); TEST_ASSERT_EQUAL_HEX8(0x00, last_op());
}

static void test_control_lost_and_not_permitted(void)
{
    ready();
    cc_trainer_set_erg(&T, 200); cc_trainer_tick(&T, 100);
    resp(110, 0x05, 1);
    uint8_t st = 0xFF;
    cc_trainer_on_status(&T, 200, &st, 1);
    TEST_ASSERT_EQUAL(CC_TRAINER_REQ_CONTROL, T.state);
    cc_trainer_tick(&T, 1200); TEST_ASSERT_EQUAL_HEX8(0x00, last_op());
    resp(1210, 0x00, 1); resp(1220, 0x07, 1);
    TEST_ASSERT_EQUAL_HEX8(0x05, last_op());          /* target restored after regaining control */

    resp(1230, 0x05, CC_FTMS_RES_NOT_PERMITTED);
    TEST_ASSERT_EQUAL(CC_TRAINER_REQ_CONTROL, T.state);
    TEST_ASSERT_EQUAL(2, T.control_lost);
}

static void test_start_not_supported_and_rejected_target(void)
{
    cc_trainer_on_ready(&T, 0, &FEAT, NULL);
    resp(1, 0x00, 1);
    resp(2, 0x07, CC_FTMS_RES_NOT_SUPPORTED);
    TEST_ASSERT_EQUAL(CC_TRAINER_READY, T.state);
    cc_trainer_set_erg(&T, 200); cc_trainer_tick(&T, 10);
    int n = W.n;
    resp(20, 0x05, CC_FTMS_RES_INVALID_PARAM);
    cc_trainer_tick(&T, 100);
    TEST_ASSERT_EQUAL(n, W.n);              /* not resent in a loop */
    TEST_ASSERT_EQUAL(1, T.rejected);
}

static void test_keepalive_and_clamp(void)
{
    cc_ftms_range_t pr = {0, 1500, 1};
    cc_trainer_on_ready(&T, 0, &FEAT, &pr);
    resp(1, 0x00, 1); resp(2, 0x07, 1);
    cc_trainer_set_erg(&T, 2000); cc_trainer_tick(&T, 10);
    uint8_t e[] = {0x05, 0xDC, 0x05};       /* clamped to 1500 */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(e, W.buf[W.n - 1], 3);
    resp(20, 0x05, 1);
    int n = W.n;
    cc_trainer_tick(&T, 5000); TEST_ASSERT_EQUAL(n, W.n);
    cc_trainer_tick(&T, 5010); TEST_ASSERT_EQUAL(n + 1, W.n);     /* keep-alive */
}

static void test_reset_option_and_stale(void)
{
    cc_trainer_cfg_t c; cc_trainer_default_cfg(&c); c.send_reset = true;
    cc_trainer_init(&T, &c, wr, &W);
    cc_trainer_on_ready(&T, 0, &FEAT, NULL);
    resp(1, 0x00, 1); TEST_ASSERT_EQUAL_HEX8(0x01, last_op());
    resp(2, 0x07, 1);                       /* stale: ignored */
    TEST_ASSERT_EQUAL_HEX8(0x01, last_op());
    resp(3, 0x01, 1); TEST_ASSERT_EQUAL_HEX8(0x00, last_op());    /* re-request after reset */
    resp(4, 0x00, 1); TEST_ASSERT_EQUAL_HEX8(0x07, last_op());
    cc_trainer_on_disconnected(&T);
    cc_trainer_tick(&T, 10000);
    TEST_ASSERT_EQUAL(CC_TRAINER_OFF, T.state);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_handshake);
    RUN_TEST(test_target_before_ready_is_applied);
    RUN_TEST(test_single_outstanding_and_coalesce);
    RUN_TEST(test_sim_rate_limit_and_urgent);
    RUN_TEST(test_timeout_retry_then_rerequest);
    RUN_TEST(test_control_lost_and_not_permitted);
    RUN_TEST(test_start_not_supported_and_rejected_target);
    RUN_TEST(test_keepalive_and_clamp);
    RUN_TEST(test_reset_option_and_stale);
    return UNITY_END();
}
