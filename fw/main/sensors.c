/* sensors.c: the sensor manager (brief 4, 5.1, 5.11; spec 6 screens 9, 10, 11, 22; spec 10.7): the BLE
 * central half of hal_ble.h. One power meter (Cycling Power, 0x1818), one heart-rate strap (0x180D) and
 * one smart trainer (Fitness Machine, 0x1826; QUESTIONS Q57). For the trainer the GATT sequence goes on
 * after the Indoor Bike Data subscribe: Control Point indications, Fitness Machine Status
 * notifications, then Feature and Supported Power Range reads; the core runs the control sequencer
 * (cc_on_trainer_*) and writes the control point through trn_write.
 *
 * Two sides:
 *  - NimBLE callbacks run in the host task. They run the GATT sequence on their own (service, then
 *    characteristics, then descriptors, then the measurement CCCD), log each step, and post what the
 *    core task must hear through a queue. Scan reports go into a mutex-guarded list instead, because a
 *    busy scan would flood the queue.
 *  - Everything that decides runs in the core task (fw_sensors_tick and the UI hooks): which sensors
 *    are saved, when to scan, when to connect, the reconnect backoff, saving and forgetting.
 *
 * Identities live in config/sensors.a|b on the separate storage (brief 5.9, cc_bonds_*), not in NimBLE's
 * store: the firmware never initialises NVS (Q29). Sensors are not bonded at the link layer; their
 * measurements are readable without encryption on the meters and straps seen so far (Q42).
 *
 * The radio is shared with the phone link's advertising (link_gatt.c). Only one GAP procedure runs at
 * a time (NimBLE refuses a connect while scanning and a scan while connecting), and both the scan and
 * the connection set-up listen for at most half the time, so advertising events keep their slots.
 *
 * Every step logs at WARN under the tag "sensors" (bring-up step 6 reads them from the capture). */
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "ant_esp.h"
#include "ble_parse.h"
#include "cc700/calib.h"
#include "cc700/core.h"
#include "cc700/settings.h"
#include "cc700/ftms.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "fw.h"
#include "fw_sensors.h"
#include "hal_ble.h"
#include "hal_clock.h"
#include "host/ble_hs.h"
#include "mem_esp.h"
#include "sens_logic.h"

static const char *TAG = "sensors";

#define UUID_CPS 0x1818
#define UUID_CP_MEAS 0x2A63
#define UUID_CP_FEATURE 0x2A65
#define UUID_CP_CTRL 0x2A66
#define UUID_HRS 0x180D
#define UUID_HR_MEAS 0x2A37
#define UUID_CCCD 0x2902
/* XDS AD350 (non-standard; see ble_parse.h): service 0x1828, measurement 0x2A63, start 0x2A55 */
#define UUID_XDS 0x1828
#define UUID_XDS_START 0x2A55
#define UUID_FTMS CC_FTMS_UUID_SERVICE
#define UUID_FTMS_FEATURE CC_FTMS_UUID_FEATURE
#define UUID_FTMS_IBD CC_FTMS_UUID_INDOOR_BIKE_DATA
#define UUID_FTMS_PRANGE CC_FTMS_UUID_POWER_RANGE
#define UUID_FTMS_CP CC_FTMS_UUID_CONTROL_POINT
#define UUID_FTMS_STATUS CC_FTMS_UUID_STATUS
#define NK 4 /* slots and links indexed by kind 1..3 */

#define CONNECT_TIMEOUT_MS 10000 /* one attempt; then the spec 10.7 backoff */
#define PAIR_TRIES 3             /* a new sensor that cannot be set up this often is not saved */
/* Scan: active (the name usually comes in the scan response), 50 ms of every 100 ms. Units 0.625 ms. */
#define SCAN_ITVL 160
#define SCAN_WINDOW 80
/* Connection set-up: listen 30 ms of every 60 ms; then a 30-50 ms interval, 4 s supervision timeout. */
static const struct ble_gap_conn_params CONN_PARAMS = {
    .scan_itvl = 96, .scan_window = 48, .itvl_min = 24, .itvl_max = 40, .latency = 0,
    .supervision_timeout = 400, .min_ce_len = 0, .max_ce_len = 0,
};

static const char *const KIND_NAME[NK] = {"?", "power meter", "heart rate", "trainer"};

/* ------------------------------------------------------------------ host task side */
typedef enum {
    EV_POWER, EV_HR, EV_CAL_METER, EV_CAL_IND, EV_CAL_WRITE_FAILED,
    EV_CONNECTED, EV_CONNECT_FAILED, EV_SUBSCRIBED, EV_DISCONNECTED, EV_SYNC,
    EV_TRN_READY, EV_TRN_IBD, EV_TRN_CP, EV_TRN_STATUS,
    EV_XDS_UP, EV_XDS,
} ev_kind_t;
typedef struct {
    ev_kind_t kind;
    uint32_t at_ms;
    fw_cp_meas_t cp;
    int bpm;
    int rpm;                 /* EV_XDS: cadence; the watts are in cp.watts */
    int sensor;              /* 1 power, 2 heart rate */
    int status;              /* connect status or disconnect reason */
    uint32_t features;
    int has_cp, connected;
    uint8_t ind[8];
    uint8_t ind_len;
    uint8_t raw[32];         /* trainer notifications and indications, as received */
    uint8_t raw_len;
    cc_ftms_features_t feat; /* EV_TRN_READY */
    cc_ftms_range_t prange;
    int has_prange;
} sens_ev_t;

#define MAX_CHRS 16
typedef struct {
    uint16_t conn;
    uint16_t svc_start, svc_end;
    uint16_t meas, feature, ctrl;   /* value handles, 0 if absent */
    uint16_t xds_start;             /* XDS 0x2A55 value handle, 0 if absent */
    uint8_t xds, xds_tried;         /* the power meter is on the XDS profile; 0x1828 discovery was started */
    uint16_t meas_cccd, ctrl_cccd;  /* 0 until found */
    uint16_t chr_vals[MAX_CHRS];    /* every characteristic value handle in the service */
    int n_chrs;
    /* trainer only: Fitness Machine Status, Supported Power Range, the set-up step, what was read */
    uint16_t status, status_cccd, prange;
    int step;
    cc_ftms_features_t feat;
    cc_ftms_range_t pr;
    int has_pr;
} link_t;

static QueueHandle_t q;
static link_t L[NK]; /* indexed by hal_sensor_kind_t (1 power, 2 heart rate, 3 trainer); host task only */
static SemaphoreHandle_t scan_lock;
static fw_scan_list_t scan_list; /* under scan_lock */

static void post(const sens_ev_t *e)
{
    if (q && xQueueSend(q, e, 0) != pdTRUE)
        ESP_LOGW(TAG, "event queue full: event %d for sensor %d dropped", (int)e->kind, e->sensor);
}

static void post_simple(ev_kind_t kind, int sensor, int status)
{
    sens_ev_t e = {.kind = kind, .sensor = sensor, .status = status, .at_ms = hal_clock_monotonic_ms()};
    post(&e);
}

static int kind_of(uint16_t conn)
{
    for (int k = 1; k < NK; k++)
        if (L[k].conn == conn && conn != BLE_HS_CONN_HANDLE_NONE)
            return k;
    return 0;
}

static void drop_link(int k, uint16_t conn, const char *why, int status)
{
    ESP_LOGW(TAG, "%s: %s (status %d); disconnecting", KIND_NAME[k], why, status);
    ble_gap_terminate(conn, BLE_ERR_REM_USER_CONN_TERM);
}

static int write_cccd(uint16_t conn, uint16_t cccd_handle, uint16_t bits, ble_gatt_attr_fn *cb)
{
    uint8_t v[2] = {(uint8_t)bits, (uint8_t)(bits >> 8)};
    return ble_gattc_write_flat(conn, cccd_handle, v, sizeof v, cb, NULL);
}

static int on_feature(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)arg;
    int k = kind_of(conn);
    if (k != HAL_SENSOR_POWER)
        return 0;
    uint32_t f = 0;
    if (err->status == 0 && attr) {
        uint8_t b[4];
        uint16_t n = 0;
        if (ble_hs_mbuf_to_flat(attr->om, b, sizeof b, &n) == 0)
            fw_parse_cp_feature(b, n, &f);
    }
    ESP_LOGW(TAG, "power meter: feature read %s, flags 0x%08" PRIx32 ", control point %s",
             err->status == 0 ? "ok" : "failed", f, L[k].ctrl ? "present" : "absent");
    sens_ev_t e = {.kind = EV_CAL_METER, .connected = 1, .features = f, .has_cp = L[k].ctrl != 0};
    post(&e);
    return 0;
}

/* Trainer set-up after the Indoor Bike Data subscribe, one GATT step at a time (Q57). */
static void trn_next(uint16_t conn);

static int on_trn_step(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)arg;
    if (kind_of(conn) != HAL_SENSOR_TRAINER)
        return 0;
    link_t *p = &L[HAL_SENSOR_TRAINER];
    int done = p->step - 1; /* the step that just finished */
    uint8_t b[16];
    uint16_t n = 0;
    int got = err->status == 0 && attr && ble_hs_mbuf_to_flat(attr->om, b, sizeof b, &n) == 0;
    switch (done) {
    case 0:
        if (err->status != 0) {
            drop_link(HAL_SENSOR_TRAINER, conn, "control point indications refused", err->status);
            return 0;
        }
        ESP_LOGW(TAG, "trainer: control point indications on (0x%04x)", p->ctrl);
        break;
    case 1:
        ESP_LOGW(TAG, "trainer: status notifications %s", err->status == 0 ? "on" : "refused (carrying on)");
        break;
    case 2:
        if (got && cc_ftms_parse_features(b, n, &p->feat))
            ESP_LOGW(TAG, "trainer: features machine 0x%08" PRIx32 ", target 0x%08" PRIx32, p->feat.machine,
                     p->feat.target);
        else
            ESP_LOGW(TAG, "trainer: feature read failed (status %d); offering ERG and simulation", err->status);
        break;
    case 3:
        p->has_pr = got && cc_ftms_parse_range(b, n, &p->pr);
        if (p->has_pr)
            ESP_LOGW(TAG, "trainer: power range %d to %d W", p->pr.min, p->pr.max);
        else
            ESP_LOGW(TAG, "trainer: power range read failed (status %d)", err->status);
        break;
    default:
        break;
    }
    trn_next(conn);
    return 0;
}

static void trn_next(uint16_t conn)
{
    link_t *p = &L[HAL_SENSOR_TRAINER];
    int rc = 0;
    for (;;) {
        int st = p->step++;
        if (st == 0) {
            rc = write_cccd(conn, p->ctrl_cccd ? p->ctrl_cccd : (uint16_t)(p->ctrl + 1), 0x0002, on_trn_step);
        } else if (st == 1) {
            if (!p->status) continue;
            rc = write_cccd(conn, p->status_cccd ? p->status_cccd : (uint16_t)(p->status + 1), 0x0001, on_trn_step);
        } else if (st == 2) {
            if (!p->feature) continue;
            rc = ble_gattc_read(conn, p->feature, on_trn_step, NULL);
        } else if (st == 3) {
            if (!p->prange) continue;
            rc = ble_gattc_read(conn, p->prange, on_trn_step, NULL);
        } else {
            ESP_LOGW(TAG, "trainer: set up; handing control to the core");
            post_simple(EV_SUBSCRIBED, HAL_SENSOR_TRAINER, 0);
            sens_ev_t e = {.kind = EV_TRN_READY, .sensor = HAL_SENSOR_TRAINER, .at_ms = hal_clock_monotonic_ms(),
                           .feat = p->feat, .prange = p->pr, .has_prange = p->has_pr};
            post(&e);
            return;
        }
        break;
    }
    if (rc != 0)
        drop_link(HAL_SENSOR_TRAINER, conn, "trainer set-up could not continue", rc);
}

/* The 0x2A55 start write answers ATT error 0x81 although the meter starts streaming ~100 ms later:
   not a failure and never a reason to disconnect. */
static int on_xds_start(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    if (kind_of(conn) != HAL_SENSOR_POWER)
        return 0;
    ESP_LOGW(TAG, "power meter (xds): start write answered status %d (%s)", err->status,
             err->status == 0 ? "ok" : fw_xds_write_ok(err->status) ? "0x81 as expected, not a failure"
                                                                    : "unexpected; waiting for data anyway");
    return 0;
}

static int on_subscribe(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)attr; (void)arg;
    int k = kind_of(conn);
    if (!k)
        return 0;
    if (err->status != 0) {
        drop_link(k, conn, "subscribe failed: the measurement CCCD write was refused", err->status);
        return 0;
    }
    ESP_LOGW(TAG, "%s: subscribe ok, notifications on (measurement 0x%04x, CCCD 0x%04x)", KIND_NAME[k],
             L[k].meas, L[k].meas_cccd);
    if (k == HAL_SENSOR_TRAINER) {
        L[k].step = 0;
        trn_next(conn); /* EV_SUBSCRIBED once the whole set-up is done */
        return 0;
    }
    post_simple(EV_SUBSCRIBED, k, 0);
    if (k == HAL_SENSOR_POWER && L[k].xds) {
        /* No feature characteristic and no calibration on this profile. The core task times the
           800 ms wait and writes the start command (fw_sensors_tick). */
        post_simple(EV_XDS_UP, k, 0);
        sens_ev_t e = {.kind = EV_CAL_METER, .connected = 1, .features = 0, .has_cp = 0};
        post(&e);
        return 0;
    }
    if (k == HAL_SENSOR_POWER) {
        if (L[k].feature && ble_gattc_read(conn, L[k].feature, on_feature, NULL) == 0)
            return 0;
        ESP_LOGW(TAG, "power meter: no feature characteristic; calibration unsupported");
        sens_ev_t e = {.kind = EV_CAL_METER, .connected = 1, .features = 0, .has_cp = L[k].ctrl != 0};
        post(&e);
    }
    return 0;
}

static int on_dsc(uint16_t conn, const struct ble_gatt_error *err, uint16_t chr_val_handle,
                  const struct ble_gatt_dsc *dsc, void *arg)
{
    (void)chr_val_handle; (void)arg;
    int k = kind_of(conn);
    if (!k)
        return 0;
    if (err->status == 0 && dsc) {
        if (ble_uuid_u16(&dsc->uuid.u) == UUID_CCCD) {
            uint16_t owner = fw_dsc_owner(L[k].chr_vals, L[k].n_chrs, dsc->handle);
            if (owner && owner == L[k].meas && !L[k].meas_cccd) L[k].meas_cccd = dsc->handle;
            if (owner && owner == L[k].ctrl && !L[k].ctrl_cccd) L[k].ctrl_cccd = dsc->handle;
            if (owner && owner == L[k].status && !L[k].status_cccd) L[k].status_cccd = dsc->handle;
        }
        return 0;
    }
    if (err->status != BLE_HS_EDONE)
        ESP_LOGW(TAG, "%s: descriptor discovery ended with status %d", KIND_NAME[k], err->status);
    if (!L[k].meas_cccd) {
        /* Not found (or discovery failed): most sensors put it straight after the value. */
        L[k].meas_cccd = (uint16_t)(L[k].meas + 1);
        ESP_LOGW(TAG, "%s: no CCCD found for the measurement; trying handle 0x%04x", KIND_NAME[k], L[k].meas_cccd);
    }
    int rc = write_cccd(conn, L[k].meas_cccd, 0x0001, on_subscribe);
    if (rc != 0)
        drop_link(k, conn, "subscribe could not start", rc);
    return 0;
}

static int on_chr(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_chr *chr, void *arg)
{
    (void)arg;
    int k = kind_of(conn);
    if (!k)
        return 0;
    if (err->status == 0 && chr) {
        uint16_t u = ble_uuid_u16(&chr->uuid.u);
        if (L[k].n_chrs < MAX_CHRS) L[k].chr_vals[L[k].n_chrs++] = chr->val_handle;
        if (k == HAL_SENSOR_POWER && L[k].xds) {
            if (u == UUID_CP_MEAS) L[k].meas = chr->val_handle;
            if (u == UUID_XDS_START) L[k].xds_start = chr->val_handle;
            return 0;
        }
        if ((k == HAL_SENSOR_POWER && u == UUID_CP_MEAS) || (k == HAL_SENSOR_HR && u == UUID_HR_MEAS))
            L[k].meas = chr->val_handle;
        if (k == HAL_SENSOR_POWER && u == UUID_CP_FEATURE) L[k].feature = chr->val_handle;
        if (k == HAL_SENSOR_POWER && u == UUID_CP_CTRL) L[k].ctrl = chr->val_handle;
        if (k == HAL_SENSOR_TRAINER) {
            if (u == UUID_FTMS_IBD) L[k].meas = chr->val_handle;
            if (u == UUID_FTMS_FEATURE) L[k].feature = chr->val_handle;
            if (u == UUID_FTMS_CP) L[k].ctrl = chr->val_handle;
            if (u == UUID_FTMS_STATUS) L[k].status = chr->val_handle;
            if (u == UUID_FTMS_PRANGE) L[k].prange = chr->val_handle;
        }
        return 0;
    }
    ESP_LOGW(TAG, "%s: characteristics (status %d): %d found, measurement 0x%04x, feature 0x%04x, control 0x%04x",
             KIND_NAME[k], err->status == BLE_HS_EDONE ? 0 : err->status, L[k].n_chrs, L[k].meas, L[k].feature,
             L[k].ctrl);
    if (!L[k].meas) {
        drop_link(k, conn, "discover failed: no measurement characteristic", err->status);
        return 0;
    }
    if (k == HAL_SENSOR_POWER && fw_pwr_profile(!L[k].xds, L[k].xds, L[k].xds_start != 0) == FW_PWR_NONE) {
        drop_link(k, conn, "discover failed: service 0x1828 has no 0x2A55", err->status);
        return 0;
    }
    if (k == HAL_SENSOR_TRAINER && !L[k].ctrl) {
        drop_link(k, conn, "discover failed: no fitness machine control point", err->status);
        return 0;
    }
    int rc = ble_gattc_disc_all_dscs(conn, L[k].svc_start, L[k].svc_end, on_dsc, NULL);
    if (rc != 0)
        drop_link(k, conn, "descriptor discovery could not start", rc);
    return 0;
}

static int on_svc(uint16_t conn, const struct ble_gatt_error *err, const struct ble_gatt_svc *svc, void *arg)
{
    (void)arg;
    int k = kind_of(conn);
    if (!k)
        return 0;
    if (err->status == 0 && svc) {
        L[k].svc_start = svc->start_handle;
        L[k].svc_end = svc->end_handle;
        return 0;
    }
    if (!L[k].svc_start && k == HAL_SENSOR_POWER && !L[k].xds_tried) {
        /* No Cycling Power service: try the XDS AD350's 0x1828 before giving up. A meter that has
           0x1818 never gets here, so the standard path is unchanged. */
        L[k].xds_tried = 1;
        L[k].xds = 1;
        ble_uuid16_t xu = BLE_UUID16_INIT(UUID_XDS);
        ESP_LOGW(TAG, "power meter: no service 0x1818; looking for the XDS service 0x1828");
        int xrc = ble_gattc_disc_svc_by_uuid(conn, &xu.u, on_svc, NULL);
        if (xrc != 0)
            drop_link(k, conn, "service discovery could not start", xrc);
        return 0;
    }
    if (!L[k].svc_start) {
        drop_link(k, conn,
                  k == HAL_SENSOR_POWER ? "discover failed: no service 0x1818 or 0x1828"
                  : k == HAL_SENSOR_HR  ? "discover failed: no service 0x180D"
                                        : "discover failed: no service 0x1826",
                  err->status);
        return 0;
    }
    ESP_LOGW(TAG, "%s: discover ok%s, service handles 0x%04x-0x%04x", KIND_NAME[k],
             L[k].xds ? " (XDS profile, service 0x1828)" : "", L[k].svc_start, L[k].svc_end);
    int rc = ble_gattc_disc_all_chrs(conn, L[k].svc_start, L[k].svc_end, on_chr, NULL);
    if (rc != 0)
        drop_link(k, conn, "characteristic discovery could not start", rc);
    return 0;
}

static int central_event(struct ble_gap_event *ev, void *arg)
{
    int k = (int)(intptr_t)arg;
    switch (ev->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (ev->connect.status != 0) {
            post_simple(EV_CONNECT_FAILED, k, ev->connect.status);
            return 0;
        }
        memset(&L[k], 0, sizeof L[k]);
        L[k].conn = ev->connect.conn_handle;
        post_simple(EV_CONNECTED, k, 0);
        {
            ble_uuid16_t u = BLE_UUID16_INIT(k == HAL_SENSOR_POWER ? UUID_CPS : k == HAL_SENSOR_HR ? UUID_HRS : UUID_FTMS);
            int rc = ble_gattc_disc_svc_by_uuid(L[k].conn, &u.u, on_svc, NULL);
            if (rc != 0)
                drop_link(k, L[k].conn, "service discovery could not start", rc);
        }
        return 0;
    case BLE_GAP_EVENT_DISCONNECT:
        if (ev->disconnect.conn.conn_handle != L[k].conn) {
            /* An older link of this kind (forgotten, then a new sensor paired) closing late. */
            ESP_LOGW(TAG, "%s: an earlier link closed (reason 0x%x)", KIND_NAME[k], ev->disconnect.reason);
            return 0;
        }
        L[k].conn = BLE_HS_CONN_HANDLE_NONE;
        post_simple(EV_DISCONNECTED, k, ev->disconnect.reason);
        if (k == HAL_SENSOR_POWER) {
            sens_ev_t e = {.kind = EV_CAL_METER, .connected = 0};
            post(&e);
        }
        return 0;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        uint8_t b[32];
        uint16_t n = 0;
        if (ble_hs_mbuf_to_flat(ev->notify_rx.om, b, sizeof b, &n) != 0)
            return 0;
        sens_ev_t e = {.at_ms = hal_clock_monotonic_ms(), .sensor = k};
        if (k == HAL_SENSOR_TRAINER) {
            uint16_t h = ev->notify_rx.attr_handle;
            e.kind = h == L[k].meas ? EV_TRN_IBD : h == L[k].ctrl ? EV_TRN_CP : h == L[k].status ? EV_TRN_STATUS : EV_SYNC;
            if (e.kind == EV_SYNC)
                return 0; /* not one we subscribed to */
            e.raw_len = (uint8_t)(n < sizeof e.raw ? n : sizeof e.raw);
            memcpy(e.raw, b, e.raw_len);
            post(&e);
        } else if (k == HAL_SENSOR_POWER && L[k].xds) {
            fw_xds_meas_t xm;
            if (ev->notify_rx.attr_handle != L[k].meas)
                return 0;
            int xr = fw_parse_xds_measurement(b, n, &xm);
            if (xr != 0) {
                ESP_LOGW(TAG, "power meter (xds): packet dropped (%s, %u bytes)", xr == -1 ? "too short" : "out of range",
                         (unsigned)n);
                return 0;
            }
            e.kind = EV_XDS;
            e.cp.watts = (int16_t)xm.watts;
            e.rpm = xm.rpm;
            post(&e);
        } else if (k == HAL_SENSOR_POWER && ev->notify_rx.attr_handle == L[k].ctrl && ev->notify_rx.indication) {
            e.kind = EV_CAL_IND;
            e.ind_len = (uint8_t)(n < sizeof e.ind ? n : sizeof e.ind);
            memcpy(e.ind, b, e.ind_len);
            post(&e);
        } else if (k == HAL_SENSOR_POWER && ev->notify_rx.attr_handle == L[k].meas) {
            if (fw_parse_cp_measurement(b, n, &e.cp) == 0) {
                e.kind = EV_POWER;
                post(&e);
            }
        } else if (k == HAL_SENSOR_HR && ev->notify_rx.attr_handle == L[k].meas) {
            e.bpm = fw_parse_hr_measurement(b, n);
            if (e.bpm >= 0) {
                e.kind = EV_HR;
                post(&e);
            }
        }
        return 0;
    }
    case BLE_GAP_EVENT_ENC_CHANGE:
        ESP_LOGW(TAG, "%s: encryption change, status %d", KIND_NAME[k], ev->enc_change.status);
        return 0;
    case BLE_GAP_EVENT_PASSKEY_ACTION:
        /* A sensor asking for a passkey: the unit cannot enter one (Q42). Refuse rather than hang. */
        ESP_LOGW(TAG, "%s: the sensor asked for pairing with a passkey (action %d); refused", KIND_NAME[k],
                 ev->passkey.params.action);
        ble_gap_terminate(ev->passkey.conn_handle, BLE_ERR_AUTH_FAIL);
        return 0;
    default:
        return 0;
    }
}

static int disc_event(struct ble_gap_event *ev, void *arg)
{
    (void)arg;
    if (ev->type == BLE_GAP_EVENT_DISC_COMPLETE) {
        ESP_LOGW(TAG, "scan ended by the stack (reason %d)", ev->disc_complete.reason);
        return 0;
    }
    if (ev->type != BLE_GAP_EVENT_DISC)
        return 0;
    fw_adv_t a;
    fw_adv_parse(ev->disc.data, ev->disc.length_data, &a);
    int announce = 0, is_rsp = ev->disc.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP, dump;
    fw_scan_ent_t snap = {0};
    if (xSemaphoreTake(scan_lock, pdMS_TO_TICKS(5)) != pdTRUE)
        return 0;
    fw_scan_ent_t *e = fw_scan_report(&scan_list, ev->disc.addr.val, ev->disc.addr.type, ev->disc.rssi, &a,
                                      hal_clock_monotonic_ms(), &announce);
    dump = fw_scan_should_dump(e, is_rsp);
    if (announce || dump)
        snap = *e;
    xSemaphoreGive(scan_lock);
    if (dump) {
        /* The raw payload once per device and packet type, for sensors, devices with no name yet and
           sensor-like names: the H1's and PM500's advertising is Unverified, and the first capture
           settles where their UUIDs, name and manufacturer data sit (0x1816 CSC is listed, not used). */
        char s[18], hex[2 * 64 + 1], uu[8 * 5 + 1];
        fw_uuid_list(&a, uu, sizeof uu);
        fw_addr_str(snap.addr, s);
        fw_hex(ev->disc.data, ev->disc.length_data, hex, sizeof hex);
        ESP_LOGW(TAG, "adv %s (type %u) %s rssi %d: uuids [%s], name \"%s\", mfr %s, raw %s", s, snap.addr_type,
                 is_rsp ? "scan-rsp" : "adv", ev->disc.rssi, uu, a.has_name ? a.name : "", a.has_mfr ? "yes" : "no",
                 hex);
    }
    if (announce) {
        char s[18];
        fw_addr_str(snap.addr, s);
        ESP_LOGW(TAG, "found %s (type %u): kinds%s%s%s, rssi %d, name \"%s\"", s, snap.addr_type,
                 snap.kinds & FW_KIND_BIT(FW_KIND_POWER)
                     ? (fw_pwr_profile_hint(snap.std_power, snap.xds) == FW_PWR_XDS ? " power-meter(xds,0x1828)" : " power-meter")
                     : "",
                 snap.kinds & FW_KIND_BIT(FW_KIND_HR) ? " heart-rate" : "",
                 snap.kinds & FW_KIND_BIT(FW_KIND_TRAINER) ? " trainer" : "",
                 snap.rssi, snap.name[0] ? snap.name : "(none yet)");
    }
    return 0;
}

/* ------------------------------------------------------------------ core task side */
typedef enum { SL_WAIT, SL_CONNECTING, SL_LINKED, SL_UP } slot_state_t;
static const char *const SLOT_STATE[] = {"waiting", "connecting", "connected, setting up", "subscribed"};

typedef struct {
    int have;           /* a target: a saved sensor, or one being paired */
    int pairing;        /* not saved yet: saved when the first subscribe succeeds */
    cc_bond_t id;
    slot_state_t st;
    unsigned failures;  /* attempts or drops in a row since the last subscribe (spec 10.7) */
    uint32_t due_ms;    /* next attempt, in SL_WAIT */
    uint32_t last_sample_ms;
    int have_sample;
    int rssi;           /* of the live connection, 0 unknown */
} slot_t;

static slot_t S[NK];
static cc_bonds_t bonds;
static cc_slots_t bond_slots;
static int bonds_loaded;
static int scan_wanted, scan_running, cancel_sent;
static int connecting; /* the kind whose connect is in flight, 0 none */
static uint32_t scan_retry_ms, rssi_next_ms;
static fw_xds_start_t xds_seq;     /* the XDS power meter's start sequence (core task) */
static fw_xds_crank_t xds_crank;   /* its cadence as a synthetic crank counter */
/* ANT+ (QUESTIONS Q61). A bond whose addr_type is CC_BOND_ADDR_ANT is an ANT+ sensor, served by
   ant_mgr.c through the nRF; the BLE half never connects it, and the ANT+ half never sees a BLE bond. */
static fw_xds_crank_t ant_crank;   /* a power meter's cadence over ANT+, as a synthetic crank counter */
static int ant_applied;            /* the ANT+ setting as last given to the manager */
static int cal_ant_up;             /* the ANT+ meter was last reported to calib.c as connected */
#define ANT_PAIR_TRY_MS 60000u     /* a new ANT+ sensor that sends no data in this time is not saved */

static int is_ant_bond(const cc_bond_t *b) { return b->addr_type == CC_BOND_ADDR_ANT; }
static int is_ant_slot(const slot_t *s) { return s->have && is_ant_bond(&s->id); }

static const char *addr_s(const cc_bond_t *b)
{
    static char s[2][24];
    static int i;
    i ^= 1;
    if (is_ant_bond(b)) {
        uint8_t dt, tr;
        uint16_t num;
        fw_ant_addr_unpack(b->addr, &dt, &num, &tr);
        snprintf(s[i], sizeof s[i], "ANT+ %u/%u/%u", dt, num, tr);
    } else {
        fw_addr_str(b->addr, s[i]);
    }
    return s[i];
}

/* The short identity the screens show: the last four hex digits of a BLE address, a device number for ANT+. */
static void bond_id4(const cc_bond_t *b, char out[8])
{
    if (is_ant_bond(b)) {
        uint8_t dt, tr;
        uint16_t num;
        fw_ant_addr_unpack(b->addr, &dt, &num, &tr);
        fw_ant_num_str(num, out);
    } else {
        char t[5];
        fw_addr_id4(b->addr, t);
        snprintf(out, 8, "%s", t);
    }
}

static void core_state(int k)
{
    /* OK comes with data (10.7). An ANT+ sensor is "off" while the setting is Off: kept, not used. */
    int on = S[k].have && (!is_ant_slot(&S[k]) || ant_applied);
    cc_on_sensor_state(k, on ? CC_SENS_SEARCHING : CC_SENS_OFF);
}

/* Gives the manager the ANT+ bonds (and none for a kind with a BLE bond or no bond). */
static void ant_sync_bonds(void)
{
    for (int k = 1; k <= 2; k++) {
        if (is_ant_slot(&S[k])) {
            uint8_t dt, tr;
            uint16_t num;
            fw_ant_addr_unpack(S[k].id.addr, &dt, &num, &tr);
            ant_id_t id = {dt, num, tr};
            if (fw_ant_set_bond(k, &id) != 0)
                ESP_LOGW(TAG, "ANT+ bond for %s refused by the manager (device type %u, number %u)", KIND_NAME[k], dt, num);
        } else {
            fw_ant_set_bond(k, NULL);
        }
    }
}

static void save_bonds(const char *why)
{
    hal_fs_t *fs = cc_fs();
    int rc = fs ? cc_bonds_save(fs, &bonds, &bond_slots) : -1;
    ESP_LOGW(TAG, "%s: config/sensors %s (%d saved)", why, rc == 0 ? "written" : "NOT written (storage error)",
             bonds.count);
}

static void retry_later(int k, uint32_t now, const char *what, int status)
{
    slot_t *s = &S[k];
    s->failures++;
    s->st = SL_WAIT;
    if (s->pairing && s->failures >= PAIR_TRIES) {
        ESP_LOGW(TAG, "%s %s: %s (status %d); pairing abandoned after %d tries, not saved", KIND_NAME[k],
                 addr_s(&s->id), what, status, PAIR_TRIES);
        memset(s, 0, sizeof *s);
        core_state(k);
        return;
    }
    uint32_t d = fw_backoff_ms(s->failures);
    s->due_ms = now + d;
    ESP_LOGW(TAG, "%s %s: %s (status %d); next try in %" PRIu32 " s (failure %u)", KIND_NAME[k],
             addr_s(&s->id), what, status, d / 1000u, s->failures);
}

static void load_bonds(uint32_t now)
{
    hal_fs_t *fs = cc_fs();
    if (!fs)
        return;
    bonds_loaded = 1;
    int got = cc_bonds_load(fs, &bonds, &bond_slots);
    ESP_LOGW(TAG, "config/sensors: %s, %d saved", got ? "loaded" : "none valid", bonds.count);
    for (int k = 1; k < NK; k++) {
        const cc_bond_t *b = cc_bonds_find(&bonds, (uint8_t)k);
        if (!b)
            continue;
        memset(&S[k], 0, sizeof S[k]);
        S[k].have = 1;
        S[k].id = *b;
        S[k].st = SL_WAIT;
        S[k].due_ms = now;
        ESP_LOGW(TAG, "saved %s %s (type %u) \"%s\": %s", KIND_NAME[k], addr_s(b), b->addr_type, b->name,
                 is_ant_bond(b) ? "ANT+ sensor, used only while the ANT+ setting is On" : "reconnecting");
        core_state(k);
    }
    ant_sync_bonds();
}

static void on_event(const sens_ev_t *e, uint32_t now)
{
    int k = e->sensor;
    slot_t *s = &S[k >= 1 && k < NK ? k : 0];
    switch (e->kind) {
    case EV_POWER:
        if (!s->have) break; /* forgotten while its link closes */
        s->last_sample_ms = e->at_ms;
        s->have_sample = 1;
        cc_on_sensor_state(1, CC_SENS_OK);
        cc_on_power_sample(e->at_ms, e->cp.watts, e->cp.has_crank, e->cp.crank_revs, e->cp.crank_time);
        break;
    case EV_XDS_UP:
        if (!s->have) break;
        fw_xds_start_begin(&xds_seq, now);
        ESP_LOGW(TAG, "power meter (xds): subscribed; start command in %u ms", (unsigned)FW_XDS_DELAY_MS);
        break;
    case EV_XDS:
        if (!s->have) break;
        {
            uint16_t revs, ctime;
            if (xds_seq.state != FW_XDS_STREAMING)
                ESP_LOGW(TAG, "power meter (xds): first data, %d W, %d rpm", e->cp.watts, e->rpm);
            fw_xds_start_data(&xds_seq);
            s->last_sample_ms = e->at_ms;
            s->have_sample = 1;
            fw_xds_crank_feed(&xds_crank, e->at_ms, e->rpm, &revs, &ctime);
            cc_on_sensor_state(1, CC_SENS_OK);
            cc_on_power_sample(e->at_ms, e->cp.watts, 1, revs, ctime);
        }
        break;
    case EV_HR:
        if (!s->have) break;
        s->last_sample_ms = e->at_ms;
        s->have_sample = 1;
        cc_on_sensor_state(2, CC_SENS_OK);
        cc_on_hr_sample(e->at_ms, e->bpm);
        break;
    case EV_TRN_READY:
        if (!s->have) break;
        cc_on_trainer_ready(now, &e->feat, e->has_prange ? &e->prange : NULL);
        break;
    case EV_TRN_IBD:
        if (!s->have) break;
        s->last_sample_ms = e->at_ms;
        s->have_sample = 1;
        cc_on_trainer_ibd(e->at_ms, e->raw, e->raw_len);
        break;
    case EV_TRN_CP:
        if (s->have) cc_on_trainer_cp(now, e->raw, e->raw_len);
        break;
    case EV_TRN_STATUS:
        if (s->have) cc_on_trainer_status(now, e->raw, e->raw_len);
        break;
    case EV_CAL_METER: cc_calibration_meter(e->connected, e->features, e->has_cp); break;
    case EV_CAL_IND: cc_calibration_indication(now, e->ind, e->ind_len); break;
    case EV_CAL_WRITE_FAILED: cc_calibration_write_failed(); break;
    case EV_CONNECTED:
        if (connecting == k)
            connecting = 0;
        cancel_sent = 0; /* a cancel that lost the race to the connection */
        if (!s->have) {
            ESP_LOGW(TAG, "%s: connected after it was forgotten; disconnecting", KIND_NAME[k]);
            hal_ble_disconnect((hal_sensor_kind_t)k);
            break;
        }
        s->st = SL_LINKED;
        ESP_LOGW(TAG, "%s %s: connected; discovering", KIND_NAME[k], addr_s(&s->id));
        break;
    case EV_CONNECT_FAILED:
        if (connecting == k)
            connecting = 0;
        if (!s->have)
            break;
        if (cancel_sent) {
            /* Cancelled by us to make way for the scan: not the sensor's failure. */
            cancel_sent = 0;
            s->st = SL_WAIT;
            s->due_ms = now;
            ESP_LOGW(TAG, "%s %s: connect cancelled for the scan", KIND_NAME[k], addr_s(&s->id));
            break;
        }
        retry_later(k, now, e->status == BLE_HS_ETIMEOUT ? "connect failed: not found within 10 s" : "connect failed",
                    e->status);
        break;
    case EV_SUBSCRIBED:
        if (!s->have)
            break;
        s->st = SL_UP;
        s->failures = 0;
        if (s->pairing) {
            s->pairing = 0;
            if (cc_bonds_put(&bonds, &s->id) == 0)
                save_bonds("paired");
            ESP_LOGW(TAG, "paired %s %s (type %u) \"%s\"", KIND_NAME[k], addr_s(&s->id), s->id.addr_type, s->id.name);
        }
        core_state(k);
        break;
    case EV_DISCONNECTED:
        if (connecting == k)
            connecting = 0;
        if (k == HAL_SENSOR_TRAINER)
            cc_on_trainer_lost();
        if (k == HAL_SENSOR_POWER)
            fw_xds_start_reset(&xds_seq);
        if (!s->have) {
            ESP_LOGW(TAG, "%s: disconnected (reason 0x%x); forgotten, not reconnecting", KIND_NAME[k], e->status);
            break;
        }
        s->rssi = 0;
        retry_later(k, now, "disconnected", e->status);
        break;
    case EV_SYNC:
        /* NimBLE (re)started: every link and procedure is gone. */
        connecting = 0;
        cancel_sent = 0;
        scan_running = 0;
        fw_xds_start_reset(&xds_seq);
        cc_on_trainer_lost();
        for (int i = 1; i < NK; i++)
            if (S[i].have) {
                S[i].st = SL_WAIT;
                S[i].due_ms = now;
            }
        break;
    }
}

static void manage_scan(uint32_t now)
{
    int active = ble_gap_disc_active();
    if (scan_running && !active) {
        int n = 0, idx[FW_SCAN_MAX];
        xSemaphoreTake(scan_lock, portMAX_DELAY);
        n = fw_scan_visible(&scan_list, FW_KIND_ALL, idx, FW_SCAN_MAX);
        xSemaphoreGive(scan_lock);
        ESP_LOGW(TAG, "scan stop: %d sensor(s) in the list", n);
        scan_running = 0;
    }
    if (!scan_wanted) {
        if (active)
            ble_gap_disc_cancel(); /* logged as "scan stop" on the next tick */
        return;
    }
    if (active)
        return;
    if (ble_gap_conn_active()) {
        if (!cancel_sent) {
            cancel_sent = 1;
            ESP_LOGW(TAG, "scan waits: cancelling the %s connect first", KIND_NAME[connecting]);
            ble_gap_conn_cancel();
        }
        return;
    }
    if ((int32_t)(now - scan_retry_ms) < 0)
        return;
    uint8_t own;
    struct ble_gap_disc_params p;
    memset(&p, 0, sizeof p);
    p.itvl = SCAN_ITVL;
    p.window = SCAN_WINDOW;
    p.passive = 0;
    p.filter_duplicates = 0; /* keep the signal bars current */
    int rc = ble_hs_id_infer_auto(0, &own);
    if (rc == 0)
        rc = ble_gap_disc(own, BLE_HS_FOREVER, &p, disc_event, NULL);
    if (rc == 0) {
        scan_running = 1;
        ESP_LOGW(TAG, "scan start: active, 50 ms of every 100 ms, for 0x1818, 0x180D and 0x1826");
    } else {
        scan_retry_ms = now + 1000;
        ESP_LOGW(TAG, "scan start failed (%d); retrying in 1 s", rc);
    }
}

static void manage_connects(uint32_t now)
{
    if (scan_wanted || scan_running || connecting || ble_gap_disc_active() || ble_gap_conn_active())
        return;
    int pick = 0;
    for (int k = 1; k < NK; k++) {
        slot_t *s = &S[k];
        if (!s->have || is_ant_slot(s) || s->st != SL_WAIT || (int32_t)(now - s->due_ms) < 0)
            continue; /* an ANT+ bond is never connected over BLE */
        if (!pick || (s->pairing && !S[pick].pairing) || (int32_t)(s->due_ms - S[pick].due_ms) < 0)
            pick = k;
    }
    if (!pick)
        return;
    slot_t *s = &S[pick];
    ESP_LOGW(TAG, "connect %s %s (type %u) \"%s\": %s, attempt %u", KIND_NAME[pick], addr_s(&s->id),
             s->id.addr_type, s->id.name, s->pairing ? "pairing" : "saved", s->failures + 1);
    s->st = SL_CONNECTING;
    connecting = pick;
    if (hal_ble_connect((hal_sensor_kind_t)pick, s->id.addr, s->id.addr_type) != 0) {
        connecting = 0;
        retry_later(pick, now, "connect could not start", -1);
    }
}

/* ------------------------------------------------------------------ hal_ble.h, central half */
void hal_ble_scan(int on) { fw_sensors_scan(on); }

int hal_ble_connect(hal_sensor_kind_t kind, const uint8_t addr[6], uint8_t addr_type)
{
    if (kind < HAL_SENSOR_POWER || kind > HAL_SENSOR_TRAINER)
        return -1;
    ble_addr_t a = {.type = addr_type};
    memcpy(a.val, addr, 6);
    uint8_t own;
    int rc = ble_hs_id_infer_auto(0, &own);
    if (rc == 0)
        rc = ble_gap_connect(own, &a, CONNECT_TIMEOUT_MS, &CONN_PARAMS, central_event, (void *)(intptr_t)kind);
    if (rc != 0)
        ESP_LOGW(TAG, "%s: ble_gap_connect refused (%d)", KIND_NAME[kind], rc);
    return rc == 0 ? 0 : -1;
}

void hal_ble_disconnect(hal_sensor_kind_t kind)
{
    if (kind >= HAL_SENSOR_POWER && kind <= HAL_SENSOR_TRAINER && L[kind].conn != BLE_HS_CONN_HANDLE_NONE)
        ble_gap_terminate(L[kind].conn, BLE_ERR_REM_USER_CONN_TERM);
}

/* ------------------------------------------------------------------ UI hooks (core task) */
void fw_sensors_scan(int on)
{
    fw_ant_scan(on); /* the ANT+ scan runs only while Add sensor is open AND the setting is On (ant_mgr.c) */
    if (on == scan_wanted)
        return;
    scan_wanted = on;
    if (on && scan_lock) {
        xSemaphoreTake(scan_lock, portMAX_DELAY);
        fw_scan_clear(&scan_list);
        xSemaphoreGive(scan_lock);
    }
}

int fw_sensors_scan_list(ui_scan_item_t *out, int max)
{
    if (!scan_lock || max <= 0)
        return 0;
    uint8_t want = 0;
    for (int k = 1; k < NK; k++)
        if (!S[k].have)
            want |= FW_KIND_BIT(k); /* one of each: a kind already paired is not offered (spec 6, 9) */
    int idx[FW_SCAN_MAX];
    if (max > FW_SCAN_MAX)
        max = FW_SCAN_MAX;
    xSemaphoreTake(scan_lock, portMAX_DELAY);
    fw_scan_expire(&scan_list, hal_clock_monotonic_ms(), FW_SCAN_AGE_MS);
    int n = fw_scan_visible(&scan_list, want, idx, max);
    int kept = 0;
    for (int i = 0; i < n; i++) {
        const fw_scan_ent_t *e = &scan_list.e[idx[i]];
        /* A device already saved as another kind is not offered again: the Volt lists Cycling Power
           too, and once saved as the trainer it must not come back as a power meter (Q57). */
        int saved = 0;
        for (int k = 1; k < NK; k++)
            if (S[k].have && memcmp(S[k].id.addr, e->addr, 6) == 0)
                saved = 1;
        if (saved)
            continue;
        ui_scan_item_t *it = &out[kept++];
        memset(it, 0, sizeof *it);
        snprintf(it->name, sizeof it->name, "%s", e->name[0] ? e->name : "Sensor");
        fw_addr_id4(e->addr, it->id4);
        it->kind = fw_scan_kind(e->kinds, want);
        it->bars = fw_rssi_bars(e->rssi);
        memcpy(it->addr, e->addr, 6);
        it->addr_type = e->addr_type;
    }
    xSemaphoreGive(scan_lock);
    /* ANT+ sensors found by the nRF's scan, after the BLE ones, while the setting is On (QUESTIONS Q61).
       One sensor per kind, as for BLE: a kind already saved, over either radio, is not offered, so the same
       meter is never recorded twice. */
    if (ant_applied && kept < max) {
        ant_scan_ent_t ents[ANT_SCAN_MAX];
        int na = fw_ant_scan_list(ents, ANT_SCAN_MAX, hal_clock_monotonic_ms());
        for (int i = 0; i < na && kept < max; i++) {
            int k = fw_ant_kind_of_devtype(ents[i].devtype);
            if (!k || S[k].have)
                continue;
            ui_scan_item_t *it = &out[kept++];
            memset(it, 0, sizeof *it);
            fw_ant_label(ents[i].devtype, it->name, sizeof it->name);
            fw_ant_num_str(ents[i].num, it->id4);
            it->kind = k;
            it->bars = fw_rssi_bars(ents[i].rssi);
            fw_ant_addr_pack(it->addr, ents[i].devtype, ents[i].num, ents[i].trans);
            it->addr_type = CC_BOND_ADDR_ANT;
        }
    }
    return kept;
}

static void ant_pair(const ui_scan_item_t *it)
{
    uint8_t dt, tr;
    uint16_t num;
    fw_ant_addr_unpack(it->addr, &dt, &num, &tr);
    int k = fw_ant_kind_of_devtype(dt);
    if (!ant_applied || !k || k != it->kind || num == 0) {
        ESP_LOGW(TAG, "ANT+ pair refused: setting %s, device type %u, number %u", ant_applied ? "On" : "Off", dt, num);
        return;
    }
    if (S[k].have) {
        ESP_LOGW(TAG, "pair: replacing the saved %s %s", KIND_NAME[k], addr_s(&S[k].id));
        fw_sensors_forget(k); /* one sensor per kind, whichever radio it was on */
    }
    slot_t *s = &S[k];
    memset(s, 0, sizeof *s);
    s->have = 1;
    s->pairing = 1;
    s->id.kind = (uint8_t)k;
    s->id.addr_type = CC_BOND_ADDR_ANT;
    memcpy(s->id.addr, it->addr, 6);
    snprintf(s->id.name, sizeof s->id.name, "%s", it->name);
    s->st = SL_WAIT;
    s->due_ms = hal_clock_monotonic_ms() + ANT_PAIR_TRY_MS; /* ANT+ pairing: the deadline for the first data */
    scan_wanted = 0;
    fw_ant_scan(0);
    ant_sync_bonds();
    ESP_LOGW(TAG, "pair %s %s \"%s\", %d bars: ANT+, saved with the first data (or dropped after %u s)", KIND_NAME[k],
             addr_s(&s->id), s->id.name, it->bars, (unsigned)(ANT_PAIR_TRY_MS / 1000u));
    core_state(k);
}

void fw_sensors_pair(const ui_scan_item_t *it)
{
    int k = it->kind;
    if (k < 1 || k >= NK)
        return;
    if (it->addr_type == CC_BOND_ADDR_ANT) {
        ant_pair(it);
        return;
    }
    if (S[k].have) {
        ESP_LOGW(TAG, "pair refused: a %s is already saved; forget it first", KIND_NAME[k]);
        return;
    }
    slot_t *s = &S[k];
    memset(s, 0, sizeof *s);
    s->have = 1;
    s->pairing = 1;
    s->id.kind = (uint8_t)k;
    s->id.addr_type = it->addr_type;
    memcpy(s->id.addr, it->addr, 6);
    snprintf(s->id.name, sizeof s->id.name, "%s", it->name);
    s->st = SL_WAIT;
    s->due_ms = hal_clock_monotonic_ms();
    scan_wanted = 0; /* the connect needs the radio's one GAP procedure */
    fw_ant_scan(0);
    ESP_LOGW(TAG, "pair %s %s (type %u) \"%s\", %d bars: connecting", KIND_NAME[k], addr_s(&s->id), it->addr_type,
             s->id.name, it->bars);
    core_state(k);
}

void fw_sensors_forget(int kind)
{
    if (kind < 1 || kind >= NK)
        return;
    slot_t *s = &S[kind];
    ESP_LOGW(TAG, "forget %s %s", KIND_NAME[kind], s->have ? addr_s(&s->id) : "(none)");
    int was_connecting = connecting == kind;
    int was_ant = is_ant_slot(s);
    memset(s, 0, sizeof *s);
    if (was_ant) {
        fw_ant_set_bond(kind, NULL); /* closes the channel if this boot opened it */
        if (kind == HAL_SENSOR_POWER)
            memset(&ant_crank, 0, sizeof ant_crank);
    }
    if (was_connecting)
        ble_gap_conn_cancel(); /* its failure event finds no target and is ignored */
    hal_ble_disconnect((hal_sensor_kind_t)kind);
    if (kind == HAL_SENSOR_POWER) {
        fw_xds_start_reset(&xds_seq);
        cc_calibration_meter(0, 0, 0);
        cal_ant_up = 0;
    }
    if (kind == HAL_SENSOR_TRAINER)
        cc_on_trainer_lost();
    if (cc_bonds_remove(&bonds, (uint8_t)kind))
        save_bonds("forgotten");
    core_state(kind);
}

int fw_sensors_saved(int kind, char *name, int name_cap, char *id4, int id4_cap, int *bars)
{
    if (kind < 1 || kind >= NK)
        return 0;
    const slot_t *s = &S[kind];
    if (name && name_cap > 0)
        snprintf(name, (size_t)name_cap, "%s", s->have ? s->id.name : "");
    if (id4 && id4_cap > 0) {
        char t[8] = "";
        if (s->have)
            bond_id4(&s->id, t);
        snprintf(id4, (size_t)id4_cap, "%s", t);
    }
    if (bars)
        *bars = s->have && s->rssi ? fw_rssi_bars(s->rssi) : 0;
    return s->have;
}

/* ------------------------------------------------------------------ trainer control point */
static int on_trn_write(uint16_t conn, const struct ble_gatt_error *err, struct ble_gatt_attr *attr, void *arg)
{
    (void)conn; (void)attr; (void)arg;
    if (err->status != 0)
        ESP_LOGW(TAG, "trainer: control point write failed (status %d); the core retries", err->status);
    return 0;
}

/* The core's write-with-response to the Fitness Machine Control Point (cc_trainer_bind). Runs in the
   core task; reads the link's handles as the calibration write below does. The answer comes back as
   an indication (EV_TRN_CP); a lost one is the sequencer's timeout. */
static int trn_write(void *ctx, const uint8_t *buf, size_t len)
{
    (void)ctx;
    const link_t *p = &L[HAL_SENSOR_TRAINER];
    if (p->conn == BLE_HS_CONN_HANDLE_NONE || !p->ctrl)
        return -1;
    int rc = ble_gattc_write_flat(p->conn, p->ctrl, buf, (uint16_t)len, on_trn_write, NULL);
    if (rc != 0)
        ESP_LOGW(TAG, "trainer: control point write 0x%02x could not start (%d)", buf[0], rc);
    return rc == 0 ? 0 : -1;
}

/* ------------------------------------------------------------------ start, tick, status */
void fw_sensors_start(void)
{
    cc_trainer_bind(trn_write, NULL);
    if (!q)
        q = fw_queue_create_psram(64, sizeof(sens_ev_t)); /* host task to core task only; PSRAM if any */
    if (!scan_lock)
        scan_lock = xSemaphoreCreateMutex();
    for (int k = 0; k < NK; k++)
        L[k].conn = BLE_HS_CONN_HANDLE_NONE;
    post_simple(EV_SYNC, 0, 0);
}

/* ANT+ (QUESTIONS Q61), in the core task: follow the setting, drain the decoded values into the core by the
   same entry points the BLE sensors use, save a new sensor with its first data and drop one that never
   sends any. With the setting Off (the default) the first line returns and nothing else runs. */
static void ant_tick(uint32_t now)
{
    int want = cc_view()->ant_on ? 1 : 0;
    if (want != ant_applied) {
        ant_applied = want;
        fw_ant_set_enabled(want);
        ESP_LOGW(TAG, "ANT+ sensors setting is now %s", want ? "On" : "Off");
        for (int k = 1; k <= 2; k++)
            if (is_ant_slot(&S[k]))
                core_state(k); /* off: kept but not used; on: searching until data arrives */
    }
    /* The ANT+ power meter is the calibration target while it is the bonded meter and receiving. Only
       transitions are reported: the call restarts the screen's state. A BLE meter's flow is untouched. */
    {
        int up = is_ant_slot(&S[1]) && fw_ant_state(1, now) == ANT_ST_OK;
        if (up != cal_ant_up) {
            if (up || is_ant_slot(&S[1]))
                cc_calibration_meter_ant(up); /* lost, or the setting went Off: never a BLE meter's state */
            cal_ant_up = up;
            ESP_LOGW(TAG, "power meter (ANT+): zero offset %s", up ? "available" : "not available");
        }
    }
    if (!ant_applied)
        return;
    ant_event_t e;
    while (fw_ant_pop(&e)) {
        if (e.kind == ANT_EV_CAL) {
            ESP_LOGW(TAG, "power meter (ANT+): calibration %s, offset %d",
                     e.cal_ok ? "success (0xAC)" : "failed (0xAF)", e.cal_offset);
            cc_calibration_ant_response(now, e.cal_ok, (int16_t)e.cal_offset);
            continue;
        }
        int k = e.kind == ANT_EV_HR ? 2 : 1;
        slot_t *s = &S[k];
        if (!is_ant_slot(s))
            continue; /* forgotten, or replaced by a BLE sensor, while the value was on its way */
        s->last_sample_ms = e.at_ms;
        s->have_sample = 1;
        cc_on_sensor_state(k, CC_SENS_OK);
        if (e.kind == ANT_EV_HR) {
            cc_on_hr_sample(e.at_ms, e.bpm);
        } else {
            uint16_t revs = 0, ctime = 0;
            /* The core takes crank revolutions and an event time from a power meter, as BLE sends; ANT+
               gives a cadence, so the XDS meter's synthetic crank counter turns it back (sens_logic.c). */
            if (e.has_cadence)
                fw_xds_crank_feed(&ant_crank, e.at_ms, e.rpm, &revs, &ctime);
            cc_on_power_sample(e.at_ms, e.watts, e.has_cadence, revs, ctime);
        }
        if (s->pairing) {
            s->pairing = 0;
            if (cc_bonds_put(&bonds, &s->id) == 0)
                save_bonds("paired");
            ESP_LOGW(TAG, "paired %s %s \"%s\" (first ANT+ data)", KIND_NAME[k], addr_s(&s->id), s->id.name);
        }
    }
    for (int k = 1; k <= 2; k++) {
        slot_t *s = &S[k];
        if (is_ant_slot(s) && s->pairing && (int32_t)(now - s->due_ms) >= 0) {
            ESP_LOGW(TAG, "%s %s: no ANT+ data in %u s; pairing abandoned, not saved", KIND_NAME[k], addr_s(&s->id),
                     (unsigned)(ANT_PAIR_TRY_MS / 1000u));
            memset(s, 0, sizeof *s);
            fw_ant_set_bond(k, NULL);
            core_state(k);
        }
    }
}

void fw_sensors_tick(uint32_t now_ms)
{
    if (!q)
        return;
    if (!bonds_loaded)
        load_bonds(now_ms);
    if (bonds_loaded)
        ant_tick(now_ms);
    sens_ev_t e;
    while (xQueueReceive(q, &e, 0) == pdTRUE)
        on_event(&e, now_ms);
    if (ble_hs_synced()) {
        manage_scan(now_ms);
        manage_connects(now_ms);
        /* Signal bars for the heart-rate screen (board 22), once a second. */
        if ((int32_t)(now_ms - rssi_next_ms) >= 0) {
            rssi_next_ms = now_ms + 1000;
            for (int k = 1; k < NK; k++) {
                int8_t r = 0;
                if (S[k].st == SL_UP && L[k].conn != BLE_HS_CONN_HANDLE_NONE && ble_gap_conn_rssi(L[k].conn, &r) == 0)
                    S[k].rssi = r;
            }
        }
    }
    /* XDS start sequence: the 800 ms wait after the CCCD write, the 0x2A55 write, one retry after 3 s. */
    {
        fw_xds_act_t act = fw_xds_start_tick(&xds_seq, now_ms);
        const link_t *p = &L[HAL_SENSOR_POWER];
        if (act == FW_XDS_ACT_WRITE || act == FW_XDS_ACT_RETRY) {
            int rc = p->conn == BLE_HS_CONN_HANDLE_NONE || !p->xds_start
                         ? -1
                         : ble_gattc_write_flat(p->conn, p->xds_start, FW_XDS_START_CMD, FW_XDS_START_CMD_LEN,
                                                on_xds_start, NULL);
            ESP_LOGW(TAG, "power meter (xds): start command %s%s", act == FW_XDS_ACT_RETRY ? "again (no data in 3 s), " : "",
                     rc == 0 ? "sent" : "could not be sent");
        } else if (act == FW_XDS_ACT_GIVE_UP) {
            ESP_LOGW(TAG, "power meter (xds): no data after two start commands; disconnecting");
            hal_ble_disconnect(HAL_SENSOR_POWER);
        }
    }
    /* Calibration over ANT+ (Q62): one manual zero request page; the answer is an 0xAC or 0xAF page
       (ant_tick). A refusal (meter not receiving, setting Off) is a failure at once. */
    if (cc_calibration_take_request_ant() && fw_ant_calibrate() != 0)
        cc_calibration_write_failed();
    /* Calibration (5.11): indications on the Control Point, then opcode 0x0C. */
    if (cc_calibration_take_request()) {
        link_t *p = &L[HAL_SENSOR_POWER];
        static const uint8_t op = CC_CPS_OP_START_OFFSET_COMP;
        uint16_t cccd = p->ctrl_cccd ? p->ctrl_cccd : (uint16_t)(p->ctrl + 1);
        if (p->conn == BLE_HS_CONN_HANDLE_NONE || !p->ctrl || write_cccd(p->conn, cccd, 0x0002, NULL) != 0 ||
            ble_gattc_write_flat(p->conn, p->ctrl, &op, 1, NULL, NULL) != 0)
            cc_calibration_write_failed();
    }
}

void fw_sensors_status_log(const char *when)
{
    static const char *const CORE[] = {"off", "searching", "ok", "lost"};
    const cc_view_t *v = cc_view();
    uint32_t now = hal_clock_monotonic_ms();
    for (int k = 1; k < NK; k++) {
        const slot_t *s = &S[k];
        unsigned cs = (unsigned)(k == 1 ? v->power_state : k == 2 ? v->hr_state : v->trainer.state);
        const char *core = cs < 4 ? CORE[cs] : "?";
        if (!s->have) {
            ESP_LOGW(TAG, "status %s: %s none saved (core %s)", when, KIND_NAME[k], core);
            continue;
        }
        char age[24];
        if (s->have_sample)
            snprintf(age, sizeof age, "%" PRIu32 " ms ago", now - s->last_sample_ms);
        else
            snprintf(age, sizeof age, "never");
        if (is_ant_slot(s)) {
            ESP_LOGW(TAG, "status %s: %s %s \"%s\" %sANT+, setting %s, core %s, last sample %s", when, KIND_NAME[k],
                     addr_s(&s->id), s->id.name, s->pairing ? "pairing, " : "", ant_applied ? "On" : "Off (kept, not used)",
                     core, age);
            continue;
        }
        char due[24] = "";
        if (s->st == SL_WAIT)
            snprintf(due, sizeof due, ", next try in %" PRId32 " ms", (int32_t)(s->due_ms - now));
        ESP_LOGW(TAG, "status %s: %s %s \"%s\" %s%s%s, failures %u, core %s, last sample %s, rssi %d", when,
                 KIND_NAME[k], addr_s(&s->id), s->id.name, s->pairing ? "pairing, " : "", SLOT_STATE[s->st], due,
                 s->failures, core, age, s->rssi);
    }
    if (S[HAL_SENSOR_TRAINER].have)
        ESP_LOGW(TAG, "status %s: trainer control %s, mode %d, gear %d/%d, grade %" PRId32 " (0.1 %%), erg %" PRId32
                 " W, rejected %" PRIu32, when, v->trainer.control ? "granted" : "not granted", v->trainer.mode,
                 v->trainer.gear, v->trainer.n_gears, v->trainer.grade_x10, v->trainer.erg_w, v->trainer.rejected);
    ESP_LOGW(TAG, "status %s: scan %s, connect in flight %s, phone %s", when, scan_running ? "on" : "off",
             connecting ? KIND_NAME[connecting] : "none", fw_link_connected() ? "connected" : "not connected");
    fw_ant_status_log(when);
}
