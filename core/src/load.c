#include "cc700/load.h"

#include <math.h>
#include <string.h>

void cc_load_reset(cc_load_t *l) { memset(l, 0, sizeof *l); }

void cc_load_add(cc_load_t *l, uint16_t watts)
{
    uint32_t i = l->n % CC_NP_WINDOW_S;
    l->ring_sum += watts;
    l->ring_sum -= l->ring[i]; /* 0 until the ring has filled once */
    l->ring[i] = watts;
    l->sum_j += watts;
    l->n++;
    if (l->n < CC_NP_WINDOW_S)
        return;
    double a = (double)l->ring_sum / CC_NP_WINDOW_S;
    l->sum4 += a * a * a * a;
    l->np = (int32_t)floor(sqrt(sqrt(l->sum4 / (double)(l->n - CC_NP_WINDOW_S + 1))) + 0.5);
}

int cc_load_np(const cc_load_t *l, int32_t *np)
{
    if (l->n < CC_NP_MIN_S)
        return 0;
    *np = l->np;
    return 1;
}

uint32_t cc_load_kj(const cc_load_t *l) { return (uint32_t)((l->sum_j + 500u) / 1000u); }

int32_t cc_tss_x10(int32_t np, uint32_t timer_s, int32_t ftp)
{
    if (ftp <= 0 || np < 0)
        return 0;
    uint64_t den = (uint64_t)ftp * (uint64_t)ftp * 36u;
    return (int32_t)(((uint64_t)timer_s * (uint64_t)np * (uint64_t)np * 10u + den / 2u) / den);
}
