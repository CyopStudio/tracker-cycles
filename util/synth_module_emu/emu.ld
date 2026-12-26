/* QEMU mps2-an500 (Cortex-M7): code in SSRAM1, data and stack in SSRAM2/3, synth pool in PSRAM */
ENTRY(Reset_Handler)
MEMORY
{
    CODE (rx)  : ORIGIN = 0x00000000, LENGTH = 4M
    DATA (rwx) : ORIGIN = 0x20000000, LENGTH = 4M
    PSRAM (rwx): ORIGIN = 0x60000000, LENGTH = 16M
}
SECTIONS
{
    .text : { KEEP(*(.vectors)) *(.text*) *(.rodata*) *(.eh_frame*) KEEP(*(.init)) KEEP(*(.fini)) } > CODE
    .ARM.extab : { *(.ARM.extab*) } > CODE
    .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > CODE
    .preinit_array : { PROVIDE_HIDDEN(__preinit_array_start = .); KEEP(*(.preinit_array*)) PROVIDE_HIDDEN(__preinit_array_end = .); } > CODE
    .init_array : { PROVIDE_HIDDEN(__init_array_start = .); KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) PROVIDE_HIDDEN(__init_array_end = .); } > CODE
    .fini_array : { PROVIDE_HIDDEN(__fini_array_start = .); KEEP(*(.fini_array*)) PROVIDE_HIDDEN(__fini_array_end = .); } > CODE
    .data : { __data_start = .; *(.data*) . = ALIGN(4); __data_end = .; } > DATA AT > CODE
    __data_load = LOADADDR(.data);
    .bss (NOLOAD) : { . = ALIGN(4); __bss_start__ = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end__ = .; } > DATA
    . = ALIGN(8);
    end = .;
    __end__ = .;
    __heap_limit = end + HEAP_BYTES;
    __stack = ORIGIN(DATA) + LENGTH(DATA);
    .psram (NOLOAD) : { *(.psram*) } > PSRAM
}
