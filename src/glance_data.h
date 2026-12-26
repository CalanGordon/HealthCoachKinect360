// What the net of src/glance.h has learnt, as bytes in the program: data/glance.bin, which src/net.h says how to read; and one picture
// with what the net said of it where it learnt, the first of data/glance_tries.bin.

#ifndef APP_GLANCE_DATA_H
#define APP_GLANCE_DATA_H

#include <stddef.h>
#include <stdint.h>

extern const uint8_t glance_data[];
extern const uint8_t glance_data_end[];
extern const uint8_t glance_try_data[];

static inline size_t glance_data_bytes(void)
{
	return (size_t)(glance_data_end - glance_data);
}

#endif
