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

/* A release counts once M has read up this long, so contact bounce neither
 * ends a hold nor arms one. */
#define SH01_BOOT_RELEASE_MS 50u
/* Key samples further apart than this saw nothing in between: what they
 * timed starts over. A normal loop samples about every 130 ms
 * (docs/UPDATE.md "Key sampling"); only a stalled bus gets this far. */
#define SH01_BOOT_KEY_GAP_MS 300u

typedef enum { BOOT_STAY, BOOT_START_APP } boot_next_t;
/* The keys held, read each on its own. */
enum { BOOT_KEY_NONE = 0u, BOOT_KEY_M = 1u, BOOT_KEY_OTHER = 2u };
typedef uint8_t boot_keys_t;
/* M during WAIT_CONFIRM. A hold counts only from a press after a release seen
 * in this prompt, so a key held since before it, or stuck, approves nothing. */
typedef enum { BOOT_HOLD_UNARMED, BOOT_HOLD_UP, BOOT_HOLD_DOWN } boot_hold_t;

typedef struct {
    sh01b_status_t status; /* state, detail, want_offset, ... as sent */
    uint32_t image_crc;    /* RECEIVING: as approved */
    uint8_t hold;          /* boot_hold_t */
    bool m_down;           /* M at the last key sample */
    uint32_t key_at;       /* when the keys were last read */
    uint32_t m_since;      /* M has read m_down since then */
    uint32_t held_since;   /* BOOT_HOLD_DOWN: when the hold, as timed, began */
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
