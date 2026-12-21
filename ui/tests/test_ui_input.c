/* Input regressions of the screen manager (ui_app.c) on the real core: buttons go in through
 * cc_on_button, touch through ui_app_touch, and clicks as LVGL events on the object under the point.
 * Usage: test_ui_input DIR (DIR is wiped and used as the unit's storage). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cc700/store.h"
#include "dirfs.h"
#include "ui.h"

static uint32_t now = 1000;
static uint8_t fb[240 * 320 * 2];
static hal_fs_t *fs;
static int fails;

static void expect(int cond, const char *what)
{
    printf("%s: %s\n", cond ? "ok" : "FAILED", what);
    if (!cond) fails++;
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *p)
{
    (void)a;
    (void)p;
    lv_display_flush_ready(d);
}
static uint32_t tick(void) { return now; }

/* ------------------------------------------------------------------ hooks: what was forgotten */
static int bond_erased, sensor_forgotten;
static void erase_bond(void) { bond_erased++; }
static void sensor_forget(int kind) { (void)kind; sensor_forgotten++; }
static int sensor_saved(int kind, char *name, int name_cap, char *id4, int id4_cap, int *bars)
{
    if (name) snprintf(name, (size_t)name_cap, "PM500");
    if (id4) snprintf(id4, (size_t)id4_cap, "7C2E");
    if (bars) *bars = 3;
    return kind == 1;
}
static const ui_app_hooks_t hooks = {.erase_bond = erase_bond, .sensor_forget = sensor_forget, .sensor_saved = sensor_saved};

/* ------------------------------------------------------------------ driving */
static void render(void)
{
    ui_app_render();
    lv_refr_now(NULL);
}
static void step(void)
{
    now += 100;
    cc_tick(now);
    ui_app_step(now);
    render();
}
static void run_ms(uint32_t ms)
{
    for (uint32_t t = 0; t < ms; t += 100) step();
}
static void press(cc_btn_t b, uint32_t ms)
{
    cc_on_button(now, b, 1);
    run_ms(ms);
    cc_on_button(now, b, 0);
    step();
}
/* A tap that reaches the screen by position (LVGL lost the pressed object) */
static void tap(int x, int y)
{
    ui_app_touch(1, (int16_t)x, (int16_t)y);
    ui_app_touch(0, (int16_t)x, (int16_t)y);
    ui_app_post_touch();
    step();
}
static void send_click(int x, int y)
{
    lv_point_t p = {x, y};
    lv_obj_t *o = lv_indev_search_obj(lv_screen_active(), &p);
    if (o) lv_obj_send_event(o, LV_EVENT_CLICKED, NULL);
}
/* A tap delivered as LVGL's click on the object under the point */
static void click(int x, int y)
{
    ui_app_touch(1, (int16_t)x, (int16_t)y);
    ui_app_touch(0, (int16_t)x, (int16_t)y);
    send_click(x, y);
    ui_app_post_touch();
    step();
}

/* A fresh unit on Ready, with the phone connected */
static void boot(const char *root)
{
    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s' && mkdir -p '%s'", root, root);
    if (system(cmd) != 0) exit(2);
    fs = dirfs_new(root);
    cc_init(fs, now);
    ui_app_init(fs, now, &hooks);
    cc_on_phone(1);
    bond_erased = sensor_forgotten = 0;
    step();
}

/* ------------------------------------------------------------------ KEEP is always safe */
/* Ride for 3 s, pause, and open Discard ride?; with_focus moves the focus to DISCARD RIDE */
static void to_discard(const char *root, int with_focus)
{
    boot(root);
    press(CC_BTN_R, 100);
    run_ms(3000);
    press(CC_BTN_R, 1200);
    press(CC_BTN_L, 100);
    press(CC_BTN_PWR, 100);
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    if (with_focus) press(CC_BTN_PWR, 100);
    expect(cc_view()->state == CC_RS_CONFIRM_DISCARD && cc_view()->focus == (with_focus ? CC_CF_DISCARD : CC_CF_KEEP),
           "on Discard ride?");
}
static int kept(void) { return cc_view()->state == CC_RS_PAUSE_MENU; }

static void test_keep_discard(const char *root)
{
    to_discard(root, 1);
    tap(200, 304);
    expect(kept(), "discard: footer KEEP by position keeps the ride");
    to_discard(root, 1);
    click(200, 304);
    expect(kept(), "discard: footer KEEP by click keeps the ride");
    to_discard(root, 0);
    click(120, 254);
    expect(kept(), "discard: the KEEP RIDE button by click keeps the ride");
    to_discard(root, 0);
    click(120, 194);
    expect(cc_view()->state == CC_RS_READY, "discard: the DISCARD RIDE button by click discards");
    to_discard(root, 1);
    press(CC_BTN_R, 100);
    expect(cc_view()->state == CC_RS_READY, "discard: the right button still activates the focused button");
}

/* Menu, Sensors, power meter, kebab; or Menu, Phone, kebab. Focus then moved to the destructive button. */
static void to_forget(const char *root, int phone)
{
    boot(root);
    press(CC_BTN_L, 100);
    for (int i = 0; i < (phone ? 5 : 2); i++) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    if (!phone) press(CC_BTN_R, 100);
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    press(CC_BTN_PWR, 100);
    expect(ui_app_top() == SCR_CONFIRM && ui_app_model()->focus == 1, phone ? "on Forget phone?" : "on Forget sensor?");
}

static void test_keep_forget(const char *root)
{
    for (int phone = 0; phone < 2; phone++) {
        for (int by_click = 0; by_click < 2; by_click++) {
            to_forget(root, phone);
            if (by_click) click(200, 304);
            else tap(200, 304);
            expect(ui_app_top() != SCR_CONFIRM && !bond_erased && !sensor_forgotten, "forget: footer KEEP forgets nothing");
        }
        to_forget(root, phone);
        press(CC_BTN_R, 100);
        expect(phone ? bond_erased == 1 : sensor_forgotten == 1, "forget: the right button still activates the focused button");
    }
}

/* ------------------------------------------------------------------ holding a stepper repeats */
#define STEP_X(i) (8 + (i) * 58 + 25) /* steppers -5, -1, +1, +5 */
#define STEP_Y 200

/* Menu, Profile, then FTP or Max heart rate; the focus starts on -5 */
static void to_editor(const char *root, int max_hr)
{
    boot(root);
    press(CC_BTN_L, 100);
    for (int i = 0; i < 3; i++) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    if (max_hr) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    expect(ui_app_top() == (max_hr ? SCR_MAX_HR : SCR_PROFILE), "on the stepper screen");
}
static void focus_on(int i)
{
    for (int k = 0; k < i; k++) press(CC_BTN_PWR, 100);
}
/* A finger held still for ms, then lifted, with LVGL's click if by_click */
static void hold(int x, int y, uint32_t ms, int by_click)
{
    for (uint32_t t = 0; t < ms; t += 100) {
        ui_app_touch(1, (int16_t)x, (int16_t)y);
        step();
    }
    ui_app_touch(0, (int16_t)x, (int16_t)y);
    if (by_click) send_click(x, y);
    ui_app_post_touch();
    step();
}
static int ftp_edit(void) { return ui_app_model()->ftp_edit; }
static int hr_edit(void) { return ui_app_model()->maxhr_edit; }

static void test_hold_button(const char *root)
{
    to_editor(root, 0);
    focus_on(3);
    int f0 = ftp_edit();
    press(CC_BTN_R, 400);
    expect(ftp_edit() == f0 + 5, "button: a press under 0.5 s is one step");
    press(CC_BTN_R, 900);
    expect(ftp_edit() == f0 + 5 + 3 * 5, "button: held 0.9 s steps at 0.5, 0.7 and 0.9 s, none on release");
    f0 = ftp_edit();
    press(CC_BTN_R, 2500);
    expect(ftp_edit() == f0 + 11 * 5, "button: held 2.5 s repeats at 5 per second past the core's 1 s hold");
    f0 = ftp_edit();
    press(CC_BTN_R, 100);
    expect(ftp_edit() == f0 + 5, "button: the next short press is one step again");
    press(CC_BTN_R, 30000);
    expect(ftp_edit() == CC_FTP_MAX_W, "button: FTP stops at the top of the range");

    to_editor(root, 1);
    press(CC_BTN_R, 100); /* off -> 175 */
    focus_on(1);
    press(CC_BTN_R, 30000);
    expect(hr_edit() == CC_MAXHR_OFF, "button: holding -1 stops at off, no wrap round to 179");
    focus_on(2);
    press(CC_BTN_R, 30000);
    expect(hr_edit() == CC_MAXHR_MAX_BPM, "button: max heart rate stops at the top of the range");

    to_editor(root, 0);
    focus_on(4); /* SAVE */
    press(CC_BTN_R, 1500);
    expect(ui_app_top() == SCR_PROFILE, "button: a hold on SAVE does nothing");
}

static void test_hold_touch(const char *root)
{
    for (int by_click = 0; by_click < 2; by_click++) {
        to_editor(root, 0);
        int f0 = ftp_edit();
        hold(STEP_X(3), STEP_Y, 300, by_click);
        expect(ftp_edit() == f0 + 5, "touch: a short tap is one step");
        hold(STEP_X(2), STEP_Y, 1000, by_click);
        /* steps at 0.5, 0.7 and 0.9 s of the hold */
        expect(ftp_edit() == f0 + 5 + 3, "touch: held 1 s repeats, and the release adds no step");
        hold(STEP_X(3), STEP_Y, 30000, by_click);
        expect(ftp_edit() == CC_FTP_MAX_W, "touch: FTP stops at the top of the range");
    }
    to_editor(root, 1);
    hold(STEP_X(3), STEP_Y, 300, 0); /* off -> 185 */
    hold(STEP_X(0), STEP_Y, 30000, 0);
    expect(hr_edit() == CC_MAXHR_OFF, "touch: holding -5 stops at off");

    to_editor(root, 0);
    int f0 = ftp_edit();
    ui_app_touch(1, STEP_X(3), STEP_Y);
    step();
    ui_app_touch(1, STEP_X(3), STEP_Y - 60);
    run_ms(2000);
    ui_app_touch(0, STEP_X(3), STEP_Y - 60);
    ui_app_post_touch();
    step();
    expect(ftp_edit() == f0, "touch: a drag neither steps nor repeats");

    to_editor(root, 0);
    hold(120, 120, 2000, 0);
    expect(ui_app_top() == SCR_PROFILE && ftp_edit() == f0, "touch: a hold off the steppers does nothing");
}

/* ------------------------------------------------------------------ Phone: rides waiting */
/* The label on the active screen whose text is s */
static int shows(lv_obj_t *o, const char *s)
{
    if (lv_obj_check_type(o, &lv_label_class) && !strcmp(lv_label_get_text(o), s)) return 1;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++)
        if (shows(lv_obj_get_child(o, (int32_t)i), s)) return 1;
    return 0;
}

static void save_ride(void)
{
    press(CC_BTN_R, 100);
    run_ms(3000);
    press(CC_BTN_R, 1200);
    press(CC_BTN_L, 100);
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100); /* Finish and save */
    press(CC_BTN_R, 100); /* DONE */
    run_ms(2000);
}

static void test_phone_waiting(const char *root)
{
    boot(root);
    ui_model_t *m = ui_app_model();
    save_ride();
    save_ride();
    press(CC_BTN_L, 100);
    for (int i = 0; i < 5; i++) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    expect(ui_app_top() == SCR_PHONE && m->rides_total == 2, "on Phone with two rides saved");
    expect(m->rides_waiting == 2 && shows(lv_screen_active(), "2"), "phone: both rides are waiting");
    expect(shows(lv_screen_active(), "--"), "phone: an unknown last sync shows --");
    cc_ride_mark(fs, m->rides[0].ride_id, 1);
    ui_app_refresh_lists(); /* the firmware does this when the phone's RIDE_MARK moves lib_changes */
    step();
    expect(m->rides_waiting == 1 && shows(lv_screen_active(), "1"), "phone: a ride marked uploaded is not waiting");
}

/* ------------------------------------------------------------------ Summary page 2, alert settings */
static void test_summary_pages_and_alert_rows(const char *root)
{
    boot(root);
    ui_model_t *m = ui_app_model();
    press(CC_BTN_R, 100);
    run_ms(3000);
    press(CC_BTN_R, 1200);
    press(CC_BTN_L, 100);
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100); /* Finish and save */
    expect(cc_view()->state == CC_RS_SUMMARY && m->summary_page == 0, "the summary opens on its first page");
    tap(120, 150);
    expect(m->summary_page == 1 && shows(lv_screen_active(), "NORM POWER"), "a tap on the grid shows page 2");
    press(CC_BTN_PWR, 100);
    expect(m->summary_page == 0 && !ui_app_blank() && shows(lv_screen_active(), "AVG SPEED"),
           "power turns the page after a ride, and does not blank");
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100); /* DONE */
    press(CC_BTN_L, 100); /* Menu */
    for (int i = 0; i < 4; i++) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100); /* History */
    press(CC_BTN_R, 100); /* the ride */
    expect(ui_app_top() == SCR_SUMMARY && m->summary_page == 0, "History opens the summary on its first page");
    press(CC_BTN_PWR, 100);
    expect(m->summary_page == 1, "power turns the page from History");
    tap(120, 150);
    expect(m->summary_page == 0 && ui_app_top() == SCR_SUMMARY, "and a tap turns it back");
    press(CC_BTN_L, 100);
    press(CC_BTN_L, 100);
    press(CC_BTN_L, 100);
    expect(ui_app_top() == SCR_READY, "back on Ready");

    press(CC_BTN_L, 100);
    for (int i = 0; i < 6; i++) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100); /* Settings */
    for (int i = 0; i < 4; i++) press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    expect(ui_app_top() == SCR_SETTINGS && cc_view()->alert_cfg.sounds == 0, "Alert sounds turns off");
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    expect(cc_view()->alert_cfg.drink_min == 20, "Drink reminder steps from 15 to 20 min");
    press(CC_BTN_PWR, 100);
    press(CC_BTN_R, 100);
    expect(cc_view()->alert_cfg.eat_kj == 400 && cc_view()->settings.autopause == 1, "Eat reminder steps from 300 to 400 kJ");
}

int main(int argc, char **argv)
{
    if (argc != 2) return 2;
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *d = lv_display_create(240, 320);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, fb, NULL, sizeof fb, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush);
    test_keep_discard(argv[1]);
    test_keep_forget(argv[1]);
    test_hold_button(argv[1]);
    test_hold_touch(argv[1]);
    test_phone_waiting(argv[1]);
    test_summary_pages_and_alert_rows(argv[1]);
    printf("%d failures\n", fails);
    return fails ? 1 : 0;
}
