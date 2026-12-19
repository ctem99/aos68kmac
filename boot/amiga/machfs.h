/* machfs.c: a new HFS volume on a hard drive's partition, for the installer (installer.c) */
struct mac_medium {
	unsigned int start, count;                                      /* the partition, in 512-byte blocks */
	int (*read)(unsigned int lba, unsigned char *buf, unsigned int bytes);              /* 0: done */
	int (*write)(unsigned int lba, const unsigned char *buf, unsigned int bytes);
	void (*wrote)(unsigned int kb);                                 /* KB written so far; may be 0 */
};
#define MAC_NAME 27                      /* characters of a volume name (Inside Macintosh: Files, drVN: Str27) */
/* KB that mac_format writes on a volume of so many MB, about: the two trees, each 1/128 of it (libhfs/hfs.c hfs_format) */
#define MAC_KB(mb) ((mb) * 16 + 64)
void mac_init(void *sys, void *dos);                                     /* before anything else of it, memcpy included */
int mac_format(const struct mac_medium *m, const char *name);           /* name in ISO Latin-1; 0: made */
int mac_name(const char *name);                                         /* 0: can be a volume's name */
