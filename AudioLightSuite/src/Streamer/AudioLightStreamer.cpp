#define _CRT_SECURE_NO_WARNINGS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shobjidl.h>
#ifdef _DEBUG
#define _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif //_DEBUG
#include "Config\StartupOptions.h"
#include "StreamerRuntime.h"
#include "Utils\MessageBoxUtils.h"

#pragma comment(lib, "Crypt32.lib")
#pragma comment(lib, "Shell32.lib")

// -----------------------------------------------------------------------------

static constexpr GUID STREAMER_GUID = { 0x8d93b6c8, 0xc642, 0x4d5e, { 0x8e, 0x9a, 0xfd, 0x78, 0x02, 0x88, 0xb6, 0x76 } };

static HRESULT SetAppUserModelId() noexcept;

// -----------------------------------------------------------------------------

INT APIENTRY wWinMain(_In_ HINSTANCE hInstance, _In_opt_ HINSTANCE hPrevInstance, _In_ LPWSTR lpCmdLineW, _In_ INT nCmdShow)
{
    HRESULT hRes;
    LPCSTR szStartupError = nullptr;

#ifdef _DEBUG
    //_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF | _CRTDBG_CHECK_CRT_DF | _CRTDBG_LEAK_CHECK_DF);
#endif //_DEBUG

    // WebView and the window size use physical pixels for the current monitor.
    if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) && GetLastError() != ERROR_ACCESS_DENIED)
    {
        return (int)HRESULT_FROM_WIN32(GetLastError());
    }

    // Set the process identity before any dialog or other window is created.
    hRes = SetAppUserModelId();
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to set the application identity.", L"Audio Light Streamer", hRes);
        return (int)hRes;
    }

    // Let the dashboard report invalid startup options after it opens.
    hRes = ParseCommandLine(lpCmdLineW, &szStartupError);
    return (int)RunStreamerRuntime(hInstance, FAILED(hRes) ? szStartupError : nullptr);
}

static HRESULT SetAppUserModelId() noexcept
{
    WCHAR szGuidW[39];
    WCHAR szAppIdW[80];

    if (::StringFromGUID2(STREAMER_GUID, szGuidW, _countof(szGuidW)) == 0 ||
        swprintf_s(szAppIdW, L"AudioLight.Streamer.%.*s", 36, szGuidW + 1) < 0)
    {
        return E_FAIL;
    }
    return ::SetCurrentProcessExplicitAppUserModelID(szAppIdW);
}
