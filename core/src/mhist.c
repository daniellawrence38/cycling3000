/* The last five minutes of a ride metric (mhist.h). */
#include "cc700/mhist.h"

#include <string.h>

#include "cc700/sensors.h"

void cc_mhist_reset(cc_mhist_t *h) { memset(h, 0, sizeof *h); }

void cc_mhist_push(cc_mhist_t *h, int ok, int32_t value)
{
    uint16_t v = CC_MHIST_NONE;
    if (ok && value >= 0)
        v = (uint16_t)(value > (int32_t)CC_MHIST_MAX ? CC_MHIST_MAX : (uint32_t)value);
    h->head = h->n ? (uint16_t)((h->head + 1u) % CC_MHIST_N) : 0u;
    h->v[h->head] = v;
    if (h->n < CC_MHIST_N)
        h->n++;
}

int32_t cc_mhist_at(const cc_mhist_t *h, int age_s)
{
    if (age_s < 0 || age_s >= (int)h->n)
        return -1;
    uint16_t v = h->v[(h->head + CC_MHIST_N - (unsigned)age_s) % CC_MHIST_N];
    return v == CC_MHIST_NONE ? -1 : (int32_t)v;
}

int cc_mhist_stats(const cc_mhist_t *h, cc_mhist_stats_t *st)
{
    memset(st, 0, sizeof *st);
    int64_t sum = 0;
    for (int a = 0; a < (int)h->n; a++) {
        int32_t v = cc_mhist_at(h, a);
        if (v < 0)
            continue;
        if (!st->n_valid || v < st->min) st->min = v;
        if (!st->n_valid || v > st->max) st->max = v;
        sum += v;
        st->n_valid++;
    }
    if (st->n_valid)
        st->avg = (int32_t)cc_bin_mean(sum, st->n_valid);
    return st->n_valid;
}

static int32_t fdiv(int32_t a, int32_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

void cc_mhist_axis(int32_t min, int32_t max, int32_t min_span, int32_t min_step, int32_t *lo, int32_t *hi,
                   int32_t *step)
{
    static const int32_t MANT[4] = {10, 20, 25, 50}; /* tenths: 1, 2, 2.5, 5 */
    if (min < 0) min = 0;
    if (max < min) max = min;
    if (min_span < 1) min_span = 1;
    if (min_step < 1) min_step = 1;
    for (int32_t dec = 1; dec <= 100000000; dec *= 10) {
        for (int i = 0; i < 4; i++) {
            int32_t s = MANT[i] * dec / 10;
            if (s < min_step || (MANT[i] == 25 && dec == 1)) continue; /* 2.5 needs at least 25 */
            int32_t l = fdiv(min, s) * s;
            if (l == min && l > 0) l -= s;            /* readings strictly inside, but never below 0 */
            int32_t h = (fdiv(max, s) + 1) * s;       /* the step above max */
            while (h - l < min_span) h += s;          /* widened upwards */
            if ((h - l) / s + 1 <= 6) {
                *lo = l;
                *hi = h;
                *step = s;
                return;
            }
        }
    }
    *lo = 0;
    *hi = max + 1;
    *step = max + 1;
}
