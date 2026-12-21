/* core.h: the unit's single-threaded, event-driven core (brief 2). One task owns it: cc_tick at 10 Hz
 * or faster plus the event functions below. The UI reads cc_view() and sends commands back; it holds
 * screen navigation but never ride state. No heap after cc_init. */
#ifndef CC700_CORE_H
#define CC700_CORE_H

#include <stdint.h>

#include "cc700/alerts.h"
#include "cc700/altitude.h"
#include "cc700/fit.h"
#include "cc700/hrhist.h"
#include "cc700/mhist.h"
#include "cc700/link.h"
#include "cc700/nav.h"
#include "cc700/sensors.h"
#include "cc700/settings.h"
#include "cc700/store.h"
#include "cc700/trainer.h"
#include "cc700/workout.h"
#include "hal_fs.h"
#include "hal_gnss.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CC_RS_READY,
    CC_RS_RECORDING,
    CC_RS_PAUSED,
    CC_RS_PAUSE_MENU,
    CC_RS_CONFIRM_DISCARD,
    CC_RS_SAVING,
    CC_RS_SUMMARY,
} cc_ride_state_t;

typedef enum { CC_BTN_L, CC_BTN_R, CC_BTN_PWR, CC_BTN_N } cc_btn_t;

/* A button gesture the core leaves to the UI (menus, page changes, blanking). */
typedef struct {
    cc_btn_t btn;
    int hold;
} cc_gesture_t;

/* CC_PAGE_PLAN: where you are in the workout (Daniel's test ride, 5 December 2026; QUESTIONS Q53). It
   follows Workout in the ring and is there only when a workout is loaded. */
/* CC_PAGE_TRAINER: the smart trainer's page (docs/TRAINER.md; QUESTIONS Q57). It follows Main and is
   there only while a trainer is saved or linked. */
typedef enum { CC_PAGE_MAIN, CC_PAGE_WORKOUT, CC_PAGE_CLIMB, CC_PAGE_NAV, CC_PAGE_PLAN, CC_PAGE_TRAINER } cc_page_t;
#define CC_RING_MAX 6
typedef enum { CC_SENS_OFF, CC_SENS_SEARCHING, CC_SENS_OK, CC_SENS_LOST } cc_sens_state_t;
enum { CC_PM_RESUME, CC_PM_FINISH, CC_PM_DISCARD, CC_PM_N };
enum { CC_CF_KEEP, CC_CF_DISCARD, CC_CF_N };

#define CC_HOLD_BOTTOM_MS 1000u
#define CC_HOLD_POWER_MS 2000u

typedef struct {
    cc_ride_state_t state;
    int pause_auto;                  /* PAUSED by the auto-pause rule */
    int focus;                       /* pause menu row or Confirm button */
    /* timers (s) */
    uint32_t timer_s, elapsed_s, paused_s, lap_s;
    /* live values; *_ok false means "--" */
    int power3_ok, power10_ok, hr_ok, cad_ok, speed_ok;
    int32_t power3, power10, hr, cad;
    uint32_t speed_mms;
    uint32_t dist_m;
    uint32_t avg_speed_mms;
    int32_t avg_power; int avg_power_ok;
    int zone;                         /* of the 3 s power, 0 if invalid */
    int hr_zone;                      /* 1..5 of hr at max_hr (zones.h), 0 if hr invalid or max HR not set */
    int grad_ok; int32_t grad_x10; int steep;
    int alt_ok; int32_t alt_m; uint32_t ascent_m;
    /* status */
    cc_sens_state_t power_state, hr_state;
    int gps_fix, gps_lost;
    int32_t lat_e7, lon_e7;           /* last usable fix (valid while gps_fix) */
    float course_deg;
    int phone_connected;
    int battery_pct, charging;
    int utc_known;
    uint32_t utc;                     /* 0 if unknown */
    int16_t tz_min;
    /* loaded content */
    int workout_loaded;
    char workout_name[CC_WO_MAX_NAME + 1];
    uint32_t workout_secs; int workout_steps;
    cc_wo_view_t wo;
    const cc_workout_t *wo_plan;      /* the loaded workout's steps for the Plan page; NULL if none.
                                         Points into the core: read on the core's task only */
    int route_loaded;
    char route_name[CC_RT_MAX_NAME + 1];
    uint32_t route_dist_m; uint16_t route_ascent_m; uint8_t route_climbs;
    cc_nav_view_t nav;
    /* page ring */
    cc_page_t ring[CC_RING_MAX];
    int ring_n;
    /* overlays */
    cc_banner_t banner;               /* id CC_AL_NONE: none */
    struct { int active; cc_btn_t side; uint32_t elapsed_ms; } hold;
    /* finished ride (SUMMARY) */
    cc_ride_meta_t summary;
    int storage_error;
    int power_off_request;
    uint16_t ftp;
    uint16_t max_hr;                  /* bpm, CC_MAXHR_OFF (0) when not set (QUESTIONS Q47) */
    cc_settings_t settings;
    uint32_t ride_id;
    int ride_count;
    uint32_t saved_seq;               /* increments each time a ride is saved (EVENT_RIDE_SAVED) */
    uint32_t saved_ride_id;
    uint32_t bell_seq;                /* increments on each bell ring (QUESTIONS Q51); the host plays it */
    uint32_t beep_seq;                /* increments on each alert beep, already spaced CC_BEEP_GAP_MS apart
                                         (Q59); the host plays CC_ALERT_TONE once per change */
    cc_alertcfg_t alert_cfg;          /* beeps and eat/drink options (Q59, Q60) */
    /* Ride load so far (Q58) */
    int np_ok; int32_t np;
    uint32_t work_kj;
    int score_ok; int32_t score;      /* of the workout so far, over the steps ridden so far */
    /* The rider's own climb or segment in progress (Q61; docs/PROTOCOL-EXT.md 3) */
    struct {
        int count;                    /* segments on the unit */
        int active;
        int kind;                     /* 1 climb, 2 segment */
        char name[41];
        uint32_t length_m, pos_m, dist_left_m;
        int ele_ok;
        uint32_t ascent_m, ascent_left_m;
        uint32_t elapsed_s;
        int best_ok; uint32_t best_s;
        int gap_ok; int32_t gap_s;    /* negative: ahead of the best */
        float prof[24]; int prof_n;   /* elevations (m) evenly across it, for the profile strip */
        float prof_pos;               /* 0..1 */
    } seg;
    /* Forecast wind (Q62) in 0.1 km/h. ok: a forecast covers now. rel_ok: moving with a course, so
       head_x10 (+ against the rider, - behind) and rel_deg (where it comes from, clockwise from straight
       ahead, 0..359) are valid. */
    struct {
        int ok, rel_ok;
        int32_t speed_x10, gust_x10, head_x10;
        int from_deg, rel_deg;
    } wind;
    /* Heart rate over the last 5 min of this ride, one entry a second while recording or paused,
       reset at START (hrhist.h). The heart-rate graph draws it; read it with cc_hrhist_at. */
    cc_hrhist_t hr_hist;
    /* The last 5 minutes of power, cadence and speed for the metric graphs, indexed by cc_mh_chan_t
       (QUESTIONS Q54; mhist.h). Same rules as hr_hist. */
    cc_mhist_t m_hist[CC_MH_COUNT];
    /* Smart trainer (QUESTIONS Q57). state: OFF none saved, SEARCHING saved but not linked (or no
       data yet), OK linked with fresh data, LOST linked but its data stopped. */
    struct {
        cc_sens_state_t state;
        int linked;                   /* GATT set up */
        int control;                  /* control granted: targets flow */
        int mode;                     /* cc_trainer_mode_t being sent */
        int gear, n_gears;            /* virtual gear, 1-based */
        int32_t ratio_x100;           /* its ratio x 100 */
        int32_t grade_x10;            /* grade sent in simulation, 0.1 % */
        int sat;                      /* +1 at the trainer's grade ceiling, -1 at its floor, else 0 */
        int32_t erg_w, erg_offset_w;  /* ERG target being sent and the rider's trim */
        int power_ok, cad_ok, speed_ok;
        int32_t power, cad;           /* W, rpm, as the trainer reports them */
        uint32_t speed_mms;
        uint32_t rejected;            /* targets the trainer refused */
    } trainer;
} cc_view_t;

int cc_init(hal_fs_t *fs, uint32_t now_ms);
void cc_tick(uint32_t now_ms);

/* Inputs */
void cc_on_button(uint32_t now_ms, cc_btn_t b, int down);
/* How long b has been held down (ms), 0 if it is up: the UI repeats a held stepper from this. */
uint32_t cc_button_held_ms(uint32_t now_ms, cc_btn_t b);
void cc_on_power_sample(uint32_t now_ms, int32_t watts, int has_crank, uint16_t revs, uint16_t time);
void cc_on_hr_sample(uint32_t now_ms, int32_t bpm);
void cc_on_sensor_state(int kind, cc_sens_state_t st); /* kind 1 power, 2 heart rate, 3 trainer */

/* Smart trainer (FTMS, QUESTIONS Q57). The radio side (fw/main/sensors.c) binds a write-with-response
 * to the Fitness Machine Control Point, then reports the link and feeds the bytes it receives. The
 * core runs the control sequencer and the virtual gearbox. While no power meter (or strap) has been
 * heard for CC_TRAINER_DEFER_MS, the trainer's power and cadence (heart rate) feed the ride; while
 * there is no GPS fix, its speed gives the ride speed and distance and no GPS-lost alert is raised. */
void cc_trainer_bind(cc_trainer_write_fn write, void *ctx);
void cc_on_trainer_ready(uint32_t now_ms, const cc_ftms_features_t *feat, const cc_ftms_range_t *power_range);
void cc_on_trainer_lost(void);
void cc_on_trainer_ibd(uint32_t now_ms, const uint8_t *b, size_t n);    /* Indoor Bike Data */
void cc_on_trainer_cp(uint32_t now_ms, const uint8_t *b, size_t n);     /* control point indication */
void cc_on_trainer_status(uint32_t now_ms, const uint8_t *b, size_t n); /* Fitness Machine Status */
/* The rider's shift on the Trainer page: dir > 0 harder, < 0 easier (in ERG: +/- 5 W). Returns 1 if
 * the gear or offset changed. */
int cc_cmd_trainer_shift(int dir);
void cc_on_gnss(uint32_t now_ms, const hal_gnss_fix_t *fix);
void cc_on_baro(uint32_t now_ms, int32_t pa);
void cc_on_battery(int pct, int charging);
void cc_on_phone(int connected);
void cc_set_utc(uint32_t now_ms, uint32_t unix_s);
void cc_set_tz(int16_t tz_min);

/* Commands from the UI */
int cc_cmd_start(uint32_t now_ms);
void cc_cmd_pause_menu_select(uint32_t now_ms, int row);  /* touch on a pause menu row */
void cc_cmd_confirm_select(uint32_t now_ms, int button);  /* touch on a Confirm button */
void cc_cmd_summary_done(void);
/* A completed tap on a ride page while recording (ui_app tap_xy). Returns 1 if it was the second tap
 * of a double tap and rang the bell (QUESTIONS Q51); the UI should then undo the first tap's effect. */
int cc_cmd_bell_tap(uint32_t now_ms, int16_t x, int16_t y);
int cc_cmd_set_ftp(uint16_t ftp);                         /* stopped only; 0 on success */
/* Max HR for the heart-rate zones (QUESTIONS Q47): CC_MAXHR_OFF or CC_MAXHR_MIN_BPM..CC_MAXHR_MAX_BPM.
 * Stopped only; 0 on success, -1 while a ride is active, -2 out of range. Unit only: the link
 * protocol has no message for it yet. */
int cc_cmd_set_max_hr(uint16_t bpm);
int cc_cmd_settings(const cc_settings_t *s);              /* brightness, screen off, units, auto-pause */
int cc_cmd_alert_cfg(const cc_alertcfg_t *c);            /* any time; 0 on success, -2 out of range */
int cc_cmd_load_workout(const uint8_t id[8]);
int cc_cmd_load_route(const uint8_t id[8]);
void cc_cmd_unload_workout(void);
void cc_cmd_unload_route(void);
/* The host could not switch the unit off (hal_power_off returned): clears power_off_request, so the
 * rider's next power-off request is a new one the host acts on, instead of a flag that stays set and
 * is either resent every tick or ignored until reboot. The ride, if there was one, is already saved. */
void cc_power_off_cancel(void);

/* Fills the link server's host callbacks with the core's. */
void cc_link_host_bind(cc_link_host_t *h);

/* Gestures for the UI, oldest first. Returns 0 when none. */
int cc_poll_gesture(cc_gesture_t *g);

const cc_view_t *cc_view(void);
hal_fs_t *cc_fs(void);
/* Ride state code for the protocol: 0 ready, 1 recording, 2 paused. */
int cc_ride_active(void);

#ifdef __cplusplus
}
#endif
#endif
