#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// -----------------------------------------------------------------------------

// Combine an HRESULT with its system description for a user-facing error dialog.
int ErrorMessageBoxW(_In_opt_ HWND hWnd, _In_opt_z_ LPCWSTR szMessageW, _In_opt_z_ LPCWSTR szCaptionW, _In_ HRESULT hRes);
