/* provisional.h: every provisional constant in one place (START-HERE rule 5, spec 13.2).
 * Daniel revises these after riding. Change them here only. */
#ifndef CC700_PROVISIONAL_H
#define CC700_PROVISIONAL_H

/* Workout status pill (spec 7.6, V§7, V§7.1) */
#define CC_PILL_DWELL_S        2    /* consecutive seconds outside on the same side before leaving IN RANGE */
#define CC_PILL_SETTLE_S       5    /* pill hidden for the first seconds of each step */
#define CC_SHORT_STEP_S        60   /* steps shorter than this: no pill, no next-step banner */
#define CC_NEXTSTEP_LEAD_S     5    /* next-step banner shows in the last seconds of a step */

/* FTP (spec 2, 6) */
#define CC_FTP_DEFAULT_W       200
#define CC_FTP_MIN_W           50
#define CC_FTP_MAX_W           600

/* Max heart rate for the five heart-rate zones (Daniel's request, 18 November 2026; QUESTIONS Q47).
 * 0 means not set: no zones are shown. The Profile editor's first step from "Off" starts at
 * CC_MAXHR_START_BPM; a step down from CC_MAXHR_MIN_BPM turns the zones off again. */
#define CC_MAXHR_OFF           0
#define CC_MAXHR_DEFAULT_BPM   CC_MAXHR_OFF
#define CC_MAXHR_MIN_BPM       100
#define CC_MAXHR_MAX_BPM       230
#define CC_MAXHR_START_BPM     180

/* Bell (Daniel's request, 3 December 2026; QUESTIONS Q51). The stock buzzer tone the bell plays:
 * nRF id 16, e2 01 <tone>, tone < 0x1C (docs/NRF-PROTOCOL.md). Which code sounds most like a bell is
 * not known: 0x18 / 0x19 are the stock key clicks and 0x07 the stock power-off tone. 0x10 (16) is the
 * loudest by ear with the tone finder build (Daniel, 6 December 2026, Q56). */
#define CC_BELL_TONE           0x10

/* Alert beeps (Daniel's request, 21 December 2026; QUESTIONS Q59), on the same stock buzzer frame and the
 * same loudest tone as the bell. The number of beeps says what it is: 1 something on the road or in the
 * workout, 2 eat or drink, 3 something is wrong. The gap must stay above hal_nrf_buzzer's 300 ms limit. */
#define CC_ALERT_TONE          CC_BELL_TONE
#define CC_BEEP_GAP_MS         500
#define CC_BEEPS_INFO          1
#define CC_BEEPS_FUEL          2
#define CC_BEEPS_WARN          3
#define CC_TURN_BEEP_M         100  /* as the banner tile turning blue (spec 8.2) */

/* Eat and drink reminders (Q60). Work is counted from power; a second without power counts as this share
 * of FTP, so a ride without a power meter is still reminded. */
#define CC_FUEL_NOPOWER_PCT    60
#define CC_FUEL_DRINK_DEFAULT  15   /* minutes; 0 is off */
#define CC_FUEL_EAT_DEFAULT    300  /* kJ; 0 is off */

/* Workout score (Q58): credit falls from 1 at the edge of the range to 0 this far outside it, as a
 * percentage of the middle of the range. Easy steps (target below Z3) count this much. */
#define CC_SCORE_FALLOFF_PCT   15
#define CC_SCORE_EASY_PCT      25

/* Sensors (brief 5.1, spec 10.7) */
#define CC_FIX_FRESH_MS        1500 /* a fix this recent is the current second's: 1 Hz fixes jitter around it */
#define CC_POWER_STALE_MS      2000 /* an empty second reuses the previous bin if the last sample is this recent */
#define CC_POWER_LOST_MS       3000
#define CC_HR_LOST_MS          5000
#define CC_CADENCE_ZERO_MS     3000 /* no new crank event for this long: cadence 0 */

/* Smart trainer (docs/TRAINER.md; QUESTIONS Q57). The Volt sends Indoor Bike Data at about 1 Hz. */
#define CC_TRAINER_STALE_MS    3000 /* trainer data older than this is not used (speed, power, cadence) */
#define CC_TRAINER_DEFER_MS    3000 /* a power meter or strap heard this recently wins over the trainer */

/* Auto-pause (spec 10.3) in mm/s */
#define CC_AUTOPAUSE_BELOW_MMS 700
#define CC_AUTOPAUSE_SECS      5
#define CC_AUTORESUME_MMS      1400
#define CC_AUTORESUME_SECS     2

/* Gradient (brief 5.3), tenths of a percent */
#define CC_STEEP_ON_X10        80
#define CC_STEEP_OFF_X10       70
#define CC_STEEP_ON_SECS       3

/* Off route (spec 8.3) */
#define CC_OFFROUTE_OUT_M      40
#define CC_OFFROUTE_OUT_SECS   8
#define CC_OFFROUTE_BACK_M     25
#define CC_OFFROUTE_BACK_SECS  3
#define CC_OFFROUTE_MIN_KMH    3
#define CC_CLIMB_AHEAD_M       500

/* Headwind (Q62): slower than this the course means nothing; above it the course is averaged with this
 * weight for each new second */
#define CC_WIND_MIN_MPS        1.5f
#define CC_WIND_COURSE_ALPHA   0.4f

/* Retention (spec 10.4) */
#define CC_RIDES_KEEP          100
#define CC_RIDES_HARD_MAX      240

/* Libraries (spec 7.3, 8.1) */
#define CC_MAX_WORKOUTS        20
#define CC_MAX_ROUTES          10
#define CC_MAX_SEGMENTS        40   /* the rider's own climbs and segments (Q61) */

/* Low battery thresholds (spec 10.2) */
#define CC_LOWBATT_1_PCT       15
#define CC_LOWBATT_2_PCT       5

#endif
