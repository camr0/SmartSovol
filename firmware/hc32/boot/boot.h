/* Bootloader decisions (docs/UPDATE.md), free of hardware so the host tests
 * run them. boot/main.c supplies the boot_port_* functions on the chip. */
#ifndef SH01_BOOT_CORE_H
#define SH01_BOOT_CORE_H
#include "sh01_boot.h"
#include <stdbool.h>
#include <stdint.h>

#define SH01_BOOT_MAJOR 1u
#define SH01_BOOT_MINOR 2u
/* A code must be on the display this long before a guess counts: nobody reads
 * and types four digits faster, and it slows guessing by a compromised bridge. */
#define SH01_BOOT_CODE_MIN_MS 3000u
/* DONE or FAILED is reported this long before the app starts. */
#define SH01_BOOT_REPORT_MS 1000u

typedef enum { BOOT_STAY, BOOT_START_APP } boot_next_t;
/* What a random number is for; each use hashes the pool differently, so a
 * session on the bus says nothing about the codes. */
typedef enum { BOOT_RANDOM_SESSION = 1, BOOT_RANDOM_CODE = 2 } boot_random_t;

typedef struct {
    sh01b_status_t status;       /* state, detail, want_offset, ... as sent */
    uint8_t code[SH01B_CODE_LEN];     /* ASCII, on the display */
    uint8_t rejected[SH01B_CODE_LEN]; /* last wrong guess, ignored if repeated */
    uint32_t image_crc;
    uint32_t code_shown_at;
    uint32_t deadline; /* WAIT_CODE, RECEIVING: timeout; DONE, FAILED: end of report */
} boot_t;

/* Committed app record and CRC-32 over the image both match. */
bool boot_app_valid(void);
/* SH01B_CODE_TRIES wrong codes since power-up: no more codes until a power cycle. */
bool boot_locked(void);
void boot_begin(boot_t *b, uint32_t now);
/* One exchange with the bridge, then whatever the reply asks for. */
boot_next_t boot_step(boot_t *b, uint32_t now);
/* DONE/FAILED: the report window has passed. */
bool boot_report_over(const boot_t *b, uint32_t now);
uint32_t boot_poll_ms(const boot_t *b);

/* ---- Supplied by the board (boot/main.c) or the host test ---- */
uint32_t boot_port_read32(uint32_t address);
/* Only for pages and words in SH01B_APP_BASE..0x6FFF; false otherwise or on error. */
bool boot_port_erase(uint32_t page);
bool boot_port_program(uint32_t address, uint32_t word);
/* Write the status frame, then read a reply frame. False on any bus error. */
bool boot_port_exchange(const uint8_t status[SH01B_STATUS_LEN], uint8_t reply[SH01B_REPLY_LEN]);
uint32_t boot_port_random(boot_random_t use);
/* The noise sources passed their check at boot; false: issue no codes. */
bool boot_port_entropy_ok(void);
void boot_port_show_code(const uint8_t code[SH01B_CODE_LEN]);
void boot_port_show_progress(uint8_t percent);
/* NONE: done. SH01B_FAIL_CODE: locked out. SH01B_FAIL_ENTROPY: no codes.
 * Anything else: failed. */
void boot_port_show_result(sh01b_fail_t fail);
/* Wrong codes since power-up, kept in RAM through resets (SH01B_MISSES_ADDR). */
uint32_t boot_port_misses(void);
void boot_port_set_misses(uint32_t misses);
/* Any panel key is pressed. */
bool boot_port_key(void);
/* Called during long Flash loops (watchdog). */
void boot_port_busy(void);
#endif
