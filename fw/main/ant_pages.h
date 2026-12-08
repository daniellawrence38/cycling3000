/* ant_pages.h: decoding of the 8-byte ANT+ data pages the nRF forwards (docs/NRF-PROTOCOL.md, "ANT+
 * through the nRF"; QUESTIONS Q61). Pure C, no ESP-IDF; host-tested by core/tests/test_ant_pages.c.
 *
 * The layouts are the public ANT+ device profiles' (heart rate, device type 120; bicycle power, device
 * type 11), written out here from the profile definitions, never from anyone's source code. None of it
 * has been seen on our unit: Unverified until Daniel's bench check (Q61).
 *
 * What is decoded:
 *   heart rate  every page carries the heart beat event time (1/1024 s, bytes 4-5), the beat count
 *               (byte 6) and the computed heart rate (byte 7, 0 = not yet valid). Byte 0 bit 7 is the page
 *               toggle bit and is ignored; the page number is not needed for these three fields.
 *   power 0x10  standard power only: event count (1), pedal power (2: 0xFF unused, else bit 7 the right
 *               pedal flag and bits 0-6 a percentage), instantaneous cadence (3: 0xFF invalid),
 *               accumulated power (4-5), instantaneous power (6-7). A page whose event count has not
 *               changed carries no new data (the meter repeats it when the rider is not pedalling).
 *   power 0x12  crank torque: event count (1), crank ticks (2), instantaneous cadence (3: 0xFF invalid),
 *               accumulated crank period in 1/2048 s (4-5), accumulated torque in 1/32 Nm (6-7). Power is
 *               128 * pi * (change in torque) / (change in period), over the events since the last page of
 *               this kind (the ANT+ power profile's average-power formula). Used only while no 0x10 page
 *               has arrived in the last ANT_PWR_P10_QUIET_MS (a meter that sends both is read from 0x10).
 * Not decoded, and ignored: power 0x11 (wheel torque: it needs a wheel speed the core does not have),
 * 0x20 crank torque frequency (needs per-meter calibration), the calibration and common pages, and the
 * speed and cadence sensors 121, 122 and 123 (the core has no input for a separate cadence or wheel
 * sensor; Q61). */
#ifndef FW_ANT_PAGES_H
#define FW_ANT_PAGES_H
#include <stdint.h>

/* ------------------------------------------------------------------ heart rate */
typedef struct {
    uint8_t page;        /* byte 0 with the toggle bit cleared */
    uint8_t bpm;         /* computed heart rate, 1..255 */
    uint16_t beat_time;  /* heart beat event time, 1/1024 s, wraps */
    uint8_t beat_count;  /* wraps */
} ant_hr_t;
/* Returns 1 and fills *out if the page carries a valid heart rate (computed HR not 0), else 0. */
int ant_hr_decode(const uint8_t p[8], ant_hr_t *out);

/* ------------------------------------------------------------------ bicycle power */
#define ANT_PWR_P10_QUIET_MS 5000u

typedef struct {
    uint8_t have10, ev10;
    uint16_t acc10;
    uint8_t have12, ev12;
    uint16_t period12, torque12;
    uint8_t seen10;
    uint32_t last10_ms;
} ant_pwr_t;

typedef struct {
    int page;            /* 0x10 or 0x12 */
    int watts;           /* instantaneous (0x10) or the average over the new events (0x12) */
    int has_cadence;
    int cadence_rpm;
    int has_avg;         /* 0x10: average power from the accumulated power, over the new events */
    int avg_watts;
    int has_balance;     /* 0x10: pedal power byte in use */
    int balance_pct;     /* the percentage in bits 0-6 (of the right pedal when balance_right) */
    int balance_right;   /* bit 7 */
    unsigned events;     /* how many events since the last page of this kind (event count delta, 1..255) */
} ant_pwr_sample_t;

void ant_pwr_reset(ant_pwr_t *s); /* forget the previous pages (a channel reopened, or the sensor was lost) */
/* Feeds one power page (device type 11). Returns 1 and fills *out if it carries new data, 0 if it is a
 * repeat of the last event, a page this file does not decode, or invalid. now_ms is the arrival time. */
int ant_pwr_feed(ant_pwr_t *s, uint32_t now_ms, const uint8_t p[8], ant_pwr_sample_t *out);

/* Calibration (Q62): data page 0x01 of the bicycle power profile. Byte 1 is the calibration ID: 0xAC
 * calibration response success, 0xAF calibration failed; byte 2 is the auto-zero status, bytes 6 and 7 the
 * signed calibration data (the offset), little endian. Every other ID (0x12 auto-zero support, 0xBB and
 * 0xBD custom, 0x10 CTF) is not an answer to the manual zero request. Page 0x01 is never power data. */
#define ANT_PAGE_CALIBRATION 0x01
#define ANT_CAL_ID_REQUEST 0xAA /* general calibration request (manual zero): what we send */
#define ANT_CAL_ID_SUCCESS 0xAC
#define ANT_CAL_ID_FAILED 0xAF
typedef struct {
    int success;        /* 1 for 0xAC, 0 for 0xAF */
    uint8_t autozero;   /* byte 2 */
    int16_t offset;     /* bytes 6-7 */
} ant_cal_t;
/* Returns 1 and fills *out for a page 0x01 with ID 0xAC or 0xAF, else 0. */
int ant_cal_decode(const uint8_t p[8], ant_cal_t *out);
#endif
