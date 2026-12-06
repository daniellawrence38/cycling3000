#include "cc700/vshift.h"

#include <math.h>
#include <string.h>

#define G_MS2 9.80665f

const float CC_VSHIFT_TABLE_24[24] = {
    0.75f, 0.87f, 0.99f, 1.11f, 1.23f,          /* +0.12 */
    1.38f, 1.53f, 1.68f,                        /* +0.15 */
    1.86f, 2.04f, 2.22f, 2.40f,                 /* +0.18 */
    2.61f, 2.82f, 3.03f, 3.24f,                 /* +0.21 */
    3.49f, 3.74f, 3.99f, 4.24f,                 /* +0.25 */
    4.54f, 4.84f, 5.14f,                        /* +0.30 */
    5.49f,                                      /* +0.35 */
};

static uint8_t nearest_gear(const cc_vshift_t *vs, float r)
{
    uint8_t best = 0;
    float bd = 1e9f;
    for (uint8_t i = 0; i < vs->n_gears; i++) {
        float d = fabsf(vs->ratios[i] * vs->trim - r);
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

void cc_vshift_init(cc_vshift_t *vs)
{
    memset(vs, 0, sizeof *vs);
    memcpy(vs->ratios, CC_VSHIFT_TABLE_24, sizeof CC_VSHIFT_TABLE_24);
    vs->n_gears = 24;
    vs->trim = 1.0f;
    vs->gain = 1.0f;
    vs->m_rider_kg = 80.0f;
    vs->m_trainer_kg = 65.0f; /* Volt V1 on the bench, 6 Dec 2026 (TRAINER.md, Bench results) */
    vs->crr_x10000 = 40;
    vs->cw_x100 = 51;
    vs->grade_min_pct = -10.0f;
    vs->grade_max_pct = 16.0f;
    vs->erg_step_w = 5;
    cc_vshift_set_phys(vs, 50, 17);
    vs->gear = nearest_gear(vs, vs->r_phys);
}

void cc_vshift_set_phys(cc_vshift_t *vs, uint8_t chainring, uint8_t cog)
{
    vs->r_phys = cog ? (float)chainring / (float)cog : 1.0f;
}

bool cc_vshift_up(cc_vshift_t *vs)
{
    if (vs->gear + 1 >= vs->n_gears) return false;
    vs->gear++;
    return true;
}

bool cc_vshift_down(cc_vshift_t *vs)
{
    if (vs->gear == 0) return false;
    vs->gear--;
    return true;
}

float cc_vshift_ratio(const cc_vshift_t *vs) { return vs->ratios[vs->gear] * vs->trim; }

static int16_t round_s16(float x)
{
    if (x > 32767.0f) return 32767;
    if (x < -32768.0f) return -32768;
    return (int16_t)lroundf(x);
}

void cc_vshift_compute(const cc_vshift_t *vs, float route_grade_pct, float speed_kmh,
                       cc_vshift_out_t *out)
{
    float k_raw = cc_vshift_ratio(vs) / vs->r_phys;
    float k = 1.0f + vs->gain * (k_raw - 1.0f);
    float v = speed_kmh / 3.6f;
    float crr = (float)vs->crr_x10000 / 10000.0f;
    float cw = (float)vs->cw_x100 / 100.0f;
    float G = route_grade_pct / 100.0f;

    float f_virt = vs->m_rider_kg * G_MS2 * (crr + G) + cw * k * k * v * v;
    float f_t = k * f_virt;
    float g_eff = (f_t - cw * v * v) / (vs->m_trainer_kg * G_MS2) - crr;

    out->k = k;
    out->virt_speed_kmh = speed_kmh * k;
    out->grade_pct = g_eff * 100.0f;
    float g = out->grade_pct;
    out->sat_high = g > vs->grade_max_pct;
    out->sat_low = g < vs->grade_min_pct;
    if (out->sat_high) g = vs->grade_max_pct;
    if (out->sat_low) g = vs->grade_min_pct;
    out->sim.wind_mm_s = 0;
    out->sim.grade_x100 = round_s16(g * 100.0f);
    out->sim.crr_x10000 = vs->crr_x10000;
    out->sim.cw_x100 = vs->cw_x100;
}

int16_t cc_vshift_erg_up(cc_vshift_t *vs)
{
    if (vs->erg_offset_w < 100) vs->erg_offset_w += vs->erg_step_w;
    return vs->erg_offset_w;
}

int16_t cc_vshift_erg_down(cc_vshift_t *vs)
{
    if (vs->erg_offset_w > -100) vs->erg_offset_w -= vs->erg_step_w;
    return vs->erg_offset_w;
}
