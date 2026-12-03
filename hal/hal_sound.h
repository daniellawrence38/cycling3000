/* hal_sound.h - play a tone sequence. Backends live in fw/ and the simulator:
 *   nrf_beeper  internal buzzer: nRF id 16, payload e2 01 <tone> 00 00 00 00 00, tone < 0x1C
 *               (docs/NRF-PROTOCOL.md). Fixed stock tones, not frequencies: the segment list is
 *               reduced to one tone code per strike. Approved (Q51) and used directly
 *               via hal_nrf_buzzer(); this header is for the other backends.
 *   ledc_piezo  external piezo on a spare GPIO (no spare GPIO identified)
 *   ble_pod     custom BLE bell peripheral (one write)
 *   phone       relay to the Android app, which plays tools/bell/bell.wav
 *   sim         simulator: SDL audio or a log line
 * Non-blocking: queue the sequence and return. A new call replaces any
 * sequence still playing. */
#ifndef HAL_SOUND_H
#define HAL_SOUND_H

#include <stdint.h>
#include "cc700/bell.h"

typedef enum { HAL_SOUND_NONE, HAL_SOUND_NRF, HAL_SOUND_LEDC, HAL_SOUND_BLE_POD, HAL_SOUND_PHONE } hal_sound_backend_t;

int  hal_sound_play(const cc_tone_seg_t *segs, uint8_t n);   /* 0 ok, <0 unavailable */
void hal_sound_stop(void);
hal_sound_backend_t hal_sound_backend(void);

#endif
