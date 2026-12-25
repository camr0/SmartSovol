/*
 * SH01 remote-control link: HC32F005 (I2C master) <-> ESP32 bridge (I2C slave).
 * Shared by firmware/hc32 (C11, freestanding) and esphome/components/smartsovol (C++). Pure C, no libc.
 * Spec: docs/PROTOCOL.md. Changing a layout means bumping SH01R_PROTO_VERSION.
 */
#ifndef SH01_REMOTE_H
#define SH01_REMOTE_H

#include <stdbool.h>
#include <stdint.h>

#define SH01R_I2C_ADDR       0x2Cu /* 7-bit. Bus also has AHT20 0x38, SHT4x 0x44..0x46 */
#define SH01R_PROTO_VERSION  2u
#define SH01R_POLL_MS        1000u
#define SH01R_BACKOFF_MS     5000u /* HC32 retry delay after a failed transfer */

/* ---- Status frame: HC32 writes it to the ESP32 (master write) ---- */
#define SH01R_STATUS_MAGIC   0xD5u
#define SH01R_STATUS_LEN     26u

typedef enum {
    SH01R_STATE_OFF      = 0, /* screen off, heater off */
    SH01R_STATE_STANDBY  = 1, /* on, not drying (menus, idle) */
    SH01R_STATE_DRYING   = 2,
    SH01R_STATE_FINISHED = 3, /* cycle ran to completion */
    SH01R_STATE_FAULT    = 4  /* heating inhibited by a fault */
} sh01r_state_t;

#define SH01R_FLAG_HEATER_ON     0x01u
#define SH01R_FLAG_FAN_ON        0x02u
#define SH01R_FLAG_SENSOR_SHT4X  0x04u /* active chamber sensor is the external SHT4x */
#define SH01R_FLAG_SENSOR_AHT20  0x08u /* active chamber sensor is the built-in AHT20 */
#define SH01R_FLAG_RESUMED       0x10u /* current cycle resumed after power loss */

#define SH01R_TEMP_UNKNOWN   INT16_MIN
#define SH01R_U16_UNKNOWN    0xFFFFu

typedef struct {
    uint16_t boot_id;        /* picked once per dryer boot, never 0 */
    uint8_t  seq;            /* increments every frame */
    uint8_t  state;          /* sh01r_state_t */
    int16_t  chamber_c_x10;  /* active chamber sensor, 0.1 C; SH01R_TEMP_UNKNOWN */
    uint16_t humidity_x10;   /* 0.1 %RH; SH01R_U16_UNKNOWN */
    uint16_t ntc_adc_x10;    /* heater-plate NTC raw ADC mean x10; SH01R_U16_UNKNOWN */
    uint8_t  target_c;
    uint8_t  fan_pct;
    uint16_t remaining_min;
    uint16_t total_min;
    uint8_t  flags;          /* SH01R_FLAG_* */
    uint8_t  error_code;     /* firmware's own E-code number, 0 = none */
    uint8_t  profile;        /* firmware profile index, 0xFF = none */
    uint8_t  ack_seq;        /* cmd_seq of the last command processed */
    uint8_t  ack_result;     /* sh01r_result_t for ack_seq */
    uint8_t  fw_major, fw_minor; /* SmartSovol firmware version */
} sh01r_status_t;

/* ---- Command frame: HC32 reads it from the ESP32 (master read) ---- */
#define SH01R_CMD_MAGIC      0xC3u
#define SH01R_CMD_LEN        10u

typedef enum {
    SH01R_OP_NOP           = 0,
    SH01R_OP_START         = 1, /* temp_c, minutes, fan_pct */
    SH01R_OP_STOP          = 2,
    SH01R_OP_SET_TEMP      = 3, /* temp_c, while drying */
    SH01R_OP_SET_FAN       = 4, /* fan_pct, while drying */
    SH01R_OP_SET_REMAINING = 5, /* minutes, while drying */
    SH01R_OP_ENTER_UPDATE  = 6  /* not while drying; reboots into the bootloader (docs/UPDATE.md) */
} sh01r_op_t;

typedef enum {
    SH01R_RES_NONE      = 0, /* nothing processed since boot */
    SH01R_RES_OK        = 1,
    SH01R_RES_BAD_RANGE = 2, /* value outside what the firmware supports */
    SH01R_RES_BAD_STATE = 3, /* not allowed in the current state */
    SH01R_RES_BAD_OP    = 4,
    SH01R_RES_FAULT     = 5, /* refused: a fault inhibits heating */
    SH01R_RES_LOCKED    = 6  /* ENTER_UPDATE refused: too many wrong codes since power-up */
} sh01r_result_t;

typedef struct {
    uint8_t  seq;     /* ESP increments for each new command */
    uint8_t  op;      /* sh01r_op_t */
    uint8_t  temp_c;
    uint16_t minutes;
    uint8_t  fan_pct;
    uint16_t boot_echo; /* boot_id the ESP last saw; the dryer runs no other */
} sh01r_cmd_t;

/* CRC-8, poly 0x31, init 0xFF, no reflection, no final XOR (Sensirion). */
static inline uint8_t sh01r_crc8(const uint8_t *p, uint32_t n) {
    uint8_t crc = 0xFFu;
    while (n--) {
        crc ^= *p++;
        for (uint8_t b = 0u; b < 8u; ++b)
            crc = (uint8_t)((crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x31u) : (uint8_t)(crc << 1));
    }
    return crc;
}

static inline void sh01r_put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline uint16_t sh01r_get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

/* Little-endian layout:
 *  0 magic | 1 version | 2-3 boot_id | 4 seq | 5 state | 6-7 chamber
 *  8-9 humidity | 10-11 ntc | 12-13 remaining | 14-15 total | 16 target | 17 fan
 * 18 flags | 19 error | 20 profile | 21 ack_seq | 22 ack_result | 23 fw_major
 * 24 fw_minor | 25 crc */
static inline void sh01r_status_pack(const sh01r_status_t *s, uint8_t out[SH01R_STATUS_LEN]) {
    out[0] = SH01R_STATUS_MAGIC;
    out[1] = SH01R_PROTO_VERSION;
    sh01r_put16(&out[2], s->boot_id);
    out[4] = s->seq;
    out[5] = s->state;
    sh01r_put16(&out[6], (uint16_t)s->chamber_c_x10);
    sh01r_put16(&out[8], s->humidity_x10);
    sh01r_put16(&out[10], s->ntc_adc_x10);
    sh01r_put16(&out[12], s->remaining_min);
    sh01r_put16(&out[14], s->total_min);
    out[16] = s->target_c;
    out[17] = s->fan_pct;
    out[18] = s->flags;
    out[19] = s->error_code;
    out[20] = s->profile;
    out[21] = s->ack_seq;
    out[22] = s->ack_result;
    out[23] = s->fw_major;
    out[24] = s->fw_minor;
    out[25] = sh01r_crc8(out, SH01R_STATUS_LEN - 1u);
}

static inline bool sh01r_status_unpack(const uint8_t in[SH01R_STATUS_LEN], sh01r_status_t *s) {
    if (in[0] != SH01R_STATUS_MAGIC || in[1] != SH01R_PROTO_VERSION ||
        in[25] != sh01r_crc8(in, SH01R_STATUS_LEN - 1u))
        return false;
    s->boot_id = sh01r_get16(&in[2]);
    s->seq = in[4];
    s->state = in[5];
    s->chamber_c_x10 = (int16_t)sh01r_get16(&in[6]);
    s->humidity_x10 = sh01r_get16(&in[8]);
    s->ntc_adc_x10 = sh01r_get16(&in[10]);
    s->remaining_min = sh01r_get16(&in[12]);
    s->total_min = sh01r_get16(&in[14]);
    s->target_c = in[16];
    s->fan_pct = in[17];
    s->flags = in[18];
    s->error_code = in[19];
    s->profile = in[20];
    s->ack_seq = in[21];
    s->ack_result = in[22];
    s->fw_major = in[23];
    s->fw_minor = in[24];
    return true;
}

/* 0 magic | 1-2 boot_echo | 3 seq | 4 op | 5 temp_c | 6-7 minutes | 8 fan_pct | 9 crc */
static inline void sh01r_cmd_pack(const sh01r_cmd_t *c, uint8_t out[SH01R_CMD_LEN]) {
    out[0] = SH01R_CMD_MAGIC;
    sh01r_put16(&out[1], c->boot_echo);
    out[3] = c->seq;
    out[4] = c->op;
    out[5] = c->temp_c;
    sh01r_put16(&out[6], c->minutes);
    out[8] = c->fan_pct;
    out[9] = sh01r_crc8(out, SH01R_CMD_LEN - 1u);
}

/* False for anything that isn't a well-formed frame, e.g. an empty slave FIFO (all 0xFF). */
static inline bool sh01r_cmd_unpack(const uint8_t in[SH01R_CMD_LEN], sh01r_cmd_t *c) {
    if (in[0] != SH01R_CMD_MAGIC || in[9] != sh01r_crc8(in, SH01R_CMD_LEN - 1u))
        return false;
    c->boot_echo = sh01r_get16(&in[1]);
    c->seq = in[3];
    c->op = in[4];
    c->temp_c = in[5];
    c->minutes = sh01r_get16(&in[6]);
    c->fan_pct = in[8];
    return true;
}

#endif
