#include "cc700/bell.h"

#include <stdlib.h>
#include <string.h>

static bool reached(uint32_t now, uint32_t t) { return (int32_t)(now - t) >= 0; }

void cc_bell_default_cfg(cc_bell_cfg_t *c)
{
    c->button_enabled = true;
    c->touch_enabled = true;
    c->max_press_ms = 250;
    c->dbl_window_ms = 350;
    c->max_move_px = 30;
    c->cooldown_ms = 1000;
    c->suppress_ms = 1000;
    c->tap_window_ms = 450;
}

void cc_bell_init(cc_bell_t *b, const cc_bell_cfg_t *cfg)
{
    memset(b, 0, sizeof *b);
    if (cfg) b->cfg = *cfg; else cc_bell_default_cfg(&b->cfg);
}

static bool ring(cc_bell_t *b, uint32_t now)
{
    if (!reached(now, b->cooldown_until)) return false;
    b->cooldown_until = now + b->cfg.cooldown_ms;
    b->rings++;
    return true;
}

bool cc_bell_on_power_short(cc_bell_t *b, uint32_t now)
{
    return b->cfg.button_enabled && ring(b, now);
}

void cc_bell_suppress(cc_bell_t *b, uint32_t now)
{
    b->suppress_until = now + b->cfg.suppress_ms;
    b->phase = 0;
    b->tap_armed = false;
}

static bool near(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t r)
{
    return abs(x1 - x0) <= r && abs(y1 - y0) <= r;
}

bool cc_bell_on_touch(cc_bell_t *b, uint32_t now, int16_t x, int16_t y, bool down)
{
    if (!b->cfg.touch_enabled) return false;
    if (!reached(now, b->suppress_until)) { b->phase = 0; return false; }

    /* A stale second tap window expires. */
    if (b->phase == 2 && (now - b->first_up_ms) > b->cfg.dbl_window_ms) b->phase = 0;

    if (down) {
        if (b->phase == 0 || b->phase == 2) {
            if (b->phase == 2 && !near(b->first_x, b->first_y, x, y, b->cfg.max_move_px))
                b->phase = 0;                       /* too far from the first tap: restart */
            b->phase = b->phase == 2 ? 3 : 1;
            b->down_ms = now;
            b->down_x = x; b->down_y = y;
            b->moved = false;
        } else if (!near(b->down_x, b->down_y, x, y, b->cfg.max_move_px)) {
            b->moved = true;                        /* pressed and dragging */
        }
        return false;
    }

    /* release */
    if (b->phase != 1 && b->phase != 3) return false;
    bool tap = !b->moved && near(b->down_x, b->down_y, x, y, b->cfg.max_move_px) &&
               (now - b->down_ms) < b->cfg.max_press_ms;
    if (!tap) { b->phase = 0; return false; }
    if (b->phase == 1) {
        b->phase = 2;
        b->first_up_ms = now;
        b->first_x = b->down_x; b->first_y = b->down_y;
        return false;
    }
    b->phase = 0;
    return ring(b, now);
}

bool cc_bell_on_tap(cc_bell_t *b, uint32_t now, int16_t x, int16_t y)
{
    if (!b->cfg.touch_enabled) return false;
    if (!reached(now, b->suppress_until)) { b->tap_armed = false; return false; }
    if (b->tap_armed && (now - b->tap_ms) <= b->cfg.tap_window_ms &&
        near(b->tap_x, b->tap_y, x, y, b->cfg.max_move_px)) {
        b->tap_armed = false;
        return ring(b, now);
    }
    b->tap_armed = true;
    b->tap_ms = now;
    b->tap_x = x; b->tap_y = y;
    return false;
}

static const cc_tone_seg_t PATTERN[] = {
    /* strike 1 */
    {4000, 40, 100}, {3990, 50, 70}, {3980, 60, 45}, {3970, 70, 25}, {3960, 60, 12},
    {0, 60, 0},
    /* strike 2 */
    {4000, 40, 100}, {3990, 50, 70}, {3980, 70, 45}, {3970, 90, 25}, {3960, 110, 12},
    {3950, 120, 5},
};

uint8_t cc_bell_pattern(const cc_tone_seg_t **segs)
{
    *segs = PATTERN;
    return (uint8_t)(sizeof PATTERN / sizeof PATTERN[0]);
}
