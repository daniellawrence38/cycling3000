/* fuel.h: eat and drink reminders (QUESTIONS Q60). Drink on the ride timer, eat on the work done, both
 * counted from START and not while paused. The core raises the banner when nothing else is showing. */
#ifndef CC700_FUEL_H
#define CC700_FUEL_H

#include <stdint.h>

#include "cc700/settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t drink_s;   /* riding seconds since the last drink reminder was due */
    uint32_t eat_cj;    /* work since the last eat reminder was due, in J x 100 */
    int drink, eat;     /* due and not yet shown */
} cc_fuel_t;

void cc_fuel_reset(cc_fuel_t *f);
/* One recorded second. A second without power counts as CC_FUEL_NOPOWER_PCT of FTP. */
void cc_fuel_second(cc_fuel_t *f, const cc_alertcfg_t *c, int power_ok, int32_t watts, int32_t ftp);
/* The options changed: a changed option counts again from now, so nothing fires at once. */
void cc_fuel_config(cc_fuel_t *f, const cc_alertcfg_t *was, const cc_alertcfg_t *now);

#ifdef __cplusplus
}
#endif
#endif
