/* The Kickstart modules switched off (devices/romdev.c romdev_patch, by RomTag name). Two kinds: a module the cartridge
 * replaces, whose replacement lives in cart/devices/ (or the directory named) with its own RomTag (romtags.S) under the
 * SAME name; and a module for hardware a Mac does not have, which nothing replaces (opening it fails as on an Amiga
 * without that hardware). To switch off another module: add its name here; to replace one, also a RomTag + code.
 * tests/kssites.py and kickfile/kssites.h read the names here and leave out the write sites inside these modules. */
#ifndef KSHIDDEN_H
#define KSHIDDEN_H
static const char *const ks_hidden[] = {
	/* replaced by the cartridge */
	"battclock.resource",       /* battclock.c: Macintosh RTC instead of the $DC0000 clock chip */
	"audio.device",             /* audio.c: native audio.device on the Mac sound chip (ASC/EASC) */
	"bootmenu",                 /* cart/bootmenu/: the Early Startup Control with the port's own pages */
	"trackdisk.device",         /* cart/floppy/: DF0:-DF3: on ADF images in RAM, no floppy hardware */
	/* no such hardware on a Mac; nothing of the port opens them */
	"scsi.device",              /* the A600/A1200/A4000 IDE (Gayle) driver; disks: macscsi.device (cart/scsi.c) */
	"card.resource",            /* PCMCIA (Gayle) */
	"carddisk.device",          /* PCMCIA memory cards, through card.resource */
	"A4000 bonus",              /* 40.068 A4000: Ramsey's page and burst mode ($DE0003, $DE0043), set from code copied to
	                             * chip RAM that reads and writes $07F7FFF0-$07F7FFFF */
	/* serial.device and parallel.device are disk modules in 3.1 (DEVS:): the cartridge residents of
	 * the same name are simply found first. Not replaced, fine on the virtual chips or absent
	 * hardware: see the report/README list. */
	0
};
#define KS_NHIDDEN ((int)(sizeof ks_hidden / sizeof ks_hidden[0]) - 1)
#endif
