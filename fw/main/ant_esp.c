/* ant_esp.c: see ant_esp.h. Every state change and every frame sent is logged at WARN under the tag
 * "ant" (QUESTIONS Q61: the bench check reads these lines). */
#include "ant_esp.h"

#include <inttypes.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "hal_clock.h"

static const char *TAG = "ant";

static ant_mgr_t mgr;
static SemaphoreHandle_t lock;
static volatile int enabled_flag; /* read without the lock by the nRF task: Off costs one load per frame */
static int ever_init;

/* what the log last said, so a line is written on a change only (under the lock) */
static ant_ch_state_t seen_st[2];
static uint8_t seen_status[2] = {0xFF, 0xFF};
static uint8_t seen_scan_active, seen_scan_stopping;

static const char *const KIND[2] = {"power", "HR"};

static void ensure_init(void)
{
    if (ever_init)
        return;
    ever_init = 1; /* the first caller is the core task's boot path or the nRF task; both go through lock */
    ant_mgr_init(&mgr);
}

static void lock_take(void)
{
    if (!lock)
        return;
    xSemaphoreTake(lock, portMAX_DELAY);
}
static void lock_give(void)
{
    if (lock)
        xSemaphoreGive(lock);
}

/* hal_nrf_esp.c's nRF task and sensors.c's core task both start after this runs once from
   fw_ant_set_enabled's first call; the mutex itself is made on first use under a critical section. */
static portMUX_TYPE init_mux = portMUX_INITIALIZER_UNLOCKED;
static void ensure_lock(void)
{
    if (lock)
        return;
    SemaphoreHandle_t m = xSemaphoreCreateMutex();
    portENTER_CRITICAL(&init_mux);
    if (!lock) {
        lock = m;
        m = NULL;
    }
    portEXIT_CRITICAL(&init_mux);
    if (m)
        vSemaphoreDelete(m);
    ensure_init();
}

static int send_cb(void *ctx, const ant_tx_t *tx)
{
    (void)ctx;
    uint8_t frame[FW_NRF_CMD_FRAME_LEN];
    int n = -1;
    switch (tx->what) {
    case ANT_TX_OPEN:
        n = fw_nrf_build_ant_open(frame, tx->id.devtype, tx->id.num, tx->id.trans, FW_ANT_OPEN_TIMEOUT_S);
        break;
    case ANT_TX_CLOSE: n = fw_nrf_build_ant_close(frame, tx->id.devtype); break;
    case ANT_TX_SCAN: n = fw_nrf_build_ant_scan(frame, tx->seconds); break;
    case ANT_TX_SCAN_STOP: n = fw_nrf_build_ant_scan(frame, 0); break;
    case ANT_TX_CALIBRATE: n = fw_nrf_build_ant_calibrate(frame); break;
    }
    if (n != FW_NRF_CMD_FRAME_LEN)
        return -1;
    int rc = hal_nrf_ant_send(frame);
    static const char *const WHAT[] = {"open", "close", "scan start", "scan stop", "calibration request"};
    if (tx->what == ANT_TX_OPEN)
        ESP_LOGW(TAG, "send %s %s device type %u number %u trans %u: %s", WHAT[tx->what], tx->id.devtype == 11 ? "power" : "HR",
                 tx->id.devtype, tx->id.num, tx->id.trans, rc == 0 ? "sent" : "NOT sent (will retry)");
    else if (tx->what == ANT_TX_CALIBRATE)
        ESP_LOGW(TAG, "send power meter manual zero request (page 0x01, ID 0xAA): %s; the nRF's ack proves nothing, only an 0xAC page does",
                 rc == 0 ? "sent" : "NOT sent (will retry)");
    else if (tx->what == ANT_TX_CLOSE)
        ESP_LOGW(TAG, "send %s device type %u: %s", WHAT[tx->what], tx->id.devtype, rc == 0 ? "sent" : "NOT sent (will retry)");
    else
        ESP_LOGW(TAG, "send %s (%u s): %s", WHAT[tx->what], tx->seconds, rc == 0 ? "sent" : "NOT sent (will retry)");
    return rc;
}

static void log_changes(uint32_t now)
{
    for (int i = 0; i < 2; i++) {
        const ant_ch_t *c = &mgr.ch[i];
        if (!c->have)
            continue;
        if (c->st != seen_st[i]) {
            ESP_LOGW(TAG, "%s %u/%u/%u: %s -> %s (open sent %s, failures %u, pages %" PRIu32 ", ignored %" PRIu32 ")",
                     KIND[i], c->id.devtype, c->id.num, c->id.trans, ant_ch_state_name(seen_st[i]),
                     ant_ch_state_name(c->st), c->owned ? "yes" : "no", c->fails, c->pages, c->ignored);
            seen_st[i] = c->st;
        }
        if (c->last_status != seen_status[i]) {
            ESP_LOGW(TAG, "%s channel status %u (%s; 3 connected, 4 not connected and is NOT a disconnect, 5 search timeout), "
                          "names our sensor: %s",
                     KIND[i], c->last_status, c->last_status == 3 ? "connected" : c->last_status == 4 ? "not connected"
                     : c->last_status == 5 ? "search timeout" : "other",
                     c->status_match ? "yes" : "no");
            seen_status[i] = c->last_status;
        }
    }
    if (mgr.scan_active != seen_scan_active || mgr.scan_stopping != seen_scan_stopping) {
        ESP_LOGW(TAG, "scan %s", mgr.scan_active ? "running" : mgr.scan_stopping ? "stopping" : "stopped");
        seen_scan_active = mgr.scan_active;
        seen_scan_stopping = mgr.scan_stopping;
    }
    (void)now;
}

/* ---------------------------------------------------------------- nRF task side */
void fw_ant_on_frame(const fw_nrf_frame_t *f)
{
    if (!enabled_flag)
        return; /* Off: every ANT frame is ignored, with no lock taken */
    lock_take();
    ant_mgr_on_frame(&mgr, hal_clock_monotonic_ms(), f);
    log_changes(0);
    lock_give();
}

void fw_ant_tick(int link_running, uint32_t ref_ms)
{
    /* Off and nothing owed (no close, no scan stop pending): a single flag read and out. A close or a scan
       stop that is owed when the setting goes Off is still sent, so the flag is not the whole test. */
    if (!enabled_flag && !lock)
        return;
    lock_take();
    uint32_t now = hal_clock_monotonic_ms();
    int owed = mgr.enabled || mgr.scan_active || mgr.ch[0].close_due || mgr.ch[1].close_due;
    if (owed) {
        ant_mgr_step(&mgr, now, link_running, ref_ms, send_cb, NULL);
        log_changes(now);
    }
    lock_give();
}

/* ---------------------------------------------------------------- core task side */
void fw_ant_set_enabled(int on)
{
    ensure_lock();
    lock_take();
    int was = mgr.enabled;
    ant_mgr_set_enabled(&mgr, on);
    enabled_flag = mgr.enabled;
    if (was != mgr.enabled)
        ESP_LOGW(TAG, "ANT+ sensors setting %s", mgr.enabled ? "On: bonded sensors are opened once the nRF link allows"
                                                             : "Off: closing the channels opened this boot, then silent");
    lock_give();
}

int fw_ant_enabled(void) { return enabled_flag; }

int fw_ant_set_bond(int kind, const ant_id_t *id)
{
    ensure_lock();
    lock_take();
    int rc = ant_mgr_set_bond(&mgr, kind, id);
    if (rc == 0 && kind >= 1 && kind <= 2)
        ESP_LOGW(TAG, "bond %s: %s", KIND[kind - 1], id ? "set" : "cleared");
    lock_give();
    return rc;
}

void fw_ant_scan(int want)
{
    ensure_lock();
    lock_take();
    ant_mgr_scan_want(&mgr, want);
    lock_give();
}

int fw_ant_calibrate(void)
{
    if (!lock || !enabled_flag)
        return -1;
    lock_take();
    int rc = ant_mgr_calibrate(&mgr, hal_clock_monotonic_ms());
    ESP_LOGW(TAG, "manual zero requested: %s", rc == 0 ? "queued, one frame" : "refused (setting Off, meter not receiving, or a scan is open)");
    lock_give();
    return rc;
}

int fw_ant_pop(ant_event_t *e)
{
    if (!lock || !enabled_flag)
        return 0;
    lock_take();
    int rc = ant_mgr_pop(&mgr, e);
    lock_give();
    return rc;
}

ant_st_t fw_ant_state(int kind, uint32_t now_ms)
{
    if (!lock)
        return ANT_ST_OFF;
    lock_take();
    ant_st_t s = ant_mgr_state(&mgr, kind, now_ms);
    lock_give();
    return s;
}

int fw_ant_scan_list(ant_scan_ent_t *out, int max, uint32_t now_ms)
{
    if (!lock || !enabled_flag)
        return 0;
    lock_take();
    int n = ant_mgr_scan_list(&mgr, now_ms, out, max);
    lock_give();
    return n;
}

void fw_ant_status_log(const char *when)
{
    if (!lock) {
        ESP_LOGW(TAG, "status %s: ANT+ setting Off, never On this boot; nothing sent", when);
        return;
    }
    lock_take();
    ESP_LOGW(TAG, "status %s: setting %s, %" PRIu32 " frame(s) sent, %" PRIu32 " ANT frame(s) heard, scan %s", when,
             mgr.enabled ? "On" : "Off", mgr.frames_sent, mgr.frames_rx,
             mgr.scan_active ? "running" : mgr.scan_stopping ? "stopping" : "off");
    for (int i = 0; i < 2; i++) {
        const ant_ch_t *c = &mgr.ch[i];
        if (!c->have) {
            ESP_LOGW(TAG, "status %s: %s no ANT+ sensor bonded", when, KIND[i]);
            continue;
        }
        ESP_LOGW(TAG, "status %s: %s %u/%u/%u %s, open sent %s, last channel status %u, pages %" PRIu32 " accepted %" PRIu32
                      " ignored, failures %u",
                 when, KIND[i], c->id.devtype, c->id.num, c->id.trans, ant_ch_state_name(c->st), c->owned ? "yes" : "no",
                 c->last_status, c->pages, c->ignored, c->fails);
    }
    lock_give();
}
