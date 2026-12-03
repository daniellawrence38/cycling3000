#include "cc700/ftms.h"

#include <string.h>

static uint16_t rd_u16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static int16_t  rd_s16(const uint8_t *p) { return (int16_t)rd_u16(p); }
static uint32_t rd_u24(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16); }
static uint32_t rd_u32(const uint8_t *p) { return rd_u24(p) | ((uint32_t)p[3] << 24); }
static void wr_u16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)(v & 0xFF); p[1] = (uint8_t)(v >> 8); }

bool cc_ftms_parse_features(const uint8_t *b, size_t n, cc_ftms_features_t *out)
{
    if (n < 8) return false;
    out->machine = rd_u32(b);
    out->target = rd_u32(b + 4);
    return true;
}

bool cc_ftms_parse_range(const uint8_t *b, size_t n, cc_ftms_range_t *out)
{
    if (n < 6) return false;
    out->min = rd_s16(b);
    out->max = rd_s16(b + 2);
    out->inc = rd_u16(b + 4);
    return true;
}

/* Indoor Bike Data flags (FTMS 4.9.1). Bit 0 "More Data" is inverted:
 * when it is 0 the Instantaneous Speed field IS present. */
#define F_MORE_DATA   (1u << 0)
#define F_AVG_SPEED   (1u << 1)
#define F_CADENCE     (1u << 2)
#define F_AVG_CAD     (1u << 3)
#define F_DISTANCE    (1u << 4)
#define F_RESISTANCE  (1u << 5)
#define F_POWER       (1u << 6)
#define F_AVG_POWER   (1u << 7)
#define F_ENERGY      (1u << 8)
#define F_HR          (1u << 9)
#define F_MET         (1u << 10)
#define F_ELAPSED     (1u << 11)
#define F_REMAINING   (1u << 12)

bool cc_ftms_parse_ibd(const uint8_t *b, size_t n, cc_ftms_ibd_t *out)
{
    memset(out, 0, sizeof *out);
    if (n < 2) return false;
    uint16_t f = rd_u16(b);
    size_t i = 2;
#define NEED(k) do { if (i + (k) > n) return false; } while (0)
    if (!(f & F_MORE_DATA)) { NEED(2); out->has_speed = true; out->speed_x100_kmh = rd_u16(b + i); i += 2; }
    if (f & F_AVG_SPEED) { NEED(2); i += 2; }
    if (f & F_CADENCE)   { NEED(2); out->has_cadence = true; out->cadence_x2 = rd_u16(b + i); i += 2; }
    if (f & F_AVG_CAD)   { NEED(2); i += 2; }
    if (f & F_DISTANCE)  { NEED(3); out->has_distance = true; out->distance_m = rd_u24(b + i); i += 3; }
    if (f & F_RESISTANCE){ NEED(2); out->has_resistance = true; out->resistance = rd_s16(b + i); i += 2; }
    if (f & F_POWER)     { NEED(2); out->has_power = true; out->power_w = rd_s16(b + i); i += 2; }
    if (f & F_AVG_POWER) { NEED(2); i += 2; }
    if (f & F_ENERGY)    { NEED(5); i += 5; }
    if (f & F_HR)        { NEED(1); out->has_hr = true; out->hr_bpm = b[i]; i += 1; }
    if (f & F_MET)       { NEED(1); i += 1; }
    if (f & F_ELAPSED)   { NEED(2); i += 2; }
    if (f & F_REMAINING) { NEED(2); i += 2; }
#undef NEED
    return true;
}

void cc_ftms_ibd_merge(cc_ftms_ibd_t *acc, const cc_ftms_ibd_t *p)
{
    if (p->has_speed)      { acc->has_speed = true; acc->speed_x100_kmh = p->speed_x100_kmh; }
    if (p->has_cadence)    { acc->has_cadence = true; acc->cadence_x2 = p->cadence_x2; }
    if (p->has_power)      { acc->has_power = true; acc->power_w = p->power_w; }
    if (p->has_hr)         { acc->has_hr = true; acc->hr_bpm = p->hr_bpm; }
    if (p->has_resistance) { acc->has_resistance = true; acc->resistance = p->resistance; }
    if (p->has_distance)   { acc->has_distance = true; acc->distance_m = p->distance_m; }
}

bool cc_ftms_parse_response(const uint8_t *b, size_t n, cc_ftms_response_t *out)
{
    if (n < 3 || b[0] != CC_FTMS_OP_RESPONSE) return false;
    out->request_op = b[1];
    out->result = b[2];
    return true;
}

int cc_ftms_parse_status(const uint8_t *b, size_t n)
{
    return n < 1 ? -1 : (int)b[0];
}

size_t cc_ftms_enc_request_control(uint8_t *buf) { buf[0] = CC_FTMS_OP_REQUEST_CONTROL; return 1; }
size_t cc_ftms_enc_reset(uint8_t *buf)           { buf[0] = CC_FTMS_OP_RESET; return 1; }
size_t cc_ftms_enc_start(uint8_t *buf)           { buf[0] = CC_FTMS_OP_START; return 1; }

size_t cc_ftms_enc_stop(uint8_t *buf, bool pause)
{
    buf[0] = CC_FTMS_OP_STOP;
    buf[1] = pause ? 0x02 : 0x01;
    return 2;
}

size_t cc_ftms_enc_set_power(uint8_t *buf, int16_t watts)
{
    buf[0] = CC_FTMS_OP_SET_POWER;
    wr_u16(buf + 1, (uint16_t)watts);
    return 3;
}

size_t cc_ftms_enc_set_resistance(uint8_t *buf, uint8_t level_x10)
{
    buf[0] = CC_FTMS_OP_SET_RESISTANCE;
    buf[1] = level_x10;
    return 2;
}

size_t cc_ftms_enc_set_sim(uint8_t *buf, const cc_ftms_sim_t *s)
{
    buf[0] = CC_FTMS_OP_SET_SIM;
    wr_u16(buf + 1, (uint16_t)s->wind_mm_s);
    wr_u16(buf + 3, (uint16_t)s->grade_x100);
    buf[5] = s->crr_x10000;
    buf[6] = s->cw_x100;
    return 7;
}
