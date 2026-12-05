/* Plan: where you are in the workout (Daniel's test ride, 5 December 2026; QUESTIONS Q53). Not a mockup
 * board: a ride page in the visual language of the others (spec 12), in the ring after Workout.
 *
 * The whole workout as a profile: one column per pixel, its height the target (% of FTP) at that time and
 * its colour the target's power zone, so ramps slope and intervals stand out. The part already ridden is
 * dimmed, and a white marker stands at the current position. Below: the step now and the step next.
 *
 * Drawing cost: one plain object with a draw callback over a static table of PLN_W columns, filled when
 * the screen is rebuilt (once a second, as every ride page). No allocation per frame. */
#include <stdio.h>
#include <string.h>

#include "cc700/zones.h"
#include "ui.h"

/* Profile box (screen pixels) */
#define PLN_X 8
#define PLN_Y 108
#define PLN_W 224
#define PLN_H 92
#define PLN_TOP 8 /* the plot object reaches this far above the box, for the marker's triangle */

typedef struct {
    uint8_t h[PLN_W];       /* column height in px, 0 for none */
    uint32_t rgb[PLN_W];    /* column colour (already dimmed where ridden) */
    int pos_x;              /* marker column, -1 for none */
    int ftp_y;              /* row of the 100 % line inside the box, -1 if off the box */
} pln_plot_t;

static pln_plot_t pln;

static void pln_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    const pln_plot_t *p = lv_obj_get_user_data(o);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    a.y1 += PLN_TOP;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    /* Runs of equal height and colour are drawn as one rectangle */
    for (int x = 0; x < PLN_W;) {
        int x1 = x;
        while (x1 + 1 < PLN_W && p->h[x1 + 1] == p->h[x] && p->rgb[x1 + 1] == p->rgb[x]) x1++;
        if (p->h[x]) {
            d.bg_color = lv_color_hex(p->rgb[x]);
            lv_area_t r = {a.x1 + x, a.y1 + PLN_H - p->h[x], a.x1 + x1, a.y1 + PLN_H - 1};
            lv_draw_rect(layer, &d, &r);
        }
        x = x1 + 1;
    }
    if (p->ftp_y >= 0) { /* the 100 % line, dotted */
        d.bg_color = lv_color_hex(C_STATUS);
        for (int x = 0; x < PLN_W; x += 6) {
            lv_area_t r = {a.x1 + x, a.y1 + p->ftp_y, a.x1 + x + 2, a.y1 + p->ftp_y};
            lv_draw_rect(layer, &d, &r);
        }
    }
    if (p->pos_x >= 0) { /* the position: a 2 px line and a triangle above the box */
        d.bg_color = lv_color_hex(C_TEXT);
        int32_t x = a.x1 + p->pos_x;
        lv_area_t r = {x - 1, a.y1, x, a.y1 + PLN_H - 1};
        lv_draw_rect(layer, &d, &r);
        for (int i = 0; i < 6; i++) {
            lv_area_t t = {x - 6 + i, a.y1 - 7 + i, x + 5 - i, a.y1 - 7 + i};
            lv_draw_rect(layer, &d, &t);
        }
    }
}

/* Target in tenths of a percent at t seconds into a step: the ramp's value then, or a fixed step's
   midpoint (the bar stands for the range). */
static int32_t step_p10(const cc_step_t *s, uint32_t t)
{
    if (s->ramp) return cc_ramp_p10(s->p0, s->p1, s->secs, (int32_t)t);
    return (s->p0 + s->p1) / 2;
}

static void upper(char *d, size_t n, const char *s)
{
    snprintf(d, n, "%s", s ? s : "");
    for (char *c = d; *c; c++) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
}

/* One "NOW" or "NEXT" row: caps label and a time on the first line, the step label and its watts below */
static void step_row(lv_obj_t *r, int y, const char *what, const char *time, const char *label, int32_t lo,
                     int32_t hi, int zone)
{
    char t[32];
    ui_ride_caps(r, 8, y, 0, LV_TEXT_ALIGN_LEFT, what);
    ui_ride_caps(r, 232, y, 0, LV_TEXT_ALIGN_RIGHT, time);
    upper(t, sizeof t, label);
    ui_text(r, 8, y + 18, 120, 26, &font_b700_18, C_TEXT, LV_TEXT_ALIGN_LEFT, 1, t);
    if (lo == hi) snprintf(t, sizeof t, "%d", (int)lo);
    else snprintf(t, sizeof t, "%d\xE2\x80\x93%d", (int)lo, (int)hi);
    int uw = ui_text_w(&UI_RIDE_UNIT_FONT, 0, "W");
    ui_text(r, 232 - uw - 4, y + 16, 0, 28, &font_c600_28, C_TEXT, LV_TEXT_ALIGN_RIGHT, 0, t);
    int b = ui_last_baseline;
    ui_text_base(r, 232, b, &UI_RIDE_UNIT_FONT, UI_RIDE_UNIT_COLOR, LV_TEXT_ALIGN_RIGHT, 0, "W");
    if (zone >= 1) ui_rect(r, 0, y + 20, 4, 20, cc_zone_rgb[zone], 0); /* zone tab at the left edge */
}

void scr_plan(lv_obj_t *r, const ui_model_t *m)
{
    const cc_view_t *v = &m->v;
    const cc_wo_view_t *w = &v->wo;
    const cc_workout_t *wo = v->wo_plan;
    char t[48];
    ui_status(r, m);
    ui_text(r, 8, 26, 150, 20, &font_b700_16, C_TEXT, LV_TEXT_ALIGN_LEFT, 0, v->workout_name);
    if (w->complete) snprintf(t, sizeof t, "COMPLETE");
    else snprintf(t, sizeof t, "STEP %d / %d", w->step + 1, w->nsteps);
    ui_ride_caps(r, 232, 27, 0, LV_TEXT_ALIGN_RIGHT, t);

    /* Position in the workout, in seconds of workout time */
    uint32_t total = wo ? wo->total_secs : 0, pos = 0;
    if (wo) {
        for (int i = 0; i < w->step && i < wo->nsteps; i++) pos += wo->steps[i].secs;
        pos += w->elapsed_s;
        if (w->complete || pos > total) pos = total;
    }
    ui_ride_caps(r, 8, 50, 0, LV_TEXT_ALIGN_LEFT, "DONE");
    ui_ride_caps(r, 232, 50, 0, LV_TEXT_ALIGN_RIGHT, "TO GO");
    ui_fmt_hms(t, sizeof t, pos);
    ui_text(r, 8, 66, 0, 32, &font_c600_32, C_TEXT, LV_TEXT_ALIGN_LEFT, 0, t);
    ui_fmt_hms(t, sizeof t, total - pos);
    ui_text(r, 232, 66, 0, 32, &font_c600_32, C_TEXT, LV_TEXT_ALIGN_RIGHT, 0, t);

    /* Profile */
    memset(&pln, 0, sizeof pln);
    pln.pos_x = -1;
    pln.ftp_y = -1;
    if (wo && total > 0 && wo->nsteps > 0) {
        int32_t maxp = 1000;
        for (int i = 0; i < wo->nsteps; i++) {
            if (wo->steps[i].p0 > maxp) maxp = wo->steps[i].p0;
            if (wo->steps[i].p1 > maxp) maxp = wo->steps[i].p1;
        }
        maxp = maxp * 108 / 100; /* headroom over the highest target */
        int si = 0;
        uint32_t s_start = 0;
        for (int x = 0; x < PLN_W; x++) {
            uint32_t tt = (uint32_t)(((uint64_t)(2 * x + 1) * total) / (2 * PLN_W)); /* column centre */
            while (si + 1 < wo->nsteps && tt >= s_start + wo->steps[si].secs) s_start += wo->steps[si++].secs;
            int32_t p = step_p10(&wo->steps[si], tt - s_start);
            int h = (int)(p * (PLN_H - 2) / maxp);
            pln.h[x] = (uint8_t)(h < 2 ? 2 : h > PLN_H ? PLN_H : h);
            int z = cc_zone_of_p10(p);
            uint32_t c = z >= 1 ? cc_zone_rgb[z] : C_DOT;
            pln.rgb[x] = tt < pos ? ui_mix_bg(c, 40) : c;
        }
        pln.pos_x = (int)((uint64_t)pos * (PLN_W - 1) / total);
        pln.ftp_y = PLN_H - (int)(1000 * (PLN_H - 2) / maxp);
        lv_obj_t *plot = lv_obj_create(r);
        lv_obj_remove_style_all(plot);
        lv_obj_set_scrollable(plot, false);
        lv_obj_set_clickable(plot, false);
        lv_obj_set_pos(plot, PLN_X, PLN_Y - PLN_TOP);
        lv_obj_set_size(plot, PLN_W, PLN_H + PLN_TOP);
        lv_obj_set_user_data(plot, &pln);
        lv_obj_add_event_cb(plot, pln_draw, LV_EVENT_DRAW_MAIN, NULL);
        /* "FTP" tags the 100 % line at the right, or at the left when the marker is near the right */
        int fy = PLN_Y + pln.ftp_y - 15;
        if (pln.pos_x < PLN_W - 34) ui_text(r, 232, fy, 0, 14, &font_b600_11, C_STATUS, LV_TEXT_ALIGN_RIGHT, 0, "FTP");
        else ui_text(r, 8, fy, 0, 14, &font_b600_11, C_STATUS, LV_TEXT_ALIGN_LEFT, 0, "FTP");
    }
    ui_hline(r, 0, PLN_Y + PLN_H + 4, 240, C_DIV);

    /* Now and next */
    int y = PLN_Y + PLN_H + 9;
    if (w->complete) {
        ui_text(r, 8, y + 4, 0, 24, &font_b700_20, C_TEXT, LV_TEXT_ALIGN_LEFT, 0, "Workout complete");
        ui_text(r, 8, y + 30, 224, 16, &font_b500_13, C_STATUS, LV_TEXT_ALIGN_LEFT, 0,
                "Keep riding, or pause and finish the ride from the menu.");
    } else {
        ui_fmt_hms(t, sizeof t, w->remaining_s);
        char tl[24];
        snprintf(tl, sizeof tl, "%s LEFT", t);
        step_row(r, y, "NOW", tl, w->label, w->lo_w, w->hi_w, w->target_zone);
        ui_hline(r, 0, y + 46, 240, C_DIV);
        if (w->has_next) {
            ui_fmt_hms(t, sizeof t, w->next_secs);
            step_row(r, y + 50, "NEXT", t, w->next_label, w->next_lo_w, w->next_hi_w, w->next_zone);
        } else {
            ui_ride_caps(r, 8, y + 50, 0, LV_TEXT_ALIGN_LEFT, "NEXT");
            ui_text(r, 8, y + 68, 0, 26, &font_b700_18, C_STATUS, LV_TEXT_ALIGN_LEFT, 1, "FINISH");
        }
    }
    int pi = 0;
    for (int i = 0; i < v->ring_n; i++) if (v->ring[i] == CC_PAGE_PLAN) pi = i;
    ui_dots(r, v->ring_n > 0 ? v->ring_n : 5, pi);
}
