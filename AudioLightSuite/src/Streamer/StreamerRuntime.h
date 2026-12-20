#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

// -----------------------------------------------------------------------------

// Own the dashboard and live audio runtime until its window closes.
HRESULT RunStreamerRuntime(_In_ HINSTANCE hInstance, _In_opt_z_ LPCSTR szStartupError = nullptr) noexcept;
