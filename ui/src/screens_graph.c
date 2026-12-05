/* Metric graphs: the last 5 minutes of one ride metric as a line, opened by tapping that metric on a ride
 * page while recording. Heart rate came first (QUESTIONS Q46, Daniel's request of 18 November 2026);
 * power, cadence and speed followed after his test ride of 5 December 2026 ("tap all the metrics and get a
 * graph the same as the heart rate one", QUESTIONS Q54). Not a mockup board: the visual language of the
 * ride pages (spec 12). The board keeps its first name, "HrGraph"; m->graph picks the metric.
 *
 * Heart rate is coloured and banded by heart-rate zone once a max HR is set (Q47); power by power zone at
 * the FTP. Cadence and speed have no zones.
 *
 * Drawing cost: the screen is rebuilt once a second like every ride page. The plot is one plain object
 * with a draw callback over a static table of 300 y positions (no allocation per frame), plus a handful
 * of labels, grid lines and band rectangles. */
#include <stdio.h>
#include <string.h>

#include "cc700/hrhist.h"
#include "cc700/mhist.h"
#include "cc700/zones.h"
#include "ui.h"

/* Plot box (screen pixels) */
#define GR_X 34
#define GR_Y 172
#define GR_W 198
#define GR_H 90
#define GR_PAD 6 /* the plot object is this much larger on every side, so the end marker is not clipped */
#define GR_N CC_HRHIST_N
_Static_assert(CC_HRHIST_N == CC_MHIST_N, "the graphs share one plot table");

typedef struct {
    int16_t y[GR_N]; /* by age (0 newest): pixel row inside the box, -1 for no reading */
    int any;
} gr_plot_t;

static gr_plot_t gr; /* read by the draw callback while the screen it belongs to is shown */

static int32_t gr_x(int W, int age) { return (int32_t)((W - 1) * (GR_N - 1 - age) / (GR_N - 1)); }

static void gr_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    const gr_plot_t *p = lv_obj_get_user_data(o);
    if (!p || !p->any) return;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    a.x1 += GR_PAD;
    a.y1 += GR_PAD;
    const int W = GR_W;
    lv_draw_line_dsc_t ld;
    lv_draw_line_dsc_init(&ld);
    ld.color = lv_color_hex(C_TEXT);
    ld.width = 2;
    ld.round_start = ld.round_end = 1;
    lv_draw_rect_dsc_t dd;
    lv_draw_rect_dsc_init(&dd);
    dd.bg_color = lv_color_hex(C_TEXT);
    dd.radius = 1;
    /* Oldest to newest. A gap breaks the line; a reading with gaps on both sides is a dot. */
    for (int age = GR_N - 1; age >= 0; age--) {
        int y = p->y[age];
        if (y < 0) continue;
        int32_t x = a.x1 + gr_x(W, age);
        int newer = age > 0 ? p->y[age - 1] : -1;
        int older = age < GR_N - 1 ? p->y[age + 1] : -1;
        if (newer >= 0) {
            ld.p1.x = x;
            ld.p1.y = a.y1 + y;
            ld.p2.x = a.x1 + gr_x(W, age - 1);
            ld.p2.y = a.y1 + newer;
            lv_draw_line(layer, &ld);
        } else if (older < 0) {
            lv_area_t d = {x - 1, a.y1 + y - 1, x + 1, a.y1 + y + 1};
            lv_draw_rect(layer, &dd, &d);
        }
    }
    /* The newest reading, marked as on the climb profile */
    if (p->y[0] >= 0) {
        lv_draw_rect_dsc_t rd;
        lv_draw_rect_dsc_init(&rd);
        rd.bg_color = lv_color_hex(C_TEXT);
        rd.radius = LV_RADIUS_CIRCLE;
        rd.border_width = 2;
        rd.border_color = lv_color_hex(C_BG);
        int32_t x = a.x1 + W - 1, y = a.y1 + p->y[0];
        lv_area_t c = {x - 5, y - 5, x + 5, y + 5};
        lv_draw_rect(layer, &rd, &c);
    }
}

/* ------------------------------------------------------------------ one metric */
typedef struct {
    const char *title, *unit;
    int scale;                 /* stored values per display unit: 10 for speed (one decimal) */
    int now_ok; int32_t now;   /* the value the ride page shows, in stored units */
    int zone;                  /* of the value now, 0 for none */
    uint32_t zone_rgb;
    cc_sens_state_t sens;      /* the source's state, for the chip; CC_SENS_OK hides it */
    const char *sens_off, *sens_wait;
    const char *empty_title, *empty_off, *empty_wait;
} gr_metric_t;

/* A sample age_s old, in stored units, or -1 */
static int32_t sample(const ui_model_t *m, int age, int mi)
{
    const cc_view_t *v = &m->v;
    switch (m->graph) {
    case UI_GRAPH_HR: return cc_hrhist_at(&v->hr_hist, age);
    case UI_GRAPH_POWER: return cc_mhist_at(&v->m_hist[CC_MH_POWER], age);
    case UI_GRAPH_CADENCE: return cc_mhist_at(&v->m_hist[CC_MH_CADENCE], age);
    case UI_GRAPH_SPEED: {
        int32_t s = cc_mhist_at(&v->m_hist[CC_MH_SPEED], age);
        return s < 0 || !mi ? s : (s * 621 + 500) / 1000; /* tenths of a km/h to tenths of a mph */
    }
    }
    return -1;
}

static int zone_of(const ui_model_t *m, int32_t val)
{
    const cc_view_t *v = &m->v;
    if (m->graph == UI_GRAPH_HR) return v->max_hr ? cc_zone_of_hr(val, v->max_hr) : 0;
    if (m->graph == UI_GRAPH_POWER) return v->ftp > 0 ? cc_zone_of_power(val, v->ftp) : 0;
    return 0;
}

static uint32_t zone_rgb(const ui_model_t *m, int z)
{
    if (z < 1) return C_TEXT;
    return m->graph == UI_GRAPH_HR ? cc_hr_zone_rgb[z] : cc_zone_rgb[z];
}

static void describe(const ui_model_t *m, int mi, gr_metric_t *g)
{
    const cc_view_t *v = &m->v;
    memset(g, 0, sizeof *g);
    g->scale = 1;
    g->sens = CC_SENS_OK;
    switch (m->graph) {
    case UI_GRAPH_HR:
        g->title = "Heart rate"; g->unit = "bpm";
        g->now_ok = v->hr_ok; g->now = v->hr; g->zone = v->hr_ok ? v->hr_zone : 0;
        g->sens = v->hr_state; g->sens_off = "NO STRAP"; g->sens_wait = "SEARCHING";
        g->empty_title = "No heart rate";
        g->empty_off = "No strap is paired. Pair one in Menu, Sensors, when stopped.";
        g->empty_wait = "Put the strap on to wake it. The graph fills as readings arrive.";
        break;
    case UI_GRAPH_POWER:
        g->title = "Power"; g->unit = "W";
        g->now_ok = v->power3_ok; g->now = v->power3; g->zone = v->power3_ok ? v->zone : 0;
        g->sens = v->power_state; g->sens_off = "NO METER"; g->sens_wait = "SEARCHING";
        g->empty_title = "No power";
        g->empty_off = "No power meter is paired. Pair one in Menu, Sensors, when stopped.";
        g->empty_wait = "Pedal to wake the power meter. The graph fills as readings arrive.";
        break;
    case UI_GRAPH_CADENCE:
        g->title = "Cadence"; g->unit = "rpm";
        g->now_ok = v->cad_ok; g->now = v->cad;
        g->sens = v->power_state; g->sens_off = "NO METER"; g->sens_wait = "SEARCHING";
        g->empty_title = "No cadence";
        g->empty_off = "Cadence comes from the power meter. Pair one in Menu, Sensors.";
        g->empty_wait = "Cadence comes from the power meter's crank. Pedal to start it.";
        break;
    case UI_GRAPH_SPEED:
        g->title = "Speed"; g->unit = mi ? "mph" : "km/h"; g->scale = 10;
        g->now_ok = v->speed_ok;
        g->now = (int32_t)(((uint64_t)v->speed_mms * 36u + 500u) / 1000u);
        if (mi) g->now = (g->now * 621 + 500) / 1000;
        g->empty_title = "No speed";
        g->empty_off = g->empty_wait = "Speed comes from GPS. Indoors, or before a fix, there is none.";
        break;
    }
    g->zone_rgb = zone_rgb(m, g->zone);
}

static void fmt(char *t, size_t n, int ok, int32_t val, int scale)
{
    if (!ok) snprintf(t, n, "--");
    else if (scale == 10) snprintf(t, n, "%d.%d", (int)(val / 10), (int)(val % 10));
    else snprintf(t, n, "%d", (int)val);
}

static void stat_cell(lv_obj_t *r, int x, const char *lbl, int ok, int32_t val, int scale)
{
    char t[12];
    fmt(t, sizeof t, ok, val, scale);
    ui_ride_caps(r, x + 8, 122, 0, LV_TEXT_ALIGN_LEFT, lbl);
    ui_text(r, x + 8, 138, 0, 24, &font_c600_24, ok ? C_TEXT : C_MUTED, LV_TEXT_ALIGN_LEFT, 0, t);
}

void scr_graph(lv_obj_t *r, const ui_model_t *m)
{
    const cc_view_t *v = &m->v;
    int mi = v->settings.units == CC_UNITS_MI;
    gr_metric_t g;
    describe(m, mi, &g);
    char t[24];
    ui_status(r, m);
    ui_header36(r, 22, g.title, "LAST 5 MIN");

    /* Now: the same value as the ride page's field, coloured by its zone, with the zone chip */
    fmt(t, sizeof t, g.now_ok, g.now, g.scale);
    ui_text(r, 8, 60, 0, 58, &font_c700_56, !g.now_ok ? C_MUTED : g.zone_rgb, LV_TEXT_ALIGN_LEFT, 0, t);
    int b = ui_last_baseline;
    ui_text_base(r, 8 + ui_text_w(&font_c700_56, 0, t) + 6, b, &font_b600_18, UI_RIDE_UNIT_COLOR, LV_TEXT_ALIGN_LEFT,
                 0, g.unit);
    if (g.sens != CC_SENS_OK && g.sens_off) {
        int lh = lv_font_get_line_height(&font_b700_12) + 6;
        ui_chip(r, 232, 60 + (58 - lh) / 2, lh, &font_b700_12, g.sens == CC_SENS_OFF ? CHIP_OUTLINE : CHIP_PENDING,
                NULL, g.sens == CC_SENS_OFF ? g.sens_off : g.sens_wait);
    } else if (g.zone >= 1) {
        int zh = lv_font_get_line_height(&font_b700_20) + 2;
        ui_zone_chip(r, 232, 60 + (58 - zh) / 2, zh, &font_b700_20, g.zone, g.zone_rgb);
    }
    ui_hline(r, 0, 119, 240, C_DIV);

    /* Min, average and max of the window */
    int n_valid = 0;
    int32_t mn = 0, mx = 0;
    int64_t sum = 0;
    for (int age = 0; age < GR_N; age++) {
        int32_t s = sample(m, age, mi);
        if (s < 0) continue;
        if (!n_valid || s < mn) mn = s;
        if (!n_valid || s > mx) mx = s;
        sum += s;
        n_valid++;
    }
    int ok = n_valid > 0;
    int32_t avg = ok ? (int32_t)((2 * sum + n_valid) / (2 * n_valid)) : 0; /* half up */
    stat_cell(r, 0, "MIN", ok, mn, g.scale);
    stat_cell(r, 80, "AVG", ok, avg, g.scale);
    stat_cell(r, 160, "MAX", ok, mx, g.scale);
    ui_vline(r, 79, 120, 44, C_DIV);
    ui_vline(r, 159, 120, 44, C_DIV);
    ui_hline(r, 0, 164, 240, C_DIV);

    /* Time axis: 5 min ago at the left edge, now at the right */
    ui_text(r, GR_X, 266, 0, 14, &font_b600_11, C_STATUS, LV_TEXT_ALIGN_LEFT, 0, "\xE2\x88\x92" "5:00");
    ui_text(r, GR_X, 266, GR_W, 14, &font_b600_11, C_STATUS, LV_TEXT_ALIGN_CENTER, 0, "\xE2\x88\x92" "2:30");
    ui_text(r, GR_X + GR_W, 266, 0, 14, &font_b600_11, C_STATUS, LV_TEXT_ALIGN_RIGHT, 1, "NOW");

    if (!ok) {
        gr.any = 0;
        ui_hline(r, GR_X, GR_Y + GR_H - 1, GR_W, C_DIV);
        ui_text(r, GR_X, GR_Y + 18, GR_W, 20, &font_b700_15, C_TEXT, LV_TEXT_ALIGN_CENTER, 0, g.empty_title);
        ui_text(r, GR_X + 4, GR_Y + 42, GR_W - 8, 16, &font_b500_12, C_STATUS, LV_TEXT_ALIGN_CENTER, 0,
                g.sens == CC_SENS_OFF ? g.empty_off : g.empty_wait);
        ui_footer(r, "BACK", FOOT_BACK, "", FOOT_NONE);
        return;
    }

    int32_t lo, hi, step;
    switch (m->graph) {
    case UI_GRAPH_HR: {
        int l, h, s;
        cc_hrhist_axis((int)mn, (int)mx, &l, &h, &s);
        lo = l; hi = h; step = s;
        break;
    }
    case UI_GRAPH_POWER: cc_mhist_axis(mn, mx, 50, 10, &lo, &hi, &step); break;
    case UI_GRAPH_CADENCE: cc_mhist_axis(mn, mx, 20, 5, &lo, &hi, &step); break;
    default: cc_mhist_axis(mn, mx, 50, 10, &lo, &hi, &step); break; /* speed tenths: 5 km/h, whole lines */
    }

    /* Faint zone bands behind the grid and the line (heart rate with a max HR, power with an FTP). Each
       row of the box takes the zone of the value it stands for; runs of rows are one opaque rectangle in
       the zone colour mixed into the background: no alpha to blend at the once-a-second redraw. */
    if (zone_of(m, (lo + hi) / 2) >= 1) {
        int run_z = -1, run_top = 0;
        for (int row = 0; row <= GR_H; row++) {
            int z = -2;
            if (row < GR_H) {
                int32_t val = hi - (int32_t)((int64_t)(hi - lo) * row / (GR_H - 1));
                z = zone_of(m, val);
            }
            if (z != run_z) {
                if (run_z >= 1)
                    ui_rect(r, GR_X, GR_Y + run_top, GR_W, row - run_top, ui_mix_bg(zone_rgb(m, run_z), 56), 0);
                run_z = z;
                run_top = row;
            }
        }
    }
    ui_vline(r, GR_X + GR_W / 2, GR_Y, GR_H, C_DIV); /* the −2:30 mark */
    for (int32_t gl = ((lo + step - 1) / step) * step; gl <= hi; gl += step) {
        int y = GR_Y + (GR_H - 1) - (int)((int64_t)(GR_H - 1) * (gl - lo) / (hi - lo));
        ui_hline(r, GR_X, y, GR_W, C_DIV);
        fmt(t, sizeof t, 1, gl / g.scale, 1);
        int ly = y - 7;
        if (ly < GR_Y - 6) ly = GR_Y - 6;
        ui_text(r, GR_X - 4, ly, 0, 14, &font_b600_11, C_STATUS, LV_TEXT_ALIGN_RIGHT, 0, t);
    }
    gr.any = 0;
    for (int age = 0; age < GR_N; age++) {
        int32_t s = sample(m, age, mi);
        if (s < 0) { gr.y[age] = -1; continue; }
        gr.y[age] = (int16_t)((GR_H - 1) - (int64_t)(GR_H - 1) * (s - lo) / (hi - lo));
        gr.any = 1;
    }
    lv_obj_t *plot = lv_obj_create(r);
    lv_obj_remove_style_all(plot);
    lv_obj_set_scrollable(plot, false);
    lv_obj_set_clickable(plot, false);
    lv_obj_set_pos(plot, GR_X - GR_PAD, GR_Y - GR_PAD);
    lv_obj_set_size(plot, GR_W + 2 * GR_PAD, GR_H + 2 * GR_PAD);
    lv_obj_set_user_data(plot, &gr);
    lv_obj_add_event_cb(plot, gr_draw, LV_EVENT_DRAW_MAIN, NULL);
    ui_footer(r, "BACK", FOOT_BACK, "", FOOT_NONE);
}
