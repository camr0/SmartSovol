/* SmartSovol bootloader (docs/UPDATE.md). Addresses: protocol/sh01_boot.h. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00000000, LENGTH = 0x00001800 /* up to SH01B_APP_BASE */
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x00000FF0 /* below SH01B_RAM_KEPT */
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text*)
        *(.rodata*)
        . = ALIGN(4);
    } > FLASH

    .ARM.exidx :
    {
        . = ALIGN(4);
        *(.ARM.exidx*)
        . = ALIGN(4);
    } > FLASH

    _sidata = LOADADDR(.data);

    .data :
    {
        . = ALIGN(4);
        _sdata = .;
        *(.data*)
        . = ALIGN(4);
        _edata = .;
    } > RAM AT > FLASH

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        _sbss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        _ebss = .;
    } > RAM

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
    }
}

ASSERT(_ebss <= ORIGIN(RAM) + LENGTH(RAM), "RAM overflow")
ASSERT(_estack <= 0x20000FF0, "stack would reach the kept RAM (SH01B_RAM_KEPT)")
ASSERT(LOADADDR(.data) + SIZEOF(.data) <= 0x1800, "bootloader exceeds 6 KB (SH01B_APP_BASE)")
