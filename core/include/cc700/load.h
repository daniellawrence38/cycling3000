/* load.h: ride load from the recorded 1 s power (QUESTIONS Q58): normalised power, work and TSS.
 *
 * Normalised power is the fourth root of the mean fourth power of the 30 s rolling average. It is fed one
 * value for each second that has power; seconds without power are skipped. */
#ifndef CC700_LOAD_H
#define CC700_LOAD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CC_NP_WINDOW_S 30
#define CC_NP_MIN_S    30 /* seconds of power before there is a normalised power */

typedef struct {
    uint16_t ring[CC_NP_WINDOW_S];
    uint32_t ring_sum;
    uint32_t n;      /* seconds fed */
    uint64_t sum_j;  /* power sum, J */
    double sum4;     /* of the rolling average. A double: (2500 W)^4 over 24 h is 3.4e18 */
    int32_t np;      /* kept up to date by cc_load_add, so reading it costs no floating point */
} cc_load_t;

void cc_load_reset(cc_load_t *l);
void cc_load_add(cc_load_t *l, uint16_t watts); /* one second of power */
int cc_load_np(const cc_load_t *l, int32_t *np); /* 0 before CC_NP_MIN_S seconds */
uint32_t cc_load_kj(const cc_load_t *l);         /* half up */

/* Training stress score x 10, half up: timer_s x (np / ftp)^2 / 36 x 10. 0 if ftp is 0. */
int32_t cc_tss_x10(int32_t np, uint32_t timer_s, int32_t ftp);

#ifdef __cplusplus
}
#endif
#endif
