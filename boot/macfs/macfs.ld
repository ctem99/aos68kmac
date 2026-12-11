/* Filesystem handler: one section at 0 (p96/elf2hunk.py: one HUNK_CODE + RELOC32), the entry first; with ld
   --gc-sections (Makefile) the entry is the root of what is kept */
SECTIONS {
  . = 0;
  .text : { KEEP(*(.text.entry)) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) . = ALIGN(4); }
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) }
}
