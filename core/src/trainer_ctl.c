#include "cc700/trainer_ctl.h"

#include <string.h>

#include "cc700/provisional.h"
#include "cc700/util.h"

static int null_write(void *ctx, const uint8_t *buf, size_t len)
{
    (void)ctx; (void)buf; (void)len;
    return -1; /* caught by the sequencer's timeout */
}

void cc_tctl_init(cc_tctl_t *c, cc_trainer_write_fn write, void *ctx)
{
    memset(c, 0, sizeof *c);
    cc_trainer_init(&c->t, NULL, write ? write : null_write, ctx);
    cc_vshift_init(&c->vs);
}

void cc_tctl_bind(cc_tctl_t *c, cc_trainer_write_fn write, void *ctx)
{
    c->t.write = write ? write : null_write;
    c->t.ctx = ctx;
}

void cc_tctl_on_ready(cc_tctl_t *c, uint32_t now_ms, const cc_ftms_features_t *feat,
                      const cc_ftms_range_t *power_range)
{
    cc_ftms_features_t f = {0, 0};
    if (feat) f = *feat;
    /* A trainer whose feature read failed or lists no targets still has a control point (the radio
       side checks): offer both modes and let its responses say which it takes (rule 8). */
    if (f.target == 0) f.target = CC_FTMS_TS_POWER | CC_FTMS_TS_SIM;
    c->linked = 1;
    c->out_ok = 0;
    c->shifted = 1; /* the first target goes as soon as control is granted */
    cc_trainer_set_none(&c->t);
    cc_trainer_on_ready(&c->t, now_ms, &f, power_range);
}

void cc_tctl_on_lost(cc_tctl_t *c)
{
    c->linked = 0;
    c->ibd_have = 0;
    c->out_ok = 0;
    memset(&c->ibd, 0, sizeof c->ibd);
    cc_trainer_on_disconnected(&c->t);
}

int cc_tctl_on_ibd(cc_tctl_t *c, uint32_t now_ms, const uint8_t *b, size_t n)
{
    cc_ftms_ibd_t part;
    if (!cc_ftms_parse_ibd(b, n, &part))
        return 0;
    if (!c->ibd_have || cc_ms_since(now_ms, c->ibd_ms) > CC_TRAINER_STALE_MS)
        memset(&c->ibd, 0, sizeof c->ibd); /* old fields are not carried into a new run of data */
    cc_ftms_ibd_merge(&c->ibd, &part);
    c->ibd_ms = now_ms;
    c->ibd_have = 1;
    return 1;
}

void cc_tctl_on_cp(cc_tctl_t *c, uint32_t now_ms, const uint8_t *b, size_t n)
{
    if (c->linked) cc_trainer_on_cp_indication(&c->t, now_ms, b, n);
}

void cc_tctl_on_status(cc_tctl_t *c, uint32_t now_ms, const uint8_t *b, size_t n)
{
    if (c->linked) cc_trainer_on_status(&c->t, now_ms, b, n);
}

int cc_tctl_fresh(const cc_tctl_t *c, uint32_t now_ms)
{
    return c->linked && c->ibd_have && cc_ms_since(now_ms, c->ibd_ms) <= CC_TRAINER_STALE_MS;
}

cc_trainer_mode_t cc_tctl_mode_for(const cc_tctl_t *c, const cc_tctl_in_t *in)
{
    if (in->recording && in->erg_ok && in->erg_w > 0 && cc_trainer_supports_erg(&c->t))
        return CC_TRAINER_MODE_ERG;
    if (cc_trainer_supports_sim(&c->t))
        return CC_TRAINER_MODE_SIM;
    return CC_TRAINER_MODE_NONE;
}

int cc_tctl_shift(cc_tctl_t *c, int dir, int erg_mode)
{
    if (dir == 0)
        return 0;
    if (erg_mode) {
        int16_t before = c->vs.erg_offset_w;
        int16_t after = dir > 0 ? cc_vshift_erg_up(&c->vs) : cc_vshift_erg_down(&c->vs);
        return after != before;
    }
    int changed = dir > 0 ? cc_vshift_up(&c->vs) : cc_vshift_down(&c->vs);
    if (changed) {
        c->shifted = 1;
        c->shifts++;
    }
    return changed;
}

void cc_tctl_tick(cc_tctl_t *c, uint32_t now_ms, const cc_tctl_in_t *in)
{
    if (!c->linked)
        return;
    switch (cc_tctl_mode_for(c, in)) {
    case CC_TRAINER_MODE_ERG: {
        int32_t w = in->erg_w + c->vs.erg_offset_w;
        if (w < 0) w = 0;
        if (w > 2000) w = 2000;
        c->erg_w = w;
        c->out_ok = 0;
        cc_trainer_set_erg(&c->t, (int16_t)w);
        break;
    }
    case CC_TRAINER_MODE_SIM: {
        float kmh = cc_tctl_fresh(c, now_ms) && c->ibd.has_speed ? (float)c->ibd.speed_x100_kmh / 100.0f : 0.0f;
        cc_vshift_compute(&c->vs, in->grade_ok ? in->grade_pct : 0.0f, kmh, &c->out);
        c->out_ok = 1;
        /* urgent: a shift, or coming from ERG or nothing (a mode change is not a grade drift) */
        cc_trainer_set_sim(&c->t, &c->out.sim, c->shifted != 0 || c->t.mode != CC_TRAINER_MODE_SIM);
        c->shifted = 0;
        break;
    }
    default:
        c->out_ok = 0;
        cc_trainer_set_none(&c->t);
        break;
    }
    cc_trainer_tick(&c->t, now_ms);
}
