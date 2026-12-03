/* trainer.h - FTMS control-point sequencer for a smart trainer.
 *
 * Transport-agnostic: the caller installs a write callback (write-with-response
 * to 0x2AD9) and feeds back control-point indications and status notifications.
 * It owns the protocol rules that make FTMS control reliable:
 *   - Request Control, then Start, before any target.
 *   - One outstanding control-point write at a time; wait for the 0x80 response.
 *   - Coalesce targets: only the latest desired ERG/SIM value is ever sent.
 *   - Rate-limit simulation updates, except "urgent" ones (a gear shift).
 *   - Re-request control after Control Permission Lost, a trainer Reset, or a
 *     "not permitted" response.
 *   - Timeout and retry a write that gets no response.
 *
 * Same pattern as link.h: protocol logic in core, radio calls in fw/.
 * (Logged as Q49 in docs/QUESTIONS.md: brief 4 keeps BLE central logic out of
 * core; this module makes no BLE calls.)
 */
#ifndef CC700_TRAINER_H
#define CC700_TRAINER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cc700/ftms.h"

typedef int (*cc_trainer_write_fn)(void *ctx, const uint8_t *buf, size_t len);

typedef enum {
    CC_TRAINER_OFF = 0,       /* not connected / not set up */
    CC_TRAINER_REQ_CONTROL,   /* Request Control sent or pending */
    CC_TRAINER_STARTING,      /* Start sent */
    CC_TRAINER_READY,         /* in control, targets flow */
} cc_trainer_state_t;

typedef enum {
    CC_TRAINER_MODE_NONE = 0,
    CC_TRAINER_MODE_ERG,
    CC_TRAINER_MODE_SIM,
} cc_trainer_mode_t;

typedef struct {
    uint32_t timeout_ms;          /* no response -> retry. Default 2000 */
    uint8_t  max_retries;         /* then drop to REQ_CONTROL. Default 3 */
    uint32_t sim_min_interval_ms; /* non-urgent SIM writes. Default 500 */
    uint32_t keepalive_ms;        /* resend current target. Default 5000, 0 = off */
    uint32_t backoff_ms;          /* wait before re-requesting control. Default 1000 */
    bool     send_reset;          /* send Reset after first Request Control. Default false */
} cc_trainer_cfg_t;

typedef struct {
    /* config and transport */
    cc_trainer_cfg_t cfg;
    cc_trainer_write_fn write;
    void *ctx;
    /* capability, from 0x2ACC / 0x2AD8 */
    cc_ftms_features_t feat;
    bool has_power_range;
    cc_ftms_range_t power_range;
    /* state */
    cc_trainer_state_t state;
    bool reset_done;
    int  outstanding_op;          /* -1 none */
    uint32_t outstanding_ms;
    uint8_t  retries;
    uint8_t  last_buf[8];
    size_t   last_len;
    uint32_t wait_until_ms;       /* backoff */
    /* targets */
    cc_trainer_mode_t mode;
    int16_t       erg_w;
    cc_ftms_sim_t sim;
    bool dirty, urgent;
    uint32_t last_target_ms;
    /* diagnostics */
    uint32_t writes, responses, timeouts, control_lost, rejected;
    uint8_t  last_result, last_result_op;
} cc_trainer_t;

void cc_trainer_default_cfg(cc_trainer_cfg_t *cfg);
void cc_trainer_init(cc_trainer_t *t, const cc_trainer_cfg_t *cfg,
                     cc_trainer_write_fn write, void *ctx);

/* Call once indications on 0x2AD9 are enabled and 0x2ACC (and 0x2AD8 if present)
 * have been read. power_range may be NULL. */
void cc_trainer_on_ready(cc_trainer_t *t, uint32_t now_ms,
                         const cc_ftms_features_t *feat, const cc_ftms_range_t *power_range);
void cc_trainer_on_disconnected(cc_trainer_t *t);
void cc_trainer_on_cp_indication(cc_trainer_t *t, uint32_t now_ms, const uint8_t *b, size_t n);
void cc_trainer_on_status(cc_trainer_t *t, uint32_t now_ms, const uint8_t *b, size_t n);
void cc_trainer_tick(cc_trainer_t *t, uint32_t now_ms);

/* Targets. Safe to call in any state; applied once READY. */
void cc_trainer_set_erg(cc_trainer_t *t, int16_t watts);
void cc_trainer_set_sim(cc_trainer_t *t, const cc_ftms_sim_t *sim, bool urgent);
void cc_trainer_set_none(cc_trainer_t *t);

bool cc_trainer_supports_erg(const cc_trainer_t *t);
bool cc_trainer_supports_sim(const cc_trainer_t *t);

#endif
