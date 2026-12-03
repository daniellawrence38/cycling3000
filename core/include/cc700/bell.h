/* bell.h - bell trigger logic and tone pattern.
 *
 * Triggers:
 *   - Power button short press while riding (currently ignored, spec 4). Primary:
 *     works with gloves and in rain. The caller passes the short press here only
 *     in the riding state; hold behaviour is unchanged.
 *   - Double tap on the riding pages. Secondary, can be switched off.
 * Both share a cooldown so a bounce or a third tap cannot machine-gun it.
 *
 * Output: cc_bell_pattern() gives a tone sequence for hal_sound (see
 * hal/hal_sound.h). The backend (internal beeper via the nRF link, an LEDC
 * piezo, a BLE bell pod, or the phone) is chosen in fw/; this module does not
 * care. Integer only, no heap.
 */
#ifndef CC700_BELL_H
#define CC700_BELL_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool     button_enabled;     /* default true */
    bool     touch_enabled;      /* default true */
    uint16_t max_press_ms;       /* a tap is shorter than this. 250 */
    uint16_t dbl_window_ms;      /* first up to second down. 350 */
    uint16_t max_move_px;        /* drift within a tap, and between taps. 30 */
    uint16_t cooldown_ms;        /* after a ring. 1000 */
    uint16_t suppress_ms;        /* after a scroll or swipe. 1000 */
    uint16_t tap_window_ms;      /* cc_bell_on_tap: release to release. 450 */
} cc_bell_cfg_t;

typedef struct {
    cc_bell_cfg_t cfg;
    uint8_t  phase;              /* 0 idle, 1 first down, 2 waiting second, 3 second down */
    uint32_t down_ms, first_up_ms;
    int16_t  down_x, down_y, first_x, first_y;
    bool     moved;
    bool     tap_armed;          /* cc_bell_on_tap: one tap seen */
    uint32_t tap_ms;
    int16_t  tap_x, tap_y;
    uint32_t cooldown_until, suppress_until;
    uint32_t rings;
} cc_bell_t;

typedef struct {
    uint16_t freq_hz;            /* 0 = silence */
    uint16_t dur_ms;
    uint8_t  level_pct;          /* drive level 0..100 (duty or volume) */
} cc_tone_seg_t;

void cc_bell_default_cfg(cc_bell_cfg_t *cfg);
void cc_bell_init(cc_bell_t *b, const cc_bell_cfg_t *cfg);

/* Return true when the bell should ring now. */
bool cc_bell_on_power_short(cc_bell_t *b, uint32_t now_ms);
bool cc_bell_on_touch(cc_bell_t *b, uint32_t now_ms, int16_t x, int16_t y, bool down);

/* For a UI that already turns presses into taps (ui_app's tap_xy): call once per completed tap,
 * at its release. Rings on the second tap within tap_window_ms and max_move_px of the first. */
bool cc_bell_on_tap(cc_bell_t *b, uint32_t now_ms, int16_t x, int16_t y);

/* Tell the detector a gesture other than a tap happened (scroll, swipe). */
void cc_bell_suppress(cc_bell_t *b, uint32_t now_ms);

/* "Ding-ding": two strikes near a 4 kHz piezo resonance, stepped decay,
 * slight pitch drop. Returns the segment count. */
uint8_t cc_bell_pattern(const cc_tone_seg_t **segs);

#endif
