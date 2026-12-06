/* Trainer: the smart trainer's ride page (QUESTIONS Q57; docs/TRAINER.md). Not a mockup board: a ride
 * page in the visual language of the others (spec 12), in the ring after Main while a trainer is saved.
 *
 * Simulation (free ride): the virtual gear, big, with its ratio and the grade being sent (MAX or MIN when
 * the trainer's limit clips it). ERG (a workout step with a target): the target power and the rider's
 * trim. Below, the trainer's own power, cadence and speed. At the bottom two touch zones: the left half
 * of the screen shifts easier (or -5 W in ERG), the right half harder (+5 W); ui_app.c's tap_xy does
 * it while this page shows, and a double tap here does not ring the bell. Buttons keep their riding
 * meanings (spec 4). */
#include <stdio.h>
#include <string.h>

#include "ui.h"

static int page_index(const ui_model_t *m, cc_page_t p)
{
    for (int i = 0; i < m->v.ring_n; i++)
        if (m->v.ring[i] == p) return i;
    return 0;
}

static void cell(lv_obj_t *r, int x, int w, int y, const char *lbl, const char *val, const char *unit, int ok)
{
    ui_ride_caps(r, x + 8, y, 0, LV_TEXT_ALIGN_LEFT, lbl);
    ui_text(r, x + 8, y + 18, 0, 30, &font_c600_28, ok ? C_TEXT : C_MUTED, LV_TEXT_ALIGN_LEFT, 0, val);
    if (unit && *unit && ok) {
        int vw = ui_text_w(&font_c600_28, 0, val);
        if (x + 8 + vw + 4 + ui_text_w(&UI_RIDE_UNIT_FONT, 0, unit) <= x + w)
            ui_text_bottom(r, x + 8 + vw + 4, y + 18 + 28, &UI_RIDE_UNIT_FONT, UI_RIDE_UNIT_COLOR, LV_TEXT_ALIGN_LEFT, 0,
                           unit);
    }
}

void scr_trainer(lv_obj_t *r, const ui_model_t *m)
{
    const cc_view_t *v = &m->v;
    char t[32], u[32];
    int erg = v->trainer.mode == CC_TRAINER_MODE_ERG;
    ui_status(r, m);

    /* title row: TRAINER and the link state */
    ui_ride_caps(r, 8, 28, 0, LV_TEXT_ALIGN_LEFT, "TRAINER");
    ui_chip_kind_t ck;
    const char *chip;
    if (v->trainer.state == CC_SENS_OFF) { ck = CHIP_NEUTRAL; chip = "NONE"; }
    else if (!v->trainer.linked) { ck = CHIP_PENDING; chip = "SEARCHING"; }
    else if (!v->trainer.control) { ck = CHIP_PENDING; chip = "CONNECTING"; }
    else if (v->trainer.state == CC_SENS_LOST) { ck = CHIP_BAD; chip = "NO DATA"; }
    else { ck = CHIP_OK; chip = erg ? "ERG" : "SIM"; }
    ui_chip(r, 232, 26, 22, &font_b700_11, ck, NULL, chip);

    /* the hero: gear (simulation) or target power (ERG) */
    if (erg) {
        ui_ride_caps(r, 8, 56, 0, LV_TEXT_ALIGN_LEFT, "TARGET");
        snprintf(t, sizeof t, "%d", (int)v->trainer.erg_w);
        ui_text(r, 8, 72, 0, 84, &font_c700_96, C_TEXT, LV_TEXT_ALIGN_LEFT, 0, t);
        int nw = ui_text_w(&font_c700_96, 0, t);
        ui_text_bottom(r, 8 + nw + 6, 143, &font_b600_22, UI_RIDE_UNIT_COLOR, LV_TEXT_ALIGN_LEFT, 0, "W");
        if (v->trainer.erg_offset_w)
            snprintf(u, sizeof u, "Trim %+d W", (int)v->trainer.erg_offset_w);
        else
            snprintf(u, sizeof u, "Workout target");
        ui_text(r, 232, 54, 0, 20, &font_b600_16, C_STATUS, LV_TEXT_ALIGN_RIGHT, 0, u);
    } else {
        ui_ride_caps(r, 8, 56, 0, LV_TEXT_ALIGN_LEFT, "GEAR");
        snprintf(t, sizeof t, "%d", v->trainer.gear);
        ui_text(r, 8, 72, 0, 84, &font_c700_96, C_TEXT, LV_TEXT_ALIGN_LEFT, 0, t);
        int nw = ui_text_w(&font_c700_96, 0, t);
        snprintf(u, sizeof u, "/ %d", v->trainer.n_gears);
        ui_text_bottom(r, 8 + nw + 6, 143, &font_b600_22, UI_RIDE_UNIT_COLOR, LV_TEXT_ALIGN_LEFT, 0, u);
        /* ratio and grade, right-aligned */
        snprintf(u, sizeof u, "%d.%02d", (int)(v->trainer.ratio_x100 / 100), (int)(v->trainer.ratio_x100 % 100));
        ui_text(r, 232, 72, 0, 30, &font_c600_28, C_TEXT, LV_TEXT_ALIGN_RIGHT, 0, u);
        ui_ride_caps(r, 232, 102, 0, LV_TEXT_ALIGN_RIGHT, "RATIO");
        int32_t g = v->trainer.grade_x10;
        int32_t ga = g < 0 ? -g : g;
        if (v->trainer.sat > 0) snprintf(u, sizeof u, "MAX grade");
        else if (v->trainer.sat < 0) snprintf(u, sizeof u, "MIN grade");
        else snprintf(u, sizeof u, "%s%d.%d%% grade", g < 0 ? "-" : "", (int)(ga / 10), (int)(ga % 10));
        ui_text(r, 232, 120, 0, 22, &font_b600_18, v->trainer.sat ? C_YELLOW : C_STATUS, LV_TEXT_ALIGN_RIGHT, 0, u);
    }
    ui_hline(r, 0, 158, 240, C_DIV);

    /* the trainer's own readings */
    char pw[12], cad[12], spd[12];
    int mi = v->settings.units == CC_UNITS_MI;
    snprintf(pw, sizeof pw, v->trainer.power_ok ? "%d" : "--", (int)v->trainer.power);
    snprintf(cad, sizeof cad, v->trainer.cad_ok ? "%d" : "--", (int)v->trainer.cad);
    if (v->trainer.speed_ok) ui_fmt_speed(spd, sizeof spd, v->trainer.speed_mms, mi);
    else snprintf(spd, sizeof spd, "--");
    cell(r, 0, 80, 164, "POWER", pw, "W", v->trainer.power_ok);
    ui_vline(r, 80, 160, 52, C_DIV);
    cell(r, 80, 80, 164, "CADENCE", cad, "", v->trainer.cad_ok);
    ui_vline(r, 160, 160, 52, C_DIV);
    cell(r, 160, 80, 164, mi ? "MPH" : "KM/H", spd, "", v->trainer.speed_ok);
    ui_hline(r, 0, 214, 240, C_DIV);

    /* the shift zones (taps handled by tap_xy) */
    ui_rect(r, 8, 222, 108, 76, C_PANEL, 8);
    ui_rect(r, 124, 222, 108, 76, C_PANEL, 8);
    ui_text(r, 8, 232, 108, 34, &font_c700_30, C_TEXT, LV_TEXT_ALIGN_CENTER, 0, erg ? "-5" : "-");
    ui_text(r, 124, 232, 108, 34, &font_c700_30, C_TEXT, LV_TEXT_ALIGN_CENTER, 0, erg ? "+5" : "+");
    ui_text(r, 8, 270, 108, 18, &font_b700_13, C_STATUS, LV_TEXT_ALIGN_CENTER, 0, erg ? "WATTS" : "EASIER");
    ui_text(r, 124, 270, 108, 18, &font_b700_13, C_STATUS, LV_TEXT_ALIGN_CENTER, 0, erg ? "WATTS" : "HARDER");
    ui_dots(r, m->v.ring_n > 0 ? m->v.ring_n : 1, page_index(m, CC_PAGE_TRAINER));
}
