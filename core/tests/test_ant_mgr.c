/* test_ant_mgr.c: the ANT+ manager's rules (fw/main/ant_mgr.c) on the host, over simulated hours. The
 * rules are the pitfalls of docs/NRF-PROTOCOL.md; the guarantee that matters most is the first test: with
 * the setting Off the manager produces no frame at all (QUESTIONS Q61). */
#include <string.h>

#include "../../fw/main/ant_mgr.c"
#include "../../fw/main/ant_pages.c"
#include "../../fw/main/nrf_proto.c"
#include "unity.h"

void setUp(void) {}
void tearDown(void) {}

/* ---------------------------------------------------------------- a recording sender */
typedef struct {
    ant_tx_t tx[64];
    uint32_t at[64];
    int n;
    int fail_next; /* refuse this many sends */
    uint32_t now;
} rec_t;

static int rec_send(void *ctx, const ant_tx_t *tx)
{
    rec_t *r = ctx;
    if (r->fail_next > 0) {
        r->fail_next--;
        return -1;
    }
    if (r->n < 64) {
        r->tx[r->n] = *tx;
        r->at[r->n] = r->now;
        r->n++;
    }
    return 0;
}

static int count_what(const rec_t *r, ant_tx_kind_t w)
{
    int c = 0;
    for (int i = 0; i < r->n; i++)
        c += r->tx[i].what == w;
    return c;
}

static const ant_id_t PM = {FW_ANT_DEV_POWER, 12345, 5};
static const ant_id_t HR = {FW_ANT_DEV_HR, 1234, 1};

/* A world: the manager, the recorder, the clock, and the handshake's reference time. */
typedef struct {
    ant_mgr_t m;
    rec_t r;
    uint32_t now;
    uint32_t ref;
    int running;
} w_t;

static void w_init(w_t *w)
{
    memset(w, 0, sizeof *w);
    ant_mgr_init(&w->m);
    w->running = 1;
    w->ref = 0;
}

static int w_step(w_t *w)
{
    w->r.now = w->now;
    return ant_mgr_step(&w->m, w->now, w->running, w->ref, rec_send, &w->r);
}

/* Runs ms of time in 100 ms steps. */
static void w_run(w_t *w, uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 100) {
        w->now += 100;
        w_step(w);
    }
}

static void feed_status(w_t *w, uint8_t devtype, uint16_t num, uint8_t trans, uint8_t status)
{
    uint8_t p[8] = {0x17, devtype, (uint8_t)num, (uint8_t)(num >> 8), trans, status, 0, 0};
    fw_nrf_frame_t f = {.kind = 4, .id = 1, .payload = p, .plen = 8};
    ant_mgr_on_frame(&w->m, w->now, &f);
}

static void feed_page(w_t *w, uint8_t devtype, const uint8_t pg[8])
{
    fw_nrf_frame_t f = {.kind = 4, .id = devtype, .payload = pg, .plen = 8};
    ant_mgr_on_frame(&w->m, w->now, &f);
}

static void feed_hr(w_t *w, uint8_t bpm)
{
    uint8_t p[8] = {0x04, 0, 0, 0, 0x40, 0x12, 0x21, bpm};
    feed_page(w, FW_ANT_DEV_HR, p);
}

static uint8_t pm_ev;
static void feed_pm(w_t *w, uint16_t watts, uint8_t rpm)
{
    uint8_t p[8] = {0x10, ++pm_ev, 0xFF, rpm, 0, 0, (uint8_t)watts, (uint8_t)(watts >> 8)};
    feed_page(w, FW_ANT_DEV_POWER, p);
}

static void feed_scan(w_t *w, uint8_t devtype, uint16_t num, uint8_t trans, int8_t rssi, uint8_t flag)
{
    uint8_t p[8] = {0xF3, 0x03, devtype, (uint8_t)num, (uint8_t)(num >> 8), trans, (uint8_t)rssi, flag};
    fw_nrf_frame_t f = {.kind = 4, .id = 16, .payload = p, .plen = 8};
    ant_mgr_on_frame(&w->m, w->now, &f);
}

/* ---------------------------------------------------------------- Off sends nothing */
static void test_off_sends_nothing_over_a_long_run(void)
{
    w_t w;
    w_init(&w);
    /* boot with both ANT bonds present and the setting Off */
    TEST_ASSERT_EQUAL(0, ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM));
    TEST_ASSERT_EQUAL(0, ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR));
    TEST_ASSERT_EQUAL(0, w.m.enabled);
    int sent = 0;
    /* 24 simulated hours at 100 ms: the link is running, frames from the nRF keep arriving (the nRF keeps
       its channels across ESP resets and re-broadcasts their status every 5 s), the rider opens Add sensor
       now and then, forgets and re-pairs, and the handshake reference moves */
    for (uint32_t i = 0; i < 24u * 3600u * 10u; i++) {
        w.now += 100;
        if (i % 50 == 0) {
            feed_status(&w, FW_ANT_DEV_HR, 1234, 1, 4);
            feed_status(&w, FW_ANT_DEV_POWER, 12345 & 0xFF, 5, 3);
        }
        if (i % 3 == 0)
            feed_hr(&w, 70 + (uint8_t)(i % 20));
        if (i % 3 == 1)
            feed_pm(&w, 200, 90);
        if (i % 1000 == 0)
            feed_scan(&w, FW_ANT_DEV_POWER, 777, 5, -50, 1);
        if (i % 7777 == 0)
            ant_mgr_scan_want(&w.m, (int)((i / 7777) & 1));
        if (i % 20000 == 0) {
            ant_mgr_set_bond(&w.m, ANT_KIND_POWER, NULL);
            ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
        }
        if (i % 30000 == 0)
            w.ref = w.now;
        w.running = (i % 9000) > 3;
        sent += w_step(&w);
        ant_mgr_set_enabled(&w.m, 0); /* repeated Off is not an edge */
    }
    TEST_ASSERT_EQUAL(0, sent);
    TEST_ASSERT_EQUAL(0, w.r.n);
    TEST_ASSERT_EQUAL_UINT32(0, w.m.frames_sent);
    TEST_ASSERT_EQUAL_UINT32(0, w.m.frames_rx); /* every ANT frame is ignored while Off */
    ant_event_t e;
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_ST_OFF, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    TEST_ASSERT_EQUAL(ANT_ST_OFF, ant_mgr_state(&w.m, ANT_KIND_POWER, w.now));
    ant_scan_ent_t l[4];
    TEST_ASSERT_EQUAL(0, ant_mgr_scan_list(&w.m, w.now, l, 4));
    /* control: the same world with the setting On does send (the run above is not silent for want of input) */
    w_t c;
    w_init(&c);
    ant_mgr_set_bond(&c.m, ANT_KIND_POWER, &PM);
    ant_mgr_set_bond(&c.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&c.m, 1);
    w_run(&c, 60000);
    TEST_ASSERT_TRUE(c.r.n >= 2);
}

static void test_off_from_the_start_is_silent_before_and_after_the_link(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    w.running = 0;
    w_run(&w, 20000);
    w.running = 1;
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    /* a bond forgotten or replaced while Off: still nothing (no channel was opened, so none is closed) */
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, NULL);
    w_run(&w, 10000);
    TEST_ASSERT_EQUAL(0, w.r.n);
}

/* ---------------------------------------------------------------- On: the boot rules */
static void test_boot_waits_for_the_running_handshake_and_8_seconds(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    /* handshake not RUNNING: nothing, for as long as it takes */
    w.running = 0;
    w_run(&w, 30000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    /* RUNNING now, power-on sent 1 s ago: still inside the settle time */
    w.ref = w.now - 1000;
    w_run(&w, 6000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    w.running = 1;
    w.ref = w.now - 1000;
    w_run(&w, 6000); /* 7 s after */
    TEST_ASSERT_EQUAL(0, w.r.n);
    w_run(&w, 1100); /* 8.1 s after */
    TEST_ASSERT_EQUAL(1, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[0].what);
    TEST_ASSERT_EQUAL(FW_ANT_DEV_HR, w.r.tx[0].id.devtype);
    TEST_ASSERT_EQUAL_UINT16(1234, w.r.tx[0].id.num);
    TEST_ASSERT_EQUAL(1, w.r.tx[0].id.trans);
    /* opened ONCE, and no close frame, over the next minutes with no data */
    w_run(&w, 25000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_OPEN));
    TEST_ASSERT_EQUAL(0, count_what(&w.r, ANT_TX_CLOSE));
}

static void test_boot_with_both_bonds_opens_each_once_and_closes_nothing(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 7900);
    TEST_ASSERT_EQUAL(0, w.r.n);
    w_run(&w, 1000);
    TEST_ASSERT_EQUAL(2, w.r.n); /* one at a time, ANT_TX_GAP_MS apart */
    TEST_ASSERT_TRUE(w.r.at[1] - w.r.at[0] >= ANT_TX_GAP_MS);
    TEST_ASSERT_EQUAL(0, count_what(&w.r, ANT_TX_CLOSE));
}

static void test_data_before_our_open_needs_a_matching_status(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w.now = 1000;
    ant_event_t e;
    /* the nRF kept a channel across our reset: pages arrive at 1 s, before we have opened. Not vouched
       for yet (no status): not used, it might be another strap of this type */
    feed_hr(&w, 80);
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(1, w.m.ch[1].ignored);
    /* its status names a different strap (low byte of the number differs): still not ours */
    feed_status(&w, FW_ANT_DEV_HR, 99, 1, 3);
    feed_hr(&w, 80);
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    /* the status names ours, high byte truncated to zero as the nRF does: the data is used */
    feed_status(&w, FW_ANT_DEV_HR, 1234 & 0xFF, 1, 3);
    feed_hr(&w, 81);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_EV_HR, e.kind);
    TEST_ASSERT_EQUAL(81, e.bpm);
    TEST_ASSERT_EQUAL(ANT_ST_OK, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    /* it still waits the 8 s and opens once, then data needs no vouching */
    TEST_ASSERT_EQUAL(0, w.r.n);
    w.now = 7000;
    feed_status(&w, FW_ANT_DEV_HR, 1234 & 0xFF, 1, 4); /* the 5 s rebroadcast */
    w_run(&w, 1500);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_OPEN));
    w.now += 20000;
    feed_hr(&w, 90); /* no status for 20 s, but the channel is ours now */
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(90, e.bpm);
    /* a status whose full number differs when it kept its high byte is another sensor */
    feed_status(&w, FW_ANT_DEV_HR, 0x1111, 1, 3);
    TEST_ASSERT_EQUAL(0, w.m.ch[1].status_match);
}

/* ---------------------------------------------------------------- lost, timeout, back-off */
static void test_status_4_is_not_a_disconnect_and_silence_is(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    ant_event_t e;
    /* live: data every 250 ms and the 5 s rebroadcast of status 4 */
    for (int i = 0; i < 80; i++) {
        w.now += 250;
        feed_hr(&w, 75);
        if (i % 20 == 0)
            feed_status(&w, FW_ANT_DEV_HR, 1234 & 0xFF, 1, 4);
        w_step(&w);
    }
    TEST_ASSERT_EQUAL(ANT_ST_OK, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    while (ant_mgr_pop(&w.m, &e)) {
    }
    TEST_ASSERT_EQUAL(1, w.r.n); /* a status 4 caused nothing to be sent */
    /* the data stops but status 4 keeps coming: lost after 5 s, still nothing sent */
    uint32_t last = w.now;
    for (int i = 0; i < 40; i++) {
        w.now += 250;
        if (i % 20 == 0)
            feed_status(&w, FW_ANT_DEV_HR, 1234 & 0xFF, 1, 4);
        w_step(&w);
        if (w.now - last < ANT_LOST_MS - 300)
            TEST_ASSERT_EQUAL(ANT_ST_OK, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    }
    TEST_ASSERT_EQUAL(ANT_ST_LOST, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    TEST_ASSERT_EQUAL(1, w.r.n);
    /* it comes back by itself */
    feed_hr(&w, 77);
    TEST_ASSERT_EQUAL(ANT_ST_OK, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
}

static void test_search_timeout_reopens_with_back_off_not_hammering(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    uint32_t opened = w.r.at[0];
    /* the strap/meter is asleep: the nRF's search times out (status 5) 25 s later */
    w.now = opened + 25000;
    feed_status(&w, FW_ANT_DEV_POWER, 12345 & 0xFF, 5, 5);
    TEST_ASSERT_EQUAL(ANT_ST_SEARCHING, ant_mgr_state(&w.m, ANT_KIND_POWER, w.now));
    /* 29 s later still nothing; after 30 s one open */
    uint32_t t5 = w.now;
    w_run(&w, 29000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    w_run(&w, 1500);
    TEST_ASSERT_EQUAL(2, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[1].what);
    TEST_ASSERT_TRUE(w.r.at[1] - t5 >= ANT_BACKOFF_MS);
    /* a status 5 repeated for a channel we never reopened is just one more back-off, not a burst */
    int guard = 0;
    for (int round = 0; round < 6; round++) {
        w.now += 25000;
        feed_status(&w, FW_ANT_DEV_POWER, 12345 & 0xFF, 5, 5);
        feed_status(&w, FW_ANT_DEV_POWER, 12345 & 0xFF, 5, 5);
        w_run(&w, 125000);
        guard++;
    }
    /* never a close, and at most one open per back-off window: the long back-off after repeated failures */
    TEST_ASSERT_EQUAL(0, count_what(&w.r, ANT_TX_CLOSE));
    TEST_ASSERT_TRUE(w.r.n <= 2 + guard);
    TEST_ASSERT_TRUE(w.r.n >= 2 + guard - 1);
    for (int i = 2; i < w.r.n; i++)
        TEST_ASSERT_TRUE(w.r.at[i] - w.r.at[i - 1] >= ANT_BACKOFF_MS);
}

static void test_no_sign_of_life_after_open_is_a_timeout_without_a_status_5(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    /* status 4 forever, no data, no status 5: after 35 s the channel is treated as timed out and, 30 s
       after that, opened again; never closed */
    for (int i = 0; i < 300; i++) {
        w.now += 100;
        if (i % 50 == 0)
            feed_status(&w, FW_ANT_DEV_HR, 1234 & 0xFF, 1, 4);
        w_step(&w);
    }
    TEST_ASSERT_EQUAL(1, w.r.n);
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(2, w.r.n);
    TEST_ASSERT_EQUAL(0, count_what(&w.r, ANT_TX_CLOSE));
}

/* ---------------------------------------------------------------- Off at run time, forgetting, replacing */
static void test_turning_off_closes_only_what_was_opened_once_then_silence(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(2, count_what(&w.r, ANT_TX_OPEN));
    w.r.n = 0;
    ant_mgr_set_enabled(&w.m, 0);
    w_run(&w, 120000);
    TEST_ASSERT_EQUAL(2, w.r.n);
    TEST_ASSERT_EQUAL(2, count_what(&w.r, ANT_TX_CLOSE));
    TEST_ASSERT_TRUE(w.r.tx[0].id.devtype != w.r.tx[1].id.devtype);
    /* silent afterwards, whatever the nRF says */
    w.r.n = 0;
    for (int i = 0; i < 2000; i++) {
        w.now += 100;
        feed_hr(&w, 70);
        feed_status(&w, FW_ANT_DEV_HR, 1234 & 0xFF, 1, 3);
        w_step(&w);
    }
    TEST_ASSERT_EQUAL(0, w.r.n);
    ant_event_t e;
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    /* back On: opened once more */
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 5000);
    TEST_ASSERT_EQUAL(2, count_what(&w.r, ANT_TX_OPEN));
}

static void test_off_before_anything_was_opened_sends_no_close(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    ant_mgr_set_enabled(&w.m, 1);
    w.running = 0; /* the handshake is not up yet: no open went out */
    w_run(&w, 5000);
    ant_mgr_set_enabled(&w.m, 0);
    w.running = 1;
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    /* a channel that went through a search timeout is not "opened" any more either */
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 1000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    feed_status(&w, FW_ANT_DEV_POWER, 12345 & 0xFF, 5, 5);
    w.r.n = 0;
    ant_mgr_set_enabled(&w.m, 0);
    w_run(&w, 10000);
    TEST_ASSERT_EQUAL(0, w.r.n);
}

static void test_forget_and_replace(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    /* forget: one close for the opened channel */
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, NULL);
    w_run(&w, 5000);
    TEST_ASSERT_EQUAL(2, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_CLOSE, w.r.tx[1].what);
    TEST_ASSERT_EQUAL(FW_ANT_DEV_HR, w.r.tx[1].id.devtype);
    TEST_ASSERT_EQUAL(ANT_ST_OFF, ant_mgr_state(&w.m, ANT_KIND_HR, w.now));
    /* pair another strap: opened, and replacing it closes the old one before opening the new one */
    ant_id_t hr2 = {FW_ANT_DEV_HR, 4321, 1};
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &hr2);
    w_run(&w, 2000);
    TEST_ASSERT_EQUAL(3, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[2].what);
    TEST_ASSERT_EQUAL_UINT16(4321, w.r.tx[2].id.num);
    ant_id_t hr3 = {FW_ANT_DEV_HR, 5555, 1};
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &hr3);
    w_run(&w, 2000);
    TEST_ASSERT_EQUAL(5, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_CLOSE, w.r.tx[3].what);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[4].what);
    TEST_ASSERT_EQUAL_UINT16(5555, w.r.tx[4].id.num);
    /* wrong device type for the kind, or a wildcard number, is refused */
    TEST_ASSERT_EQUAL(-1, ant_mgr_set_bond(&w.m, ANT_KIND_HR, &PM));
    ant_id_t z = {FW_ANT_DEV_HR, 0, 1};
    TEST_ASSERT_EQUAL(-1, ant_mgr_set_bond(&w.m, ANT_KIND_HR, &z));
    TEST_ASSERT_EQUAL(-1, ant_mgr_set_bond(&w.m, 3, &HR));
}

static void test_a_refused_send_is_not_committed_and_retried(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w.r.fail_next = 3; /* a power-off in progress, or the port not at 115200 */
    w_run(&w, 8200);
    TEST_ASSERT_EQUAL(0, w.r.n);
    w_run(&w, 3000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[0].what);
    TEST_ASSERT_EQUAL(1, w.m.ch[1].owned);
    TEST_ASSERT_TRUE(w.m.frames_sent == 1);
}

/* ---------------------------------------------------------------- scanning */
static void test_scan_only_while_add_sensor_is_open_and_on(void)
{
    w_t w;
    w_init(&w);
    /* Off: Add sensor open sends nothing */
    ant_mgr_scan_want(&w.m, 1);
    w_run(&w, 30000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    ant_mgr_scan_want(&w.m, 0);
    /* On, Add sensor closed: nothing */
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 30000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    /* open Add sensor: one scan, T = 30 */
    ant_mgr_scan_want(&w.m, 1);
    w_run(&w, 2000);
    TEST_ASSERT_EQUAL(1, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_SCAN, w.r.tx[0].what);
    TEST_ASSERT_EQUAL(30, w.r.tx[0].seconds);
    /* results: a meter and a strap, a repeat, a speed sensor (not listed), the end marker */
    feed_scan(&w, FW_ANT_DEV_POWER, 54321, 5, -60, 1);
    feed_scan(&w, FW_ANT_DEV_HR, 12345, 1, -70, 3);
    feed_scan(&w, FW_ANT_DEV_POWER, 54321, 5, -55, 2);
    feed_scan(&w, FW_ANT_DEV_SPD, 999, 1, -40, 1);
    ant_scan_ent_t l[4];
    TEST_ASSERT_EQUAL(2, ant_mgr_scan_list(&w.m, w.now, l, 4));
    TEST_ASSERT_EQUAL(FW_ANT_DEV_POWER, l[0].devtype);
    TEST_ASSERT_EQUAL_UINT16(54321, l[0].num);
    TEST_ASSERT_EQUAL(-55, l[0].rssi);
    TEST_ASSERT_EQUAL(FW_ANT_DEV_HR, l[1].devtype);
    /* the scan ends by itself with Add sensor still open: it is started again once, not hammered */
    feed_scan(&w, FW_ANT_DEV_POWER, 0, 0, 0, 0);
    w_run(&w, 2000);
    TEST_ASSERT_EQUAL(2, count_what(&w.r, ANT_TX_SCAN));
    /* leaving Add sensor: T = 0 once */
    ant_mgr_scan_want(&w.m, 0);
    w_run(&w, 5000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_SCAN_STOP));
    TEST_ASSERT_EQUAL(0, w.r.tx[w.r.n - 1].seconds);
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_SCAN_STOP));
    TEST_ASSERT_EQUAL(2, count_what(&w.r, ANT_TX_SCAN));
    /* results after Add sensor was left are not listed */
    int before = w.m.n_scan;
    feed_scan(&w, FW_ANT_DEV_POWER, 1111, 5, -50, 1);
    TEST_ASSERT_EQUAL(before, w.m.n_scan);
}

static void test_scan_closes_open_channels_and_reopens_them_after(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_OPEN));
    w.r.n = 0;
    ant_mgr_scan_want(&w.m, 1);
    w_run(&w, 3000);
    /* close, then scan */
    TEST_ASSERT_EQUAL(2, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_CLOSE, w.r.tx[0].what);
    TEST_ASSERT_EQUAL(FW_ANT_DEV_HR, w.r.tx[0].id.devtype);
    TEST_ASSERT_EQUAL(ANT_TX_SCAN, w.r.tx[1].what);
    TEST_ASSERT_TRUE(w.r.at[1] - w.r.at[0] >= ANT_SCAN_SETTLE_MS);
    /* pair a meter found in the list: the bond is set and Add sensor closes */
    feed_scan(&w, FW_ANT_DEV_POWER, 54321, 5, -60, 1);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    ant_mgr_scan_want(&w.m, 0);
    w_run(&w, 400);
    TEST_ASSERT_EQUAL(3, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_SCAN_STOP, w.r.tx[2].what);
    /* no open until the scan reports its end... or 2 s */
    w_run(&w, 1500);
    TEST_ASSERT_EQUAL(3, w.r.n);
    feed_scan(&w, 0, 0, 0, 0, 0);
    w_run(&w, 1000);
    TEST_ASSERT_EQUAL(5, w.r.n);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[3].what);
    TEST_ASSERT_EQUAL(ANT_TX_OPEN, w.r.tx[4].what);
    /* and with no end report, 2 s is enough */
    w.r.n = 0;
    ant_mgr_scan_want(&w.m, 1);
    w_run(&w, 4000);
    ant_mgr_scan_want(&w.m, 0);
    w_run(&w, 1900);
    TEST_ASSERT_EQUAL(0, count_what(&w.r, ANT_TX_OPEN));
    w_run(&w, 3000);
    TEST_ASSERT_TRUE(count_what(&w.r, ANT_TX_OPEN) >= 1);
}

static void test_setting_off_during_a_scan_stops_it_once(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_enabled(&w.m, 1);
    ant_mgr_scan_want(&w.m, 1);
    w_run(&w, 9000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_SCAN));
    ant_mgr_set_enabled(&w.m, 0);
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_SCAN_STOP));
    TEST_ASSERT_EQUAL(2, w.r.n);
}

/* ---------------------------------------------------------------- data to the core */
static void test_hr_and_power_events(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    ant_event_t e;
    w.now += 100;
    feed_hr(&w, 142);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_EV_HR, e.kind);
    TEST_ASSERT_EQUAL(142, e.bpm);
    TEST_ASSERT_EQUAL_UINT32(w.now, e.at_ms);
    pm_ev = 10;
    feed_pm(&w, 250, 88);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_EV_POWER, e.kind);
    TEST_ASSERT_EQUAL(250, e.watts);
    TEST_ASSERT_EQUAL(1, e.has_cadence);
    TEST_ASSERT_EQUAL(88, e.rpm);
    TEST_ASSERT_EQUAL(ANT_ST_OK, ant_mgr_state(&w.m, ANT_KIND_POWER, w.now));
    /* a repeated event count is no new data, and while the rider freewheels the meter's repeats become 0 W
       after 2 s, once a second */
    uint8_t rep[8] = {0x10, pm_ev, 0xFF, 88, 0, 0, 250, 0};
    int zeros = 0, others = 0;
    for (int i = 0; i < 40; i++) { /* 10 s of 4 Hz pages */
        w.now += 250;
        feed_page(&w, FW_ANT_DEV_POWER, rep);
        while (ant_mgr_pop(&w.m, &e)) {
            if (e.watts == 0 && e.has_cadence && e.rpm == 0)
                zeros++;
            else
                others++;
        }
    }
    TEST_ASSERT_EQUAL(0, others);
    TEST_ASSERT_TRUE(zeros >= 7 && zeros <= 9);
    TEST_ASSERT_EQUAL(ANT_ST_OK, ant_mgr_state(&w.m, ANT_KIND_POWER, w.now)); /* pages keep arriving: alive */
    /* pedalling again */
    feed_pm(&w, 180, 70);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(180, e.watts);
}

static void test_other_frames_are_ignored(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    int n = w.r.n;
    /* a command acknowledgement (kind 5), data of a type nobody bonded, a speed sensor page, junk */
    uint8_t ack[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    fw_nrf_frame_t f = {.kind = 5, .id = 1, .payload = ack, .plen = 8};
    ant_mgr_on_frame(&w.m, w.now, &f);
    ant_mgr_on_frame(&w.m, w.now, NULL);
    feed_page(&w, FW_ANT_DEV_SPD, ack);
    feed_page(&w, FW_ANT_DEV_POWER, ack); /* power channel has no bond */
    uint8_t baro[8] = {0xF1, 0x03, 0, 0, 0, 0, 0, 0};
    fw_nrf_frame_t g = {.kind = 4, .id = 16, .payload = baro, .plen = 8};
    ant_mgr_on_frame(&w.m, w.now, &g);
    ant_event_t e;
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(n, w.r.n);
    /* a status for an unbonded type changes nothing */
    feed_status(&w, FW_ANT_DEV_POWER, 5, 5, 5);
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(n, w.r.n);
}

static void test_event_queue_drops_the_oldest(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&w.m, 1);
    w_run(&w, 9000);
    for (int i = 0; i < ANT_EV_MAX + 5; i++)
        feed_hr(&w, (uint8_t)(100 + i));
    TEST_ASSERT_EQUAL_UINT32(5, w.m.ev_dropped);
    ant_event_t e;
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(105, e.bpm);
}

/* ---------------------------------------------------------------- manual zero (Q62) */
static void feed_cal(w_t *w, uint8_t id, int16_t off)
{
    uint8_t p[8] = {0x01, id, 0x01, 0xFF, 0xFF, 0xFF, (uint8_t)(uint16_t)off, (uint8_t)((uint16_t)off >> 8)};
    feed_page(w, FW_ANT_DEV_POWER, p);
}

/* a world with the power meter bonded, the setting On, the link up and the channel live */
static void cal_world(w_t *w)
{
    w_init(w);
    ant_mgr_set_bond(&w->m, ANT_KIND_POWER, &PM);
    ant_mgr_set_enabled(&w->m, 1);
    w_run(w, 9000);
    feed_status(w, FW_ANT_DEV_POWER, PM.num, PM.trans, FW_ANT_ST_CONNECTED);
    pm_ev = 20;
    feed_pm(w, 200, 80);
    ant_event_t e;
    while (ant_mgr_pop(&w->m, &e)) {}
}

static void test_calibration_nothing_sent_when_off_or_not_connected(void)
{
    w_t w;
    w_init(&w);
    ant_mgr_set_bond(&w.m, ANT_KIND_POWER, &PM);
    TEST_ASSERT_EQUAL(-1, ant_mgr_calibrate(&w.m, w.now)); /* setting Off */
    w_run(&w, 60000);
    TEST_ASSERT_EQUAL(0, w.r.n);
    ant_mgr_set_enabled(&w.m, 1); /* On, but the channel has not produced data */
    w_run(&w, 9000);
    int before = w.r.n;
    TEST_ASSERT_EQUAL(-1, ant_mgr_calibrate(&w.m, w.now));
    w_run(&w, 2000);
    TEST_ASSERT_EQUAL(before, w.r.n);
    TEST_ASSERT_EQUAL(0, count_what(&w.r, ANT_TX_CALIBRATE));
    /* no power meter bonded at all */
    w_t v;
    w_init(&v);
    ant_mgr_set_bond(&v.m, ANT_KIND_HR, &HR);
    ant_mgr_set_enabled(&v.m, 1);
    w_run(&v, 9000);
    feed_status(&v, FW_ANT_DEV_HR, HR.num, HR.trans, FW_ANT_ST_CONNECTED);
    feed_hr(&v, 100);
    TEST_ASSERT_EQUAL(-1, ant_mgr_calibrate(&v.m, v.now));
    /* Off again after being On: no frame, even if one was queued */
    w_t x;
    cal_world(&x);
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&x.m, x.now));
    ant_mgr_set_enabled(&x.m, 0);
    w_run(&x, 2000);
    TEST_ASSERT_EQUAL(0, count_what(&x.r, ANT_TX_CALIBRATE));
}

static void test_calibration_exactly_one_frame_per_request(void)
{
    w_t w;
    cal_world(&w);
    int opens = count_what(&w.r, ANT_TX_OPEN);
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&w.m, w.now));
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&w.m, w.now)); /* a second press while queued adds nothing */
    w_run(&w, 3000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_CALIBRATE));
    TEST_ASSERT_EQUAL(opens, count_what(&w.r, ANT_TX_OPEN));
    for (int i = 0; i < 200; i++) { /* 20 s: never again by itself, answer or no answer; pages keep coming */
        w.now += 100;
        feed_pm(&w, 200, 80);
        w_step(&w);
    }
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_CALIBRATE));
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&w.m, w.now)); /* the next request: one more */
    w_run(&w, 1000);
    TEST_ASSERT_EQUAL(2, count_what(&w.r, ANT_TX_CALIBRATE));
}

static void test_calibration_refused_send_is_retried_then_dropped(void)
{
    w_t w;
    cal_world(&w);
    w.r.fail_next = 2;
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&w.m, w.now));
    w_run(&w, 2000);
    TEST_ASSERT_EQUAL(1, count_what(&w.r, ANT_TX_CALIBRATE)); /* the third try went out, once */
    /* a send that keeps failing is dropped once the screen has given up */
    w.r.fail_next = 1000;
    int n = w.r.n;
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&w.m, w.now));
    w_run(&w, ANT_CAL_PENDING_MS + 2000);
    w.r.fail_next = 0;
    w_run(&w, 5000);
    TEST_ASSERT_EQUAL(n, w.r.n);
}

static void test_calibration_not_during_a_scan_and_dropped_if_the_meter_goes(void)
{
    w_t w;
    cal_world(&w);
    ant_mgr_scan_want(&w.m, 1);
    TEST_ASSERT_EQUAL(-1, ant_mgr_calibrate(&w.m, w.now));
    ant_mgr_scan_want(&w.m, 0);
    w_run(&w, 5000);
    w_t v;
    cal_world(&v);
    TEST_ASSERT_EQUAL(0, ant_mgr_calibrate(&v.m, v.now));
    ant_mgr_scan_want(&v.m, 1); /* Add sensor opened before the frame went: it does not go */
    w_run(&v, 1000);
    TEST_ASSERT_EQUAL(0, count_what(&v.r, ANT_TX_CALIBRATE));
    ant_mgr_scan_want(&v.m, 0);
    w_run(&v, 10000);
    TEST_ASSERT_EQUAL(0, count_what(&v.r, ANT_TX_CALIBRATE)); /* dropped, not sent late */
    /* the meter forgotten */
    w_t x;
    cal_world(&x);
    ant_mgr_calibrate(&x.m, x.now);
    ant_mgr_set_bond(&x.m, ANT_KIND_POWER, NULL);
    w_run(&x, 2000);
    TEST_ASSERT_EQUAL(0, count_what(&x.r, ANT_TX_CALIBRATE));
}

static void test_calibration_frame_is_the_pinned_one(void)
{
    /* the manager asks for ANT_TX_CALIBRATE; the glue builds exactly the frame pinned whole in
       test_nrf_proto.c (kind 2, id 11, 01 AA FF FF FF FF FF FF) */
    static const uint8_t PINNED[16] = {0xa5, 0x0c, 0x6f, 0xf1, 0x02, 0x0b, 0x01, 0xaa, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x8c, 0x34};
    w_t w;
    cal_world(&w);
    ant_mgr_calibrate(&w.m, w.now);
    w_run(&w, 1000);
    int idx = -1;
    for (int i = 0; i < w.r.n; i++)
        if (w.r.tx[i].what == ANT_TX_CALIBRATE)
            idx = i;
    TEST_ASSERT_TRUE(idx >= 0);
    TEST_ASSERT_EQUAL(FW_ANT_DEV_POWER, w.r.tx[idx].id.devtype);
    uint8_t b[16];
    TEST_ASSERT_EQUAL(16, fw_nrf_build_ant_calibrate(b));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(PINNED, b, 16);
}

static void test_calibration_responses_become_events_and_never_power(void)
{
    w_t w;
    cal_world(&w);
    ant_event_t e;
    w.now += 100;
    feed_cal(&w, 0xAC, -123);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_EV_CAL, e.kind);
    TEST_ASSERT_EQUAL(1, e.cal_ok);
    TEST_ASSERT_EQUAL(-123, e.cal_offset);
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e)); /* and no power event beside it */
    feed_cal(&w, 0xAF, 7);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_EV_CAL, e.kind);
    TEST_ASSERT_EQUAL(0, e.cal_ok);
    TEST_ASSERT_EQUAL(7, e.cal_offset);
    /* other calibration IDs: auto-zero support 0x12, custom 0xBB, 0xBD, CTF 0x10: no event, no power */
    static const uint8_t ids[] = {0x12, 0xBB, 0xBD, 0x10, 0xAA, 0x00};
    for (unsigned i = 0; i < sizeof ids; i++) {
        feed_cal(&w, ids[i], 99);
        TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    }
    /* a page 0x01 from the heart-rate type is not ours; and pages while the zero-power timer runs do not
       turn page 0x01 into a power event */
    uint8_t p[8] = {0x01, 0xAC, 0, 0xFF, 0xFF, 0xFF, 5, 0};
    w.now += 3000;
    feed_page(&w, FW_ANT_DEV_POWER, p);
    TEST_ASSERT_EQUAL(1, ant_mgr_pop(&w.m, &e));
    TEST_ASSERT_EQUAL(ANT_EV_CAL, e.kind);
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
    /* Off: ignored */
    ant_mgr_set_enabled(&w.m, 0);
    feed_cal(&w, 0xAC, 1);
    TEST_ASSERT_EQUAL(0, ant_mgr_pop(&w.m, &e));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_off_sends_nothing_over_a_long_run);
    RUN_TEST(test_off_from_the_start_is_silent_before_and_after_the_link);
    RUN_TEST(test_boot_waits_for_the_running_handshake_and_8_seconds);
    RUN_TEST(test_boot_with_both_bonds_opens_each_once_and_closes_nothing);
    RUN_TEST(test_data_before_our_open_needs_a_matching_status);
    RUN_TEST(test_status_4_is_not_a_disconnect_and_silence_is);
    RUN_TEST(test_search_timeout_reopens_with_back_off_not_hammering);
    RUN_TEST(test_no_sign_of_life_after_open_is_a_timeout_without_a_status_5);
    RUN_TEST(test_turning_off_closes_only_what_was_opened_once_then_silence);
    RUN_TEST(test_off_before_anything_was_opened_sends_no_close);
    RUN_TEST(test_forget_and_replace);
    RUN_TEST(test_a_refused_send_is_not_committed_and_retried);
    RUN_TEST(test_scan_only_while_add_sensor_is_open_and_on);
    RUN_TEST(test_scan_closes_open_channels_and_reopens_them_after);
    RUN_TEST(test_setting_off_during_a_scan_stops_it_once);
    RUN_TEST(test_hr_and_power_events);
    RUN_TEST(test_other_frames_are_ignored);
    RUN_TEST(test_event_queue_drops_the_oldest);
    RUN_TEST(test_calibration_nothing_sent_when_off_or_not_connected);
    RUN_TEST(test_calibration_exactly_one_frame_per_request);
    RUN_TEST(test_calibration_refused_send_is_retried_then_dropped);
    RUN_TEST(test_calibration_not_during_a_scan_and_dropped_if_the_meter_goes);
    RUN_TEST(test_calibration_frame_is_the_pinned_one);
    RUN_TEST(test_calibration_responses_become_events_and_never_power);
    return UNITY_END();
}
