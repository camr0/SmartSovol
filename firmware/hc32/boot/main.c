/* Bootloader on the board: boot_port_* for boot.c, and the boot decision
 * (docs/UPDATE.md "Boot"). No interrupts: time comes from polling SysTick. */
#include "boot.h"
#include "ddl.h"
#include "flash_hal.h"
#include "hal.h"
#include "lcd.h"
#include "sensor.h"
#include "sh01_remote.h"
#include "sysctrl.h"
#include "wdt.h"

/* The app's grace for the FT232/SWD header before P27/P31 become LCD/FAN. */
#define GRACE_MS 2500u

/* ---- Milliseconds from the free-running 24-bit SysTick; call at least every 4 s ---- */
static uint32_t ms, cycles, last_tick;
static uint32_t millis(void) {
    uint32_t tick = SysTick->VAL, per_ms = SystemCoreClock / 1000u;
    cycles += (last_tick - tick) & 0xFFFFFFu; /* counts down */
    last_tick = tick;
    ms += cycles / per_ms;
    cycles %= per_ms;
    return ms;
}

/* ---- Randomness. No hardware RNG on this part, so two sources are folded
 * into a pool: the core clock cycles (SysTick) across WDT counter ticks, the
 * WDT running on its own ~10 kHz RC oscillator, and plate-ADC noise when a
 * reading succeeds. The grace samples both. The check only catches a dead
 * source: at the 4 MHz reset clock the polled WDT timing is quantized to the
 * loop period, so it varies little, and an open or shorted NTC sits at a rail.
 * If neither source varied at all across the grace, no code is issued. ---- */
#define WDT_TICKS 4u
#define WDT_STUCK_SPINS 20000u /* several ms without a WDT tick: not running */
static uint32_t pool, cycles_min = UINT32_MAX, cycles_max;
static uint16_t adc_min = UINT16_MAX, adc_max;
static void stir(uint32_t value) {
    pool = (pool ^ value) * 0x01000193u;
    pool ^= pool >> 13;
}
/* SysTick cycles across WDT_TICKS ticks of the WDT counter; 0 if it is stuck. */
static uint32_t wdt_cycles(void) {
    uint32_t start = 0u, spins = 0u;
    uint8_t last = Wdt_ReadWdtValue();
    for (unsigned edges = 0u; edges <= WDT_TICKS;) {
        uint8_t count = Wdt_ReadWdtValue();
        if (count == last) {
            if (++spins > WDT_STUCK_SPINS)
                return 0u;
            continue;
        }
        last = count;
        spins = 0u;
        if (!edges++)
            start = SysTick->VAL;
    }
    return (start - SysTick->VAL) & 0xFFFFFFu; /* counts down */
}
static void sample(void) {
    uint32_t cycles = wdt_cycles();
    uint16_t adc;
    if (cycles) {
        cycles_min = cycles < cycles_min ? cycles : cycles_min;
        cycles_max = cycles > cycles_max ? cycles : cycles_max;
    }
    stir(cycles);
    if (hal_adc(&adc)) {
        adc_min = adc < adc_min ? adc : adc_min;
        adc_max = adc > adc_max ? adc : adc_max;
        stir(adc);
    }
}
bool boot_port_entropy_ok(void) {
    return (cycles_max && cycles_max > cycles_min) || (adc_max && (unsigned)(adc_max - adc_min) >= 2u);
}
uint32_t boot_port_random(boot_random_t use) {
    for (unsigned i = 0u; i < 4u; ++i)
        sample();
    uint32_t x = pool ^ (uint32_t)use * 0x9E3779B9u; /* then the murmur3 finaliser */
    x ^= x >> 16;
    x *= 0x85EBCA6Bu;
    x ^= x >> 13;
    x *= 0xC2B2AE35u;
    return x ^ (x >> 16);
}

void boot_port_busy(void) {
    Wdt_Feed();
    (void)millis();
}

/* ---- Flash: flash_hal.c built with SH01_BOOTLOADER refuses anything outside
 * SH01B_APP_BASE..0x6FFF ---- */
uint32_t boot_port_read32(uint32_t address) { return *(volatile const uint32_t *)address; }
bool boot_port_erase(uint32_t page) { return flash_hal_erase(page); }
bool boot_port_program(uint32_t address, uint32_t word) { return flash_hal_write(address, word); }

bool boot_port_exchange(const uint8_t status[SH01B_STATUS_LEN], uint8_t reply[SH01B_REPLY_LEN]) {
    bool ok = bus_write(SH01R_I2C_ADDR, status, SH01B_STATUS_LEN) &&
              bus_read(SH01R_I2C_ADDR, reply, SH01B_REPLY_LEN);
    bus_error_t error = bus_last_error();
    stir(SysTick->VAL); /* the bridge's timing varies the phase */
    if (!ok && (error == BUS_SCL_LOW || error == BUS_SDA_LOW))
        bus_recover();
    return ok;
}

bool boot_port_key(void) { return hal_key(0u) || hal_key(1u) || hal_key(2u); }
void boot_port_show_code(const uint8_t code[SH01B_CODE_LEN]) { lcd_digits(code); }
void boot_port_show_progress(uint8_t percent) { lcd_letter_percent('U', percent); }
void boot_port_show_result(sh01b_fail_t fail) {
    lcd_text(fail == SH01B_FAIL_NONE      ? "donE"
             : fail == SH01B_FAIL_CODE    ? "LoC"
             : fail == SH01B_FAIL_ENTROPY ? "Ent"
                                          : "FAIL");
}

static volatile uint32_t *const misses = (volatile uint32_t *)SH01B_MISSES_ADDR;
static volatile uint32_t *const mailbox = (volatile uint32_t *)SH01B_MAILBOX_ADDR;
uint32_t boot_port_misses(void) { return sh01b_misses(misses); }
void boot_port_set_misses(uint32_t count) {
    misses[0] = count;
    misses[1] = ~count;
}

/* As after a reset, but with heater and fan pins already driven off. */
__attribute__((noreturn)) static void start_app(void) {
    const volatile uint32_t *app = (const volatile uint32_t *)SH01B_APP_BASE;
    SysTick->CTRL = 0u;
    __enable_irq();
    __asm volatile("msr msp, %0\n\t"
                   "bx %1" ::"r"(app[0]),
                   "r"(app[1])
                   : "memory");
    __builtin_unreachable();
}

/* Clears a request. The misses stay until a power cycle. */
static bool update_requested(void) {
    if (mailbox[0] != SH01B_MAILBOX_MAGIC || mailbox[1] != ~SH01B_MAILBOX_MAGIC)
        return false;
    mailbox[0] = mailbox[1] = 0u;
    return true;
}

int32_t main(void) {
    __disable_irq();
    /* Heater pin low first. The fan pin keeps its reset state (SWD, fan off)
     * until the grace ends, as in the app. */
    bool ready = hal_early_init();
    (void)Sysctrl_SetPeripheralGate(SysctrlPeripheralWdt, TRUE);
    (void)Wdt_Init(WdtResetEn, WdtT3s28);
    Wdt_Start();
    SysTick->LOAD = 0xFFFFFFu;
    SysTick->VAL = 0u;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk; /* no interrupt */
    last_tick = SysTick->VAL;

    /* A lockout beats a request (the app makes none while locked). */
    if ((boot_locked() || !update_requested()) && boot_app_valid())
        start_app();

    while (millis() < GRACE_MS) {
        Wdt_Feed();
        sample();
    }
    if (!ready || !hal_lcd_pins_init()) {
        if (boot_app_valid())
            start_app();
        for (;;) {
        } /* the watchdog resets and tries again */
    }
    lcd_init();
    lcd_enable(true);
    boot_t b;
    boot_begin(&b, millis());
    for (;;) {
        Wdt_Feed();
        if (boot_step(&b, millis()) == BOOT_START_APP)
            start_app();
        /* Recovery with dead noise sources: let the watchdog reset us and
         * sample again, rather than wait for a power cycle. */
        if (b.status.state == SH01B_STATE_FAILED && b.status.detail == SH01B_FAIL_ENTROPY &&
            !(b.status.flags & SH01B_FLAG_APP_VALID) && boot_report_over(&b, millis()))
            for (;;) {
            }
        for (uint32_t since = millis(); millis() - since < boot_poll_ms(&b);)
            Wdt_Feed();
    }
}
