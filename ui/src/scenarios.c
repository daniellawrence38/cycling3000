/* Scenario fixtures for the screenshot tool: one per Board:scenario of the mockups, named identically
 * (brief 6.1). Each fills a model with the values the mockup shows, so the LVGL screen can be compared
 * with the board. Live values come from the core instead (ccsim live mode). */
#include <string.h>

#include "cc700/zones.h"
#include "ui.h"

#define LOCAL(d) (d) /* times below are already local (UTC+8) seconds */

static void set_str(char *d, size_t n, const char *s) { strncpy(d, s, n - 1); d[n - 1] = 0; }

void ui_model_demo(ui_model_t *m)
{
    memset(m, 0, sizeof *m);
    cc_view_t *v = &m->v;
    m->clock_min = 14 * 60 + 32;
    v->battery_pct = 68;
    v->gps_fix = 1;
    v->power_state = CC_SENS_OK;
    v->hr_state = CC_SENS_OK;
    v->phone_connected = 1;
    v->ftp = 260;
    v->settings.ftp = 260;
    v->settings.brightness = CC_BRIGHT_AUTO;
    v->settings.screen_off = CC_SCREENOFF_1MIN;
    v->settings.units = CC_UNITS_KM;
    v->settings.autopause = 1;
    v->settings.tz_min = 480;
    v->alert_cfg.sounds = 1;
    v->alert_cfg.drink_min = 15;
    v->alert_cfg.eat_kj = 300;
    v->tz_min = 480;
    v->ring_n = 5;
    v->ring[0] = CC_PAGE_MAIN; v->ring[1] = CC_PAGE_WORKOUT; v->ring[2] = CC_PAGE_PLAN; v->ring[3] = CC_PAGE_CLIMB;
    v->ring[4] = CC_PAGE_NAV;
    /* ride values shown on Main and Alerts */
    v->state = CC_RS_RECORDING;
    v->power3_ok = 1; v->power3 = 248; v->zone = 4;
    v->power10_ok = 1; v->power10 = 242;
    v->hr_ok = 1; v->hr = 152;
    v->cad_ok = 1; v->cad = 88;
    v->speed_ok = 1; v->speed_mms = 9000;
    v->dist_m = 32600;
    v->timer_s = 4367;
    v->lap_s = 312;
    v->avg_power_ok = 1; v->avg_power = 221;
    v->workout_loaded = 1;
    set_str(v->workout_name, sizeof v->workout_name, "4 x 8 min threshold");
    v->workout_secs = 4080; v->workout_steps = 10;
    v->route_loaded = 1;
    set_str(v->route_name, sizeof v->route_name, "Swan River loop");
    v->route_dist_m = 38400; v->route_ascent_m = 210; v->route_climbs = 2;
    m->pm_paired = m->hr_paired = 1;
    set_str(m->pm_name, sizeof m->pm_name, "PM500");
    set_str(m->pm_id4, sizeof m->pm_id4, "7C2E");
    set_str(m->hr_id4, sizeof m->hr_id4, "41B9");
    m->phone = UI_PHONE_CONNECTED;
    set_str(m->phone_name, sizeof m->phone_name, "Pixel 8");
    set_str(m->last_sync, sizeof m->last_sync, "14:20 today");
    m->rides_waiting = 1;
    /* libraries */
    static const ui_wo_item_t wo[] = {
        {"4 x 8 min threshold", 4080, 10, {0}}, {"Sweet spot 3 x 12", 4260, 8, {0}}, {"VO2max 5 x 3 min", 3000, 12, {0}},
        {"Endurance 90", 5400, 3, {0}}, {"Recovery spin 45", 2700, 3, {0}}, {"Threshold 2 x 20", 4500, 8, {0}},
        {"Ramp test to failure", 2460, 24, {0}}};
    memcpy(m->workouts, wo, sizeof wo);
    m->n_workouts = 7;
    static const ui_rt_item_t rt[] = {{"Swan River loop", 38400, 210, 2, 1, {0}}, {"Kings Park hills", 24600, 380, 4, 1, {0}},
                                      {"Perth Hills 80", 81200, 1150, 7, 1, {0}}};
    memcpy(m->routes, rt, sizeof rt);
    m->n_routes = 3;
    static const ui_ride_item_t rides[] = {
        {1793430900, LOCAL(1793457120), 42300, 6492, 214, 1, 0}, {1793258100, LOCAL(1793284320), 31700, 4865, 196, 1, 1},
        {1793085300, LOCAL(1793111520), 56000, 8380, 188, 1, 1}, {1792912500, LOCAL(1792938720), 18900, 3138, 175, 1, 1},
        {1792826100, LOCAL(1792852320), 63400, 9682, 201, 1, 1}};
    memcpy(m->rides, rides, sizeof rides);
    m->n_rides = 5;
    m->rides_total = 12;
}

/* ------------------------------------------------------------------ ride pages */
static void f_main(ui_model_t *m) { ui_model_demo(m); }

static void workout_base(ui_model_t *m, int power, int zone, cc_pill_state_t pill, int delta)
{
    ui_model_demo(m);
    cc_wo_view_t *w = &m->v.wo;
    w->loaded = 1; w->step = 2; w->nsteps = 6; w->label = "Threshold";
    w->step_secs = 360; w->elapsed_s = 199; w->remaining_s = 161;
    w->lo_w = 247; w->hi_w = 260; w->target_zone = 4;
    w->pill = pill; w->pill_delta = delta; w->actual_zone = zone;
    m->v.power3 = power; m->v.zone = zone; m->v.cad = 92;
}
static void f_wo_in(ui_model_t *m) { workout_base(m, 252, 4, CC_PILL_IN, 0); }
static void f_wo_high(ui_model_t *m) { workout_base(m, 291, 5, CC_PILL_HIGH, 31); }
static void f_wo_low(ui_model_t *m) { workout_base(m, 214, 3, CC_PILL_LOW, 33); }

/* Plan (QUESTIONS Q53): "4 x 8 min threshold" at FTP 260, 9 steps, 60 min: a 10 min warm-up ramp, four
   8 min threshold steps with 4 min recoveries between them, a 6 min cool-down ramp. */
static cc_workout_t plan_wo;
static const char plan_name[] = "4 x 8 min threshold";
static void plan_base(ui_model_t *m, int step, uint32_t elapsed)
{
    ui_model_demo(m);
    cc_workout_t *p = &plan_wo;
    memset(p, 0, sizeof *p);
    set_str(p->name, sizeof p->name, plan_name);
    int n = 0;
    p->steps[n++] = (cc_step_t){600, 500, 750, 1, 0, 0, 0, "Warm up"};
    for (int i = 0; i < 4; i++) {
        p->steps[n++] = (cc_step_t){480, 950, 1000, 0, 0, (uint8_t)(i + 1), 4, "Threshold"};
        if (i < 3) p->steps[n++] = (cc_step_t){240, 500, 600, 0, 0, 0, 0, "Recover"};
    }
    p->steps[n++] = (cc_step_t){360, 600, 450, 1, 0, 0, 0, "Cool down"};
    p->nsteps = (uint8_t)n;
    for (int i = 0; i < n; i++) p->total_secs += p->steps[i].secs;
    cc_view_t *v = &m->v;
    v->wo_plan = p;
    v->workout_secs = p->total_secs;
    v->workout_steps = p->nsteps;
    set_str(v->workout_name, sizeof v->workout_name, plan_name); /* not p->name: GCC 14 cannot bound it (stringop-truncation) */
    cc_wo_view_t *w = &v->wo;
    const cc_step_t *s = &p->steps[step];
    w->loaded = 1; w->step = step; w->nsteps = p->nsteps; w->label = s->label;
    w->step_secs = s->secs; w->elapsed_s = elapsed; w->remaining_s = s->secs - elapsed;
    int32_t pc = s->ramp ? cc_ramp_p10(s->p0, s->p1, s->secs, (int32_t)elapsed) : -1;
    if (s->ramp) { w->lo_w = w->hi_w = (pc * 260 + 500) / 1000; w->target_zone = cc_zone_of_p10(pc); }
    else { w->lo_w = (s->p0 * 260 + 500) / 1000; w->hi_w = (s->p1 * 260 + 500) / 1000; w->target_zone = cc_zone_of_p10((s->p0 + s->p1) / 2); }
    if (step + 1 < p->nsteps) {
        const cc_step_t *nx = &p->steps[step + 1];
        w->has_next = 1; w->next_label = nx->label; w->next_secs = nx->secs;
        w->next_lo_w = (nx->p0 * 260 + 500) / 1000; w->next_hi_w = (nx->p1 * 260 + 500) / 1000;
        if (nx->ramp) w->next_hi_w = w->next_lo_w; /* a ramp shows where it starts */
        w->next_zone = cc_zone_of_p10(nx->ramp ? nx->p0 : (nx->p0 + nx->p1) / 2);
    }
}
static void f_plan_mid(ui_model_t *m) { plan_base(m, 3, 199); }
static void f_plan_ramp(ui_model_t *m) { plan_base(m, 0, 300); }
static void f_plan_last(ui_model_t *m) { plan_base(m, 8, 120); }
static void f_plan_done(ui_model_t *m)
{
    plan_base(m, 8, 360);
    m->v.wo.complete = 1; m->v.wo.remaining_s = 0; m->v.wo.has_next = 0;
}

/* Trainer page (QUESTIONS Q57): Main, Trainer, Climb in the ring */
static void trainer_base(ui_model_t *m)
{
    ui_model_demo(m);
    cc_view_t *v = &m->v;
    v->ring_n = 3;
    v->ring[0] = CC_PAGE_MAIN; v->ring[1] = CC_PAGE_TRAINER; v->ring[2] = CC_PAGE_CLIMB;
    v->trainer.state = CC_SENS_OK; v->trainer.linked = 1; v->trainer.control = 1;
    v->trainer.mode = CC_TRAINER_MODE_SIM;
    v->trainer.gear = 14; v->trainer.n_gears = 24; v->trainer.ratio_x100 = 303;
    v->trainer.grade_x10 = 12;
    v->trainer.power_ok = 1; v->trainer.power = 212;
    v->trainer.cad_ok = 1; v->trainer.cad = 88;
    v->trainer.speed_ok = 1; v->trainer.speed_mms = 8890;
}
static void f_trn_sim(ui_model_t *m) { trainer_base(m); }
static void f_trn_max(ui_model_t *m)
{
    trainer_base(m);
    m->v.trainer.gear = 24; m->v.trainer.ratio_x100 = 549; m->v.trainer.sat = 1; m->v.trainer.grade_x10 = 160;
}
static void f_trn_erg(ui_model_t *m)
{
    trainer_base(m);
    m->v.trainer.mode = CC_TRAINER_MODE_ERG; m->v.trainer.erg_w = 265; m->v.trainer.erg_offset_w = 5;
}
static void f_trn_search(ui_model_t *m)
{
    trainer_base(m);
    m->v.trainer.state = CC_SENS_SEARCHING; m->v.trainer.linked = 0; m->v.trainer.control = 0;
    m->v.trainer.power_ok = m->v.trainer.cad_ok = m->v.trainer.speed_ok = 0;
}

static void f_climb(ui_model_t *m)
{
    ui_model_demo(m);
    cc_view_t *v = &m->v;
    v->grad_ok = 1; v->grad_x10 = 74; v->steep = 1;
    cc_nav_view_t *n = &v->nav;
    n->loaded = 1; n->have_pos = 1; n->climb_show = 1; n->on_climb = 1; n->climb_idx = 0;
    n->climb_dist_left_m = 1800; n->climb_ascent_left_m = 126;
    set_str(n->climb_summary, sizeof n->climb_summary, "3.4 km \xC2\xB7 212 m climb");
    static const float e[] = {10, 11.5f, 15, 22, 29.5f, 37, 45, 52, 58};
    memcpy(m->climb_prof, e, sizeof e);
    m->climb_prof_n = 9;
    m->climb_pos = 105.0f / 224.0f;
}

/* One of the rider's own climbs under way (QUESTIONS Q61) */
static void seg_base(ui_model_t *m, int kind, const char *name, int gap_ok, int32_t gap)
{
    f_climb(m);
    cc_view_t *v = &m->v;
    v->seg.count = 3; v->seg.active = 1; v->seg.kind = kind;
    set_str(v->seg.name, sizeof v->seg.name, name);
    v->seg.length_m = 2100; v->seg.pos_m = 900; v->seg.dist_left_m = 1200;
    v->seg.ele_ok = 1; v->seg.ascent_m = 95; v->seg.ascent_left_m = 58; v->seg.elapsed_s = 214;
    v->seg.best_ok = gap_ok; v->seg.best_s = 522;
    v->seg.gap_ok = gap_ok; v->seg.gap_s = gap;
    static const float e[24] = {20, 21, 24, 30, 38, 44, 47, 46, 45, 50, 58, 66, 72, 75, 80, 88, 94, 98, 99, 101, 106, 110, 113, 115};
    memcpy(v->seg.prof, e, sizeof e);
    v->seg.prof_n = 24; v->seg.prof_pos = 0.43f;
}
static void f_seg_ahead(ui_model_t *m) { seg_base(m, 1, "Greenmount Hill", 1, -12); }
static void f_seg_behind(ui_model_t *m) { seg_base(m, 1, "Kalamunda Rd to the lookout car park", 1, 65); }
static void f_seg_nobest(ui_model_t *m) { seg_base(m, 1, "Greenmount Hill", 0, 0); }
static void f_seg_flat(ui_model_t *m)
{
    seg_base(m, 2, "Riverside Dr sprint", 1, 3);
    for (int i = 0; i < 24; i++) m->v.seg.prof[i] = 4.0f + (float)(i % 3) * 0.4f;
    m->v.seg.ascent_m = m->v.seg.ascent_left_m = 2;
    m->v.grad_x10 = 3; m->v.steep = 0;
}
static void f_seg_noele(ui_model_t *m)
{
    seg_base(m, 2, "Riverside Dr sprint", 1, -754);
    m->v.seg.ele_ok = 0; m->v.seg.prof_n = 0; m->v.seg.length_m = 12400; m->v.seg.dist_left_m = 11300;
}

/* Forecast wind (QUESTIONS Q62): rel_deg is where it comes from, clockwise from straight ahead */
static void wind(ui_model_t *m, int rel_deg, int32_t head, int32_t gust)
{
    m->v.wind.ok = m->v.wind.rel_ok = 1;
    m->v.wind.rel_deg = rel_deg;
    m->v.wind.head_x10 = head;
    m->v.wind.speed_x10 = head < 0 ? -head : head;
    m->v.wind.gust_x10 = gust;
}
static void f_main_headwind(ui_model_t *m) { ui_model_demo(m); wind(m, 10, 232, 340); }
static void f_main_tailwind(ui_model_t *m) { ui_model_demo(m); wind(m, 180, -180, 260); }
static void f_main_crosswind(ui_model_t *m) { ui_model_demo(m); wind(m, 90, 0, 310); }
static void f_main_quartering(ui_model_t *m) { ui_model_demo(m); wind(m, 315, 140, 310); }

static void nav_base(ui_model_t *m, uint32_t to_turn)
{
    ui_model_demo(m);
    cc_nav_view_t *n = &m->v.nav;
    n->loaded = 1; n->have_pos = 1; n->turn_idx = 1; n->turn_type = CC_TURN_RIGHT; n->dist_to_turn_m = to_turn;
    set_str(n->instr, sizeof n->instr, "Turn right \xC2\xB7 Main St");
    n->dist_left_m = 18400; n->eta_valid = 1; n->eta_s = 52 * 60;
    float need = 1.5f * (float)to_turn * 240.0f / 95.0f;
    static const uint32_t sc[] = {100, 200, 400, 800, 1600, 3200};
    n->map_scale_m = 3200;
    for (int i = 0; i < 6; i++) if ((float)sc[i] >= (need < 200 ? 200 : need)) { n->map_scale_m = sc[i]; break; }
    m->v.speed_mms = 6833;
    /* the route: up from behind the rider, a right turn ahead, then east */
    int k = 0;
    for (float y = -400; y <= (float)to_turn; y += 50) { m->map_x[k] = 0; m->map_y[k++] = y; }
    m->map_x[k] = 0; m->map_y[k++] = (float)to_turn;
    for (float x = 50; x <= 2000; x += 100) { m->map_x[k] = x; m->map_y[k++] = (float)to_turn; }
    m->map_n = k;
    m->map_ridden = 8;
    m->course_deg = 0;
}
static void f_nav_on(ui_model_t *m) { nav_base(m, 250); }
static void f_nav_headwind(ui_model_t *m) { nav_base(m, 250); wind(m, 0, 232, 340); }
static void f_nav_tailwind(ui_model_t *m) { nav_base(m, 50); wind(m, 225, -127, 280); }
static void f_nav_crosswind(ui_model_t *m) { nav_base(m, 250); wind(m, 270, 0, 455); }
static void f_nav_turn(ui_model_t *m) { nav_base(m, 50); }
static void f_nav_off(ui_model_t *m)
{
    nav_base(m, 250);
    m->v.nav.off_route = 1;
    m->v.nav.dist_to_route_m = 120;
    for (int i = 0; i < m->map_n; i++) m->map_x[i] -= 120; /* the route is 120 m west */
}

/* ------------------------------------------------------------------ alerts */
static void alert(ui_model_t *m, cc_alert_id_t id, cc_alert_style_t st, uint32_t acc, const char *t, const char *s,
                  const char *r)
{
    ui_model_demo(m);
    cc_banner_t *b = &m->v.banner;
    b->id = id; b->style = st; b->accent_rgb = acc;
    set_str(b->title, sizeof b->title, t);
    set_str(b->sub, sizeof b->sub, s);
    set_str(b->right, sizeof b->right, r);
}
static void f_al_next(ui_model_t *m)
{
    alert(m, CC_AL_NEXTSTEP, CC_AL_STYLE_PANEL, cc_zone_rgb[1], "NEXT \xC2\xB7 RECOVER", "136\xE2\x80\x93" "150 W for 4:00", "5 s");
}
static void f_al_lap(ui_model_t *m) { alert(m, CC_AL_LAP, CC_AL_STYLE_PANEL, C_TEXT, "LAP 3", "5:12 \xC2\xB7 2.4 km", ""); }
static void f_al_drink(ui_model_t *m) { alert(m, CC_AL_FUEL, CC_AL_STYLE_PANEL, C_TEXT, "DRINK", "15 min since the last one", ""); }
static void f_al_fuel(ui_model_t *m) { alert(m, CC_AL_FUEL, CC_AL_STYLE_PANEL, C_TEXT, "EAT AND DRINK", "300 kJ \xC2\xB7 15 min", ""); }
static void f_al_complete(ui_model_t *m) { alert(m, CC_AL_COMPLETE, CC_AL_STYLE_GREEN, C_GREEN, "WORKOUT COMPLETE", "4 x 8 min threshold", ""); }
static void f_al_power(ui_model_t *m)
{
    alert(m, CC_AL_POWERLOST, CC_AL_STYLE_RED, C_RED, "POWER METER LOST", "Trying to reconnect", "");
    m->v.power3_ok = 0; m->v.zone = 0; m->v.cad_ok = 0; m->v.power_state = CC_SENS_LOST;
}
static void f_al_gps(ui_model_t *m) { alert(m, CC_AL_GPSLOST, CC_AL_STYLE_YELLOW, C_YELLOW, "GPS SIGNAL LOST", "No speed or distance", ""); }
static void f_al_batt(ui_model_t *m)
{
    alert(m, CC_AL_LOWBATT, CC_AL_STYLE_ORANGE, C_ORANGE, "LOW BATTERY 15%", "Recording continues", "");
    m->v.battery_pct = 15;
}
static void f_al_segstart(ui_model_t *m)
{
    alert(m, CC_AL_SEGSTART, CC_AL_STYLE_PANEL, C_TEXT, "GREENMOUNT HILL", "2.1 km \xC2\xB7 95 m \xC2\xB7 4.5 %", "8:42");
}
static void f_al_segstart_flat(ui_model_t *m)
{
    alert(m, CC_AL_SEGSTART, CC_AL_STYLE_PANEL, C_TEXT, "KALAMUNDA RD TO THE LOOKOUT C", "2.1 km", "");
}
static void f_al_segfaster(ui_model_t *m)
{
    alert(m, CC_AL_SEGDONE, CC_AL_STYLE_GREEN, C_GREEN, "8:30", "12 s faster \xC2\xB7 GREENMOUNT HILL", "");
}
static void f_al_segslower(ui_model_t *m)
{
    alert(m, CC_AL_SEGDONE, CC_AL_STYLE_PANEL, C_TEXT, "8:47", "5 s slower \xC2\xB7 GREENMOUNT HILL", "");
}
static void f_al_hold(ui_model_t *m)
{
    ui_model_demo(m);
    m->v.hold.active = 1; m->v.hold.side = CC_BTN_R; m->v.hold.elapsed_ms = 600;
}

/* ------------------------------------------------------------------ menus */
static void f_list(ui_model_t *m) { ui_model_demo(m); m->v.state = CC_RS_READY; }

static void f_wo_detail(ui_model_t *m)
{
    f_list(m);
    cc_workout_t *w = &m->detail_wo;
    set_str(w->name, sizeof w->name, "4 x 8 min threshold");
    w->nsteps = 10;
    w->total_secs = 4080;
    cc_step_t wu = {600, 500, 700, 1, 0, 0, 0, "Warm up"};
    w->steps[0] = wu;
    for (int i = 0; i < 4; i++) {
        cc_step_t th = {480, 950, 1000, 0, 0, (uint8_t)(i + 1), 4, "Threshold"};
        cc_step_t rc = {240, 450, 550, 0, 0, (uint8_t)(i + 1), 4, "Recover"};
        w->steps[1 + 2 * i] = th;
        w->steps[2 + 2 * i] = rc;
    }
    cc_step_t cd = {600, 550, 400, 1, 0, 0, 0, "Cool down"};
    w->steps[9] = cd;
}

static void f_ready(ui_model_t *m) { f_list(m); }
static void f_ready_search(ui_model_t *m)
{
    f_list(m);
    m->v.gps_fix = 0;
    m->v.power_state = CC_SENS_SEARCHING;
}
static void f_sensors(ui_model_t *m) { f_list(m); m->v.hr_state = CC_SENS_SEARCHING; }
static void f_add(ui_model_t *m)
{
    f_list(m);
    m->scanning = 1;
    ui_scan_item_t s[3] = {{"PM500", "7C2E", 1, 3, {0x2E, 0x7C}, 0}, {"PM500", "90D1", 1, 1, {0xD1, 0x90}, 0},
                           {"Sensor", "41B9", 2, 2, {0xB9, 0x41}, 0}};
    memcpy(m->scan, s, sizeof s);
    m->n_scan = 3;
}
static void pm(ui_model_t *m, ui_cal_state_t c) { f_list(m); m->cal = c; }
static void f_pm_idle(ui_model_t *m) { pm(m, UI_CAL_IDLE); }
static void f_pm_cal(ui_model_t *m) { pm(m, UI_CAL_RUNNING); }
static void f_pm_done(ui_model_t *m) { pm(m, UI_CAL_DONE); }
static void f_pm_failed(ui_model_t *m) { pm(m, UI_CAL_FAILED); }
static void f_prof(ui_model_t *m) { f_list(m); m->ftp_edit = 260; }
static void f_prof_ch(ui_model_t *m) { f_list(m); m->ftp_edit = 265; }

static void f_route_detail(ui_model_t *m)
{
    f_list(m);
    static const float km[] = {0, 6, 8, 9.5f, 12, 18, 24, 27, 29, 34, 38.4f};
    static const float el[] = {20, 22, 25, 85, 60, 35, 30, 175, 140, 40, 20};
    m->detail_route = 0;
    m->detail_prof_n = 96;
    m->detail_prof_len_m = 38400;
    for (int i = 0; i < 96; i++) {
        float d = 38.4f * (float)i / 95.0f;
        int k = 0;
        while (k < 9 && km[k + 1] < d) k++;
        float f = (d - km[k]) / (km[k + 1] - km[k]);
        m->detail_prof[i] = (int16_t)((el[k] + f * (el[k + 1] - el[k])) * 10.0f);
    }
    m->detail_n_climbs = 2;
    m->detail_climbs[0].start_m = 8000; m->detail_climbs[0].len_m = 1500;
    m->detail_climbs[1].start_m = 24000; m->detail_climbs[1].len_m = 3000;
}

static void summary(ui_model_t *m, int up)
{
    f_list(m);
    m->summary_ride = m->rides[0];
    m->summary.timer_s = 6492; m->summary.distance_m = 42300;
    m->summary.has_power = 1; m->summary.avg_power = 214;
    m->summary.has_hr = 1; m->summary.avg_hr = 148;
    m->summary.ascent_m = 312; m->summary.has_ascent = 1; m->summary.avg_speed_mms = 6528;
    m->summary_uploaded = up;
}
/* Page 2 (QUESTIONS Q58): ride load, and the score of a workout ride. */
static void summary_load(ui_model_t *m, int score)
{
    summary(m, 1);
    m->summary_page = 1;
    m->summary.has_np = 1; m->summary.np = 231; m->summary.work_kj = 1389;
    m->summary.max_power = 612; m->summary.max_hr = 176;
    m->summary_ftp = 260;
    m->summary_has_score = score >= 0;
    m->summary_score = (uint8_t)(score >= 0 ? score : 0);
}
static void f_sum_load(ui_model_t *m) { summary_load(m, 82); }
static void f_sum_noscore(ui_model_t *m) { summary_load(m, -1); }
static void f_sum_old(ui_model_t *m) /* a ride saved before Q58: its maxima are known, the load is not */
{
    summary(m, 1);
    m->summary_page = 1;
    m->summary.max_power = 612; m->summary.max_hr = 176;
}
static void f_sum_wait(ui_model_t *m) { summary(m, 0); }
static void f_sum_up(ui_model_t *m) { summary(m, 1); }

static void f_paused(ui_model_t *m) { ui_model_demo(m); m->v.state = CC_RS_PAUSED; m->paused_s = 42; }
static void f_paused_auto(ui_model_t *m) { f_paused(m); m->v.pause_auto = 1; m->paused_s = 15; }
static void f_pmenu(ui_model_t *m) { ui_model_demo(m); m->v.state = CC_RS_PAUSE_MENU; m->v.focus = CC_PM_RESUME; }
static void confirm(ui_model_t *m, ui_confirm_kind_t k)
{
    ui_model_demo(m);
    m->confirm = k;
    m->v.state = k == UI_CONFIRM_DISCARD ? CC_RS_CONFIRM_DISCARD : CC_RS_READY;
    m->v.focus = CC_CF_KEEP;
}
static void f_cf_discard(ui_model_t *m) { confirm(m, UI_CONFIRM_DISCARD); }
static void f_cf_sensor(ui_model_t *m) { confirm(m, UI_CONFIRM_FORGET_SENSOR); }
static void f_cf_phone(ui_model_t *m) { confirm(m, UI_CONFIRM_FORGET_PHONE); }
static void empty(ui_model_t *m, ui_empty_kind_t k) { ui_model_demo(m); m->empty = k; }
static void f_e_wo(ui_model_t *m) { empty(m, UI_EMPTY_NOWORKOUT); }
static void f_e_rt(ui_model_t *m) { empty(m, UI_EMPTY_NOROUTE); }
static void f_e_gps(ui_model_t *m) { empty(m, UI_EMPTY_GPSWAIT); }
static void f_hr(ui_model_t *m) { f_list(m); m->hr_live = 138; m->hr_bars = 3; }
static void f_hr_search(ui_model_t *m) { f_list(m); m->v.hr_state = CC_SENS_SEARCHING; }
static void f_ph(ui_model_t *m) { f_list(m); }
static void f_ph_pair(ui_model_t *m) { f_list(m); m->phone = UI_PHONE_PAIRING; m->passkey = 482916; m->v.phone_connected = 0; }
static void f_ph_none(ui_model_t *m) { f_list(m); m->phone = UI_PHONE_NOT_PAIRED; m->v.phone_connected = 0; }
static void f_settings(ui_model_t *m) { f_list(m); }
static void f_settings_alerts(ui_model_t *m) { f_list(m); m->scroll = 4; m->focus = 4; }

/* ------------------------------------------------------------------ heart-rate graph (not a board) */
/* A threshold interval and its recovery, at second s of the last 5 min (0 oldest): integers only, so
   every run draws the same picture. */
static int hrg_demo_bpm(int s)
{
    int v;
    if (s < 60) v = 128 + s / 6;                         /* end of a recovery, drifting up */
    else if (s < 200) v = 138 + (s - 60) * 20 / 140;     /* on the interval: 138 to 158 */
    else if (s < 250) v = 158 - (s - 200) * 26 / 50;     /* easy: back down to 132 */
    else v = 132 + (s - 250) * 20 / 50;                  /* the next interval starting */
    return v + (s / 4) % 3 - 1;                          /* a little beat-to-beat wobble */
}

static void hrg_fill(ui_model_t *m, int secs, int gap_a, int gap_b, int gap_c, int gap_d)
{
    cc_hrhist_reset(&m->v.hr_hist);
    for (int s = CC_HRHIST_N - secs; s < CC_HRHIST_N; s++) {
        int gap = (s >= gap_a && s < gap_b) || (s >= gap_c && s < gap_d);
        cc_hrhist_push(&m->v.hr_hist, !gap, hrg_demo_bpm(s));
    }
    int now = cc_hrhist_at(&m->v.hr_hist, 0);
    m->v.hr_ok = now > 0;
    m->v.hr = now > 0 ? now : 0;
}

static void f_hrg_data(ui_model_t *m) { ui_model_demo(m); hrg_fill(m, CC_HRHIST_N, 0, 0, 0, 0); }
/* The ride began 3:40 ago, and the strap dropped out twice (20 s and 6 s) */
static void f_hrg_gaps(ui_model_t *m) { ui_model_demo(m); hrg_fill(m, 220, 150, 170, 231, 237); }
/* The strap went quiet 30 s ago: the line stops and the reading is "--" */
static void f_hrg_lost(ui_model_t *m)
{
    ui_model_demo(m);
    hrg_fill(m, CC_HRHIST_N, CC_HRHIST_N - 30, CC_HRHIST_N, 0, 0);
    m->v.hr_state = CC_SENS_LOST;
}
/* Heart-rate zones (QUESTIONS Q47): max HR 185, so Z2 from 111, Z3 from 130, Z4 from 148, Z5 from 167 */
static void hr_zones_on(ui_model_t *m)
{
    m->v.max_hr = 185;
    m->v.hr_zone = m->v.hr_ok ? cc_zone_of_hr(m->v.hr, m->v.max_hr) : 0;
}
static void f_hrg_zones(ui_model_t *m) { f_hrg_data(m); hr_zones_on(m); }
static void f_hrg_zones_gaps(ui_model_t *m) { f_hrg_gaps(m); hr_zones_on(m); }
static void f_main_hrz(ui_model_t *m) { ui_model_demo(m); hr_zones_on(m); } /* 152 bpm: Z4 */
static void f_pmenu_set(ui_model_t *m) { f_list(m); m->v.max_hr = 185; }
static void f_pmenu_off(ui_model_t *m) { f_list(m); m->v.max_hr = 0; m->focus = 1; }
static void f_maxhr_same(ui_model_t *m) { f_list(m); m->v.max_hr = 185; m->maxhr_edit = 185; }
static void f_maxhr_ch(ui_model_t *m) { f_list(m); m->v.max_hr = 185; m->maxhr_edit = 190; m->focus = 3; }
static void f_maxhr_off(ui_model_t *m) { f_list(m); m->v.max_hr = 0; m->maxhr_edit = 0; }
static void f_maxhr_to_off(ui_model_t *m) { f_list(m); m->v.max_hr = 185; m->maxhr_edit = 0; m->focus = 1; }

/* The other metric graphs (QUESTIONS Q54). Five minutes of a threshold interval: two 2 min efforts at
   ~255 W / 92 rpm with a 1 min easy spin between them, a short sprint at the end. Speed is outdoors. */
static int32_t mg_power(int s)
{
    int32_t base = (s % 7) * 4 - 12;                        /* a little ripple */
    if (s < 120) return 250 + base;
    if (s < 180) return 140 + base;
    if (s < 285) return 258 + base;
    return 520 + (s - 285) * 25;                           /* the sprint */
}
static int32_t mg_cad(int s) { return s >= 120 && s < 180 ? 84 + (s % 5) : s < 285 ? 91 + (s % 4) : 108 + (s % 6); }
static int32_t mg_speed(int s) { return (s >= 120 && s < 180 ? 285 : s < 285 ? 336 : 405) + (s % 9) - 4; } /* tenths */

static void mg_fill(ui_model_t *m, ui_graph_t g, int speed_ok)
{
    ui_model_demo(m);
    m->graph = g;
    cc_view_t *v = &m->v;
    for (int c = 0; c < CC_MH_COUNT; c++) cc_mhist_reset(&v->m_hist[c]);
    for (int s = 0; s < CC_MHIST_N; s++) {
        cc_mhist_push(&v->m_hist[CC_MH_POWER], 1, mg_power(s));
        cc_mhist_push(&v->m_hist[CC_MH_CADENCE], 1, mg_cad(s));
        cc_mhist_push(&v->m_hist[CC_MH_SPEED], speed_ok, mg_speed(s));
    }
    v->power3 = cc_mhist_at(&v->m_hist[CC_MH_POWER], 0);
    v->zone = cc_zone_of_power(v->power3, v->ftp);
    v->cad = cc_mhist_at(&v->m_hist[CC_MH_CADENCE], 0);
    v->speed_ok = speed_ok;
    v->speed_mms = speed_ok ? (uint32_t)(mg_speed(CC_MHIST_N - 1) * 1000 / 36) : 0;
}
static void f_mg_power(ui_model_t *m) { mg_fill(m, UI_GRAPH_POWER, 1); }
static void f_mg_cad(ui_model_t *m) { mg_fill(m, UI_GRAPH_CADENCE, 1); }
static void f_mg_speed(ui_model_t *m) { mg_fill(m, UI_GRAPH_SPEED, 1); }
static void f_mg_speed_mi(ui_model_t *m) { mg_fill(m, UI_GRAPH_SPEED, 1); m->v.settings.units = CC_UNITS_MI; }
/* Indoors on the trainer: no GPS, so no speed */
static void f_mg_speed_none(ui_model_t *m) { mg_fill(m, UI_GRAPH_SPEED, 0); }
/* No power meter paired */
static void f_mg_power_none(ui_model_t *m)
{
    mg_fill(m, UI_GRAPH_POWER, 1);
    cc_mhist_reset(&m->v.m_hist[CC_MH_POWER]);
    for (int i = 0; i < 95; i++) cc_mhist_push(&m->v.m_hist[CC_MH_POWER], 0, 0);
    m->v.power3_ok = 0; m->v.zone = 0;
    m->v.power_state = CC_SENS_OFF;
}

/* No strap paired: nothing recorded */
static void f_hrg_empty(ui_model_t *m)
{
    ui_model_demo(m);
    cc_hrhist_reset(&m->v.hr_hist);
    for (int i = 0; i < 95; i++) cc_hrhist_push(&m->v.hr_hist, 0, 0);
    m->v.hr_ok = 0;
    m->v.hr = 0;
    m->v.hr_state = CC_SENS_OFF;
    m->hr_paired = 0;
}

const ui_scenario_t ui_scenarios[] = {
    {"Main", "only", SCR_MAIN, f_main},
    {"Workout", "inrange", SCR_WORKOUT, f_wo_in},
    {"Workout", "high", SCR_WORKOUT, f_wo_high},
    {"Workout", "low", SCR_WORKOUT, f_wo_low},
    {"Plan", "running", SCR_PLAN, f_plan_mid},
    {"Plan", "ramp", SCR_PLAN, f_plan_ramp},
    {"Plan", "laststep", SCR_PLAN, f_plan_last},
    {"Plan", "complete", SCR_PLAN, f_plan_done},
    {"Trainer", "sim", SCR_TRAINER, f_trn_sim},
    {"Trainer", "max", SCR_TRAINER, f_trn_max},
    {"Trainer", "erg", SCR_TRAINER, f_trn_erg},
    {"Trainer", "searching", SCR_TRAINER, f_trn_search},
    {"Climb", "only", SCR_CLIMB, f_climb},
    {"Nav", "ontrack", SCR_NAV, f_nav_on},
    {"Nav", "turn", SCR_NAV, f_nav_turn},
    {"Nav", "reroute", SCR_NAV, f_nav_off},
    /* the rider's own segments and the forecast wind (QUESTIONS Q61, Q62); not mockup boards */
    {"Climb", "segahead", SCR_CLIMB, f_seg_ahead},
    {"Climb", "segbehind", SCR_CLIMB, f_seg_behind},
    {"Climb", "segnobest", SCR_CLIMB, f_seg_nobest},
    {"Climb", "segflat", SCR_CLIMB, f_seg_flat},
    {"Climb", "segnoele", SCR_CLIMB, f_seg_noele},
    {"Main", "headwind", SCR_MAIN, f_main_headwind},
    {"Main", "tailwind", SCR_MAIN, f_main_tailwind},
    {"Main", "crosswind", SCR_MAIN, f_main_crosswind},
    {"Main", "quartering", SCR_MAIN, f_main_quartering},
    {"Nav", "headwind", SCR_NAV, f_nav_headwind},
    {"Nav", "tailwind", SCR_NAV, f_nav_tailwind},
    {"Nav", "crosswind", SCR_NAV, f_nav_crosswind},
    {"Alerts", "segstart", SCR_ALERTS, f_al_segstart},
    {"Alerts", "segstartflat", SCR_ALERTS, f_al_segstart_flat},
    {"Alerts", "segfaster", SCR_ALERTS, f_al_segfaster},
    {"Alerts", "segslower", SCR_ALERTS, f_al_segslower},
    {"Workouts", "only", SCR_WORKOUTS, f_list},
    {"WorkoutDetail", "only", SCR_WORKOUT_DETAIL, f_wo_detail},
    {"Ready", "ready", SCR_READY, f_ready},
    {"Ready", "searching", SCR_READY, f_ready_search},
    {"Menu", "only", SCR_MENU, f_list},
    {"Sensors", "only", SCR_SENSORS, f_sensors},
    {"AddSensor", "only", SCR_ADD_SENSOR, f_add},
    {"PowerMeter", "idle", SCR_POWER_METER, f_pm_idle},
    {"PowerMeter", "calibrating", SCR_POWER_METER, f_pm_cal},
    {"PowerMeter", "done", SCR_POWER_METER, f_pm_done},
    {"PowerMeter", "failed", SCR_POWER_METER, f_pm_failed},
    {"Profile", "unchanged", SCR_PROFILE, f_prof},
    {"Profile", "changed", SCR_PROFILE, f_prof_ch},
    {"Routes", "only", SCR_ROUTES, f_list},
    {"RouteDetail", "only", SCR_ROUTE_DETAIL, f_route_detail},
    {"History", "only", SCR_HISTORY, f_list},
    {"Summary", "waiting", SCR_SUMMARY, f_sum_wait},
    {"Summary", "uploaded", SCR_SUMMARY, f_sum_up},
    {"Paused", "manual", SCR_PAUSED, f_paused},
    {"Paused", "auto", SCR_PAUSED, f_paused_auto},
    {"PauseMenu", "only", SCR_PAUSE_MENU, f_pmenu},
    {"Confirm", "discard", SCR_CONFIRM, f_cf_discard},
    {"Confirm", "forgetsensor", SCR_CONFIRM, f_cf_sensor},
    {"Confirm", "forgetphone", SCR_CONFIRM, f_cf_phone},
    {"Alerts", "nextstep", SCR_ALERTS, f_al_next},
    {"Alerts", "lap", SCR_ALERTS, f_al_lap},
    {"Alerts", "complete", SCR_ALERTS, f_al_complete},
    {"Alerts", "powerlost", SCR_ALERTS, f_al_power},
    {"Alerts", "gpslost", SCR_ALERTS, f_al_gps},
    {"Alerts", "lowbatt", SCR_ALERTS, f_al_batt},
    {"Alerts", "holdpause", SCR_ALERTS, f_al_hold},
    {"Empty", "noworkout", SCR_EMPTY, f_e_wo},
    {"Empty", "noroute", SCR_EMPTY, f_e_rt},
    {"Empty", "gpswait", SCR_EMPTY, f_e_gps},
    {"HeartRate", "connected", SCR_HEART_RATE, f_hr},
    {"HeartRate", "searching", SCR_HEART_RATE, f_hr_search},
    {"Phone", "connected", SCR_PHONE, f_ph},
    {"Phone", "pairing", SCR_PHONE, f_ph_pair},
    {"Phone", "notpaired", SCR_PHONE, f_ph_none},
    {"Settings", "only", SCR_SETTINGS, f_settings},
    {"Settings", "alerts", SCR_SETTINGS, f_settings_alerts}, /* Q59, Q60; not on the board */
    {"Summary", "load", SCR_SUMMARY, f_sum_load},             /* page 2 (Q58) */
    {"Summary", "loadnoscore", SCR_SUMMARY, f_sum_noscore},
    {"Summary", "loadold", SCR_SUMMARY, f_sum_old},
    {"Alerts", "drink", SCR_ALERTS, f_al_drink},
    {"Alerts", "fuel", SCR_ALERTS, f_al_fuel},
    {"HrGraph", "data", SCR_HR_GRAPH, f_hrg_data},
    {"HrGraph", "gaps", SCR_HR_GRAPH, f_hrg_gaps},
    {"HrGraph", "lost", SCR_HR_GRAPH, f_hrg_lost},
    {"HrGraph", "empty", SCR_HR_GRAPH, f_hrg_empty},
    /* the other metrics (QUESTIONS Q54) */
    {"HrGraph", "power", SCR_HR_GRAPH, f_mg_power},
    {"HrGraph", "cadence", SCR_HR_GRAPH, f_mg_cad},
    {"HrGraph", "speed", SCR_HR_GRAPH, f_mg_speed},
    {"HrGraph", "speedmi", SCR_HR_GRAPH, f_mg_speed_mi},
    {"HrGraph", "speednone", SCR_HR_GRAPH, f_mg_speed_none},
    {"HrGraph", "powernone", SCR_HR_GRAPH, f_mg_power_none},
    /* heart-rate zones (QUESTIONS Q47); not mockup boards */
    {"HrGraph", "zones", SCR_HR_GRAPH, f_hrg_zones},
    {"HrGraph", "zonesgaps", SCR_HR_GRAPH, f_hrg_zones_gaps},
    {"Main", "hrzones", SCR_MAIN, f_main_hrz},
    {"ProfileMenu", "set", SCR_PROFILE_MENU, f_pmenu_set},
    {"ProfileMenu", "off", SCR_PROFILE_MENU, f_pmenu_off},
    {"MaxHr", "unchanged", SCR_MAX_HR, f_maxhr_same},
    {"MaxHr", "changed", SCR_MAX_HR, f_maxhr_ch},
    {"MaxHr", "off", SCR_MAX_HR, f_maxhr_off},
    {"MaxHr", "turnoff", SCR_MAX_HR, f_maxhr_to_off},
};
const int ui_n_scenarios = (int)(sizeof ui_scenarios / sizeof ui_scenarios[0]);
