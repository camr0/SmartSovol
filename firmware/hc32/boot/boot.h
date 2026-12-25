/* Bootloader decisions (docs/UPDATE.md), free of hardware so the host tests
 * run them. boot/main.c supplies the boot_port_* functions on the chip. */
#ifndef SH01_BOOT_CORE_H
#define SH01_BOOT_CORE_H
#include "sh01_boot.h"
#include <stdbool.h>
#include <stdint.h>

#define SH01_BOOT_MAJOR 2u
#define SH01_BOOT_MINOR 0u
/* DONE or FAILED is reported this long before the app starts. */
#define SH01_BOOT_REPORT_MS 1000u

/* M reading up on two samples this far apart arms a hold. */
#define SH01_BOOT_RELEASE_MS 50u
/* Key samples further apart than this saw nothing in between, so a hold
 * across them is spent. A normal loop samples about every 130 ms
 * (docs/UPDATE.md "Key sampling"); only a stalled bus gets this far. */
#define SH01_BOOT_KEY_GAP_MS 300u

typedef enum { BOOT_STAY, BOOT_START_APP } boot_next_t;
/* The keys held, read each on its own. */
enum { BOOT_KEY_NONE = 0u, BOOT_KEY_M = 1u, BOOT_KEY_OTHER = 2u };
typedef uint8_t boot_keys_t;
/* M during WAIT_CONFIRM, moved by each key sample (boot.c hold_step). */
typedef enum {
    BOOT_HOLD_UNARMED,   /* needs M seen up: prompt start, a stall, or a hold spent */
    BOOT_HOLD_RELEASING, /* M up since `since` */
    BOOT_HOLD_READY,     /* M seen released: the next press starts a hold */
    BOOT_HOLD_HOLDING,   /* M down on every sample since `since` */
} boot_hold_t;

typedef struct {
    sh01b_status_t status; /* state, detail, want_offset, ... as sent */
    uint32_t image_crc;    /* RECEIVING: as approved */
    uint8_t hold;          /* boot_hold_t */
    uint32_t key_at;       /* when the keys were last read */
    uint32_t since;        /* RELEASING, HOLDING: the sample that began it */
    uint32_t deadline; /* WAIT_CONFIRM, RECEIVING: timeout; DONE, FAILED: end of report */
} boot_t;

/* Committed app record and CRC-32 over the image both match. */
bool boot_app_valid(void);
void boot_begin(boot_t *b, uint32_t now);
/* Reads the keys at `now`, then one exchange with the bridge, then whatever
 * the reply and the keys ask for. */
boot_next_t boot_step(boot_t *b, uint32_t now);
uint32_t boot_poll_ms(const boot_t *b);

/* ---- Supplied by the board (boot/main.c) or the host test ---- */
uint32_t boot_port_read32(uint32_t address);
/* Only for pages and words in SH01B_APP_BASE..0x6FFF; false otherwise or on error. */
bool boot_port_erase(uint32_t page);
bool boot_port_program(uint32_t address, uint32_t word);
/* Write the status frame, then read a reply frame. False on any bus error. */
bool boot_port_exchange(const uint8_t status[SH01B_STATUS_LEN], uint8_t reply[SH01B_REPLY_LEN]);
/* Not 0, and likely different from the last bootloader entry's. */
uint16_t boot_port_session(void);
/* Ask to hold M. */
void boot_port_show_prompt(void);
void boot_port_show_progress(uint8_t percent);
/* NONE: done. Anything else: failed. */
void boot_port_show_result(sh01b_fail_t fail);
boot_keys_t boot_port_key(void);
/* Called during long Flash loops (watchdog). */
void boot_port_busy(void);
#endif
