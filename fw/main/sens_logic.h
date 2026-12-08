/* sens_logic.h: the sensor manager's decisions that need no radio (bring-up step 6), kept free of
 * ESP-IDF so core/tests/test_fw_sensors.c can run them on the host: advertising-data parsing, the
 * Add sensor scan list, signal bars, the reconnect backoff (spec 10.7) and which characteristic a
 * descriptor belongs to. */
#ifndef FW_SENS_LOGIC_H
#define FW_SENS_LOGIC_H
#include <stddef.h>
#include <stdint.h>

#define FW_KIND_POWER 1 /* Cycling Power, 0x1818 (hal_ble.h HAL_SENSOR_POWER) */
#define FW_KIND_HR 2    /* Heart Rate, 0x180D (HAL_SENSOR_HR) */
#define FW_KIND_TRAINER 3 /* Fitness Machine, 0x1826 (HAL_SENSOR_TRAINER; QUESTIONS Q57) */
#define FW_KIND_ALL 7   /* every kind's bit */
#define FW_KIND_BIT(k) ((uint8_t)(1u << ((k) - 1)))
#define FW_NAME_MAX 24  /* same as CC_BOND_NAME */

/* ------------------------------------------------------------------ advertising data */
typedef struct {
    uint8_t kinds;               /* FW_KIND_BIT of each of power, heart rate and trainer it lists */
    int has_name;
    char name[FW_NAME_MAX + 1];  /* printable ASCII; anything else becomes '?' */
    uint16_t uuids[8];           /* every 16-bit service UUID listed (0x1816 CSC included), for the log */
    int n_uuids;
    int has_mfr;                 /* manufacturer data (0xFF) present; the raw hex dump carries it */
    uint8_t std_power;           /* lists Cycling Power 0x1818 itself (standard profile) */
    uint8_t xds;                 /* lists 0x1828 and looks like an XDS meter (see fw_adv_parse); sets the power kind bit */
} fw_adv_t;

/* Parses one advertising or scan-response payload (Core spec Vol 3 Part C 11): 16-bit service UUID
 * lists (0x02, 0x03), 16-bit service data (0x16) and the local name (0x08 shortened, 0x09 complete;
 * complete wins). Returns 0, or -1 if a field runs past the end (what came before it is kept). */
int fw_adv_parse(const uint8_t *d, size_t len, fw_adv_t *out);

/* ------------------------------------------------------------------ XDS AD350 (non-standard power meter) */
/* Which GATT profile a power meter uses. A meter with Cycling Power 0x1818 always uses the standard
 * path, whatever else it lists. The XDS profile needs service 0x1828 and its start characteristic 0x2A55. */
typedef enum { FW_PWR_NONE = 0, FW_PWR_STANDARD = 1, FW_PWR_XDS = 2 } fw_pwr_profile_t;

/* From an advertisement or the merged scan entry flags: a hint only, discovery decides at connect time. */
fw_pwr_profile_t fw_pwr_profile_hint(uint8_t std_power, uint8_t xds);
/* From discovery: which services were found, and whether 0x1828 has 0x2A55. */
fw_pwr_profile_t fw_pwr_profile(int has_1818, int has_1828, int has_2a55);

/* The start write to 0x2A55 answers ATT application error 0x81 although the meter starts streaming
 * about 100 ms later. Returns 1 for a write status that is not a failure: 0, 0x81, or NimBLE's
 * encoding of an ATT error (0x100 | 0x81). Anything else returns 0: log it, but still wait for data. */
int fw_xds_write_ok(int status);
#define FW_XDS_START_CMD_LEN 4
extern const uint8_t FW_XDS_START_CMD[FW_XDS_START_CMD_LEN]; /* 02 16 AA 10 */

/* Start sequence timing, run from the core task's tick (never blocks): after the CCCD write is
 * acknowledged wait XDS_DELAY_MS, then write the start command; if no measurement arrives within
 * XDS_DATA_MS write it once more; after a second silence give up (the caller drops the link and the
 * reconnect backoff takes over). */
#define FW_XDS_DELAY_MS 800u
#define FW_XDS_DATA_MS 3000u
typedef enum { FW_XDS_IDLE, FW_XDS_DELAY, FW_XDS_WAIT_DATA, FW_XDS_STREAMING, FW_XDS_FAILED } fw_xds_state_t;
typedef enum { FW_XDS_ACT_NONE, FW_XDS_ACT_WRITE, FW_XDS_ACT_RETRY, FW_XDS_ACT_GIVE_UP } fw_xds_act_t;
typedef struct {
    fw_xds_state_t state;
    uint32_t due_ms;
    int writes;
} fw_xds_start_t;
void fw_xds_start_begin(fw_xds_start_t *s, uint32_t now_ms);   /* CCCD write acknowledged */
fw_xds_act_t fw_xds_start_tick(fw_xds_start_t *s, uint32_t now_ms);
void fw_xds_start_data(fw_xds_start_t *s);                      /* a valid measurement arrived */
void fw_xds_start_reset(fw_xds_start_t *s);                     /* link gone */

/* The XDS meter reports cadence in rpm; the core only takes crank revolutions and event times from a
 * power meter (cc_on_power_sample). This turns rpm into a synthetic crank counter: whole revolutions
 * accumulate at the reported rate, the event time is when the last one completed at that rate, so
 * the core's own cadence arithmetic returns the reported rpm (to rounding). No new revolution means
 * the same counter and time, as with a real meter, so the core reads 0 rpm after 3 s without one. State
 * persists across reconnects (the core keeps its last crank sample). */
typedef struct {
    int init;
    uint16_t revs, time;      /* the synthetic crank counter and event time, 1/1024 s */
    uint32_t last_event_ms;   /* when the event time was last set */
    uint32_t last_ms;
    uint32_t rem;             /* rpm * ms carried, below 60000 (one revolution) */
} fw_xds_crank_t;
void fw_xds_crank_feed(fw_xds_crank_t *c, uint32_t now_ms, int rpm, uint16_t *revs, uint16_t *time);

/* ------------------------------------------------------------------ the scan list */
#define FW_SCAN_MAX 12
#define FW_SCAN_AGE_MS 10000u /* an entry not heard for this long leaves the list */

typedef struct {
    uint8_t addr[6];             /* NimBLE order: addr[0] is the least significant byte */
    uint8_t addr_type;
    uint8_t kinds;               /* 0 until a payload from it names 0x1818, 0x180D or 0x1826 */
    int8_t rssi;
    char name[FW_NAME_MAX + 1];  /* empty if none heard yet */
    uint32_t first_ms, seen_ms;
    uint8_t std_power, xds;      /* merged from fw_adv_t over every report */
    uint8_t told;                /* bit 0: logged as a sensor; bit 1: logged with its name */
} fw_scan_ent_t;

typedef struct {
    fw_scan_ent_t e[FW_SCAN_MAX];
    int n;
} fw_scan_list_t;

void fw_scan_clear(fw_scan_list_t *l);
/* One report (advertisement or scan response) merged into the list by address. A full list drops
 * the entry not known as a sensor that was heard longest ago, else the one heard longest ago.
 * *announce is set to 1 the first time the entry is known to be a sensor, and again once if its name
 * arrives after that: the caller logs the entry then. Returns the entry. */
fw_scan_ent_t *fw_scan_report(fw_scan_list_t *l, const uint8_t addr[6], uint8_t addr_type, int rssi,
                              const fw_adv_t *adv, uint32_t now_ms, int *announce);
void fw_scan_expire(fw_scan_list_t *l, uint32_t now_ms, uint32_t max_age_ms);
/* Whether to log this report's raw payload (bring-up: the advertising of the CYCPLUS H1 and GEOID
 * PM500 is Unverified). Once per entry for advertisements and once for scan responses, and only for a
 * sensor, a device with no name heard yet, or a name that looks like a sensor (fw_name_interesting).
 * Marks the entry so the next report of the same kind returns 0. Call after fw_scan_report. */
int fw_scan_should_dump(fw_scan_ent_t *e, int is_scan_rsp);
/* Case-insensitive: CYCPLUS, H1, GEOID, PM500, PM, HR, HEART, POWER, VOLT, JETBLACK. */
int fw_name_interesting(const char *name);
/* Lower-case hex of b, cut to fit cap (always terminated). Returns the characters written. */
int fw_hex(const uint8_t *b, size_t n, char *out, size_t cap);
/* The UUIDs of an advertisement as "1818,180a", cut to fit cap (always terminated). */
void fw_uuid_list(const fw_adv_t *a, char *out, size_t cap);
/* The kind an entry offers among the wanted kinds, 0 if none. A trainer comes first: trainers such as
 * the Volt also list Cycling Power, and the trainer link carries power anyway. Then power, then heart
 * rate. */
int fw_scan_kind(uint8_t kinds, uint8_t want_mask);
/* Indexes of the sensors offering a wanted kind, in the order they were first heard (a row never
 * moves under the rider's finger as signal strengths change). Returns how many, at most max. */
int fw_scan_visible(const fw_scan_list_t *l, uint8_t want_mask, int *idx, int max);

/* ------------------------------------------------------------------ ANT+ bonds (QUESTIONS Q61)
 * An ANT+ sensor is saved in the same bond record as a BLE one: kind 1 or 2, addr_type CC_BOND_ADDR_ANT
 * (settings.h), and the six address bytes carry the ANT identity: devtype, device number low byte and
 * high byte, transmission type, 0, 0. */
void fw_ant_addr_pack(uint8_t addr[6], uint8_t devtype, uint16_t num, uint8_t trans);
void fw_ant_addr_unpack(const uint8_t addr[6], uint8_t *devtype, uint16_t *num, uint8_t *trans);
/* The bond kind of an ANT+ device type: 1 for 11 (power), 2 for 120 (heart rate), 0 for anything else. */
int fw_ant_kind_of_devtype(uint8_t devtype);
/* "ANT+ power" or "ANT+ HR" for the Add sensor row and the saved name; "ANT+" for anything else. */
void fw_ant_label(uint8_t devtype, char *out, size_t cap);
/* The device number in decimal, "54321": the identity shown where a BLE sensor shows its last four hex digits. */
void fw_ant_num_str(uint16_t num, char out[8]);

/* ------------------------------------------------------------------ small helpers */
int fw_rssi_bars(int rssi);                                /* 1 to 4 (the Add sensor rows) */
void fw_addr_id4(const uint8_t addr[6], char out[5]);      /* last four hex digits, "7C2E" */
void fw_addr_str(const uint8_t addr[6], char out[18]);     /* "C4:05:06:07:41:B9" */

/* Spec 10.7: the delay before the next connection attempt after `failures` failed attempts or drops
 * in a row: 1, 2, 4, 8, 15, then 30 s for ever. 0 failures: no delay. */
uint32_t fw_backoff_ms(unsigned failures);

/* Which characteristic a descriptor at dsc_handle belongs to: the largest value handle below it among
 * the n characteristic value handles in vals (any order). 0 if none. */
uint16_t fw_dsc_owner(const uint16_t *vals, int n, uint16_t dsc_handle);
#endif
