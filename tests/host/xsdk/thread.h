// Stands in for xsdk's thread.h where src/link.c is tested on GitHub's machine (tests/link_host.c).
#ifndef HOST_XSDK_THREAD_H
#define HOST_XSDK_THREAD_H

#include <stdint.h>

int32_t xsdk_thread_sleep(uint32_t milliseconds);

#endif
