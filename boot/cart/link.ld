ENTRY(cart_start)
SECTIONS {
  . = 0x00F00000;
  /* ks_data: the ROM data (vecs.c struct ks_data), zeros here; mkimage.py fills them in the payload at image time from
   * the ROM it is given, so cart.bin is the same with any ROM (tests/romfree.py). 480 bytes: Kickstart 40.063's and
   * 40.068 A1200's take 472 each (28 of header, 444 of tables: tests/kssites.py), 40.068 A4000's 473 (445 of tables); mkimage.py stops when they do not fit (the size here and in link_kernel.ld) */
  .cart : { cart.o(.cart) *(.text*) *(.rodata*) . = ALIGN(4); ks_data = .; . += 480; ks_data_end = .; cart_data = .; *(.data*) cart.o(.cartbss) . = ALIGN(4);
            cart_data_end = .; *(.bss*) *(COMMON) . = ALIGN(4); cart_bss_end = .; }
  cart_end = .;
  /* the initial .data kept for ColdReboot (vecs.c cart_state); below the reboot stack and the MMU tables */
  cart_copy = ALIGN(cart_end, 16);
  ASSERT(cart_copy + (cart_data_end - cart_data) <= 0x00F4E000, "cartridge too big for its data copy")
  /* RAM log ring (vecs.c blog_put, BLOG_SIZE in vecs.h): not part of the loaded image. BLOG_RING: its bytes, 32768;
   * a RELEASE=1 build links with --defsym BLOG_RING=0 (Makefile): nothing there writes or reads the ring (vecs.h:
   * the console calls compile to nothing; crash.c and diagrun.c record "Not recorded: RAM log (release build)";
   * bootlog.c is empty; bm_stub.c passes 0), and blog_buf is then defined only for an object that names it, which
   * the ASSERT refuses. The ring's 32 KB come back as fast RAM with the idle pages (vecs.c idle_pages) */
  BLOG_RING = DEFINED(BLOG_RING) ? BLOG_RING : 32768;
  PROVIDE(blog_buf = ALIGN(cart_copy + (cart_data_end - cart_data), 16));
  ASSERT(BLOG_RING > 0 || !DEFINED(blog_buf), "blog_buf used in a build without the RAM log ring (BLOG_RING 0)")
  ASSERT(ALIGN(cart_copy + (cart_data_end - cart_data), 16) + BLOG_RING <= 0x00F4E000, "no room for the RAM log")
  /* crash report record (crash.c struct crec: 64-byte head, 8 KB text, 8 KB dump): outside the image,
   * so a ColdReboot or a dead-end alert's reset keeps a record that is still to be written */
  crash_buf = ALIGN(ALIGN(cart_copy + (cart_data_end - cart_data), 16) + BLOG_RING, 16);
  ASSERT(crash_buf + 16448 <= 0x00F4DC00, "no room for the crash report record")
  /* $F4DC00-$F4DFFF: the Mac ROM's exception vectors (../memmap.h MM_ROMVEC, stage2.S takeover) */
  /* RAM behind $BFF000, the page of the CIA area that neither CIA decodes (cart/chip.c mmu_enable) */
  cia_none_page = ALIGN(crash_buf + 16448, 4096);
  /* the CPU's vector table (vbr.c), a page of its own (write protected, chip.c mmu_enable): beside the
   * page above, so one alignment serves both; vbr.c fills it at each cold start: the slots, the Line-A
   * site set and exec's handlers (vecs.h AL_SET, VBR_EXEC) */
  vbr_tab = cia_none_page + 4096;
  ASSERT(vbr_tab + 4096 <= 0x00F4D000, "no room for the page at $BFF000 and vbr_tab")
  /* room left: how far the end of the crash record (image, data copy, RAM log and record, in 16-byte
   * steps) can still move before the two pages above reach $F4DC00; the build prints it (Makefile).
   * The pages then end at $F4D000 at the latest, a page below the Mac ROM's vectors */
  cart_room = ((0x00F4DC00 - 8192) & ~0xFFF) - (crash_buf + 16448);
  /* $F4D000-$F4DBFF, the rest of that page: zeroed buffers that need not be in the image (vecs.h HIBSS), cleared at
   * every start (vecs.c cart_state; stage 2 zeroes the block at the takeover) */
  .hibss 0x00F4D000 (NOLOAD) : { hibss = .; *(.hibss) . = ALIGN(4); hibss_end = .; }
  ASSERT(hibss_end <= 0x00F4DC00, "no room for .hibss below the Mac ROM's vectors")
  /DISCARD/ : { *(.note*) *(.comment) *(.eh_frame*) }
}
