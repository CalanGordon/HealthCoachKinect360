// Stands in for xsdk's kernel.h where src/camera.c is tested on GitHub's machine: the calls it makes, which
// tests/driver.c answers.
#ifndef HOST_XSDK_KERNEL_H
#define HOST_XSDK_KERNEL_H

#include <stdbool.h>
#include <stdint.h>

typedef int32_t NTSTATUS;
typedef uint32_t HANDLE;
typedef struct OBJECT_ATTRIBUTES OBJECT_ATTRIBUTES;

enum {
	STATUS_SUCCESS = 0x00000000,
	STATUS_TIMEOUT = 0x00000102,
	STATUS_PENDING = 0x00000103,
	STATUS_IO_TIMEOUT = (int32_t)0xC00000B5,
	PAGE_READWRITE = 0x00000004,
	SYNCHRONIZATION_EVENT = 1,
	USER_MODE = 1,
};

static inline bool NT_SUCCESS(NTSTATUS status)
{
	return status >= 0;
}

int32_t KeSetEvent(void *event, int32_t increment, uint32_t wait);
void *MmAllocatePhysicalMemoryEx(uint32_t flags, uint32_t size_bytes, uint32_t protect, uint32_t min_address,
	uint32_t max_address, uint32_t alignment);
NTSTATUS NtCreateEvent(HANDLE *event, const OBJECT_ATTRIBUTES *attributes, uint32_t event_type, uint32_t initial_state);
NTSTATUS NtSetEvent(HANDLE event, int32_t *previous_state);
NTSTATUS NtWaitForSingleObjectEx(HANDLE object, uint32_t wait_mode, uint32_t alertable, const int64_t *timeout);
NTSTATUS ObReferenceObjectByHandle(HANDLE handle, uint32_t object_type, uint32_t *out_object);
uint32_t XexGetModuleHandle(const char *module_name, HANDLE *module);
NTSTATUS XexGetProcedureAddress(HANDLE module, uint32_t ordinal, void **address);

#endif
