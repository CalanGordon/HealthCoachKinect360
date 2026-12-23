// The lettering tools/font.c made, as bytes in the program: font.bin from the folder the build names.

#ifndef APP_FONT_DATA_H
#define APP_FONT_DATA_H

#include <stddef.h>
#include <stdint.h>

extern const uint8_t font_data[];
extern const uint8_t font_data_end[];

static inline size_t font_data_bytes(void)
{
	return (size_t)(font_data_end - font_data);
}

#endif
