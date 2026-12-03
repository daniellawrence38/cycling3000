/* vshift.h - emulated virtual shifting over standard FTMS simulation mode.
 *
 * For trainers with no native virtual shifting (JetBlack Volt V1). The trainer
 * stays in one real gear (r_phys, e.g. 50x17). The head unit holds a virtual
 * gear r_virt and sends the grade that makes the trainer's pedal load equal the
 * load of riding r_virt at the route grade G.
 *
 * With k = trim * r_virt / r_phys, flywheel-equivalent speed v (from Indoor
 * Bike Data), and equal cadence and crank torque in both cases, the trainer
 * force must be F_t = k * F_virtual, where
 *   F_virtual = m_r g (Crr + G) + Cw (k v)^2      (rider in the virtual gear)
 *   F_t       = m_t g (Crr + G') + Cw v^2         (what the trainer applies)
 * so
 *   G' = [ k (m_r g (Crr + G) + Cw k^2 v^2) - Cw v^2 ] / (m_t g) - Crr
 *
 * m_r is rider + bike. m_t is the mass the trainer assumes internally when it
 * turns grade into force (FTMS never sends mass). They differ in general;
 * m_t is measured on the bench (trainer_bench "mass" test). With m_t = m_r
 * this reduces to G' = k(Crr+G) - Crr + Cw v^2 (k^3 - 1)/(m g).
 *
 * `gain` softens steps: k_eff = 1 + gain (k - 1). gain = 1 is exact physics.
 *
 * float32 is allowed here (brief 2: gradient). Nothing here is covered by the
 * test vectors; tests/test_vshift.c cross-checks against tools/trainer_bench/vshift.py.
 */
#ifndef CC700_VSHIFT_H
#define CC700_VSHIFT_H

#include <stdbool.h>
#include <stdint.h>

#include "cc700/ftms.h"

#define CC_VSHIFT_MAX_GEARS 30

typedef struct {
    float   ratios[CC_VSHIFT_MAX_GEARS];
    uint8_t n_gears;
    uint8_t gear;            /* 0-based index into ratios */
    float   r_phys;          /* real chainring/cog on the trainer */
    float   trim;            /* 0.6 .. 1.6, scales every virtual ratio */
    float   gain;            /* 0 .. 1 */
    float   m_rider_kg;      /* rider + bike */
    float   m_trainer_kg;    /* mass the trainer assumes; bench-measured */
    uint8_t crr_x10000;      /* sent to trainer and used in the maths */
    uint8_t cw_x100;
    float   grade_min_pct;   /* trainer limits; saturate outside */
    float   grade_max_pct;
    int16_t erg_offset_w;    /* ERG mode: buttons trim the target instead */
    int16_t erg_step_w;
} cc_vshift_t;

typedef struct {
    float grade_pct;         /* unclamped G' */
    cc_ftms_sim_t sim;       /* clamped, quantised, ready to send */
    bool  sat_high, sat_low;
    float k;                 /* effective ratio after trim and gain */
    float virt_speed_kmh;    /* for display */
} cc_vshift_out_t;

/* 24 ratios 0.75 .. 5.49 (Zwift-style spacing; endpoints published, interior
 * values community-sourced). */
extern const float CC_VSHIFT_TABLE_24[24];

/* Defaults: 24-gear table, r_phys 50/17, 80 kg, Crr 0.0040, Cw 0.51 kg/m,
 * grade -10..+16 %, gain 1, trim 1, gear nearest r_phys (k ~ 1). */
void  cc_vshift_init(cc_vshift_t *vs);
void  cc_vshift_set_phys(cc_vshift_t *vs, uint8_t chainring, uint8_t cog);
bool  cc_vshift_up(cc_vshift_t *vs);     /* harder; false at the top */
bool  cc_vshift_down(cc_vshift_t *vs);   /* easier; false at the bottom */
float cc_vshift_ratio(const cc_vshift_t *vs);

/* Compute the grade to send. route_grade_pct is the course grade (0 indoors on
 * a flat "free ride"); speed_kmh is Indoor Bike Data speed. */
void  cc_vshift_compute(const cc_vshift_t *vs, float route_grade_pct, float speed_kmh,
                        cc_vshift_out_t *out);

/* ERG mode buttons. Return the new offset. */
int16_t cc_vshift_erg_up(cc_vshift_t *vs);
int16_t cc_vshift_erg_down(cc_vshift_t *vs);

#endif
