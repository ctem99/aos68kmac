/* qemu -kernel bench build of the same cartridge: cart at $F00000, KS 3.1 (40.068 A1200, 40.068 A4000 or 40.063) at $F80000, entry ColdStart */
ENTRY(_ks_reset)
_ks_reset = 0x00F800D2;
SECTIONS {
  . = 0x00F00000;
  /* ks_data: the ROM data (link.ld), here from the file mkimage.py --romdata made (Makefile), padded to the same size */
  .cart : { cart.o(.cart) *(.text*) *(.rodata*) . = ALIGN(4); ks_data = .; romdata.o(.data) . = ks_data + 480; ks_data_end = .;
            cart_data = .; EXCLUDE_FILE(ks.o romdata.o) *(.data*) cart.o(.cartbss)
            . = ALIGN(4); cart_data_end = .; *(.bss*) *(COMMON) . = ALIGN(4); cart_bss_end = .; }
  cart_end = .;
  cart_copy = ALIGN(cart_end, 16);   /* link.ld */
  BLOG_RING = DEFINED(BLOG_RING) ? BLOG_RING : 32768;   /* link.ld: 0 with RELEASE=1 */
  PROVIDE(blog_buf = ALIGN(cart_copy + (cart_data_end - cart_data), 16));
  ASSERT(BLOG_RING > 0 || !DEFINED(blog_buf), "blog_buf used in a build without the RAM log ring (BLOG_RING 0)")
  crash_buf = ALIGN(ALIGN(cart_copy + (cart_data_end - cart_data), 16) + BLOG_RING, 16);   /* link.ld */
  cia_none_page = ALIGN(crash_buf + 16448, 4096);   /* link.ld */
  vbr_tab = cia_none_page + 4096;   /* link.ld */
  ASSERT(vbr_tab + 4096 <= 0x00F4D000, "no room for the page at $BFF000 and vbr_tab")
  .hibss 0x00F4D000 (NOLOAD) : { hibss = .; *(.hibss) . = ALIGN(4); hibss_end = .; }   /* link.ld */
  ASSERT(hibss_end <= 0x00F4DC00, "no room for .hibss below the Mac ROM's vectors")
  . = 0x00F80000;
  .rom : { ks.o(.data) }
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) }
}
