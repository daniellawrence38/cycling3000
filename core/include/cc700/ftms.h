/* ftms.h - Bluetooth Fitness Machine Service (FTMS v1.0) codec for indoor bikes.
 *
 * Pure byte encoding/decoding. No BLE calls: the firmware's sensor manager
 * moves bytes, this module gives them meaning. Integer only.
 *
 * Opcodes and field layouts follow FTMS v1.0 (Bluetooth SIG) as summarised in
 * docs/TRAINER.md. Not yet checked byte-for-byte against the spec PDF or a
 * live trainer: the bench run (tools/trainer_bench) is the check. Behaviour
 * on the JetBlack Volt V1 is Unverified.
 */
#ifndef CC700_FTMS_H
#define CC700_FTMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* 16-bit UUIDs */
#define CC_FTMS_UUID_SERVICE            0x1826u
#define CC_FTMS_UUID_FEATURE            0x2ACCu /* read */
#define CC_FTMS_UUID_INDOOR_BIKE_DATA   0x2AD2u /* notify */
#define CC_FTMS_UUID_TRAINING_STATUS    0x2AD3u
#define CC_FTMS_UUID_RESISTANCE_RANGE   0x2AD6u /* read */
#define CC_FTMS_UUID_POWER_RANGE        0x2AD8u /* read */
#define CC_FTMS_UUID_CONTROL_POINT      0x2AD9u /* write + indicate */
#define CC_FTMS_UUID_STATUS             0x2ADAu /* notify */

/* Control point opcodes */
enum {
    CC_FTMS_OP_REQUEST_CONTROL   = 0x00,
    CC_FTMS_OP_RESET             = 0x01,
    CC_FTMS_OP_SET_RESISTANCE    = 0x04,
    CC_FTMS_OP_SET_POWER         = 0x05,
    CC_FTMS_OP_START             = 0x07,
    CC_FTMS_OP_STOP              = 0x08,
    CC_FTMS_OP_SET_SIM           = 0x11,
    CC_FTMS_OP_RESPONSE          = 0x80,
};

/* Control point result codes */
enum {
    CC_FTMS_RES_SUCCESS          = 0x01,
    CC_FTMS_RES_NOT_SUPPORTED    = 0x02,
    CC_FTMS_RES_INVALID_PARAM    = 0x03,
    CC_FTMS_RES_FAILED           = 0x04,
    CC_FTMS_RES_NOT_PERMITTED    = 0x05,
};

/* Fitness Machine Status opcodes (subset we act on) */
enum {
    CC_FTMS_ST_RESET                 = 0x01,
    CC_FTMS_ST_STOPPED_BY_USER       = 0x02,
    CC_FTMS_ST_STOPPED_BY_SAFETY     = 0x03,
    CC_FTMS_ST_STARTED_BY_USER       = 0x04,
    CC_FTMS_ST_TARGET_POWER_CHANGED  = 0x08,
    CC_FTMS_ST_SIM_PARAMS_CHANGED    = 0x12,
    CC_FTMS_ST_CONTROL_LOST          = 0xFF,
};

/* Target Setting Features bits (second u32 of 0x2ACC) */
#define CC_FTMS_TS_RESISTANCE   (1u << 2)
#define CC_FTMS_TS_POWER        (1u << 3)
#define CC_FTMS_TS_SIM          (1u << 13)

/* Fitness Machine Features bits (first u32 of 0x2ACC), subset */
#define CC_FTMS_FM_CADENCE      (1u << 1)
#define CC_FTMS_FM_RESISTANCE   (1u << 7)
#define CC_FTMS_FM_HR           (1u << 10)
#define CC_FTMS_FM_POWER        (1u << 14)

typedef struct {
    uint32_t machine;   /* Fitness Machine Features */
    uint32_t target;    /* Target Setting Features */
} cc_ftms_features_t;

typedef struct {
    int16_t  min;       /* W, or resistance in 0.1 units */
    int16_t  max;
    uint16_t inc;
} cc_ftms_range_t;

/* Indoor Bike Data, one notification. `has_*` says which fields were present.
 * A trainer may split a record across notifications using the More Data bit;
 * each part is parsed on its own and merged by the caller (cc_ftms_ibd_merge). */
typedef struct {
    bool     has_speed, has_cadence, has_power, has_hr, has_resistance, has_distance;
    uint16_t speed_x100_kmh;   /* 0.01 km/h */
    uint16_t cadence_x2;       /* 0.5 rpm */
    int16_t  power_w;
    uint8_t  hr_bpm;
    int16_t  resistance;
    uint32_t distance_m;       /* u24 */
} cc_ftms_ibd_t;

typedef struct {
    uint8_t request_op;
    uint8_t result;
} cc_ftms_response_t;

/* Simulation parameters in wire units */
typedef struct {
    int16_t wind_mm_s;   /* 0.001 m/s */
    int16_t grade_x100;  /* 0.01 % */
    uint8_t crr_x10000;  /* 0.0001 */
    uint8_t cw_x100;     /* 0.01 kg/m */
} cc_ftms_sim_t;

/* Decoders: return false on a short or malformed buffer. */
bool cc_ftms_parse_features(const uint8_t *b, size_t n, cc_ftms_features_t *out);
bool cc_ftms_parse_range(const uint8_t *b, size_t n, cc_ftms_range_t *out);
bool cc_ftms_parse_ibd(const uint8_t *b, size_t n, cc_ftms_ibd_t *out);
bool cc_ftms_parse_response(const uint8_t *b, size_t n, cc_ftms_response_t *out);
/* Status: returns the status opcode, or -1 if empty. */
int  cc_ftms_parse_status(const uint8_t *b, size_t n);

/* Copy the fields present in `part` into `acc`. */
void cc_ftms_ibd_merge(cc_ftms_ibd_t *acc, const cc_ftms_ibd_t *part);

/* Encoders: write into buf (at least 7 bytes), return length. */
size_t cc_ftms_enc_request_control(uint8_t *buf);
size_t cc_ftms_enc_reset(uint8_t *buf);
size_t cc_ftms_enc_start(uint8_t *buf);
size_t cc_ftms_enc_stop(uint8_t *buf, bool pause);
size_t cc_ftms_enc_set_power(uint8_t *buf, int16_t watts);
size_t cc_ftms_enc_set_resistance(uint8_t *buf, uint8_t level_x10);
size_t cc_ftms_enc_set_sim(uint8_t *buf, const cc_ftms_sim_t *sim);

#endif
