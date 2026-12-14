/* SPDX-License-Identifier: GPL-2.0-or-later */
#pragma once

#define WIN32_NO_STATUS
#include <Windows.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <winternl.h>
#include <stdint.h>
#include <stdbool.h>

typedef enum { MemoryMappedFilenameInformation = 2 } MAPPED_FILENAME_INFO_CLASS;
typedef NTSTATUS(STDMETHODCALLTYPE *fn_NtQueryVirtualMemory)(HANDLE, PVOID, MAPPED_FILENAME_INFO_CLASS, PVOID, SIZE_T,
							     PSIZE_T);

struct dll_blocklist_lookup {
	fn_NtQueryVirtualMemory query;
	LPVOID(WINAPI *allocate)(LPVOID, SIZE_T, DWORD, DWORD);
	bool (*matches)(const wchar_t *, size_t, uint32_t);
	DECLSPEC_ALIGN(8) volatile LONG64 failures;
};

static inline bool is_mapped_image_blocked(struct dll_blocklist_lookup *lookup, HANDLE process, void *base,
					   uint32_t timestamp)
{
	struct {
		UNICODE_STRING name;
		wchar_t path[MAX_PATH];
	} local = {0};
	UNICODE_STRING *name = &local.name;
	SIZE_T capacity = sizeof(local), bytes = 0;
	NTSTATUS status = lookup->query(process, base, MemoryMappedFilenameInformation, name, capacity, &bytes);
	if (status == STATUS_BUFFER_OVERFLOW || status == STATUS_BUFFER_TOO_SMALL ||
	    status == STATUS_INFO_LENGTH_MISMATCH) {
		// K32GetMappedFileNameW can truncate internally. Query the counted NT path without using the loader heap.
		capacity = sizeof(*name) + (UNICODE_STRING_MAX_CHARS + 1) * sizeof(wchar_t);
		name = (UNICODE_STRING *)lookup->allocate(NULL, capacity, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
		if (name) {
			bytes = 0;
			status = lookup->query(process, base, MemoryMappedFilenameInformation, name, capacity, &bytes);
		}
	}

	bool blocked = false;
	if (name && status >= 0 && bytes >= sizeof(*name) && bytes <= capacity &&
	    name->Buffer == (wchar_t *)(name + 1) && name->Length && name->Length % sizeof(wchar_t) == 0 &&
	    name->Length <= name->MaximumLength && name->Length <= bytes - sizeof(*name)) {
		blocked = lookup->matches(name->Buffer, name->Length / sizeof(wchar_t), timestamp);
	} else {
		InterlockedIncrement64(&lookup->failures);
	}
	if (name && name != &local.name) {
		VirtualFree(name, 0, MEM_RELEASE);
	}
	return blocked;
}
