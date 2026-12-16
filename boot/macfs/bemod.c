/* The back end's side of a load file of the filesystem handler (L:MacFileSystem.hfsplus with be_hfsp.c and
 * hfsplus/, L:MacFileSystem.iso with be_iso.c; Makefile): its start, its entry, and the calls it makes of
 * the server's code (becalls.h). Built once per load file with BE_KIND and BE_OPS set (Makefile). */
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "macfs.h"
#include "becalls.h"

/* The first bytes of the file (macfs.ld keeps .text.entry first): a JMP to the entry, then 'MFBE' at offset 8,
 * which the server checks before it calls the entry (handler.c be_get) */
__asm__(".section .text.entry,\"ax\"\n"
        "\t.globl\t_start\n"
        "_start:\tjmp\tbe_entry\n"
        "\t.word\t0\n"
        "\t.long\t0x4D464245\n"
        "\t.text");

/* The calls of the server: a JMP each (6 bytes, in table order), its address taken from the call table by the
 * entry, so a call costs one instruction more than within one file (the server clears the caches after the
 * entry: handler.c be_get) */
#define BEC_JMP(r, name, core, params) "\t.globl\t" #name "\n" #name ":\t.word\t0x4EF9\n\t.long\t0\n"
__asm__(".section .text.bec_jmp,\"ax\"\n"
        "\t.globl\tbec_jmp\n"
        "bec_jmp:\n"
        BEC_CALLS(BEC_JMP)
        "\t.text");
extern u8 bec_jmp[];
void *bec_copy(void *d, const void *s, size_t n);

/* The server's call table and the kind it loaded this file for: the back end's operations, or 0 when the
 * table is not the one this file was built for */
const struct fsops *be_entry(const struct be_calls *c, int kind)
{
	void (*const *f)(void) = (void (*const *)(void))(c + 1) - BEC_NCALLS;
	u32 i;
	if (c->magic != BEC_MAGIC || c->version != BEC_VERSION || c->size < sizeof *c || kind != BE_KIND) return 0;
	for (i = 0; i < BEC_NCALLS; i++) *(void (**)(void))(bec_jmp + 6 * i + 2) = f[i];
	return &BE_OPS;
}

/* memcpy below 64 bytes, memset and memcmp as libc.c has them, in the file: the HFS+ library calls them about
 * 12 million times in a walk of a tree of 330 objects, which through the server took 1.2 s more of 102 s
 * (bench/fstest TREE under qemu -icount, 2026-12-17) */
void *memcpy(void *d, const void *s, size_t n)
{
	u8 *a = d;
	const u8 *b = s;
	if (n >= 64) return bec_copy(d, s, n);
	while (n--) *a++ = *b++;
	return d;
}

void *memset(void *d, int c, size_t n)
{
	u8 *a = d;
	while (n--) *a++ = (u8)c;
	return d;
}

int memcmp(const void *x, const void *y, size_t n)
{
	const u8 *a = x, *b = y;
	for (; n; n--, a++, b++) if (*a != *b) return *a - *b;
	return 0;
}

int snprintf(char *buf, size_t n, const char *fmt, ...)
{
	va_list ap;
	int r;
	va_start(ap, fmt);
	r = vsnprintf(buf, n, fmt, ap);
	va_end(ap);
	return r;
}
