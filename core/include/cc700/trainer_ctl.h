/* trainer_ctl.h - what the CC700 asks of a smart trainer (docs/TRAINER.md; QUESTIONS Q57).
 *
 * Owns the FTMS control sequencer (trainer.h) and the virtual gearbox (vshift.h), keeps the latest
 * Indoor Bike Data, and decides the target on every tick:
 *   - ERG at the workout step's target (the middle of its range) plus the rider's ERG offset, while a
 *     workout is loaded, the ride is recording and the step has a power target;
 *   - otherwise simulation at the course grade (0 indoors) through the virtual gear, so the rider
 *     shifts as on the road. A shift is sent at once (urgent); other grade changes at most every
 *     500 ms (the sequencer's rate limit).
 * A trainer that offers only one of ERG and simulation gets that one when it applies, and nothing
 * otherwise.
 *
 * No radio calls: fw/main/sensors.c moves the bytes (the same split as link.h and trainer.h, Q49).
 */
#ifndef CC700_TRAINER_CTL_H
#define CC700_TRAINER_CTL_H

#include <stdint.h>

#include "cc700/ftms.h"
#include "cc700/trainer.h"
#include "cc700/vshift.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the ride says this tick. */
typedef struct {
    int recording;     /* the ride is RECORDING */
    int erg_ok;        /* a workout step with a power target is running */
    int32_t erg_w;     /* its target, W */
    int grade_ok;      /* a course grade is known */
    float grade_pct;   /* the course grade; 0 is used when grade_ok is 0 */
} cc_tctl_in_t;

typedef struct {
    cc_trainer_t t;
    cc_vshift_t vs;
    int linked;                  /* GATT set up and the sequencer started (cc_tctl_on_ready) */
    cc_ftms_ibd_t ibd;           /* Indoor Bike Data, fields merged across notifications */
    uint32_t ibd_ms;             /* when the last one arrived */
    int ibd_have;
    cc_vshift_out_t out;         /* the last simulation target computed */
    int out_ok;                  /* out is what is being sent (simulation mode) */
    int32_t erg_w;               /* the ERG target being sent, offset included */
    int shifted;                 /* a gear changed since the last simulation target: send it now */
    uint32_t shifts;
} cc_tctl_t;

/* write may be NULL until the radio side binds it (cc_tctl_bind); nothing is written before
 * cc_tctl_on_ready. */
void cc_tctl_init(cc_tctl_t *c, cc_trainer_write_fn write, void *ctx);
void cc_tctl_bind(cc_tctl_t *c, cc_trainer_write_fn write, void *ctx);

/* The trainer's GATT is set up: indications on the control point are enabled and Fitness Machine
 * Feature (and Supported Power Range, if present; else NULL) have been read. */
void cc_tctl_on_ready(cc_tctl_t *c, uint32_t now_ms, const cc_ftms_features_t *feat,
                      const cc_ftms_range_t *power_range);
void cc_tctl_on_lost(cc_tctl_t *c);
/* One Indoor Bike Data notification. Returns 1 if it parsed. */
int cc_tctl_on_ibd(cc_tctl_t *c, uint32_t now_ms, const uint8_t *b, size_t n);
void cc_tctl_on_cp(cc_tctl_t *c, uint32_t now_ms, const uint8_t *b, size_t n);
void cc_tctl_on_status(cc_tctl_t *c, uint32_t now_ms, const uint8_t *b, size_t n);

/* The rider's shift: dir > 0 harder, dir < 0 easier. In ERG it trims the target by the ERG step
 * instead. Returns 1 if anything changed (0 at the end of the gears or of the ERG offset range). */
int cc_tctl_shift(cc_tctl_t *c, int dir, int erg_mode);
void cc_tctl_tick(cc_tctl_t *c, uint32_t now_ms, const cc_tctl_in_t *in);

/* Indoor Bike Data heard within CC_TRAINER_STALE_MS. */
int cc_tctl_fresh(const cc_tctl_t *c, uint32_t now_ms);
/* The mode the next tick will use for these inputs: CC_TRAINER_MODE_ERG, _SIM or _NONE. */
cc_trainer_mode_t cc_tctl_mode_for(const cc_tctl_t *c, const cc_tctl_in_t *in);

#ifdef __cplusplus
}
#endif
#endif
