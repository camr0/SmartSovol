/* SmartSovol application, started by the bootloader (docs/UPDATE.md).
 * Addresses: protocol/sh01_boot.h. */
ENTRY(Reset_Handler)

MEMORY
{
    FLASH (rx)  : ORIGIN = 0x00001800, LENGTH = 0x00005600 /* SH01B_APP_BASE, SH01B_APP_MAX */
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 0x00000FF0 /* below SH01B_RAM_KEPT */
}

_estack = ORIGIN(RAM) + LENGTH(RAM);

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
        . = 0xC0; /* SH01B_INFO_OFFSET */
        KEEP(*(.app_info))
        . = ALIGN(4);
    } > FLASH

    .text :
    {
        . = ALIGN(4);
        *(.text*)
        *(.rodata*)
        KEEP(*(.firmware_info))
        *(.glue_7)
        *(.glue_7t)
        . = ALIGN(4);
        _etext = .;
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

ASSERT(ORIGIN(FLASH) % 256 == 0, "vector table must be 256-byte aligned")
ASSERT(app_info == ORIGIN(FLASH) + 0xC0, "app info must sit at SH01B_APP_BASE + SH01B_INFO_OFFSET")
ASSERT(_ebss <= ORIGIN(RAM) + LENGTH(RAM), "RAM overflow")
ASSERT(_estack <= 0x20000FF0, "stack would reach the kept RAM (SH01B_RAM_KEPT)")
ASSERT(SIZEOF(.isr_vector) + SIZEOF(.text) + SIZEOF(.ARM.exidx) + SIZEOF(.data) <= LENGTH(FLASH), "application overlaps the app record")
