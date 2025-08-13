#pragma once
#include "common.h"
#define align aligned
#include "win32/file.h"
#include "win32/io.h"
#undef align

typedef HANDLE OsFileHandle;

#define INVALID_FILE_HANDLE INVALID_HANDLE_VALUE

ssz OsWriteFile(OsFileHandle h, ssz n, u8 buf[n])
{
	assert(n <= (ssz)(u32)-1);
	DWORD written;
	if (!WriteFile(h, buf, (DWORD)n, &written, NULL)) return -1;
	assert(written == n);  // WriteFile never does partial writes
	return (ssz)written;
}

/*void *OsAlloc2MBAligned(void)
{
	
}*/
