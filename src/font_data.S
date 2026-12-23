// font.bin, which tools/font.c made as the app is built (src/font_data.h).
	.section .rodata, "a"
	.balign 16
	.globl font_data
font_data:
	.incbin "font.bin"
	.globl font_data_end
font_data_end:
	.byte 0
#ifdef __linux__
	.section .note.GNU-stack, "", %progbits
#endif
