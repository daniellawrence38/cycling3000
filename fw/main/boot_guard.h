/* boot_guard.h: boot watchdog with a strike count (docs/EXTERNAL-REVIEW.md item 15), the ESP-IDF side of
 * boot_logic.c. A hang during boot or at run time resets the unit through the task watchdog (configured
 * to panic and reboot in sdkconfig.defaults); the record in RTC no-init memory then says which stage
 * the failed boot was in, and after BG_STRIKE_LIMIT failed boots in a row the next boot is a safe boot
 * that skips that stage if it is optional. Nothing here erases, formats or writes any storage, touches
 * otadata or a partition, or switches the OTA slot: the only state is 12 bytes of RTC memory. */
#ifndef FW_BOOT_GUARD_H
#define FW_BOOT_GUARD_H
#include <stdint.h>

#include "boot_logic.h"

/* First thing in app_main: reads the reset reason, applies the strike rules, logs the outcome. */
void fw_boot_begin(void);

/* Marks the stage about to run (and logs it). Cheap; call before each stage. */
void fw_boot_stage(bg_stage_t s);

/* 1 if this boot must skip stage s (a safe boot, s optional and listed). Logs once per stage. */
int fw_boot_skip(bg_stage_t s);

/* 1 in a safe boot. */
int fw_boot_safe(void);

/* Subscribes the calling task to the task watchdog (the UI/core task). */
void fw_boot_watch_this_task(void);

/* Feeds the task watchdog for the calling task if it is subscribed. Call between slow steps of a stage. */
void fw_boot_feed(void);

/* The core task's loop, every iteration: feeds the watchdog, and once the unit has been up for
 * BG_STABLE_MS clears the strikes and the skips and tightens the watchdog from the boot to the run
 * time timeout. now_ms is the monotonic millisecond clock. */
void fw_boot_tick(uint32_t now_ms);

#endif
