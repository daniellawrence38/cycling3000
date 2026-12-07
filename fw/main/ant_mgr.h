/* ant_mgr.h: the ANT+ sensor manager's decisions, with no radio and no ESP-IDF (QUESTIONS Q61), so
 * core/tests/test_ant_mgr.c can run months of unit time on the host. One power meter (device type 11) and
 * one heart-rate strap (120), the bond kinds 1 and 2; one sensor per device type because a data frame
 * carries no device number (docs/NRF-PROTOCOL.md pitfall 6).
 *
 * THE RULES, all from "Pitfalls reported on hardware" in docs/NRF-PROTOCOL.md (other people's captures on
 * a C606, Unverified on our unit):
 *
 *   - With the setting Off the manager sends NOTHING, ever, and ignores every ANT frame: byte for byte
 *     the firmware as it was before ANT+. Turning it Off at run time closes the channels this manager
 *     opened (only those, one close each) and stops a scan it started, once, then it is silent again.
 *   - No ANT frame until the nRF handshake is RUNNING with the sensor side on, and at least
 *     ANT_LINK_SETTLE_MS (8 s) after our power-on command was sent (pitfall 2), or after boot if none
 *     was sent. No close frame at boot (pitfall 3): a close is only ever sent for a channel this boot
 *     opened, or to make way for a scan, or because the rider forgot or replaced the sensor, or the
 *     setting went Off.
 *   - Channel status 4 alone is not a disconnect (pitfall 1: the nRF re-broadcasts it every 5 s). A
 *     channel is "lost" only when its data pages stop for ANT_LOST_MS; status 5 is a search timeout.
 *     Either way the channel is opened again after a back-off (ANT_BACKOFF_MS, longer after repeated
 *     failures), never at once and never on a status 4.
 *   - The nRF keeps its channels across ESP resets (pitfall 4): at boot a bonded sensor waits for the
 *     settle time and is opened once, and data that arrives before that is used only if the channel's
 *     status already names the bonded sensor (device number low byte and transmission type).
 *   - The device number's high byte is truncated in channel status (pitfall 5): status and data are
 *     matched by device type, and the number compared on its low byte (and in full when the status
 *     carries a high byte).
 *   - A transmit acknowledgement is always positive (pitfall 7): nothing here treats an ack, or a
 *     successful send, as proof. State changes on data, status 3 and 5, and time.
 *   - A scan runs only while Add sensor is open AND the setting is On. Before it starts, the channels
 *     this manager opened are closed (the vendor's own re-pairing order: close, scan, stop scan, open;
 *     pitfall 8) and they are opened again after the scan has stopped and ended. A stop (T = 0) is
 *     always sent when the scan ends; the next open waits for the "scan ended" report or 2 s.
 *   - Frames go out at most one per call and at least ANT_TX_GAP_MS apart. A send that fails (the glue
 *     refuses it: power-off, port not at 115200) leaves the state as it was and is tried again later.
 *
 * The decoded values leave through a small event queue the firmware's core task drains (the same
 * entry points the BLE sensors use: cc_on_hr_sample, cc_on_power_sample). */
#ifndef FW_ANT_MGR_H
#define FW_ANT_MGR_H
#include <stddef.h>
#include <stdint.h>

#include "ant_pages.h"
#include "nrf_proto.h"

#define ANT_LINK_SETTLE_MS 8000u  /* after our power-on command (pitfall 2) */
#define ANT_TX_GAP_MS 300u        /* between two ANT frames */
#define ANT_LOST_MS 5000u         /* data silence that makes a live channel "lost" */
#define ANT_OPEN_WAIT_MS 35000u   /* an open that has produced neither data nor status 3 by then timed out
                                     (the nRF's own search timeout is 25 s and reports status 5) */
#define ANT_DEAD_MS 90000u        /* a lost channel silent this long with no status 5 is treated as timed out */
#define ANT_BACKOFF_MS 30000u     /* before reopening after a timeout */
#define ANT_BACKOFF_LONG_MS 120000u /* after ANT_FAILS_LONG failures in a row */
#define ANT_FAILS_LONG 3
#define ANT_STATUS_TRUST_MS 12000u /* a matching channel status vouches for data this long (5 s broadcast) */
#define ANT_SCAN_SECONDS 30u
#define ANT_SCAN_SETTLE_MS 500u   /* after the last close, before the scan starts */
#define ANT_SCAN_RESTART_MS 1000u /* after a scan ended while Add sensor is still open */
#define ANT_SCAN_STOP_WAIT_MS 2000u
#define ANT_SCAN_ENTRY_AGE_MS 30000u
#define ANT_ZERO_POWER_MS 2000u   /* repeated event count for this long reports 0 W and 0 rpm */
#define ANT_CAL_PENDING_MS 8000u  /* a calibration request not yet sent by then is dropped (the screen gives up at 10 s) */
#define ANT_SCAN_MAX 8
#define ANT_EV_MAX 16

#define ANT_KIND_POWER 1 /* the bond kinds (sens_logic.h FW_KIND_*) */
#define ANT_KIND_HR 2

typedef struct {
    uint8_t devtype;
    uint16_t num; /* the full 16 bits as bonded */
    uint8_t trans;
} ant_id_t;

/* What the manager asks the glue to send. */
typedef enum { ANT_TX_OPEN, ANT_TX_CLOSE, ANT_TX_SCAN, ANT_TX_SCAN_STOP, ANT_TX_CALIBRATE } ant_tx_kind_t;
typedef struct {
    ant_tx_kind_t what;
    ant_id_t id;     /* OPEN: all three; CLOSE: devtype */
    uint16_t seconds; /* SCAN */
} ant_tx_t;
/* Sends one frame. Returns 0 if it went out, -1 if not (nothing is committed then). */
typedef int (*ant_send_fn)(void *ctx, const ant_tx_t *tx);

typedef enum { ANT_CH_NONE = 0, ANT_CH_WAIT, ANT_CH_OPENING, ANT_CH_LIVE, ANT_CH_LOST, ANT_CH_BACKOFF } ant_ch_state_t;

/* What the sensor reads as, for the core's sensor state. */
typedef enum { ANT_ST_OFF = 0, ANT_ST_SEARCHING, ANT_ST_OK, ANT_ST_LOST } ant_st_t;

typedef enum { ANT_EV_HR = 1, ANT_EV_POWER, ANT_EV_CAL } ant_ev_kind_t;
typedef struct {
    ant_ev_kind_t kind;
    uint32_t at_ms;
    int bpm;
    int watts;
    int has_cadence;
    int rpm;
    int cal_ok;     /* ANT_EV_CAL: 1 calibration response success (0xAC), 0 calibration failed (0xAF) */
    int cal_offset; /* ANT_EV_CAL: the signed calibration data, bytes 6-7 */
} ant_event_t;

typedef struct {
    uint8_t have;        /* a bonded sensor */
    ant_id_t id;
    ant_ch_state_t st;
    uint8_t owned;       /* we sent an open this boot and have not closed it */
    uint8_t close_due;   /* a close must be sent (forgotten, replaced, or the setting went Off) */
    ant_id_t close_id;   /* what the close is for (device type only matters) */
    uint8_t have_data;
    uint32_t last_data_ms, open_ms, due_ms, state_ms;
    uint32_t status_match_ms; /* last status naming the bonded sensor, 0 = never (valid if status_match) */
    uint8_t status_match;
    uint8_t last_status;      /* for the log */
    unsigned fails;
    uint32_t pages;           /* data pages accepted, for the log */
    uint32_t ignored;         /* data pages not trusted yet */
    ant_pwr_t pwr;
    uint32_t last_event_ms;   /* power: the last new pedal event (or first page) */
    uint32_t last_zero_ms;
} ant_ch_t;

typedef struct {
    uint8_t devtype;
    uint16_t num;
    uint8_t trans;
    int8_t rssi;
    uint32_t seen_ms;
} ant_scan_ent_t;

typedef struct {
    uint8_t enabled;
    ant_ch_t ch[2]; /* [0] power (kind 1), [1] heart rate (kind 2) */
    uint8_t scan_want;
    uint8_t scan_active;
    uint8_t scan_stopping;
    uint8_t scan_end_seen;
    uint32_t scan_sent_ms, scan_end_ms, scan_stop_ms, last_close_ms, last_tx_ms;
    uint8_t tx_any;
    uint8_t cal_pending;   /* a manual zero request waits for its frame (ant_mgr_calibrate) */
    uint32_t cal_req_ms;
    ant_scan_ent_t scan[ANT_SCAN_MAX];
    int n_scan;
    ant_event_t ev[ANT_EV_MAX];
    int ev_head, ev_n;
    uint32_t frames_sent, frames_rx;
    uint32_t ev_dropped;
} ant_mgr_t;

void ant_mgr_init(ant_mgr_t *m);
/* The setting. Off to On: bonded sensors are opened once the link allows. On to Off: the channels this
 * manager opened are closed, once each. */
void ant_mgr_set_enabled(ant_mgr_t *m, int on);
/* The bonded sensor of a kind (ANT_KIND_*), or NULL for none. A different sensor replaces the old one
 * (the old channel is closed first if it was opened). The device type must be 11 for kind 1 and 120 for
 * kind 2, else the bond is ignored (-1). */
int ant_mgr_set_bond(ant_mgr_t *m, int kind, const ant_id_t *id);
/* Add sensor is open (1) or closed (0). Clears the scan list when it opens. Effective only while enabled. */
void ant_mgr_scan_want(ant_mgr_t *m, int want);

/* The rider asked for a manual zero of the ANT+ power meter (Q62). Refused (-1, nothing queued) unless the
 * setting is On, a power meter is bonded and its channel is receiving, and no scan is wanted or running.
 * Otherwise queues exactly one calibration frame (ANT_TX_CALIBRATE) for ant_mgr_step and returns 0; a
 * second call while one is queued queues nothing more. The frame is dropped if it has not gone out in
 * ANT_CAL_PENDING_MS or the conditions end. The answer arrives as an ANT_EV_CAL event, from a page 0x01
 * with calibration ID 0xAC or 0xAF; the transmit acknowledgement is never read (pitfall 7). */
int ant_mgr_calibrate(ant_mgr_t *m, uint32_t now_ms);

/* One verified frame from the nRF. Ignored while disabled. */
void ant_mgr_on_frame(ant_mgr_t *m, uint32_t now_ms, const fw_nrf_frame_t *f);
/* Time passes. link_running: the nRF handshake is RUNNING with the sensor side on and no power-off is in
 * progress. ref_ms: when our power-on command was last sent (or the boot, if none was). Sends at most one
 * frame through send. Returns 1 if a frame went out. */
int ant_mgr_step(ant_mgr_t *m, uint32_t now_ms, int link_running, uint32_t ref_ms, ant_send_fn send, void *ctx);

/* The queue of decoded values. Returns 1 and fills *out, or 0 when empty. */
int ant_mgr_pop(ant_mgr_t *m, ant_event_t *out);
ant_st_t ant_mgr_state(const ant_mgr_t *m, int kind, uint32_t now_ms);
/* Scan results, newest signal first is not promised: in the order first heard. Entries older than
 * ANT_SCAN_ENTRY_AGE_MS are dropped. Returns how many were written. */
int ant_mgr_scan_list(ant_mgr_t *m, uint32_t now_ms, ant_scan_ent_t *out, int max);

const char *ant_ch_state_name(ant_ch_state_t s);
#endif
