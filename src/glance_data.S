// data/glance.bin and the first of data/glance_tries.bin, both made by tools/learn.py (src/glance_data.h): a Sample (tools/sample.h)
// and the 301 numbers that the net said of it.
	.section .rodata, "a"
	.balign 16
	.globl glance_data
glance_data:
	.incbin "glance.bin"
	.globl glance_data_end
glance_data_end:
	.byte 0
	.balign 16
	.globl glance_try_data
glance_try_data:
	.incbin "glance_tries.bin", 0, 12632 + 4 * 301
	.byte 0
#ifdef __linux__
	.section .note.GNU-stack, "", %progbits
#endif
