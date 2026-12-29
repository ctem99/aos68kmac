/* MacBinary II (docs: "Macintosh Binary Transfer Format 'MacBinary II'", the standard's text): a Mac file with both forks in one file. Used by
 * hook.c, copy.c, ../amiga/macprefs.c */
#ifndef MACBIN_H
#define MACBIN_H
#ifndef MACPROG_H
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef int s32;
#endif
typedef u32 APTR_;
u32 lc(void *base, s32 lvo, u32 d0, u32 d1, u32 d2, u32 d3, u32 a0, u32 a1, u32 a2, u32 a3);
#define MB_HEAD 128
/* The header: 1 length of the name (1 to 63), 2 name, 65 type, 69 creator, 73 Finder flags (high byte), 83 length of the data fork, 87 of the
 * resource fork, 91 and 95 dates, 122 and 123 versions, 124 CRC of the 124 bytes before it; 0, 74 and 82 are 0. The forks follow, each filled
 * up to 128 bytes */
static inline u32 mb_long(const u8 *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }
static inline u32 mb_crc(const u8 *p, u32 n)                /* CRC-CCITT: x^16 + x^12 + x^5 + 1, from 0 */
{
	u32 c = 0, k;
	while (n--) for (c ^= (u32)*p++ << 8, k = 0; k < 8; k++) c = c & 0x8000 ? (c << 1 ^ 0x1021) & 0xFFFF : c << 1;
	return c;
}
/* The type of the file in a MacBinary file with this header, 0 = it is none. Version I has no CRC: bytes 101 to 125 are 0 then */
static inline u32 mb_type(const u8 *h)
{
	u32 k, z = 0;
	if (h[0] || h[74] || h[82] || !h[1] || h[1] > 63 || (mb_long(h + 83) | mb_long(h + 87)) >> 23) return 0;
	if (mb_crc(h, 124) != ((u32)h[124] << 8 | h[125])) { for (k = 101; k < 126; k++) z |= h[k]; if (z) return 0; }
	return mb_long(h + 65);
}
#endif
