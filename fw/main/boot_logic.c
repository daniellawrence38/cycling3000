/* boot_logic.c: see boot_logic.h. No ESP-IDF dependency. */
#include "boot_logic.h"

#include <string.h>

int bg_stage_optional(bg_stage_t s)
{
    return s == BG_STAGE_STORAGE || s == BG_STAGE_BLE;
}

const char *bg_stage_name(unsigned s)
{
    static const char *const names[BG_STAGE_COUNT] = {"none", "entry", "storage", "display",
                                                      "nrf",  "ui",    "ble",     "run"};
    return s < BG_STAGE_COUNT ? names[s] : "invalid";
}

uint32_t bg_rec_check(const bg_rec_t *r)
{
    /* FNV-1a over the fields, mixed with a constant so that an all-zero record does not check. */
    uint32_t h = 2166136261u;
    uint8_t b[8];
    b[0] = (uint8_t)r->magic;
    b[1] = (uint8_t)(r->magic >> 8);
    b[2] = (uint8_t)(r->magic >> 16);
    b[3] = (uint8_t)(r->magic >> 24);
    b[4] = r->stage;
    b[5] = r->strikes;
    b[6] = r->skip_mask;
    b[7] = r->reserved;
    for (unsigned i = 0; i < sizeof b; i++) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h ^ 0xA5C3E1B7u;
}

void bg_rec_seal(bg_rec_t *r)
{
    r->check = bg_rec_check(r);
}

int bg_rec_valid(const bg_rec_t *r)
{
    return r->magic == BG_MAGIC && r->stage < BG_STAGE_COUNT && r->reserved == 0 &&
           (r->skip_mask & ~((1u << BG_STAGE_STORAGE) | (1u << BG_STAGE_BLE))) == 0 &&
           r->check == bg_rec_check(r);
}

void bg_begin(bg_rec_t *r, int trust, bg_boot_t *out)
{
    memset(out, 0, sizeof *out);
    if (!trust || !bg_rec_valid(r)) {
        memset(r, 0, sizeof *r);
        r->magic = BG_MAGIC;
        out->rec_fresh = 1;
    }
    out->last_stage = r->stage;
    out->strikes_before = r->strikes;
    if (trust == BG_TRUST_DELIBERATE) {
        r->strikes = 0;
        r->skip_mask = 0;
    }

    if (r->strikes >= BG_STRIKE_LIMIT) {
        /* Safe boot. The stage the last boot died in is skipped if it may be, and stays skipped until a
           boot has been stable. No strike is added: this boot is not an attempt at the failed thing. */
        out->safe = 1;
        if (bg_stage_optional((bg_stage_t)r->stage))
            r->skip_mask |= (uint8_t)(1u << r->stage);
    } else {
        r->strikes++;
    }
    out->strikes_now = r->strikes;
    out->skip_mask = r->skip_mask;
    r->stage = BG_STAGE_ENTRY;
    bg_rec_seal(r);
}

void bg_enter(bg_rec_t *r, bg_stage_t s)
{
    if (!bg_rec_valid(r) || (unsigned)s >= BG_STAGE_COUNT)
        return;
    r->stage = (uint8_t)s;
    bg_rec_seal(r);
}

int bg_skip(const bg_boot_t *b, bg_stage_t s)
{
    return bg_stage_optional(s) && (b->skip_mask & (1u << s)) != 0;
}

int bg_stable(bg_rec_t *r)
{
    if (!bg_rec_valid(r))
        return 0;
    int changed = r->strikes != 0 || r->skip_mask != 0;
    r->strikes = 0;
    r->skip_mask = 0;
    bg_rec_seal(r);
    return changed;
}

int bg_uptime_stable(uint32_t uptime_ms)
{
    return uptime_ms >= BG_STABLE_MS;
}
