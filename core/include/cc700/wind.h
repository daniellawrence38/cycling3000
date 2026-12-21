/* wind.h: the forecast wind the phone sends with WIND_SET (docs/PROTOCOL-EXT.md 1; QUESTIONS Q62). Speeds
 * are 0.1 km/h, directions are where the wind comes from in degrees (north 0, east 90). Kept in RAM. */
#ifndef CC700_WIND_H
#define CC700_WIND_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CC_WIND_MAX 24
#define CC_WIND_SPEED_MAX_X10 3000
#define CC_WIND_STEP_MIN 10
#define CC_WIND_STEP_MAX 180

typedef struct {
    uint16_t from_deg, speed_x10, gust_x10;
} cc_wind_entry_t;

typedef struct {
    uint32_t t0, step_s;
    int n;                       /* 0: no forecast */
    cc_wind_entry_t e[CC_WIND_MAX];
} cc_wind_t;

/* Takes a forecast already validated (link.c); n = 0 clears. */
void cc_wind_set(cc_wind_t *w, uint32_t t0, uint16_t step_min, int n, const cc_wind_entry_t *e);
/* The wind at a Unix time, interpolated as vectors. Returns 0 outside one step before the first entry
 * to one step after the last, or without a forecast. */
int cc_wind_at(const cc_wind_t *w, uint32_t utc, int *from_deg, int32_t *speed_x10, int32_t *gust_x10);
/* The part against a rider on this course: positive is a headwind. */
int32_t cc_wind_head_x10(int32_t speed_x10, int from_deg, float course_deg);

#ifdef __cplusplus
}
#endif
#endif
