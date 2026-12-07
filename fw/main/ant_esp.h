/* ant_esp.h: the firmware glue around the ANT+ manager (ant_mgr.h; QUESTIONS Q61). It owns one manager
 * instance and a mutex, and joins three callers:
 *   - the nRF task (hal_nrf_esp.c), which owns the UART: it hands every verified frame to
 *     fw_ant_on_frame() and calls fw_ant_tick() on every pass. The manager's frames leave through
 *     hal_nrf_ant_send(), which is hal_nrf_esp.c's nrf_tx(), so the UART keeps a single owner and every
 *     transmit takes the same lock and honours the same power-off rule;
 *   - the core task (sensors.c), which sets the setting, the bonds and the scan wish, and drains the
 *     decoded values;
 *   - the log.
 * With the setting Off nothing here sends, and fw_ant_on_frame() returns before taking the mutex. */
#ifndef FW_ANT_ESP_H
#define FW_ANT_ESP_H
#include "ant_mgr.h"
#include "nrf_proto.h"

/* nRF task side */
void fw_ant_on_frame(const fw_nrf_frame_t *f);
/* link_running: handshake RUNNING, sensor side on, no power-off. ref_ms: see ant_mgr_step. */
void fw_ant_tick(int link_running, uint32_t ref_ms);
/* Implemented by hal_nrf_esp.c: sends one built 16-byte ANT frame (kind 2) through the one transmit path.
 * Returns 0 if the whole frame was queued, -1 if not (the manager then tries again). */
int hal_nrf_ant_send(const uint8_t frame[FW_NRF_CMD_FRAME_LEN]);

/* core task side */
void fw_ant_set_enabled(int on);
int fw_ant_enabled(void);
int fw_ant_set_bond(int kind, const ant_id_t *id); /* NULL: none */
void fw_ant_scan(int want);
/* The rider's CALIBRATE ZERO on an ANT+ power meter (Q62): 0 if one frame is queued, -1 if refused. */
int fw_ant_calibrate(void);
int fw_ant_pop(ant_event_t *e);
ant_st_t fw_ant_state(int kind, uint32_t now_ms);
int fw_ant_scan_list(ant_scan_ent_t *out, int max, uint32_t now_ms);
/* One line per bonded sensor and the scan, for the status log. */
void fw_ant_status_log(const char *when);
#endif
