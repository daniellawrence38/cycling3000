#include "cc700/wind.h"

#include <math.h>
#include <string.h>

#define RAD (3.14159265f / 180.0f)

void cc_wind_set(cc_wind_t *w, uint32_t t0, uint16_t step_min, int n, const cc_wind_entry_t *e)
{
    memset(w, 0, sizeof *w);
    if (n <= 0 || n > CC_WIND_MAX)
        return;
    w->t0 = t0;
    w->step_s = (uint32_t)step_min * 60u;
    w->n = n;
    memcpy(w->e, e, (size_t)n * sizeof *e);
}

int cc_wind_at(const cc_wind_t *w, uint32_t utc, int *from_deg, int32_t *speed_x10, int32_t *gust_x10)
{
    if (w->n <= 0 || w->step_s == 0)
        return 0;
    int64_t t = (int64_t)utc - w->t0;
    int64_t last = (int64_t)(w->n - 1) * w->step_s;
    if (t < -(int64_t)w->step_s || t > last + w->step_s)
        return 0;
    if (t < 0) t = 0;
    if (t > last) t = last;
    int i = (int)(t / w->step_s);
    int j = i + 1 < w->n ? i + 1 : i;
    float f = (float)(t - (int64_t)i * w->step_s) / (float)w->step_s;
    const cc_wind_entry_t *a = &w->e[i], *b = &w->e[j];
    float u = (1 - f) * (float)a->speed_x10 * sinf((float)a->from_deg * RAD) + f * (float)b->speed_x10 * sinf((float)b->from_deg * RAD);
    float v = (1 - f) * (float)a->speed_x10 * cosf((float)a->from_deg * RAD) + f * (float)b->speed_x10 * cosf((float)b->from_deg * RAD);
    float speed = hypotf(u, v);
    /* two opposite winds cancel on the way from one to the other: no direction of their own there */
    int deg = speed < 0.5f ? (f < 0.5f ? a->from_deg : b->from_deg) : (int)lroundf(atan2f(u, v) / RAD);
    *from_deg = ((deg % 360) + 360) % 360;
    *speed_x10 = (int32_t)lroundf(speed);
    *gust_x10 = (int32_t)lroundf((1 - f) * (float)a->gust_x10 + f * (float)b->gust_x10);
    return 1;
}

int32_t cc_wind_head_x10(int32_t speed_x10, int from_deg, float course_deg)
{
    return (int32_t)lroundf((float)speed_x10 * cosf(((float)from_deg - course_deg) * RAD));
}
