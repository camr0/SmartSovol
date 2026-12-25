/*
 * SH01 firmware update over the remote-control I2C link.
 * The HC32 bootloader is the I2C master; the ESP32 bridge stays the slave at
 * SH01R_I2C_ADDR. Shared by firmware/hc32 (C11, freestanding) and
 * esphome/components/smartsovol (C++). Pure C, no libc.
 * Spec: docs/UPDATE.md. Changing a layout means bumping SH01B_PROTO_VERSION.
 */
#ifndef SH01_BOOT_H
#define SH01_BOOT_H

#include <stdbool.h>
#include <stdint.h>

#define SH01B_PROTO_VERSION 2u

/* ---- Memory map (HC32F005, 512-byte pages) ---- */
#define SH01B_PAGE_BYTES     512u
#define SH01B_BOOT_BASE      0x0000u /* bootloader, never written by the bootloader */
#define SH01B_APP_BASE       0x1800u /* application vector table */
#define SH01B_APP_MAX        0x5600u /* 0x1800..0x6DFF, 43 pages */
#define SH01B_RECORD_BASE    0x6E00u /* one page: the app record, written last */
/* 0x7000..0x7FFF stays the application's settings journal; untouched. */

/* Application info, at SH01B_APP_BASE + SH01B_INFO_OFFSET (right after the
 * 48-entry vector table). The bridge reads it from the image it carries. */
#define SH01B_INFO_OFFSET    0xC0u
#define SH01B_INFO_MAGIC     0x57465353u /* "SSFW" little-endian */
typedef struct {
    uint32_t magic;
    uint8_t  fw_major, fw_minor; /* same as sh01r_status_t fw_major/minor */
    uint8_t  reserved[2];        /* 0 */
} sh01b_app_info_t;

/* App record at SH01B_RECORD_BASE, little-endian words:
 *  0 SH01B_RECORD_MAGIC | 4 image length | 8 image CRC-32 | 12 commit
 * commit = ~SH01B_RECORD_MAGIC, written last. The bootloader starts the app
 * only if all four words are right and the CRC-32 over the image matches. */
#define SH01B_RECORD_MAGIC   0x50415353u /* "SSAP" */

/* Kept RAM: the last 16 bytes, outside every stack, .data and .bss (both
 * linker scripts end RAM at SH01B_RAM_KEPT). Resets keep it; a power cycle
 * leaves garbage. 0x20000FF0..0x20000FF7 is unused.
 *
 * Mailbox, at SH01B_MAILBOX_ADDR: an update request. The app writes
 * SH01B_MAILBOX_MAGIC and its complement, then resets; the bootloader clears
 * it on entry. Garbage matches neither. */
#define SH01B_RAM_KEPT       0x20000FF0u
#define SH01B_MAILBOX_ADDR   0x20000FF8u
#define SH01B_MAILBOX_MAGIC  0x54445055u /* "UPDT" */

/* ---- Timing ---- */
#define SH01B_POLL_IDLE_MS   20u    /* between exchanges while waiting for approval */
#define SH01B_POLL_DATA_MS   2u     /* between exchanges while receiving */
#define SH01B_HOLD_MS        2000u  /* M held this long at the dryer approves the update */
#define SH01B_CONFIRM_TIMEOUT_MS 120000u /* not approved by then: back to the app */
#define SH01B_DATA_TIMEOUT_MS 10000u  /* no progress by then: transfer failed */

/* ---- Status frame: bootloader writes it to the ESP32 (master write) ---- */
#define SH01B_STATUS_MAGIC   0xB0u
#define SH01B_STATUS_LEN     16u

typedef enum {
    SH01B_STATE_WAIT_CONFIRM = 1, /* the display asks to hold M; detail = 0 */
    SH01B_STATE_RECEIVING = 2, /* approved; want_offset is the next chunk */
    SH01B_STATE_DONE      = 3, /* image written and verified; app starts next */
    SH01B_STATE_FAILED    = 4  /* detail = sh01b_fail_t */
} sh01b_state_t;

typedef enum {
    SH01B_FAIL_NONE     = 0,
    SH01B_FAIL_TIMEOUT  = 2, /* not approved, or no data progress, in time */
    SH01B_FAIL_HEADER   = 3, /* bad length, or not a SmartSovol app (version not checked) */
    SH01B_FAIL_FLASH    = 4, /* erase/program/readback error */
    SH01B_FAIL_CRC      = 5, /* written image does not match its CRC-32 */
    SH01B_FAIL_ABORTED  = 6  /* the bridge sent ABORT, or a key other than M was pressed */
} sh01b_fail_t;

#define SH01B_FLAG_APP_VALID 0x01u /* a valid app is (still) installed */

typedef struct {
    uint16_t session;     /* per bootloader entry, never 0; not a secret */
    uint8_t  state;       /* sh01b_state_t */
    uint8_t  detail;      /* FAILED: sh01b_fail_t, else 0 */
    uint16_t want_offset; /* RECEIVING: next chunk offset (multiple of 16) */
    uint16_t image_len;   /* accepted image length, 0 before approval */
    uint8_t  boot_major, boot_minor;
    uint8_t  flags;       /* SH01B_FLAG_* */
} sh01b_status_t;

/* ---- Reply frame: bootloader reads it from the ESP32 (master read) ---- */
#define SH01B_REPLY_MAGIC    0xB1u
#define SH01B_REPLY_LEN      28u   /* fits the ESP32 32-byte TX FIFO */
#define SH01B_CHUNK          16u

typedef enum {
    SH01B_REPLY_NONE   = 0,
    SH01B_REPLY_HEADER = 1, /* the image on offer, while WAIT_CONFIRM; length 0 offers nothing */
    SH01B_REPLY_DATA   = 2, /* offset + 16 bytes; past image_len padded 0xFF */
    SH01B_REPLY_ABORT = 3
} sh01b_reply_type_t;

typedef struct {
    uint8_t  type;           /* sh01b_reply_type_t */
    uint16_t session_echo;   /* the session this reply was made for */
    /* HEADER */
    uint16_t image_len;      /* bytes, 1..SH01B_APP_MAX */
    uint32_t image_crc;      /* CRC-32 (IEEE) over image_len bytes */
    /* DATA */
    uint16_t offset;
    uint8_t  data[SH01B_CHUNK];
} sh01b_reply_t;

/* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF. */
static inline uint16_t sh01b_crc16(const uint8_t *p, uint32_t n) {
    uint16_t crc = 0xFFFFu;
    while (n--) {
        crc ^= (uint16_t)(*p++ << 8);
        for (uint8_t b = 0u; b < 8u; ++b)
            crc = (uint16_t)((crc & 0x8000u) ? (uint16_t)((crc << 1) ^ 0x1021u) : (uint16_t)(crc << 1));
    }
    return crc;
}

/* CRC-32 (IEEE 802.3, reflected 0xEDB88320, init and final XOR 0xFFFFFFFF).
 * Call with crc = 0 to start; feed chunks by passing the previous result. */
static inline uint32_t sh01b_crc32(uint32_t crc, const uint8_t *p, uint32_t n) {
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (uint8_t b = 0u; b < 8u; ++b)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static inline void sh01b_put16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline uint16_t sh01b_get16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline void sh01b_put32(uint8_t *p, uint32_t v) {
    sh01b_put16(p, (uint16_t)v);
    sh01b_put16(p + 2, (uint16_t)(v >> 16));
}
static inline uint32_t sh01b_get32(const uint8_t *p) {
    return (uint32_t)sh01b_get16(p) | ((uint32_t)sh01b_get16(p + 2) << 16);
}

/* Status, little-endian:
 *  0 magic | 1 version | 2-3 session | 4 state | 5 detail | 6-7 want_offset
 *  8-9 image_len | 10 boot_major | 11 boot_minor | 12 flags | 13-14 zero | 15 crc8
 * crc8 is sh01r_crc8 from sh01_remote.h (poly 0x31, init 0xFF) over bytes 0..14. */
static inline uint8_t sh01b_crc8(const uint8_t *p, uint32_t n) {
    uint8_t crc = 0xFFu;
    while (n--) {
        crc ^= *p++;
        for (uint8_t b = 0u; b < 8u; ++b)
            crc = (uint8_t)((crc & 0x80u) ? (uint8_t)((crc << 1) ^ 0x31u) : (uint8_t)(crc << 1));
    }
    return crc;
}

static inline void sh01b_status_pack(const sh01b_status_t *s, uint8_t out[SH01B_STATUS_LEN]) {
    out[0] = SH01B_STATUS_MAGIC;
    out[1] = SH01B_PROTO_VERSION;
    sh01b_put16(&out[2], s->session);
    out[4] = s->state;
    out[5] = s->detail;
    sh01b_put16(&out[6], s->want_offset);
    sh01b_put16(&out[8], s->image_len);
    out[10] = s->boot_major;
    out[11] = s->boot_minor;
    out[12] = s->flags;
    out[13] = 0u;
    out[14] = 0u;
    out[15] = sh01b_crc8(out, SH01B_STATUS_LEN - 1u);
}

static inline bool sh01b_status_unpack(const uint8_t in[SH01B_STATUS_LEN], sh01b_status_t *s) {
    if (in[0] != SH01B_STATUS_MAGIC || in[1] != SH01B_PROTO_VERSION ||
        in[15] != sh01b_crc8(in, SH01B_STATUS_LEN - 1u))
        return false;
    s->session = sh01b_get16(&in[2]);
    s->state = in[4];
    s->detail = in[5];
    s->want_offset = sh01b_get16(&in[6]);
    s->image_len = sh01b_get16(&in[8]);
    s->boot_major = in[10];
    s->boot_minor = in[11];
    s->flags = in[12];
    return true;
}

/* Reply, little-endian:
 *  0 magic | 1 type | 2-3 session_echo | 4..25 payload | 26-27 crc16 over 0..25
 * HEADER payload: 4-5 image_len | 6-9 image_crc | rest 0
 * DATA payload:  4-5 offset | 6-21 data | rest 0
 * NONE / ABORT:  payload all 0 */
static inline void sh01b_reply_pack(const sh01b_reply_t *r, uint8_t out[SH01B_REPLY_LEN]) {
    for (uint32_t i = 0u; i < SH01B_REPLY_LEN; ++i)
        out[i] = 0u;
    out[0] = SH01B_REPLY_MAGIC;
    out[1] = r->type;
    sh01b_put16(&out[2], r->session_echo);
    if (r->type == SH01B_REPLY_HEADER) {
        sh01b_put16(&out[4], r->image_len);
        sh01b_put32(&out[6], r->image_crc);
    } else if (r->type == SH01B_REPLY_DATA) {
        sh01b_put16(&out[4], r->offset);
        for (uint32_t i = 0u; i < SH01B_CHUNK; ++i)
            out[6 + i] = r->data[i];
    }
    sh01b_put16(&out[26], sh01b_crc16(out, SH01B_REPLY_LEN - 2u));
}

static inline bool sh01b_reply_unpack(const uint8_t in[SH01B_REPLY_LEN], sh01b_reply_t *r) {
    if (in[0] != SH01B_REPLY_MAGIC || sh01b_get16(&in[26]) != sh01b_crc16(in, SH01B_REPLY_LEN - 2u))
        return false;
    r->type = in[1];
    r->session_echo = sh01b_get16(&in[2]);
    r->image_len = sh01b_get16(&in[4]);
    r->image_crc = sh01b_get32(&in[6]);
    r->offset = sh01b_get16(&in[4]);
    for (uint32_t i = 0u; i < SH01B_CHUNK; ++i)
        r->data[i] = in[6 + i];
    return true;
}

#endif
