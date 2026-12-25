/* Runs the bootloader's own boot decision on a full image file: with no
 * update requested, the bootloader must start the app it contains.
 *     check_full build/sovol_sh01_full.bin */
#include "boot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLASH_BYTES 0x8000u
#define JOURNAL 0x7000u
static uint8_t flash[FLASH_BYTES];

uint32_t boot_port_read32(uint32_t a) {
    uint32_t v;
    memcpy(&v, &flash[a], 4u);
    return v;
}
static void refuse(const char *what) {
    fprintf(stderr, "check_full: the boot path tried to %s\n", what);
    exit(1);
}
bool boot_port_erase(uint32_t page) { (void)page, refuse("erase"); return false; }
bool boot_port_program(uint32_t a, uint32_t w) { (void)a, (void)w, refuse("program"); return false; }
bool boot_port_exchange(const uint8_t s[SH01B_STATUS_LEN], uint8_t r[SH01B_REPLY_LEN]) { (void)s, (void)r, refuse("talk"); return false; }
uint32_t boot_port_random(boot_random_t u) { return u; }
bool boot_port_entropy_ok(void) { return true; }
void boot_port_show_code(const uint8_t c[SH01B_CODE_LEN]) { (void)c; }
void boot_port_show_progress(uint8_t p) { (void)p; }
void boot_port_show_result(sh01b_fail_t f) { (void)f; }
uint32_t boot_port_misses(void) { return 0u; }
void boot_port_set_misses(uint32_t n) { (void)n, refuse("count a miss"); }
bool boot_port_key(void) { return false; }
void boot_port_busy(void) {}

static bool vectors_ok(uint32_t base, uint32_t end) {
    uint32_t sp = boot_port_read32(base), reset = boot_port_read32(base + 4u);
    return sp > 0x20000000u && sp <= SH01B_RAM_KEPT && sp % 4u == 0u && (reset & 1u) &&
           reset > base && reset < end;
}

int main(int argc, char **argv) {
    FILE *f = argc == 2 ? fopen(argv[1], "rb") : NULL;
    if (!f) {
        fprintf(stderr, "usage: check_full sovol_sh01_full.bin\n");
        return 2;
    }
    memset(flash, 0xFF, sizeof flash);
    size_t size = fread(flash, 1u, sizeof flash, f);
    fclose(f);
    const char *problem = size >= JOURNAL                                    ? "reaches the journal"
                          : !vectors_ok(0u, SH01B_APP_BASE)                  ? "bad bootloader vectors"
                          : !vectors_ok(SH01B_APP_BASE, SH01B_RECORD_BASE)   ? "bad app vectors"
                          : !boot_app_valid()                                ? "app record rejected"
                                                                             : NULL;
    if (problem) {
        fprintf(stderr, "check_full: %s: %s\n", argv[1], problem);
        return 1;
    }
    printf("check_full: %s: %zu bytes, the bootloader accepts its app (%u bytes, CRC-32 0x%08X)\n",
           argv[1], size, (unsigned)boot_port_read32(SH01B_RECORD_BASE + 4u),
           (unsigned)boot_port_read32(SH01B_RECORD_BASE + 8u));
    return 0;
}
