/* ble_parse.h: the sensor characteristics the sensor manager reads (no ESP-IDF dependency, host-tested
 * by core/tests/test_fw_parse.c). */
#ifndef FW_BLE_PARSE_H
#define FW_BLE_PARSE_H
#include <stddef.h>
#include <stdint.h>

typedef struct {
    int16_t watts;
    int has_crank;
    uint16_t crank_revs;      /* cumulative */
    uint16_t crank_time;      /* last crank event, 1/1024 s */
} fw_cp_meas_t;

/* Cycling Power Measurement (0x2A63). Returns 0, or -1 if too short for the flags it declares. */
int fw_parse_cp_measurement(const uint8_t *b, size_t len, fw_cp_meas_t *out);
/* Heart Rate Measurement (0x2A37). Returns bpm, or -1. */
int fw_parse_hr_measurement(const uint8_t *b, size_t len);
/* Cycling Power Feature (0x2A65): a uint32. Returns 0, or -1 if short. */
int fw_parse_cp_feature(const uint8_t *b, size_t len, uint32_t *features);

/* XDS AD350 power meter: a private payload on the SIG UUIDs 0x1828 (service), 0x2A63 (measurement,
 * notify) and 0x2A55 (start). 11 bytes, little-endian, no flags field. Reproduced from a 415-packet
 * capture of one unit (lyd420/power-bridge docs/PROTOCOL.md, MIT); other batches may differ, and this
 * parser has not seen a real AD350 (Unverified).
 *   @0 u16 total power W, @2 s16 left, @4 s16 right, @6 s16 cadence rpm, @8 u16 crank angle, @10 u8 status
 * Left and right are derived from the total (left + right == total in every sample), not measured:
 * they are decoded for the log only and no balance is ever shown from them. */
#define FW_XDS_LEN 11
#define FW_XDS_MAX_W 3000
#define FW_XDS_MAX_RPM 250

typedef struct {
    uint16_t total_w;
    int16_t left, right;      /* derived, not measured */
    int16_t cadence_rpm;
    uint16_t crank_angle;
    uint8_t status;           /* nonzero: paused or idle */
    int watts, rpm;           /* what the ride gets: 0 and 0 while status is nonzero */
} fw_xds_meas_t;

/* Returns 0 (valid), -1 (shorter than 11 bytes; longer is accepted and the tail ignored) or -2 (a
 * value outside 0 to 3000 W or 0 to 250 rpm: the packet is dropped, *out is still filled for the log).
 * A negative cadence is out of range too. The status is checked after the range: a paused packet
 * with garbage values is still dropped. */
int fw_parse_xds_measurement(const uint8_t *b, size_t len, fw_xds_meas_t *out);
#endif
