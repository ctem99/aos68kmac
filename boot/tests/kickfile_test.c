/* Host side of tests/kickfile_test.py: kickfile/kssites.h on a Kickstart image file (512 KB, or 256 KB taken twice).
 * Prints the plain sites, the Line-A sites, the hash of the latter's words, whether a list ran out, and the two
 * encoded tables as cart/vecs.c struct ks_data holds them. */
#include <stdio.h>
#include "../kickfile/kssites.h"

int main(int argc, char **argv)
{
	static unsigned char rom[KS_LEN], tab[8 * KSS_MAX];
	static struct kss s;
	FILE *f = argc == 2 ? fopen(argv[1], "rb") : 0;
	unsigned int h;
	int i, n, ns, na, off;
	if (!f) { fprintf(stderr, "Not read: %s\n", argc == 2 ? argv[1] : "no image file named"); return 1; }
	n = (int)fread(rom, 1, KS_LEN, f);
	fclose(f);
	if (n == KS_LEN / 2) for (i = 0; i < n; i++) rom[n + i] = rom[i];
	else if (n != KS_LEN) { fprintf(stderr, "Not an image of 512 or 256 KB: %s\n", argv[1]); return 1; }
	kss_find(&s, rom);
	n = kss_encode(&s, tab, sizeof tab, &ns, &na, &off, &h);
	printf("%d %d %u %d ", ns, na, h, s.full);
	for (i = 0; i < off; i++) printf("%02x", tab[i]);
	printf(" ");
	for (; i < n; i++) printf("%02x", tab[i]);
	printf("\n");
	return 0;
}
