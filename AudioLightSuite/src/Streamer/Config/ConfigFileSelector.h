#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

// The caller supplies the stable identifier used to persist this dialog's state.
HRESULT SelectConfigFile(_In_ REFGUID guidClient, _In_opt_ HWND hOwner, _Out_ std::wstring &strPathW, _In_ BOOL bShowErrors = TRUE,
                         _In_opt_ HANDLE hCancel = nullptr);
