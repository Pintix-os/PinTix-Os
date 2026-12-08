ENTRY(_start)
SECTIONS {
    . = 1M;
    .boot   : { KEEP(*(.multiboot)) }
    .text   : { *(.text*) }
    .rodata : { *(.rodata*) }
    .data   : { *(.data*) }
    . = ALIGN(4096);
    .bss    : { *(COMMON) *(.bss*) }
    _end = .;
}
