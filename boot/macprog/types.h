#define NO_TYPE 0x3F3F3F3F                               /* four question marks */
/* Type and creator of an Amiga file that has none of its own (drives.c), by its name's extension, else by what it begins with. The one table: a line more is all that a new kind needs.
 * Types: Inside Macintosh, Macintosh Toolbox Essentials, "Finder Interface" (TEXT, PICT, APPL) and those the formats' own Mac programs use. ttxt is the text editor
 * of the Mac OS; 0 is no creator, so a program opens such a file by its own Open dialog. */
static const struct { const char *ext; u32 type, creator; } by_ext[] = {
	{ "txt", 'TEXT', 'ttxt' }, { "doc", 'TEXT', 'ttxt' }, { "readme", 'TEXT', 'ttxt' }, { "guide", 'TEXT', 'ttxt' }, { "asc", 'TEXT', 'ttxt' }, { "ascii", 'TEXT', 'ttxt' }, { "me", 'TEXT', 'ttxt' },
	{ "c", 'TEXT', 'ttxt' }, { "h", 'TEXT', 'ttxt' }, { "s", 'TEXT', 'ttxt' }, { "asm", 'TEXT', 'ttxt' }, { "i", 'TEXT', 'ttxt' }, { "bas", 'TEXT', 'ttxt' }, { "rexx", 'TEXT', 'ttxt' },
	{ "htm", 'TEXT', 'ttxt' }, { "html", 'TEXT', 'ttxt' }, { "tex", 'TEXT', 'ttxt' }, { "csv", 'TEXT', 'ttxt' }, { "hqx", 'TEXT', 0 }, { "prefs", NO_TYPE, 0 }, { "info", NO_TYPE, 0 },
	{ "pict", 'PICT', 'ttxt' }, { "pct", 'PICT', 'ttxt' }, { "gif", 'GIFf', 0 }, { "jpg", 'JPEG', 0 }, { "jpeg", 'JPEG', 0 }, { "tif", 'TIFF', 0 }, { "tiff", 'TIFF', 0 },
	{ "iff", 'ILBM', 0 }, { "ilbm", 'ILBM', 0 }, { "lbm", 'ILBM', 0 }, { "ham", 'ILBM', 0 }, { "png", 'PNGf', 0 }, { "bmp", 'BMP ', 0 }, { "pntg", 'PNTG', 0 }, { "eps", 'EPSF', 0 }, { "pdf", 'PDF ', 0 },
	{ "8svx", '8SVX', 0 }, { "aiff", 'AIFF', 0 }, { "aif", 'AIFF', 0 }, { "aifc", 'AIFC', 0 }, { "wav", 'WAVE', 0 }, { "mod", 'STrk', 0 }, { "mid", 'Midi', 0 }, { "midi", 'Midi', 0 }, { "mov", 'MooV', 0 },
	{ "sit", 'SIT!', 0 }, { "sea", 'APPL', 0 }, { "cpt", 'PACT', 0 }, { "lha", 'LHA ', 0 }, { "lzh", 'LHA ', 0 }, { "lzx", NO_TYPE, 0 }, { "zip", 'ZIP ', 0 }, { "bin", 'BINA', 0 }, { "img", 'dImg', 0 },
};
/* at: where the word stands; what: up to 4 characters; IFF files bear their kind at 8 */
static const struct { u8 at, n; const char *what; u32 type, creator; } by_head[] = {
	{ 8, 4, "ILBM", 'ILBM', 0 }, { 8, 4, "8SVX", '8SVX', 0 }, { 8, 4, "AIFF", 'AIFF', 0 }, { 8, 4, "AIFC", 'AIFC', 0 }, { 8, 4, "WAVE", 'WAVE', 0 }, { 0, 4, "GIF8", 'GIFf', 0 },
	{ 0, 3, "\xFF\xD8\xFF", 'JPEG', 0 }, { 0, 4, "MM\0*", 'TIFF', 0 }, { 0, 4, "II*\0", 'TIFF', 0 }, { 0, 4, "\x89PNG", 'PNGf', 0 }, { 0, 4, "%PDF", 'PDF ', 0 }, { 0, 4, "MThd", 'Midi', 0 },
	{ 0, 4, "SIT!", 'SIT!', 0 }, { 2, 3, "-lh", 'LHA ', 0 }, { 0, 4, "PK\3\4", 'ZIP ', 0 },
};
