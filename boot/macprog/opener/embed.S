/* the opener's resource fork, as ../shell.c lays it over the Finder's */
	.section .rodata
	.balign	4
	.globl	opener_rsrc, opener_rsrc_end
opener_rsrc:
	.incbin	"opener.rsrc"
opener_rsrc_end:
/* the program that stands in this one's place after REMOVE (../remove.c) */
	.balign	4
	.globl	missing_prog, missing_end
missing_prog:
	.incbin	"NoMacProgram"
missing_end:
