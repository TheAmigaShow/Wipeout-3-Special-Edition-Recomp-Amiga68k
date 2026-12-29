ENTRY(start)
SECTIONS{ . = 0x80010000; .text : { *(.text .text.*) *(.rodata .rodata.*) *(.data .data.* .sdata*) . = ALIGN(2048); } .bss : { *(.bss .bss.* .sbss* COMMON) } /DISCARD/ : { *(.reginfo) *(.MIPS*) *(.pdr) *(.comment) *(.gnu*) *(.note*) *(.eh_frame*) } }
