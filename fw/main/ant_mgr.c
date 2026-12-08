/* ant_mgr.c: see ant_mgr.h for the rules and where each comes from. */
#include "ant_mgr.h"

#include <string.h>

static int idx_of_devtype(uint8_t t)
{
    return t == FW_ANT_DEV_POWER ? 0 : t == FW_ANT_DEV_HR ? 1 : -1;
}

void ant_mgr_init(ant_mgr_t *m) { memset(m, 0, sizeof *m); }

const char *ant_ch_state_name(ant_ch_state_t s)
{
    switch (s) {
    case ANT_CH_NONE: return "none";
    case ANT_CH_WAIT: return "waiting";
    case ANT_CH_OPENING: return "opening";
    case ANT_CH_LIVE: return "live";
    case ANT_CH_LOST: return "lost";
    case ANT_CH_BACKOFF: return "backoff";
    }
    return "?";
}

static void ch_forget_data(ant_ch_t *c)
{
    c->have_data = 0;
    c->status_match = 0;
    ant_pwr_reset(&c->pwr);
    c->last_event_ms = 0;
    c->last_zero_ms = 0;
}

void ant_mgr_set_enabled(ant_mgr_t *m, int on)
{
    on = on ? 1 : 0;
    if (on == m->enabled)
        return;
    m->enabled = (uint8_t)on;
    m->cal_pending = 0;
    for (int i = 0; i < 2; i++) {
        ant_ch_t *c = &m->ch[i];
        if (on) {
            if (c->have) {
                c->st = ANT_CH_WAIT;
                c->due_ms = 0;
                c->fails = 0;
            }
        } else {
            if (c->owned) {
                c->close_due = 1; /* once, for the channel we opened */
                c->close_id = c->id;
                c->owned = 0;
            }
            c->st = ANT_CH_NONE;
            ch_forget_data(c);
        }
    }
    m->n_scan = 0;
}

int ant_mgr_set_bond(ant_mgr_t *m, int kind, const ant_id_t *id)
{
    if (kind < 1 || kind > 2)
        return -1;
    ant_ch_t *c = &m->ch[kind - 1];
    uint8_t want_type = kind == ANT_KIND_POWER ? FW_ANT_DEV_POWER : FW_ANT_DEV_HR;
    if (id && (id->devtype != want_type || id->num == 0))
        return -1;
    if (id && c->have && c->id.devtype == id->devtype && c->id.num == id->num && c->id.trans == id->trans)
        return 0;
    if (c->owned) { /* the channel we opened for the old sensor: close it */
        c->close_due = 1;
        c->close_id = c->id;
        c->owned = 0;
    }
    ch_forget_data(c);
    if (kind == ANT_KIND_POWER)
        m->cal_pending = 0;
    c->fails = 0;
    c->due_ms = 0;
    c->pages = c->ignored = 0;
    if (id) {
        c->have = 1;
        c->id = *id;
        c->st = m->enabled ? ANT_CH_WAIT : ANT_CH_NONE;
    } else {
        c->have = 0;
        memset(&c->id, 0, sizeof c->id);
        c->st = ANT_CH_NONE;
    }
    return 0;
}

void ant_mgr_scan_want(ant_mgr_t *m, int want)
{
    want = want ? 1 : 0;
    if (want == m->scan_want)
        return;
    m->scan_want = (uint8_t)want;
    if (want)
        m->n_scan = 0;
}

/* ------------------------------------------------------------------ events out */
static void push(ant_mgr_t *m, const ant_event_t *e)
{
    if (m->ev_n == ANT_EV_MAX) { /* the oldest goes */
        m->ev_head = (m->ev_head + 1) % ANT_EV_MAX;
        m->ev_n--;
        m->ev_dropped++;
    }
    m->ev[(m->ev_head + m->ev_n) % ANT_EV_MAX] = *e;
    m->ev_n++;
}

int ant_mgr_pop(ant_mgr_t *m, ant_event_t *out)
{
    if (!m->ev_n)
        return 0;
    *out = m->ev[m->ev_head];
    m->ev_head = (m->ev_head + 1) % ANT_EV_MAX;
    m->ev_n--;
    return 1;
}

/* ------------------------------------------------------------------ frames in */
static int id_matches(const ant_id_t *bond, uint16_t num, uint8_t trans)
{
    if (bond->trans != trans)
        return 0;
    if (num >> 8) /* a status that kept its high byte: compare it all */
        return bond->num == num;
    return (bond->num & 0xFFu) == num; /* the nRF truncated it: the low byte has to do */
}

static uint32_t backoff_ms(unsigned fails)
{
    return fails >= ANT_FAILS_LONG ? ANT_BACKOFF_LONG_MS : ANT_BACKOFF_MS;
}

/* The channel timed out (status 5, or no sign of life for too long): open it again after a back-off. */
static void ch_timed_out(ant_ch_t *c, uint32_t now_ms)
{
    c->owned = 0; /* the nRF's search ended the channel; nothing to close */
    c->fails++;
    c->st = ANT_CH_BACKOFF;
    c->state_ms = now_ms;
    c->due_ms = now_ms + backoff_ms(c->fails);
    ch_forget_data(c);
}

static void scan_note(ant_mgr_t *m, uint32_t now_ms, const fw_ant_scan_t *r)
{
    if (r->flag == 0) {
        if (m->scan_active || m->scan_stopping) {
            m->scan_end_seen = 1;
            m->scan_end_ms = now_ms;
        }
        return;
    }
    if (!m->scan_want || (r->devtype != FW_ANT_DEV_POWER && r->devtype != FW_ANT_DEV_HR) || r->num == 0)
        return;
    int free_slot = -1, oldest = 0;
    for (int i = 0; i < m->n_scan; i++) {
        ant_scan_ent_t *e = &m->scan[i];
        if (e->devtype == r->devtype && e->num == r->num && e->trans == r->trans) {
            e->rssi = r->rssi;
            e->seen_ms = now_ms;
            return;
        }
        if ((int32_t)(e->seen_ms - m->scan[oldest].seen_ms) < 0)
            oldest = i;
    }
    if (m->n_scan < ANT_SCAN_MAX)
        free_slot = m->n_scan++;
    else
        free_slot = oldest;
    m->scan[free_slot] = (ant_scan_ent_t){r->devtype, r->num, r->trans, r->rssi, now_ms};
}

static void on_data(ant_mgr_t *m, uint32_t now_ms, int idx, const uint8_t *p)
{
    ant_ch_t *c = &m->ch[idx];
    if (!c->have)
        return;
    int vouched = c->status_match && now_ms - c->status_match_ms <= ANT_STATUS_TRUST_MS;
    if (!c->owned && !vouched) {
        c->ignored++; /* might be another sensor of this type the nRF kept from before */
        return;
    }
    c->pages++;
    if (!c->have_data)
        c->last_event_ms = now_ms;
    c->have_data = 1;
    c->last_data_ms = now_ms;
    if (c->st != ANT_CH_LIVE) {
        c->st = ANT_CH_LIVE;
        c->state_ms = now_ms;
        c->fails = 0;
    }
    ant_event_t e;
    memset(&e, 0, sizeof e);
    e.at_ms = now_ms;
    if (idx == 1) {
        ant_hr_t h;
        if (ant_hr_decode(p, &h)) {
            e.kind = ANT_EV_HR;
            e.bpm = h.bpm;
            push(m, &e);
        }
        return;
    }
    ant_cal_t cal;
    if (p[0] == ANT_PAGE_CALIBRATION) { /* never power data; an 0xAC or 0xAF is the answer to a zero request */
        if (ant_cal_decode(p, &cal)) {
            e.kind = ANT_EV_CAL;
            e.cal_ok = cal.success;
            e.cal_offset = cal.offset;
            push(m, &e);
        }
        return;
    }
    ant_pwr_sample_t s;
    if (ant_pwr_feed(&c->pwr, now_ms, p, &s)) {
        c->last_event_ms = now_ms;
        e.kind = ANT_EV_POWER;
        e.watts = s.watts;
        e.has_cadence = s.has_cadence;
        e.rpm = s.cadence_rpm;
        push(m, &e);
    } else if ((p[0] == 0x10 || p[0] == 0x12) && now_ms - c->last_event_ms >= ANT_ZERO_POWER_MS &&
               now_ms - c->last_zero_ms >= 1000u) {
        /* The meter repeats its last page while the rider is not pedalling. After 2 s without a new event
           that is zero power and zero cadence (what a BLE meter reports when it coasts). */
        c->last_zero_ms = now_ms;
        e.kind = ANT_EV_POWER;
        e.has_cadence = 1;
        push(m, &e);
    }
}

void ant_mgr_on_frame(ant_mgr_t *m, uint32_t now_ms, const fw_nrf_frame_t *f)
{
    if (!m->enabled || !f)
        return; /* Off: every ANT frame is ignored */
    fw_ant_status_t st;
    fw_ant_scan_t sc;
    const uint8_t *page;
    int t;
    if (fw_nrf_parse_ant_status(f, &st) == 0) {
        int i = idx_of_devtype(st.devtype);
        if (i < 0 || !m->ch[i].have)
            return;
        ant_ch_t *c = &m->ch[i];
        m->frames_rx++;
        c->last_status = st.status;
        if (id_matches(&c->id, st.num, st.trans)) {
            c->status_match = 1;
            c->status_match_ms = now_ms;
        } else {
            c->status_match = 0; /* another sensor holds the channel: its data is not ours */
        }
        if (st.status == FW_ANT_ST_TIMEOUT && c->owned)
            ch_timed_out(c, now_ms);
        /* status 3 and 4 change nothing by themselves: 4 is re-broadcast every 5 s (pitfall 1) and data
           is what proves a channel alive */
        return;
    }
    if (fw_nrf_parse_ant_scan(f, &sc) == 0) {
        m->frames_rx++;
        scan_note(m, now_ms, &sc);
        return;
    }
    t = fw_nrf_parse_ant_data(f, &page);
    if (t >= 0) {
        int i = idx_of_devtype((uint8_t)t);
        if (i >= 0) {
            m->frames_rx++;
            on_data(m, now_ms, i, page);
        }
    }
}

int ant_mgr_calibrate(ant_mgr_t *m, uint32_t now_ms)
{
    const ant_ch_t *c = &m->ch[0];
    if (!m->enabled || !c->have || c->st != ANT_CH_LIVE || m->scan_want || m->scan_active || m->scan_stopping)
        return -1;
    if (!m->cal_pending) {
        m->cal_pending = 1;
        m->cal_req_ms = now_ms;
    }
    return 0;
}

/* ------------------------------------------------------------------ time and frames out */
static void timers(ant_mgr_t *m, uint32_t now_ms)
{
    for (int i = 0; i < 2; i++) {
        ant_ch_t *c = &m->ch[i];
        if (!c->have || !m->enabled)
            continue;
        if (c->st == ANT_CH_LIVE && now_ms - c->last_data_ms >= ANT_LOST_MS) {
            c->st = ANT_CH_LOST;
            c->state_ms = now_ms;
        }
        if (c->st == ANT_CH_LOST && c->owned && now_ms - c->last_data_ms >= ANT_DEAD_MS)
            ch_timed_out(c, now_ms);
        else if (c->st == ANT_CH_OPENING && now_ms - c->open_ms >= ANT_OPEN_WAIT_MS)
            ch_timed_out(c, now_ms);
    }
}

static int do_send(ant_mgr_t *m, uint32_t now_ms, ant_send_fn send, void *ctx, const ant_tx_t *tx)
{
    m->last_tx_ms = now_ms;
    m->tx_any = 1;
    if (!send || send(ctx, tx) != 0)
        return 0; /* nothing committed; the caller tries again after the gap */
    m->frames_sent++;
    return 1;
}

int ant_mgr_step(ant_mgr_t *m, uint32_t now_ms, int link_running, uint32_t ref_ms, ant_send_fn send, void *ctx)
{
    timers(m, now_ms);
    if (!link_running || now_ms - ref_ms < ANT_LINK_SETTLE_MS)
        return 0;
    if (m->tx_any && now_ms - m->last_tx_ms < ANT_TX_GAP_MS)
        return 0;

    /* 1. closes that are owed: a forgotten or replaced sensor, or the setting went Off */
    for (int i = 0; i < 2; i++) {
        ant_ch_t *c = &m->ch[i];
        if (!c->close_due)
            continue;
        ant_tx_t tx = {.what = ANT_TX_CLOSE, .id = c->close_id};
        int ok = do_send(m, now_ms, send, ctx, &tx);
        if (ok) {
            c->close_due = 0;
            m->last_close_ms = now_ms;
        }
        return ok;
    }

    /* 1b. the manual zero request: one frame per request, only while the power channel is receiving */
    if (m->cal_pending) {
        const ant_ch_t *pc = &m->ch[0];
        if (!m->enabled || !pc->have || pc->st != ANT_CH_LIVE || m->scan_want || m->scan_active || m->scan_stopping ||
            now_ms - m->cal_req_ms >= ANT_CAL_PENDING_MS) {
            m->cal_pending = 0;
        } else {
            ant_tx_t tx = {.what = ANT_TX_CALIBRATE, .id = {FW_ANT_DEV_POWER, pc->id.num, pc->id.trans}};
            int ok = do_send(m, now_ms, send, ctx, &tx);
            if (ok)
                m->cal_pending = 0;
            return ok;
        }
    }

    /* 2. the scan */
    int want = m->enabled && m->scan_want;
    if (m->scan_active && !want) {
        ant_tx_t tx = {.what = ANT_TX_SCAN_STOP, .seconds = 0};
        int ok = do_send(m, now_ms, send, ctx, &tx);
        if (ok) {
            m->scan_active = 0;
            m->scan_stopping = 1;
            m->scan_end_seen = 0;
            m->scan_stop_ms = now_ms;
        }
        return ok;
    }
    if (m->scan_stopping && (m->scan_end_seen || now_ms - m->scan_stop_ms >= ANT_SCAN_STOP_WAIT_MS))
        m->scan_stopping = 0;
    if (want) {
        if (m->scan_active && ((m->scan_end_seen && now_ms - m->scan_end_ms >= ANT_SCAN_RESTART_MS) ||
                               now_ms - m->scan_sent_ms >= (ANT_SCAN_SECONDS + 2u) * 1000u))
            m->scan_active = 0; /* it ended by itself and Add sensor is still open */
        if (!m->scan_active && !m->scan_stopping) {
            for (int i = 0; i < 2; i++) { /* the vendor's order: close, scan, stop, open */
                ant_ch_t *c = &m->ch[i];
                if (!c->owned)
                    continue;
                ant_tx_t tx = {.what = ANT_TX_CLOSE, .id = c->id};
                int ok = do_send(m, now_ms, send, ctx, &tx);
                if (ok) {
                    c->owned = 0;
                    c->st = ANT_CH_WAIT;
                    ch_forget_data(c);
                    m->last_close_ms = now_ms;
                }
                return ok;
            }
            if (now_ms - m->last_close_ms >= ANT_SCAN_SETTLE_MS) {
                ant_tx_t tx = {.what = ANT_TX_SCAN, .seconds = ANT_SCAN_SECONDS};
                int ok = do_send(m, now_ms, send, ctx, &tx);
                if (ok) {
                    m->scan_active = 1;
                    m->scan_end_seen = 0;
                    m->scan_sent_ms = now_ms;
                }
                return ok;
            }
        }
        return 0; /* no opens while Add sensor is open */
    }
    if (m->scan_stopping || m->scan_active)
        return 0; /* no opens until the stopped scan has reported its end (or 2 s) */

    /* 3. opens, one sensor per call */
    if (!m->enabled)
        return 0;
    for (int i = 0; i < 2; i++) {
        ant_ch_t *c = &m->ch[i];
        if (!c->have || c->owned || c->close_due || (int32_t)(now_ms - c->due_ms) < 0)
            continue;
        ant_tx_t tx = {.what = ANT_TX_OPEN, .id = c->id};
        int ok = do_send(m, now_ms, send, ctx, &tx);
        if (ok) {
            c->owned = 1;
            c->open_ms = now_ms;
            if (!(c->st == ANT_CH_LIVE && c->have_data)) { /* data already flowing from a matching status stays live */
                c->st = ANT_CH_OPENING;
                c->state_ms = now_ms;
            }
        }
        return ok;
    }
    return 0;
}

/* ------------------------------------------------------------------ views */
ant_st_t ant_mgr_state(const ant_mgr_t *m, int kind, uint32_t now_ms)
{
    if (kind < 1 || kind > 2 || !m->enabled)
        return ANT_ST_OFF;
    const ant_ch_t *c = &m->ch[kind - 1];
    if (!c->have)
        return ANT_ST_OFF;
    if (c->st == ANT_CH_LIVE)
        return now_ms - c->last_data_ms >= ANT_LOST_MS ? ANT_ST_LOST : ANT_ST_OK;
    if (c->st == ANT_CH_LOST)
        return ANT_ST_LOST;
    return ANT_ST_SEARCHING;
}

int ant_mgr_scan_list(ant_mgr_t *m, uint32_t now_ms, ant_scan_ent_t *out, int max)
{
    int w = 0;
    for (int i = 0; i < m->n_scan; i++)
        if (now_ms - m->scan[i].seen_ms < ANT_SCAN_ENTRY_AGE_MS)
            m->scan[w++] = m->scan[i];
    m->n_scan = w;
    int n = w < max ? w : max;
    for (int i = 0; i < n; i++)
        out[i] = m->scan[i];
    return n;
}
