/* the opener: one block of code and data that runs at any address */
SECTIONS {
  . = 0;
  .text : { *(.text.entry) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) . = ALIGN(4); }
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) }
}
