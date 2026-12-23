#include "threads.h"

#include "app_log.h"
#include "xsdk/thread.h"

void threads_move(AppThread to, const char *name)
{
	const NTSTATUS status = xsdk_thread_move((uint32_t)to);
	if (!NT_SUCCESS(status))
		app_log("threads: xsdk_thread_move to %u failed for %s: 0x%08X", (unsigned)to, name, (unsigned)status);
}
