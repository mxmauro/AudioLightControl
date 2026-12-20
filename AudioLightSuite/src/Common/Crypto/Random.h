#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// -----------------------------------------------------------------------------

// Fill a caller-owned buffer with bytes from the system cryptographic generator.
HRESULT RandomBytes(_Out_writes_bytes_(nLen) LPBYTE lpBytes, _In_ SIZE_T nLen);
