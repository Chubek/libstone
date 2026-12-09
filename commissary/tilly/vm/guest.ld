ENTRY(_start)
PHDRS { guest PT_LOAD FLAGS(5); }
SECTIONS {
    . = 0x200000;
    .text : { *(.text.boot) *(.text*) *(.rodata*) } :guest
    .data : { *(.data*) } :guest
    .bss : { *(.bss*) *(COMMON) } :guest
    /DISCARD/ : { *(.note*) *(.eh_frame*) *(.comment*) }
}
