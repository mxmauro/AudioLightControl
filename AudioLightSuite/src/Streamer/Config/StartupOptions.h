#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>

// -----------------------------------------------------------------------------

typedef struct StartupOptions_s {
    std::wstring strConfigPathW;
} StartupOptions;

// -----------------------------------------------------------------------------

HRESULT ParseCommandLine(_In_z_ LPCWSTR szCmdLineW);

const StartupOptions &GetStartupOptions();
