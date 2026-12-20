#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

// -----------------------------------------------------------------------------

// An empty path leaves configuration selection to the dashboard.
typedef struct StartupOptions_s {
    std::wstring strConfigPathW;
} StartupOptions;

// -----------------------------------------------------------------------------

HRESULT ParseCommandLine(_In_z_ LPCWSTR szCmdLineW, _Out_opt_ LPCSTR *lpszError = nullptr);

const StartupOptions &GetStartupOptions();
