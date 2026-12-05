/* mhist.h: the last five minutes of a ride metric at 1 Hz, for the metric graphs (QUESTIONS Q54: Daniel's
 * test ride, 5 December 2026, "tap all the metrics and get a graph the same as the heart rate one").
 *
 * The same ring as hrhist.h, with 16-bit values so power and speed fit. Each entry is a value
 * (0..CC_MHIST_MAX) or "no reading" (CC_MHIST_NONE); unlike heart rate, 0 is a real value here (no
 * pedalling, standing still). The core pushes one entry per second per channel while a ride is
 * recording or paused, the same one-second values the ride pages show, and resets them at START.
 * Heart rate keeps its own ring (hrhist.h). No heap. */
#ifndef CC700_MHIST_H
#define CC700_MHIST_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CC_MHIST_N 300          /* 5 min at 1 Hz */
#define CC_MHIST_NONE 0xFFFFu   /* no reading that second */
#define CC_MHIST_MAX 0xFFFEu    /* readings above are clamped */

/* Channels the core keeps, and the unit of each stored value */
typedef enum {
    CC_MH_POWER = 0,   /* 3 s power, W (as Main's hero field) */
    CC_MH_CADENCE,     /* rpm */
    CC_MH_SPEED,       /* tenths of a km/h (3 s GNSS speed, as Main's SPEED field) */
    CC_MH_COUNT
} cc_mh_chan_t;

typedef struct {
    uint16_t v[CC_MHIST_N];   /* CC_MHIST_NONE or 0..CC_MHIST_MAX */
    uint16_t head;            /* index of the newest entry (valid when n > 0) */
    uint16_t n;               /* entries pushed, saturating at CC_MHIST_N */
} cc_mhist_t;

typedef struct {
    int n_valid;              /* readings in the window; min, max, avg are 0 when this is 0 */
    int32_t min, max, avg;    /* avg: half-up integer mean */
} cc_mhist_stats_t;

void cc_mhist_reset(cc_mhist_t *h);
/* One second. ok 0, or a negative value, records "no reading". */
void cc_mhist_push(cc_mhist_t *h, int ok, int32_t value);
/* The entry age_s seconds old (0 = newest), or -1 for no reading, a second not yet recorded, or age_s
   outside 0..CC_MHIST_N-1. */
int32_t cc_mhist_at(const cc_mhist_t *h, int age_s);
int cc_mhist_stats(const cc_mhist_t *h, cc_mhist_stats_t *st);

/* A graph's y axis for readings min..max (0 <= min <= max): lo and hi on multiples of a "nice" step
   (1, 2, 2.5, 5 times a power of ten, and at least min_step) with the readings strictly inside, lo never
   below 0 (it may equal 0 when min is 0), the span at least min_span (widened upwards), and at most six
   grid lines from lo to hi. */
void cc_mhist_axis(int32_t min, int32_t max, int32_t min_span, int32_t min_step, int32_t *lo, int32_t *hi,
                   int32_t *step);

#ifdef __cplusplus
}
#endif
#endif
