/* Bootloader vector table and reset. The bootloader takes no interrupts; every
 * exception except reset goes on to the app's own table at SH01B_APP_BASE, so
 * the app works whether or not this part implements VTOR. */
#include "sh01_boot.h"
#include <stdint.h>

typedef void (*vector_t)(void);

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
extern void SystemInit(void);
extern int32_t main(void);
extern const vector_t vector_table[];

_Static_assert(SH01B_APP_BASE % 256u == 0u && SH01B_APP_BASE >> 8 < 256u,
               "forward() builds SH01B_APP_BASE from one byte");

/* An exception taken in bootloader code (stacked PC below SH01B_APP_BASE)
 * waits for the watchdog: the app's handlers may be erased or half written.
 * Otherwise jump to entry IPSR (the exception number) of the app's table.
 * r0 and r1 are already stacked by the exception entry; lr still holds
 * EXC_RETURN, whose bit 2 says which stack the frame is on. */
__attribute__((naked)) static void forward(void) {
    __asm volatile(".syntax unified\n\t"
                   "movs r0, #4\n\t"
                   "mov r1, lr\n\t"
                   "tst r0, r1\n\t"
                   "mrs r0, msp\n\t"
                   "beq 1f\n\t"
                   "mrs r0, psp\n"
                   "1:\n\t"
                   "ldr r0, [r0, #24]\n\t" /* stacked PC */
                   "movs r1, %0\n\t"
                   "lsls r1, r1, #8\n\t"
                   "cmp r0, r1\n"
                   "2:\n\t"
                   "blo 2b\n\t"
                   "mrs r0, ipsr\n\t"
                   "lsls r0, r0, #2\n\t"
                   "ldr r0, [r1, r0]\n\t"
                   "bx r0\n\t" ::"i"(SH01B_APP_BASE >> 8));
}

void Reset_Handler(void) {
    /* Our table, should a ROM or debugger entry have left VTOR elsewhere. */
    *(volatile uint32_t *)0xE000ED08u = (uint32_t)vector_table;
    __asm volatile("dsb\n\tisb" ::: "memory");
    for (uint32_t *s = &_sidata, *d = &_sdata; d < &_edata;)
        *d++ = *s++;
    for (uint32_t *d = &_sbss; d < &_ebss;)
        *d++ = 0u;
    SystemInit();
    (void)main();
    for (;;) {
    }
}

#define F forward
__attribute__((section(".isr_vector"), used)) const vector_t vector_table[48] = {
    (vector_t)&_estack, Reset_Handler,
    F, F, F, F, F, F, F, F, F, F, F, F, F, F,                  /* 2..15: core exceptions */
    F, F, F, F, F, F, F, F, F, F, F, F, F, F, F, F,            /* 16..31: IRQ 0..15 */
    F, F, F, F, F, F, F, F, F, F, F, F, F, F, F, F,            /* 32..47: IRQ 16..31 */
};
