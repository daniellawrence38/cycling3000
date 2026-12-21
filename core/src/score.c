/* score.c: the workout score (QUESTIONS Q58). Integer maths.
 *
 * A step of CC_SHORT_STEP_S or longer is judged second by second on the 3 s power, after its first
 * CC_PILL_SETTLE_S seconds. A shorter step is judged once, on the mean of its 1 s power, because the 3 s
 * average cannot settle in it. Seconds without power are in neither the credit nor the denominator. */
#include "cc700/workout.h"

#include "cc700/provisional.h"
#include "cc700/util.h"

static uint32_t weight(const cc_step_t *s)
{
    return cc_step_target_zone(s, s->secs / 2) >= 3 ? 100u : CC_SCORE_EASY_PCT;
}

/* 1000 inside [lo, hi], falling to 0 CC_SCORE_FALLOFF_PCT of the middle of the range outside it. */
static uint32_t credit(int32_t lo, int32_t hi, int32_t p)
{
    int64_t d = p < lo ? (int64_t)lo - p : p > hi ? (int64_t)p - hi : 0;
    int64_t span = (int64_t)CC_SCORE_FALLOFF_PCT * ((int64_t)lo + hi); /* the fall-off in W, x 200 */
    if (d == 0)
        return 1000;
    if (span <= 0 || d * 200 >= span)
        return 0;
    return 1000u - (uint32_t)cc_div_half_up(d * 200000, span);
}

/* The short step in progress, as if it ended now. */
static void short_part(const cc_wo_engine_t *e, uint64_t *num, uint32_t *den)
{
    const cc_wo_score_t *c = &e->score;
    if (!c->short_n)
        return;
    const cc_step_t *s = &e->wo.steps[c->short_step];
    int32_t lo, hi;
    cc_step_range(s, e->ftp, s->secs / 2, &lo, &hi);
    uint32_t w = weight(s) * c->short_n;
    *num += (uint64_t)w * credit(lo, hi, (int32_t)cc_div_half_up((int64_t)c->short_sum, c->short_n));
    *den += w;
}

void cc_wo_score_feed(cc_wo_engine_t *e, uint32_t timer_s, int p1_valid, int32_t p1, int p3_valid, int32_t p3)
{
    cc_wo_score_t *c = &e->score;
    if (!e->view.loaded || e->view.complete || timer_s <= c->last_t || timer_s > e->wo.total_secs)
        return;
    c->last_t = timer_s;
    /* The second that ends at timer_s is the last one of step i when timer_s == start + secs. */
    int i = e->cur;
    while (i + 1 < e->wo.nsteps && timer_s > e->start[i + 1])
        i++;
    const cc_step_t *s = &e->wo.steps[i];
    uint32_t el = timer_s - e->start[i];
    c->secs++;
    c->secs_power += p1_valid ? 1u : 0u;
    if (s->secs >= CC_SHORT_STEP_S) {
        if (el <= CC_PILL_SETTLE_S)
            return;
        uint32_t w = weight(s);
        c->passed += w;
        if (p1_valid && p3_valid) {
            int32_t lo, hi;
            cc_step_range(s, e->ftp, (int32_t)el, &lo, &hi);
            c->num += (uint64_t)w * credit(lo, hi, p3);
            c->den += w;
        }
        return;
    }
    c->passed += weight(s);
    if (p1_valid) {
        c->short_step = i;
        c->short_sum += (uint64_t)(p1 < 0 ? 0 : p1);
        c->short_n++;
    }
    if (el >= s->secs) {
        short_part(e, &c->num, &c->den);
        c->short_sum = 0;
        c->short_n = 0;
    }
}

int cc_wo_score(const cc_wo_engine_t *e, int final, int32_t *score)
{
    const cc_wo_score_t *c = &e->score;
    if (!e->view.loaded || !c->secs || c->secs_power * 2 < c->secs)
        return 0;
    uint64_t num = c->num;
    uint32_t den = c->den;
    if (final) {
        short_part(e, &num, &den);
        uint32_t total = 0;
        for (int i = 0; i < e->wo.nsteps; i++) {
            const cc_step_t *s = &e->wo.steps[i];
            total += weight(s) * (s->secs >= CC_SHORT_STEP_S ? (uint32_t)(s->secs - CC_PILL_SETTLE_S) : s->secs);
        }
        den += total - c->passed;
    }
    if (!den)
        return 0;
    *score = (int32_t)((num + 5u * (uint64_t)den) / (10u * (uint64_t)den));
    return 1;
}
