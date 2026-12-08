/* ant_pages.c: see ant_pages.h. */
#include "ant_pages.h"

#include <string.h>

int ant_hr_decode(const uint8_t p[8], ant_hr_t *out)
{
    if (p[7] == 0)
        return 0;
    out->page = (uint8_t)(p[0] & 0x7Fu);
    out->beat_time = (uint16_t)(p[4] | (p[5] << 8));
    out->beat_count = p[6];
    out->bpm = p[7];
    return 1;
}

void ant_pwr_reset(ant_pwr_t *s) { memset(s, 0, sizeof *s); }

/* 128 * pi * dtorque / dperiod, rounded, in whole watts. dperiod > 0. */
static int crank_power(uint16_t dtorque, uint16_t dperiod)
{
    uint64_t num = (uint64_t)dtorque * 402124u; /* 128 * pi = 402.12386, in thousandths */
    uint64_t den = (uint64_t)dperiod * 1000u;
    return (int)((num + den / 2u) / den);
}

int ant_pwr_feed(ant_pwr_t *s, uint32_t now_ms, const uint8_t p[8], ant_pwr_sample_t *out)
{
    if (p[0] == 0x10) {
        uint8_t ev = p[1];
        uint16_t acc = (uint16_t)(p[4] | (p[5] << 8));
        uint16_t pw = (uint16_t)(p[6] | (p[7] << 8));
        if (pw == 0xFFFFu)
            return 0; /* not a power: 65535 W is the all-ones filler */
        s->seen10 = 1;
        s->last10_ms = now_ms;
        if (s->have10 && ev == s->ev10)
            return 0; /* a repeat: no new pedal event */
        memset(out, 0, sizeof *out);
        out->page = 0x10;
        out->watts = pw;
        out->events = s->have10 ? (unsigned)(uint8_t)(ev - s->ev10) : 1u;
        if (s->have10) {
            out->has_avg = 1;
            out->avg_watts = (int)((uint16_t)(acc - s->acc10) / out->events);
        }
        if (p[3] != 0xFF) {
            out->has_cadence = 1;
            out->cadence_rpm = p[3];
        }
        if (p[2] != 0xFF && (p[2] & 0x7Fu) <= 100u) {
            out->has_balance = 1;
            out->balance_pct = p[2] & 0x7F;
            out->balance_right = (p[2] >> 7) & 1;
        }
        s->have10 = 1;
        s->ev10 = ev;
        s->acc10 = acc;
        return 1;
    }
    if (p[0] == 0x12) {
        uint8_t ev = p[1];
        uint16_t period = (uint16_t)(p[4] | (p[5] << 8));
        uint16_t torque = (uint16_t)(p[6] | (p[7] << 8));
        if (s->seen10 && now_ms - s->last10_ms < ANT_PWR_P10_QUIET_MS)
            return 0; /* read from the standard page while the meter sends it */
        int had = s->have12;
        uint8_t pev = s->ev12;
        uint16_t pper = s->period12, ptor = s->torque12;
        if (had && ev == pev)
            return 0;
        s->have12 = 1;
        s->ev12 = ev;
        s->period12 = period;
        s->torque12 = torque;
        if (!had)
            return 0; /* a power needs two pages */
        uint16_t dper = (uint16_t)(period - pper);
        if (dper == 0)
            return 0;
        memset(out, 0, sizeof *out);
        out->page = 0x12;
        out->events = (unsigned)(uint8_t)(ev - pev);
        out->watts = crank_power((uint16_t)(torque - ptor), dper);
        if (p[3] != 0xFF) {
            out->has_cadence = 1;
            out->cadence_rpm = p[3];
        }
        return 1;
    }
    return 0;
}

int ant_cal_decode(const uint8_t p[8], ant_cal_t *out)
{
    if (p[0] != ANT_PAGE_CALIBRATION || (p[1] != ANT_CAL_ID_SUCCESS && p[1] != ANT_CAL_ID_FAILED))
        return 0;
    out->success = p[1] == ANT_CAL_ID_SUCCESS;
    out->autozero = p[2];
    out->offset = (int16_t)(uint16_t)(p[6] | (p[7] << 8));
    return 1;
}
