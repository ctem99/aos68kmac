/* hfscat_test: drives/hfscat.h on an HFS volume image of the host (tests/hfscat_test.py, make hfscat-test).
 * usage: hfscat_test <image> <first block of the volume> <list>
 * <list>: one path a line, drawers and the file with "/" between, from the root (directory ID 2).
 * Output a line: "<path>\t<bytes>\t<extents>\t<CRC-32 of the data fork>\t<extents as block:count,...>"
 * (512-byte blocks from the volume's first), the fork read through hcat_fork (the three extents of the
 * catalog record, then the extents overflow file), or
 * "Not found: <path>" / "Not read: <path>"; exit status 1 with any of the two. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../drives/hfscat.h"

static FILE *img;
static int rd(void *ctx, unsigned int lba, void *buf)
{
	(void)ctx;
	return fseek(img, (long)lba * 512, SEEK_SET) || fread(buf, 512, 1, img) != 1;
}
static unsigned int crc32(unsigned int c, const unsigned char *p, unsigned int n)   /* the CRC-32 of zlib */
{
	int k;
	c = ~c;
	while (n--) {
		c ^= *p++;
		for (k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1));
	}
	return ~c;
}

int main(int argc, char **argv)
{
	static struct hcat c;
	static unsigned char buf[512];
	char line[512];
	FILE *list;
	int bad = 0;

	if (argc != 4 || !(img = fopen(argv[1], "rb")) || !(list = fopen(argv[3], "r"))) {
		fprintf(stderr, "usage: hfscat_test <image> <first block of the volume> <list>\n");
		return 2;
	}
	c.rd = rd; c.start = (unsigned int)strtoul(argv[2], 0, 0);
	if (hcat_open(&c)) { printf("Not opened: %s (no HFS master directory block)\n", argv[1]); return 1; }
	while (fgets(line, sizeof line, list)) {
		unsigned int id = 2, fid = 0, size = 0, ext[6], a, blk, left, k, s, crc = 0, done = 0, runs = 0, per = c.ab / 512;
		unsigned short e3[6];
		char *p = line, *q;
		static char where[65536];
		int ok = 1, w = 0;
		line[strcspn(line, "\n")] = 0;
		if (!line[0]) continue;
		while ((q = strchr(p, '/')) && ok) {
			*q = 0;
			ok = !hcat_dir(&c, id, p, &id);
			*q = '/';
			p = q + 1;
		}
		if (!ok || hcat_file(&c, id, p, e3, &size, &fid)) { printf("Not found: %s\n", line); bad = 1; continue; }
		for (k = 0; k < 6; k++) ext[k] = e3[k];
		for (a = 0; done < size && ok; a += left, runs++) {
			if (hcat_fork(&c, fid, ext, a, &blk, &left) || !left) { ok = 0; break; }
			if (w < (int)sizeof where - 32) w += sprintf(where + w, "%s%u:%u", w ? "," : "", c.abst + blk * per, left * per);
			for (k = 0; k < left && done < size && ok; k++)
				for (s = 0; s < per && done < size; s++) {
					unsigned int n = size - done < 512 ? size - done : 512;
					if (rd(0, c.start + c.abst + (blk + k) * per + s, buf)) { ok = 0; break; }
					crc = crc32(crc, buf, n);
					done += n;
				}
		}
		if (!ok) { printf("Not read: %s\n", line); bad = 1; continue; }
		where[w] = 0;
		printf("%s\t%u\t%u\t%08x\t%s\n", line, size, runs, crc, where);
	}
	return bad;
}
