// Memory that a driver is to write: nothing of it may be waiting in the CPU's cache by then.

#ifndef APP_FLUSH_H
#define APP_FLUSH_H

#include <stdint.h>

static inline void flush(const uint8_t *memory, uint32_t bytes)
{
#ifdef __XSDK__
	for (uint32_t i = 0; i < bytes; i += 128)
		__asm__ volatile("dcbf 0, %0" ::"r"(memory + i) : "memory");
	__asm__ volatile("sync" ::: "memory");
#else
	(void)memory;
	(void)bytes;
#endif
}

#endif
