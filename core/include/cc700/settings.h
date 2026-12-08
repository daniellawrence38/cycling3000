/* settings.h: the settings model and the two-slot files (brief 5.9).
 *
 * A record is never renamed: each save writes the older (or invalid) of two slots and fsyncs it, so a
 * power cut at any byte leaves the previous record loadable. Sensor bonds use the same scheme. */
#ifndef CC700_SETTINGS_H
#define CC700_SETTINGS_H

#include <stddef.h>
#include <stdint.h>

#include "cc700/provisional.h"
#include "hal_fs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CC_SETTINGS_A "config/settings.a"
#define CC_SETTINGS_B "config/settings.b"
#define CC_SENSORS_A "config/sensors.a"
#define CC_SENSORS_B "config/sensors.b"

enum { CC_BRIGHT_AUTO, CC_BRIGHT_25, CC_BRIGHT_50, CC_BRIGHT_75, CC_BRIGHT_100, CC_BRIGHT_N };
enum { CC_SCREENOFF_NEVER, CC_SCREENOFF_30S, CC_SCREENOFF_1MIN, CC_SCREENOFF_5MIN, CC_SCREENOFF_N };
enum { CC_UNITS_KM, CC_UNITS_MI, CC_UNITS_N };

typedef struct {
    uint16_t ftp;
    uint8_t brightness;  /* CC_BRIGHT_* */
    uint8_t screen_off;  /* CC_SCREENOFF_* */
    uint8_t units;       /* CC_UNITS_* */
    uint8_t autopause;   /* 1 on */
    int16_t tz_min;      /* minutes east of UTC, set by the phone */
    uint8_t workout_id[8]; /* all zero: none loaded */
    uint8_t route_id[8];
    uint32_t ride_counter; /* provisional ride IDs (brief 5.6) */
} cc_settings_t;

/* Where the newest valid record is, so the next save goes to the other slot. */
typedef struct {
    int newest;   /* 0 = slot a, 1 = slot b, -1 = none valid */
    uint32_t seq;
} cc_slots_t;

void cc_settings_defaults(cc_settings_t *s);
/* Loads the newest valid record. Returns 1 if one was found, 0 if defaults were used (both files are
 * then left as they are for diagnosis and the next save goes to slot a). */
int cc_settings_load(hal_fs_t *fs, cc_settings_t *s, cc_slots_t *slots);
/* Returns 0 on success. */
int cc_settings_save(hal_fs_t *fs, const cc_settings_t *s, cc_slots_t *slots);

/* Encoded record (exposed for tests). Returns the length (39). */
size_t cc_settings_encode(const cc_settings_t *s, uint32_t seq, uint8_t *out);
int cc_settings_decode(const uint8_t *b, size_t len, cc_settings_t *s, uint32_t *seq);

/* ---------------------------------------------------------------- rider profile (QUESTIONS Q47)
 * Values added after brief 5.9 fixed the settings record, kept in their own two-slot pair so the
 * settings record (magic CS, version 2, 39 bytes) is unchanged: firmware from before this record and
 * firmware after it read and write each other's settings files without loss. Record: magic `CP`,
 * version 1, seq u32, max_hr u16 (bpm, 0 = not set), CRC-32 of the preceding bytes (13 bytes). A
 * longer record of version 1 is accepted and its extra bytes ignored, for later fields.
 *
 * Theme (daylight display): the first such later field. It is appended after the 13-byte base record,
 * so the base CRC at offset 9 still covers bytes 0..8 and firmware that predates the theme reads a
 * new file unchanged (it ignores the tail). The tail is theme u8 at offset 13 and its own CRC-32 of
 * bytes 0..13 at offset 14 (18 bytes). A 13-byte record, or a tail that fails its CRC or holds
 * an unknown value, loads as dark, the default. Old firmware that rewrites the file drops the tail,
 * so the theme falls back to dark; nothing else is lost.
 *
 * ANT+ sensors (QUESTIONS Q61): a second tail in the same spirit, after the theme tail: the flag u8 at
 * offset 18 (0 off, 1 on) and its own CRC-32 of bytes 0..18 at offset 19 (23 bytes written). Firmware
 * that predates it ignores the tail and reads the rest unchanged. A 13- or 18-byte record, or a tail
 * that fails its CRC or holds any value but 0 or 1, loads as OFF (the default), and the theme and max HR
 * are read independently of it. Because its CRC covers bytes 0..18, a damaged THEME tail also reads as
 * ANT off; that is the safe direction (nothing is switched on by a bad record). Old firmware that
 * rewrites the file drops the tail, so the setting falls back to off. */
#define CC_PROFILE_A "config/profile.a"
#define CC_PROFILE_B "config/profile.b"
#define CC_PROFILE_BASE_LEN 13 /* magic, version, seq, max_hr, CRC: the record before the theme existed */
#define CC_PROFILE_THEME_LEN 18 /* base record plus theme and its CRC: as written before ANT+ */
#define CC_PROFILE_LEN 23      /* as written: the theme record plus the ANT+ flag and its CRC */

enum { CC_THEME_DARK, CC_THEME_LIGHT, CC_THEME_N };

typedef struct {
    uint16_t max_hr; /* bpm, CC_MAXHR_MIN_BPM..CC_MAXHR_MAX_BPM, or CC_MAXHR_OFF (no heart-rate zones) */
    uint8_t theme;   /* CC_THEME_DARK (default) or CC_THEME_LIGHT */
    uint8_t ant_on;  /* ANT+ sensors: 0 off (default), 1 on (QUESTIONS Q61) */
} cc_profile_t;

void cc_profile_defaults(cc_profile_t *p);
/* As cc_settings_load: 1 if a record was found, 0 if defaults were used (no file: a unit set up before
 * the record existed). */
int cc_profile_load(hal_fs_t *fs, cc_profile_t *p, cc_slots_t *slots);
int cc_profile_save(hal_fs_t *fs, const cc_profile_t *p, cc_slots_t *slots);
size_t cc_profile_encode(const cc_profile_t *p, uint32_t seq, uint8_t *out);
int cc_profile_decode(const uint8_t *b, size_t len, cc_profile_t *p, uint32_t *seq);
/* 1 if v is a storable max HR: CC_MAXHR_OFF or CC_MAXHR_MIN_BPM..CC_MAXHR_MAX_BPM. */
int cc_max_hr_valid(int32_t v);

/* ---------------------------------------------------------------- sensor bonds */
#define CC_MAX_BONDS 4
#define CC_BOND_NAME 24

/* A bond whose addr_type is CC_BOND_ADDR_ANT is an ANT+ sensor (QUESTIONS Q61), not a BLE one: addr[0] is
 * the ANT+ device type (11 power, 120 heart rate), addr[1], addr[2] the device number low and high bytes,
 * addr[3] the transmission type, addr[4..5] zero. BLE address types are 0..3, so the value cannot clash.
 * The bond file format is unchanged. */
#define CC_BOND_ADDR_ANT 0xA7

typedef struct {
    uint8_t kind;       /* 1 power, 2 heart rate, 3 smart trainer (QUESTIONS Q57) */
    uint8_t addr_type;
    uint8_t addr[6];
    char name[CC_BOND_NAME + 1];
} cc_bond_t;

typedef struct {
    uint8_t count;
    cc_bond_t b[CC_MAX_BONDS];
} cc_bonds_t;

int cc_bonds_load(hal_fs_t *fs, cc_bonds_t *b, cc_slots_t *slots);
int cc_bonds_save(hal_fs_t *fs, const cc_bonds_t *b, cc_slots_t *slots);

/* One sensor of each kind (spec 6, Sensors: one power meter and one heart-rate strap). The entry of
 * that kind, or NULL. */
const cc_bond_t *cc_bonds_find(const cc_bonds_t *b, uint8_t kind);
/* Stores e as the sensor of its kind, replacing any earlier one of that kind. Returns 0, or -1 if the
 * kind is not 1 or 2 or the table is full. */
int cc_bonds_put(cc_bonds_t *b, const cc_bond_t *e);
/* Removes the sensor of that kind. Returns 1 if one was removed. */
int cc_bonds_remove(cc_bonds_t *b, uint8_t kind);

/* Wrapping sequence comparison: a newer than b. */
static inline int cc_seq_newer(uint32_t a, uint32_t b) { return (int32_t)(a - b) > 0; }

#ifdef __cplusplus
}
#endif
#endif
