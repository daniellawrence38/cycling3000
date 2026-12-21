#include "cc700/fuel.h"

#include <string.h>

#include "cc700/provisional.h"

void cc_fuel_reset(cc_fuel_t *f) { memset(f, 0, sizeof *f); }

void cc_fuel_second(cc_fuel_t *f, const cc_alertcfg_t *c, int power_ok, int32_t watts, int32_t ftp)
{
    if (c->drink_min) {
        uint32_t every = (uint32_t)c->drink_min * 60u;
        if (++f->drink_s >= every) {
            f->drink_s -= every; /* the next one counts from when this was due */
            f->drink = 1;
        }
    }
    if (c->eat_kj) {
        uint32_t every = (uint32_t)c->eat_kj * 100000u;
        if (power_ok)
            f->eat_cj += (uint32_t)(watts < 0 ? 0 : watts) * 100u;
        else
            f->eat_cj += (uint32_t)ftp * CC_FUEL_NOPOWER_PCT;
        if (f->eat_cj >= every) {
            f->eat_cj -= every;
            f->eat = 1;
        }
    }
}

void cc_fuel_config(cc_fuel_t *f, const cc_alertcfg_t *was, const cc_alertcfg_t *now)
{
    if (was->drink_min != now->drink_min) {
        f->drink_s = 0;
        f->drink = 0;
    }
    if (was->eat_kj != now->eat_kj) {
        f->eat_cj = 0;
        f->eat = 0;
    }
}
