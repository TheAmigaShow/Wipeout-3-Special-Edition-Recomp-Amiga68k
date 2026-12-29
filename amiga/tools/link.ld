/* Linker script for AmigaOS hunk output via elf2hunk.py */
ENTRY(_start)
SECTIONS
{
  . = 0x00000000;
  .text : {
    *(.startup)
    *(.text .text.*)
    *(.rodata .rodata.*)
    . = ALIGN(4);
    *(.data .data.*)
    . = ALIGN(4);
    *(.sdata .sdata.*)
    . = ALIGN(4);
  }
  . = 0x40000000;
  .bss (NOLOAD) : {
    *(.sbss .sbss.*)
    *(.bss .bss.*)
    *(COMMON)
    . = ALIGN(4);
  }
  . = 0x60000000;
  .chip : {
    *(.chip .chip.*)
    . = ALIGN(4);
  }
  /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) *(.gnu*) *(.got*) }
}
