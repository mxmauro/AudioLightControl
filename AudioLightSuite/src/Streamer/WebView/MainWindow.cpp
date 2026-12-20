#include "MainWindow.h"
#include "resource.h"
#include "Utils\Exception2HR.h"
#include <dwmapi.h>

#pragma comment(lib, "Dwmapi.lib")

static constexpr WCHAR WINDOW_CLASS[] = L"AudioLightStreamerWebViewWindow";

HRESULT CStreamerMainWindow::Initialize(_In_ HINSTANCE hInstance) noexcept
{
    WNDCLASSEXW sClass{};

    sClass.cbSize = sizeof(sClass);
    sClass.lpfnWndProc = WindowProc;
    sClass.hInstance = hInstance;
    sClass.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_MAINICON));
    sClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    sClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    sClass.lpszClassName = WINDOW_CLASS;
    if (!RegisterClassExW(&sClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
    {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    m_hWnd = CreateWindowExW(0, WINDOW_CLASS, L"Audio Light Streamer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1500, 900,
                             nullptr, nullptr, hInstance, this);
    if (m_hWnd)
    {
        BOOL bDark = TRUE;
        RECT sWindow{};
        MONITORINFO sMonitor{ sizeof(sMonitor) };

        // Enforce the DPI-scaled minimum and center the initial window.
        if (GetWindowRect(m_hWnd, &sWindow) && GetMonitorInfoW(MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &sMonitor))
        {
            INT iWidth, iHeight, iX, iY;
            MINMAXINFO sMinimum{};

            iWidth = sWindow.right - sWindow.left;
            iHeight = sWindow.bottom - sWindow.top;
            (void)SendMessageW(m_hWnd, WM_GETMINMAXINFO, 0, reinterpret_cast<LPARAM>(&sMinimum));
            if (iWidth < sMinimum.ptMinTrackSize.x)
            {
                iWidth = sMinimum.ptMinTrackSize.x;
            }
            if (iHeight < sMinimum.ptMinTrackSize.y)
            {
                iHeight = sMinimum.ptMinTrackSize.y;
            }
            iX = sMonitor.rcWork.left + (sMonitor.rcWork.right - sMonitor.rcWork.left - iWidth) / 2;
            iY = sMonitor.rcWork.top + (sMonitor.rcWork.bottom - sMonitor.rcWork.top - iHeight) / 2;
            (void)SetWindowPos(m_hWnd, nullptr, iX, iY, iWidth, iHeight, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        (void)DwmSetWindowAttribute(m_hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &bDark, sizeof(bDark));
    }
    return m_hWnd ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

VOID CStreamerMainWindow::Show() const noexcept
{
    ShowWindow(m_hWnd, SW_SHOWDEFAULT);
    UpdateWindow(m_hWnd);
}

VOID CStreamerMainWindow::Finalize() noexcept
{
    if (m_hWnd)
    {
        DestroyWindow(m_hWnd);
        m_hWnd = nullptr;
    }
}

LRESULT CALLBACK CStreamerMainWindow::WindowProc(_In_ HWND hWnd, _In_ UINT uMessage, _In_ WPARAM wParam, _In_ LPARAM lParam) noexcept
{
    CStreamerMainWindow *pWindow = reinterpret_cast<CStreamerMainWindow *>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

    if (uMessage == WM_NCCREATE)
    {
        pWindow = static_cast<CStreamerMainWindow *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pWindow));
        pWindow->m_hWnd = hWnd;
    }
    if (pWindow)
    {
        switch (uMessage)
        {
        case CONFIGURATION_FINISHED:
            if (pWindow->m_cConfigurationFinished)
            {
                (void)TranslateToHresult([&]()
                {
                    pWindow->m_cConfigurationFinished();
                });
            }
            return 0;
        case WM_GETMINMAXINFO:
        {
            UINT uDpi;
            RECT sRect;
            MINMAXINFO *pInfo;

            uDpi = GetDpiForWindow(hWnd);
            sRect = { 0, 0, MulDiv(1280, uDpi, 96), MulDiv(720, uDpi, 96) };
            AdjustWindowRectExForDpi(&sRect, static_cast<DWORD>(GetWindowLongPtrW(hWnd, GWL_STYLE)), FALSE,
                                     static_cast<DWORD>(GetWindowLongPtrW(hWnd, GWL_EXSTYLE)), uDpi);
            pInfo = reinterpret_cast<MINMAXINFO *>(lParam);

            pInfo->ptMinTrackSize.x = sRect.right - sRect.left;
            pInfo->ptMinTrackSize.y = sRect.bottom - sRect.top;
            return 0;
        }
        case WM_DPICHANGED:
        {
            const RECT *pRect = reinterpret_cast<const RECT *>(lParam);

            SetWindowPos(hWnd, nullptr, pRect->left, pRect->top, pRect->right - pRect->left, pRect->bottom - pRect->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            return 0;
        }
        case WM_SIZE:
            if (pWindow->m_cResize)
            {
                (void)TranslateToHresult([&]()
                {
                    pWindow->m_cResize();
                });
            }
            break;
        case WM_CLOSE:
        {
            BOOL bClose = TRUE;
            HRESULT hRes = S_OK;

            if (pWindow->m_cClose)
            {
                hRes = TranslateToHresult([&]()
                {
                    bClose = pWindow->m_cClose();
                });
            }
            if (FAILED(hRes) || !bClose)
            {
                return 0;
            }
            DestroyWindow(hWnd);
            return 0;
        }
        case WM_DESTROY:
            pWindow->m_hWnd = nullptr;
            PostQuitMessage(0);
            return 0;
        }
    }
    return DefWindowProcW(hWnd, uMessage, wParam, lParam);
}
