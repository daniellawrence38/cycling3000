#include "cc700/trainer.h"

#include <string.h>

static bool reached(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

void cc_trainer_default_cfg(cc_trainer_cfg_t *c)
{
    c->timeout_ms = 2000;
    c->max_retries = 3;
    c->sim_min_interval_ms = 500;
    c->keepalive_ms = 5000;
    c->backoff_ms = 1000;
    c->send_reset = false;
}

void cc_trainer_init(cc_trainer_t *t, const cc_trainer_cfg_t *cfg,
                     cc_trainer_write_fn write, void *ctx)
{
    memset(t, 0, sizeof *t);
    if (cfg) t->cfg = *cfg; else cc_trainer_default_cfg(&t->cfg);
    t->write = write;
    t->ctx = ctx;
    t->outstanding_op = -1;
    t->state = CC_TRAINER_OFF;
}

static void send(cc_trainer_t *t, uint32_t now, const uint8_t *buf, size_t len)
{
    memcpy(t->last_buf, buf, len);
    t->last_len = len;
    t->outstanding_op = buf[0];
    t->outstanding_ms = now;
    t->writes++;
    (void)t->write(t->ctx, buf, len); /* a failed write is caught by the timeout */
}

static void go_req_control(cc_trainer_t *t, uint32_t now, uint32_t delay)
{
    t->state = CC_TRAINER_REQ_CONTROL;
    t->outstanding_op = -1;
    t->retries = 0;
    t->wait_until_ms = now + delay;
}

void cc_trainer_on_ready(cc_trainer_t *t, uint32_t now,
                         const cc_ftms_features_t *feat, const cc_ftms_range_t *pr)
{
    if (feat) t->feat = *feat;
    t->has_power_range = pr != NULL;
    if (pr) t->power_range = *pr;
    t->reset_done = false;
    go_req_control(t, now, 0);
    cc_trainer_tick(t, now);
}

void cc_trainer_on_disconnected(cc_trainer_t *t)
{
    t->state = CC_TRAINER_OFF;
    t->outstanding_op = -1;
    t->retries = 0;
}

static int16_t clamp_power(const cc_trainer_t *t, int16_t w)
{
    if (!t->has_power_range) return w < 0 ? 0 : w;
    if (w < t->power_range.min) return t->power_range.min;
    if (w > t->power_range.max) return t->power_range.max;
    return w;
}

static void maybe_send_target(cc_trainer_t *t, uint32_t now)
{
    if (t->mode == CC_TRAINER_MODE_NONE) return;
    uint32_t since = now - t->last_target_ms;
    bool due = t->dirty && (t->mode == CC_TRAINER_MODE_ERG || t->urgent ||
                            since >= t->cfg.sim_min_interval_ms);
    bool keep = t->cfg.keepalive_ms && since >= t->cfg.keepalive_ms;
    if (!due && !keep) return;
    uint8_t buf[8];
    size_t len = t->mode == CC_TRAINER_MODE_ERG
                     ? cc_ftms_enc_set_power(buf, clamp_power(t, t->erg_w))
                     : cc_ftms_enc_set_sim(buf, &t->sim);
    t->dirty = t->urgent = false;
    t->last_target_ms = now;
    send(t, now, buf, len);
}

void cc_trainer_tick(cc_trainer_t *t, uint32_t now)
{
    if (t->state == CC_TRAINER_OFF) return;
    if (t->outstanding_op >= 0) {
        if (!reached(now, t->outstanding_ms + t->cfg.timeout_ms)) return;
        t->timeouts++;
        if (t->retries < t->cfg.max_retries) {
            t->retries++;
            t->outstanding_ms = now;
            t->writes++;
            (void)t->write(t->ctx, t->last_buf, t->last_len);
        } else {
            go_req_control(t, now, t->cfg.backoff_ms);
        }
        return;
    }
    if (!reached(now, t->wait_until_ms)) return;
    uint8_t buf[8];
    switch (t->state) {
    case CC_TRAINER_REQ_CONTROL: send(t, now, buf, cc_ftms_enc_request_control(buf)); break;
    case CC_TRAINER_STARTING:    send(t, now, buf, cc_ftms_enc_start(buf)); break;
    case CC_TRAINER_READY:       maybe_send_target(t, now); break;
    default: break;
    }
}

static void enter_ready(cc_trainer_t *t)
{
    t->state = CC_TRAINER_READY;
    t->dirty = t->mode != CC_TRAINER_MODE_NONE;
    t->urgent = t->dirty;
}

void cc_trainer_on_cp_indication(cc_trainer_t *t, uint32_t now, const uint8_t *b, size_t n)
{
    cc_ftms_response_t r;
    if (!cc_ftms_parse_response(b, n, &r)) return;
    t->responses++;
    if (t->outstanding_op < 0 || r.request_op != (uint8_t)t->outstanding_op) return; /* stale */
    t->outstanding_op = -1;
    t->retries = 0;
    t->last_result = r.result;
    t->last_result_op = r.request_op;

    if (r.result == CC_FTMS_RES_NOT_PERMITTED) {
        t->control_lost++;
        go_req_control(t, now, t->cfg.backoff_ms);
        return;
    }
    bool ok = r.result == CC_FTMS_RES_SUCCESS;
    switch (r.request_op) {
    case CC_FTMS_OP_REQUEST_CONTROL:
        if (!ok) { go_req_control(t, now, t->cfg.backoff_ms); return; }
        if (t->cfg.send_reset && !t->reset_done) {
            uint8_t buf[2];
            send(t, now, buf, cc_ftms_enc_reset(buf));
            return;
        }
        t->state = CC_TRAINER_STARTING;
        break;
    case CC_FTMS_OP_RESET:
        t->reset_done = true;        /* a reset drops control: ask again */
        go_req_control(t, now, 0);
        break;
    case CC_FTMS_OP_START:
        enter_ready(t);              /* "not supported" Start is fine: carry on */
        break;
    default:                         /* a target */
        if (!ok) t->rejected++;      /* do not resend a rejected value in a loop */
        break;
    }
    cc_trainer_tick(t, now);
}

void cc_trainer_on_status(cc_trainer_t *t, uint32_t now, const uint8_t *b, size_t n)
{
    int op = cc_ftms_parse_status(b, n);
    if (t->state == CC_TRAINER_OFF) return;
    if (op == CC_FTMS_ST_CONTROL_LOST) {
        t->control_lost++;
        go_req_control(t, now, t->cfg.backoff_ms);
    } else if (op == CC_FTMS_ST_RESET) {
        t->reset_done = true;
        go_req_control(t, now, 0);
    }
}

void cc_trainer_set_erg(cc_trainer_t *t, int16_t watts)
{
    if (t->mode == CC_TRAINER_MODE_ERG && t->erg_w == watts) return;
    t->mode = CC_TRAINER_MODE_ERG;
    t->erg_w = watts;
    t->dirty = true;
}

void cc_trainer_set_sim(cc_trainer_t *t, const cc_ftms_sim_t *sim, bool urgent)
{
    bool same = t->mode == CC_TRAINER_MODE_SIM && memcmp(&t->sim, sim, sizeof *sim) == 0;
    t->mode = CC_TRAINER_MODE_SIM;
    t->sim = *sim;
    if (!same) { t->dirty = true; t->urgent = t->urgent || urgent; }
}

void cc_trainer_set_none(cc_trainer_t *t)
{
    t->mode = CC_TRAINER_MODE_NONE;
    t->dirty = t->urgent = false;
}

bool cc_trainer_supports_erg(const cc_trainer_t *t) { return (t->feat.target & CC_FTMS_TS_POWER) != 0; }
bool cc_trainer_supports_sim(const cc_trainer_t *t) { return (t->feat.target & CC_FTMS_TS_SIM) != 0; }
