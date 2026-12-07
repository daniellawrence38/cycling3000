/* boot_guard.c: see boot_guard.h. The decisions are in boot_logic.c (host-tested); this file only
 * owns the RTC record, reads the reset reason and drives the task watchdog.
 *
 * WATCHDOGS. sdkconfig.defaults turns the task watchdog's panic on (it only printed a warning before:
 * a hung task never reset the unit) and sets its first timeout to BOOT_WDT_S, so that the whole of
 * boot is covered from the moment the scheduler starts, idle tasks of both cores included. The core
 * task (which runs the display, storage, UI and the main loop) subscribes itself and feeds it every
 * loop. Once the unit has been up for BG_STABLE_MS the timeout drops to RUN_WDT_S. Other long-lived
 * tasks are deliberately not subscribed: the nRF task blocks inside UART listens and the NimBLE host
 * task is not ours, so feeding for them could not be done safely from here; a hang in either that
 * starves the idle task is still caught through the idle-task subscription.
 * Interrupt-disabled hangs are caught by the interrupt watchdog, which is on by default. */
#include "boot_guard.h"

#include <inttypes.h>
#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_task_wdt.h"

static const char *TAG = "boot";

#define BOOT_WDT_S 30 /* must match CONFIG_ESP_TASK_WDT_TIMEOUT_S in sdkconfig.defaults */
#define RUN_WDT_S 10

/* Survives watchdog, panic and software resets; undefined after a power cycle (the check value and the
   reset reason say which). */
static RTC_NOINIT_ATTR bg_rec_t rec;
static bg_boot_t boot;
static int begun;
static int stable_done;
static int watched;
static uint8_t skip_logged;

static const char *reset_name(esp_reset_reason_t r)
{
    switch (r) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_EXT: return "external pin";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "PANIC";
    case ESP_RST_INT_WDT: return "INTERRUPT WATCHDOG";
    case ESP_RST_TASK_WDT: return "TASK WATCHDOG";
    case ESP_RST_WDT: return "OTHER WATCHDOG";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "BROWN-OUT";
    case ESP_RST_USB: return "USB";
    case ESP_RST_JTAG: return "JTAG";
    case ESP_RST_CPU_LOCKUP: return "CPU LOCKUP";
    default: return "unknown";
    }
}

void fw_boot_begin(void)
{
    esp_reset_reason_t why = esp_reset_reason();
    /* RTC memory is believed only after a reset that keeps it. Power-on, brown-out, deep sleep and
       "unknown" start a fresh record (the cost of a wrong guess is one strike, never a skip). */
    int trust = BG_TRUST_NONE;
    if (why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT ||
        why == ESP_RST_CPU_LOCKUP)
        trust = BG_TRUST_FAULT;
    else if (why == ESP_RST_SW || why == ESP_RST_EXT || why == ESP_RST_USB || why == ESP_RST_JTAG)
        trust = BG_TRUST_DELIBERATE; /* flashing resets over USB: never a strike */
    bg_begin(&rec, trust, &boot);
    begun = 1;
    ESP_LOGW(TAG, "reset reason: %s; previous boot's last stage: %s; strikes %u -> %u%s", reset_name(why),
             bg_stage_name(boot.last_stage), boot.strikes_before, boot.strikes_now,
             boot.rec_fresh ? " (record was new or invalid)" : "");
    if (why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT ||
        why == ESP_RST_CPU_LOCKUP)
        ESP_LOGE(TAG, "the last run ended in a %s reset while in stage \"%s\"", reset_name(why),
                 bg_stage_name(boot.last_stage));
    if (boot.safe) {
        ESP_LOGE(TAG, "SAFE BOOT: %d failed boots in a row; the last one was in stage \"%s\". Skip mask 0x%02x "
                      "(bit n = stage n; 0 means the failed stage cannot be skipped). No strike is added by this "
                      "boot; the strikes clear after %u s of normal running.",
                 BG_STRIKE_LIMIT, bg_stage_name(boot.last_stage), boot.skip_mask, (unsigned)(BG_STABLE_MS / 1000u));
    }
}

void fw_boot_stage(bg_stage_t s)
{
    if (!begun)
        return;
    bg_enter(&rec, s);
    fw_boot_feed(); /* each stage gets the whole boot timeout */
    ESP_LOGI(TAG, "stage: %s", bg_stage_name(s));
}

int fw_boot_skip(bg_stage_t s)
{
    if (!begun || !bg_skip(&boot, s))
        return 0;
    if (!(skip_logged & (1u << s))) {
        skip_logged |= (uint8_t)(1u << s);
        ESP_LOGE(TAG, "SAFE BOOT: skipping stage \"%s\" (it was the stage of the last failed boot)",
                 bg_stage_name(s));
    }
    return 1;
}

int fw_boot_safe(void)
{
    return begun && boot.safe;
}

void fw_boot_watch_this_task(void)
{
    esp_err_t e = esp_task_wdt_add(NULL);
    if (e == ESP_OK)
        watched = 1;
    else
        ESP_LOGE(TAG, "task watchdog: could not subscribe the core task (%s)", esp_err_to_name(e));
}

static void wdt_set_run_timeout(void)
{
    esp_task_wdt_config_t cfg = {
        .timeout_ms = RUN_WDT_S * 1000,
        .idle_core_mask = (1u << 0) | (1u << 1),
        .trigger_panic = true,
    };
    esp_err_t e = esp_task_wdt_reconfigure(&cfg);
    if (e != ESP_OK)
        ESP_LOGE(TAG, "task watchdog: could not set the %d s run timeout (%s); the boot timeout stays",
                 RUN_WDT_S, esp_err_to_name(e));
}

void fw_boot_feed(void)
{
    if (watched)
        esp_task_wdt_reset();
}

void fw_boot_tick(uint32_t now_ms)
{
    fw_boot_feed();
    if (!begun || stable_done || !bg_uptime_stable(now_ms))
        return;
    stable_done = 1;
    if (bg_stable(&rec))
        ESP_LOGW(TAG, "up for %u s: strikes and skipped stages cleared", (unsigned)(BG_STABLE_MS / 1000u));
    wdt_set_run_timeout();
}
