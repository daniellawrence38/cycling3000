/* boot_logic.h: the boot guard's decisions, with no ESP-IDF dependency (host-tested by
 * core/tests/test_fw_boot_logic.c). boot_guard.c keeps one bg_rec_t in RTC no-init memory and calls
 * these functions; nothing here touches hardware, flash, partitions or storage.
 *
 * THE IDEA. A boot that never reaches "up and running normally for BG_STABLE_MS" is a strike, counted
 * when the next boot starts. The record also says which stage the failed boot was in. After
 * BG_STRIKE_LIMIT consecutive strikes the next boot is a SAFE boot: it skips the optional stage the
 * last failed boot was in (storage, Bluetooth), and it does not add a strike, so it cannot make the
 * count worse. The skip is remembered in the record until a boot has been stable, so a safe boot that
 * itself resets does not forget what it skipped. Stages that cannot be skipped (display, nRF, UI) are
 * logged but still run: without them the unit is not usable at all.
 *
 * FAIL SAFE. A record that fails its check (random RTC contents after a power cycle, a torn write) is
 * discarded and the boot is a normal one with a single strike. Nothing is ever erased or formatted. */
#ifndef FW_BOOT_LOGIC_H
#define FW_BOOT_LOGIC_H
#include <stdint.h>

#define BG_MAGIC 0xB007C0DEu
#define BG_STRIKE_LIMIT 3     /* consecutive failed boots before a safe boot */
#define BG_STABLE_MS 30000u   /* up and running this long: the boot counts as good */

typedef enum {
    BG_STAGE_NONE = 0,   /* before the first mark (also: the record is new) */
    BG_STAGE_ENTRY,      /* app_main reached */
    BG_STAGE_STORAGE,    /* eMMC mount and log file (optional) */
    BG_STAGE_DISPLAY,    /* panel, I2C, LVGL, touch */
    BG_STAGE_NRF,        /* nRF UART task and GNSS UART */
    BG_STAGE_UI,         /* ui_app_init and the first render */
    BG_STAGE_BLE,        /* NimBLE, phone link and sensors (optional) */
    BG_STAGE_RUN,        /* every stage done; the main loop is running */
    BG_STAGE_COUNT
} bg_stage_t;

/* 12 bytes. Lives in RTC no-init memory, so it survives watchdog, panic and software resets and holds
 * garbage after a power cycle; `check` is what tells the two apart. */
typedef struct {
    uint32_t magic;
    uint8_t stage;      /* bg_stage_t: the last stage ENTERED */
    uint8_t strikes;    /* consecutive boots that did not become stable */
    uint8_t skip_mask;  /* 1 << bg_stage_t of the optional stages skipped by safe boots */
    uint8_t reserved;   /* always 0 */
    uint32_t check;
} bg_rec_t;

/* What this boot has been told to do. */
typedef struct {
    int safe;             /* 1: a safe boot (strikes had reached the limit) */
    int rec_fresh;        /* 1: the record was missing or invalid and has been re-created */
    uint8_t last_stage;   /* the stage the previous boot had entered last */
    uint8_t strikes_before;
    uint8_t strikes_now;  /* after this boot's own strike (unchanged in a safe boot) */
    uint8_t skip_mask;    /* stages to skip this boot */
} bg_boot_t;

int bg_stage_optional(bg_stage_t s);   /* 1 for STORAGE and BLE */
const char *bg_stage_name(unsigned s);

uint32_t bg_rec_check(const bg_rec_t *r);   /* check value over every other field */
int bg_rec_valid(const bg_rec_t *r);        /* magic, stage in range, reserved 0, check */
void bg_rec_seal(bg_rec_t *r);              /* recompute r->check */

/* First call of the boot. `trust` is BG_TRUST_NONE when the reset reason says the RTC memory cannot be
 * believed (power-on, brown-out, deep sleep, unknown): the record is then re-created whatever it holds.
 * BG_TRUST_FAULT (panic, watchdog, lockup) keeps the strikes; BG_TRUST_DELIBERATE (software restart, reset
 * pin, USB or JTAG reset, as when the unit is flashed) keeps the record for the log but clears the strikes
 * and skips, since a reset somebody asked for is not a failed boot. Applies
 * the strike rules, sets the stage to ENTRY, seals the record, and fills *out. */
enum { BG_TRUST_NONE = 0, BG_TRUST_FAULT = 1, BG_TRUST_DELIBERATE = 2 };
void bg_begin(bg_rec_t *r, int trust, bg_boot_t *out);

/* Marks the stage being entered. A no-op on an invalid record. */
void bg_enter(bg_rec_t *r, bg_stage_t s);

/* 1 if this boot is to skip stage s (it is optional and in out->skip_mask). */
int bg_skip(const bg_boot_t *b, bg_stage_t s);

/* The unit has been up long enough: clear the strikes and the skips. Returns 1 if anything changed. */
int bg_stable(bg_rec_t *r);

/* 1 once uptime_ms has reached BG_STABLE_MS. */
int bg_uptime_stable(uint32_t uptime_ms);
#endif
