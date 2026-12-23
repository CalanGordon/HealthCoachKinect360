// Stands in for xsdk's thread.h where src/link.c and src/player_watch.c are tested on GitHub's machine (tests/link_host.c,
// tests/watch_test.c).
#ifndef HOST_XSDK_THREAD_H
#define HOST_XSDK_THREAD_H

#include <stdint.h>

#include "xsdk/kernel.h"

#define XSDK_CURRENT_THREAD ((HANDLE)0xFFFFFFFE)

int32_t xsdk_thread_sleep(uint32_t milliseconds);
NTSTATUS xsdk_thread_set_priority(HANDLE thread, int32_t priority, int32_t *previous);

#endif
