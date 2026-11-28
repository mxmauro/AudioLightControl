#include "FourPaneShell.h"
#include "Utils\WinRegistry.h"
#include <windowsx.h>
#include <algorithm>
#include <cmath>

// -----------------------------------------------------------------------------

static constexpr INT SPLITTER_WIDTH = 6;
static constexpr INT MIN_PANE_WIDTH = 180;
static constexpr INT MIN_PANE_HEIGHT = 140;
static constexpr LPCWSTR SPLITTER_REGISTRY_KEY = L"SOFTWARE\\AudioLightStreamer\\EffectPreview";

static INT CalculateTerminalScrollBarThickness(_In_ HWND hWnd) noexcept;

// -----------------------------------------------------------------------------

CFourPaneShell::~CFourPaneShell() noexcept
{
    Finalize();
}

HRESULT CFourPaneShell::Initialize(_In_ HINSTANCE hInstance, _In_z_ LPCWSTR szCaptionW, _In_opt_ HICON hIcon,
                                   _In_opt_ HICON hSmallIcon) noexcept
{
    WNDCLASSEXW sWindowClass{};
    RECT rcClient;
    HRESULT hRes;

    if ((!hInstance) || (!szCaptionW))
    {
        return E_INVALIDARG;
    }
    Finalize();
    m_hInstance = hInstance;
    m_hIcon = hIcon;
    m_hSmallIcon = hSmallIcon;
    swprintf_s(m_szClassNameW, L"AudioLightPreview%08X", static_cast<DWORD>(::GetTickCount64()));
    sWindowClass.cbSize = sizeof(sWindowClass);
    sWindowClass.style = CS_HREDRAW | CS_VREDRAW;
    sWindowClass.lpfnWndProc = StaticWndProc;
    sWindowClass.hInstance = hInstance;
    sWindowClass.hIcon = hIcon;
    sWindowClass.hIconSm = hSmallIcon;
    sWindowClass.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    sWindowClass.lpszClassName = m_szClassNameW;
    if (::RegisterClassExW(&sWindowClass) == 0)
    {
        hRes = HRESULT_FROM_WIN32(::GetLastError());
        Finalize();
        return hRes;
    }
    m_hWnd = ::CreateWindowExW(WS_EX_APPWINDOW, m_szClassNameW, szCaptionW, WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1500,
                               900, nullptr, nullptr, hInstance, this);
    if (!m_hWnd)
    {
        hRes = HRESULT_FROM_WIN32(::GetLastError());
        Finalize();
        return hRes;
    }
    LoadSplitterPositions();
    hRes = CreatePanes();
    if (FAILED(hRes))
    {
        Finalize();
        return hRes;
    }
    ResizeToMinimumWindowSize();
    if (::GetClientRect(m_hWnd, &rcClient) != FALSE)
    {
        FitColumnWidths(rcClient.bottom);
    }
    LayoutPanes();
    return S_OK;
}

VOID CFourPaneShell::Finalize() noexcept
{
    m_cDevicesPane.Finalize();
    m_cColorPane.Finalize();
    m_cAudioPane.Finalize();
    m_cEffectsPane.Finalize();
    if (m_hWnd && ::IsWindow(m_hWnd) != FALSE)
    {
        ::DestroyWindow(m_hWnd);
    }
    m_hWnd = nullptr;
    if (m_hInstance && m_szClassNameW[0] != 0)
    {
        ::UnregisterClassW(m_szClassNameW, m_hInstance);
    }
    m_hInstance = nullptr;
    m_szClassNameW[0] = 0;
    m_eDragSplitter = DragSplitter_t::None;
}

HRESULT CFourPaneShell::ProcessMessages(_In_opt_ BOOL bWaitForMessage) noexcept
{
    MSG sMessage;
    int iResult;

    if (!m_hWnd)
    {
        return E_FAIL;
    }
    if (bWaitForMessage != FALSE)
    {
        if (!::PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
        {
            return S_FALSE;
        }
    }
    else
    {
        iResult = ::GetMessageW(&sMessage, nullptr, 0, 0);
        if (iResult < 0)
        {
            return HRESULT_FROM_WIN32(::GetLastError());
        }
        if (iResult == 0)
        {
            return static_cast<HRESULT>(sMessage.wParam);
        }
    }
    if (sMessage.message == WM_QUIT)
    {
        return static_cast<HRESULT>(sMessage.wParam);
    }
    ::TranslateMessage(&sMessage);
    ::DispatchMessageW(&sMessage);
    return S_FALSE;
}

VOID CFourPaneShell::Show(_In_opt_ WORD wShowWindow) noexcept
{
    if (wShowWindow == SW_SHOWDEFAULT)
    {
        wShowWindow = SW_NORMAL;
    }
    ::ShowWindow(m_hWnd, wShowWindow);
    ::UpdateWindow(m_hWnd);
}

VOID CFourPaneShell::RequestShutdown(_In_ HRESULT hRes) noexcept
{
    ::PostQuitMessage(static_cast<int>(hRes));
}

VOID CFourPaneShell::OnDestroy(_In_ DestroyEventCallback_t cDestroyEventCallback) noexcept
{
    m_cDestroyEventCallback = cDestroyEventCallback;
}

VOID CFourPaneShell::ConfigureEffectsTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    if (iColumns > 0)
    {
        m_iEffectsColumns = iColumns;
    }
    if (iRows > 0)
    {
        m_iEffectsRows = iRows;
    }
}

VOID CFourPaneShell::ConfigureAudioTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    if (iColumns > 0)
    {
        m_iAudioColumns = iColumns;
    }
    if (iRows > 0)
    {
        m_iAudioRows = iRows;
    }
}

VOID CFourPaneShell::ConfigureColorTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    if (iColumns > 0)
    {
        m_iColorColumns = iColumns;
    }
    if (iRows > 0)
    {
        m_iColorRows = iRows;
    }
}

VOID CFourPaneShell::ConfigureDevicesTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    if (iColumns > 0)
    {
        m_iDevicesColumns = iColumns;
    }
    if (iRows > 0)
    {
        m_iDevicesRows = iRows;
    }
}

LRESULT CALLBACK CFourPaneShell::StaticWndProc(_In_ HWND hWnd, _In_ UINT uMessage, _In_ WPARAM wParam, _In_ LPARAM lParam) noexcept
{
    CFourPaneShell *lpThis = reinterpret_cast<CFourPaneShell *>(::GetWindowLongPtrW(hWnd, GWLP_USERDATA));

    if (uMessage == WM_NCCREATE)
    {
        LPCREATESTRUCTW lpCreate = reinterpret_cast<LPCREATESTRUCTW>(lParam);

        lpThis = reinterpret_cast<CFourPaneShell *>(lpCreate->lpCreateParams);
        ::SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(lpThis));
    }
    return lpThis ? lpThis->WndProc(hWnd, uMessage, wParam, lParam) : ::DefWindowProcW(hWnd, uMessage, wParam, lParam);
}

LRESULT CFourPaneShell::WndProc(_In_ HWND hWnd, _In_ UINT uMessage, _In_ WPARAM wParam, _In_ LPARAM lParam) noexcept
{
    switch (uMessage)
    {
        case WM_GETMINMAXINFO:
            SetMinimumTrackSize(hWnd, reinterpret_cast<LPMINMAXINFO>(lParam));
            return 0;

        case WM_SIZE:
            FitColumnWidths(HIWORD(lParam));
            LayoutPanes();
            ::InvalidateRect(hWnd, nullptr, FALSE);
            return 0;

        case WM_SYSCOLORCHANGE:
            ::InvalidateRect(hWnd, nullptr, TRUE);
            return 0;

        case WM_PAINT:
            {
                PAINTSTRUCT sPaint{};
                HDC hDc = ::BeginPaint(hWnd, &sPaint);

                PaintSplitters(hDc);
                ::EndPaint(hWnd, &sPaint);
            }
            return 0;

        case WM_LBUTTONDOWN:
            BeginSplitterDrag(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;

        case WM_MOUSEMOVE:
            UpdateSplitterDrag(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;

        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            EndSplitterDrag();
            return 0;

        case WM_DESTROY:
            if (m_cDestroyEventCallback)
            {
                m_cDestroyEventCallback();
            }
            ::PostQuitMessage(0);
            return 0;
    }
    return ::DefWindowProcW(hWnd, uMessage, wParam, lParam);
}

HRESULT CFourPaneShell::CreatePanes() noexcept
{
    CTUiWindowManager::InitParams_t sInitParams{};
    HRESULT hRes;

    sInitParams.hInstance = m_hInstance;
    sInitParams.hParentWnd = m_hWnd;
    sInitParams.szCaptionW = L"Effects";
    sInitParams.iCols = m_iEffectsColumns;
    sInitParams.iRows = m_iEffectsRows;
    hRes = m_cEffectsPane.Initialize(sInitParams);
    if (FAILED(hRes))
    {
        return hRes;
    }
    sInitParams.szCaptionW = L"Audio / Analysis";
    sInitParams.iCols = m_iAudioColumns;
    sInitParams.iRows = m_iAudioRows;
    hRes = m_cAudioPane.Initialize(sInitParams);
    if (FAILED(hRes))
    {
        return hRes;
    }
    sInitParams.szCaptionW = L"Color Override";
    sInitParams.iCols = m_iColorColumns;
    sInitParams.iRows = m_iColorRows;
    hRes = m_cColorPane.Initialize(sInitParams);
    if (FAILED(hRes))
    {
        return hRes;
    }
    sInitParams.szCaptionW = L"Devices";
    sInitParams.iCols = m_iDevicesColumns;
    sInitParams.iRows = m_iDevicesRows;
    return m_cDevicesPane.Initialize(sInitParams);
}

VOID CFourPaneShell::FitColumnWidths(_In_ INT iHeight) noexcept
{
    SIZE sEffectsPreferred{};
    SIZE sDevicesPreferred{};
    INT iScrollBarThickness;

    if (iHeight <= 0)
    {
        return;
    }
    iScrollBarThickness = CalculateTerminalScrollBarThickness(m_hWnd);
    if (SUCCEEDED(m_cEffectsPane.GetPreferredWindowSize(&sEffectsPreferred)))
    {
        m_iEffectsWidth = (std::max)(MIN_PANE_WIDTH, static_cast<INT>(sEffectsPreferred.cx) +
                                     ((sEffectsPreferred.cy > iHeight) ? iScrollBarThickness : 0));
    }
    if (SUCCEEDED(m_cDevicesPane.GetPreferredWindowSize(&sDevicesPreferred)))
    {
        m_iDevicesWidth = (std::max)(MIN_PANE_WIDTH, static_cast<INT>(sDevicesPreferred.cx) +
                                     ((sDevicesPreferred.cy > iHeight) ? iScrollBarThickness : 0));
    }
}

BOOL CFourPaneShell::GetMinimumWindowSize(_In_ HWND hWnd, _Out_ LPSIZE lpSize) noexcept
{
    SIZE sEffectsPreferred{ MIN_PANE_WIDTH, 0 };
    SIZE sAudioPreferred{ MIN_PANE_WIDTH, 0 };
    SIZE sColorPreferred{ MIN_PANE_WIDTH, MIN_PANE_HEIGHT };
    SIZE sDevicesPreferred{ MIN_PANE_WIDTH, 0 };
    RECT rcWindow{};
    LONG_PTR lStyle;
    LONG_PTR lExStyle;
    INT iEffectsWidth;
    INT iCenterWidth;
    INT iDevicesWidth;
    INT iScrollBarThickness;
    UINT uiDpi;

    if ((!hWnd) || (!lpSize))
    {
        return FALSE;
    }
    m_cEffectsPane.GetPreferredWindowSize(&sEffectsPreferred);
    m_cAudioPane.GetPreferredWindowSize(&sAudioPreferred);
    m_cColorPane.GetPreferredWindowSize(&sColorPreferred);
    m_cDevicesPane.GetPreferredWindowSize(&sDevicesPreferred);
    iScrollBarThickness = CalculateTerminalScrollBarThickness(hWnd);
    iEffectsWidth = (std::max)(MIN_PANE_WIDTH, static_cast<INT>(sEffectsPreferred.cx)) + iScrollBarThickness;
    iCenterWidth = (std::max)(MIN_PANE_WIDTH, (std::max)(static_cast<INT>(sAudioPreferred.cx),
                                                          static_cast<INT>(sColorPreferred.cx))) + iScrollBarThickness;
    iDevicesWidth = (std::max)(MIN_PANE_WIDTH, static_cast<INT>(sDevicesPreferred.cx)) + iScrollBarThickness;
    rcWindow.right = iEffectsWidth + iCenterWidth + iDevicesWidth + SPLITTER_WIDTH * 2;
    rcWindow.bottom = static_cast<LONG>(sColorPreferred.cy) * 2 + SPLITTER_WIDTH;
    lStyle = ::GetWindowLongPtrW(hWnd, GWL_STYLE);
    lExStyle = ::GetWindowLongPtrW(hWnd, GWL_EXSTYLE);
    uiDpi = ::GetDpiForWindow(hWnd);
    if (uiDpi == 0)
    {
        uiDpi = USER_DEFAULT_SCREEN_DPI;
    }
    if (::AdjustWindowRectExForDpi(&rcWindow, static_cast<DWORD>(lStyle), FALSE, static_cast<DWORD>(lExStyle), uiDpi) == FALSE)
    {
        return FALSE;
    }
    lpSize->cx = rcWindow.right - rcWindow.left;
    lpSize->cy = rcWindow.bottom - rcWindow.top;
    return TRUE;
}

VOID CFourPaneShell::ResizeToMinimumWindowSize() noexcept
{
    RECT rcWindow;
    SIZE sMinimumWindow{};
    INT iWidth;
    INT iHeight;

    if (!GetMinimumWindowSize(m_hWnd, &sMinimumWindow) || ::GetWindowRect(m_hWnd, &rcWindow) == FALSE)
    {
        return;
    }
    iWidth = (std::max)(rcWindow.right - rcWindow.left, sMinimumWindow.cx);
    iHeight = (std::max)(rcWindow.bottom - rcWindow.top, sMinimumWindow.cy);
    if (iWidth != rcWindow.right - rcWindow.left || iHeight != rcWindow.bottom - rcWindow.top)
    {
        ::SetWindowPos(m_hWnd, nullptr, 0, 0, iWidth, iHeight, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

VOID CFourPaneShell::SetMinimumTrackSize(_In_ HWND hWnd, _Inout_ LPMINMAXINFO lpMinMaxInfo) noexcept
{
    SIZE sMinimumWindow{};

    if ((!lpMinMaxInfo) || !GetMinimumWindowSize(hWnd, &sMinimumWindow))
    {
        return;
    }
    lpMinMaxInfo->ptMinTrackSize.x = sMinimumWindow.cx;
    lpMinMaxInfo->ptMinTrackSize.y = sMinimumWindow.cy;
}

VOID CFourPaneShell::LayoutPanes() noexcept
{
    RECT rcClient;
    SIZE sEffectsPreferred{};
    SIZE sAudioPreferred{};
    SIZE sColorPreferred{};
    SIZE sDevicesPreferred{};
    INT iEffectsMinimum;
    INT iCenterMinimum;
    INT iDevicesMinimum;
    INT iEffectsMaximum;
    INT iDevicesMaximum;
    INT iWidth;
    INT iHeight;
    INT iCenterWidth;
    INT iColorHeight;
    INT iScrollBarThickness;

    if ((!m_hWnd) || ::GetClientRect(m_hWnd, &rcClient) == FALSE)
    {
        return;
    }
    iWidth = rcClient.right;
    iHeight = rcClient.bottom;
    iScrollBarThickness = CalculateTerminalScrollBarThickness(m_hWnd);
    if (FAILED(m_cEffectsPane.GetPreferredWindowSize(&sEffectsPreferred)))
    {
        sEffectsPreferred.cx = MIN_PANE_WIDTH;
    }
    if (FAILED(m_cAudioPane.GetPreferredWindowSize(&sAudioPreferred)))
    {
        sAudioPreferred.cx = MIN_PANE_WIDTH;
    }
    if (FAILED(m_cColorPane.GetPreferredWindowSize(&sColorPreferred)))
    {
        sColorPreferred.cx = MIN_PANE_WIDTH;
        sColorPreferred.cy = MIN_PANE_HEIGHT;
    }
    if (FAILED(m_cDevicesPane.GetPreferredWindowSize(&sDevicesPreferred)))
    {
        sDevicesPreferred.cx = MIN_PANE_WIDTH;
    }
    iEffectsMinimum = (std::max)(MIN_PANE_WIDTH, static_cast<INT>(sEffectsPreferred.cx) +
                                 ((sEffectsPreferred.cy > iHeight) ? iScrollBarThickness : 0));
    iCenterMinimum = (std::max)(MIN_PANE_WIDTH,
                                 (std::max)(static_cast<INT>(sAudioPreferred.cx), static_cast<INT>(sColorPreferred.cx)));
    iDevicesMinimum = (std::max)(MIN_PANE_WIDTH, static_cast<INT>(sDevicesPreferred.cx) +
                                 ((sDevicesPreferred.cy > iHeight) ? iScrollBarThickness : 0));
    iEffectsMaximum = (std::max)(iEffectsMinimum, iWidth - iDevicesMinimum - iCenterMinimum - SPLITTER_WIDTH * 2);
    m_iEffectsWidth = (std::max)(iEffectsMinimum, (std::min)(m_iEffectsWidth, iEffectsMaximum));
    iDevicesMaximum = (std::max)(iDevicesMinimum, iWidth - m_iEffectsWidth - iCenterMinimum - SPLITTER_WIDTH * 2);
    m_iDevicesWidth = (std::max)(iDevicesMinimum, (std::min)(m_iDevicesWidth, iDevicesMaximum));
    iCenterWidth = iWidth - m_iEffectsWidth - m_iDevicesWidth - SPLITTER_WIDTH * 2;
    iColorHeight = (std::max)(1, (std::min)(static_cast<INT>(sColorPreferred.cy),
                                             (std::max)(1, iHeight - SPLITTER_WIDTH)));
    m_iAudioHeight = (std::max)(1, iHeight - iColorHeight - SPLITTER_WIDTH);

    ::SetWindowPos(m_cEffectsPane.GetHwnd(), nullptr, 0, 0, m_iEffectsWidth, iHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    ::SetWindowPos(m_cAudioPane.GetHwnd(), nullptr, m_iEffectsWidth + SPLITTER_WIDTH, 0, iCenterWidth, m_iAudioHeight,
                   SWP_NOZORDER | SWP_NOACTIVATE);
    ::SetWindowPos(m_cColorPane.GetHwnd(), nullptr, m_iEffectsWidth + SPLITTER_WIDTH, m_iAudioHeight + SPLITTER_WIDTH,
                   iCenterWidth, iColorHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    ::SetWindowPos(m_cDevicesPane.GetHwnd(), nullptr, m_iEffectsWidth + SPLITTER_WIDTH + iCenterWidth + SPLITTER_WIDTH, 0,
                   m_iDevicesWidth, iHeight, SWP_NOZORDER | SWP_NOACTIVATE);
}

static INT CalculateTerminalScrollBarThickness(_In_ HWND hWnd) noexcept
{
    UINT uiDpi = ::GetDpiForWindow(hWnd);

    if (uiDpi == 0)
    {
        uiDpi = USER_DEFAULT_SCREEN_DPI;
    }
    return (std::max)(static_cast<INT>(std::lround(12.0f * static_cast<FLOAT>(uiDpi) / 96.0f)), 10);
}

VOID CFourPaneShell::PaintSplitters(_In_ HDC hDc) noexcept
{
    RECT rcClient;
    RECT rcSplitter;
    HBRUSH hBrush;
    INT iRightSplitterX;

    if (::GetClientRect(m_hWnd, &rcClient) == FALSE)
    {
        return;
    }
    hBrush = ::CreateSolidBrush(RGB(0, 99, 177));
    if (!hBrush)
    {
        return;
    }

    rcSplitter = { m_iEffectsWidth, 0, m_iEffectsWidth + SPLITTER_WIDTH, rcClient.bottom };
    ::FillRect(hDc, &rcSplitter, hBrush);

    iRightSplitterX = rcClient.right - m_iDevicesWidth - SPLITTER_WIDTH;
    rcSplitter = { iRightSplitterX, 0, iRightSplitterX + SPLITTER_WIDTH, rcClient.bottom };
    ::FillRect(hDc, &rcSplitter, hBrush);

    rcSplitter = { m_iEffectsWidth + SPLITTER_WIDTH, m_iAudioHeight, iRightSplitterX, m_iAudioHeight + SPLITTER_WIDTH };
    ::FillRect(hDc, &rcSplitter, hBrush);
    ::DeleteObject(hBrush);
}

VOID CFourPaneShell::LoadSplitterPositions() noexcept
{
    CWindowsRegistry cRegistry;
    DWORD dwValue;

    m_iEffectsWidth = 360;
    m_iDevicesWidth = 420;
    if (SUCCEEDED(cRegistry.OpenKey(HKEY_CURRENT_USER, SPLITTER_REGISTRY_KEY, TRUE)))
    {
        if (SUCCEEDED(cRegistry.ReadDWord(L"EffectsWidth", dwValue)))
        {
            m_iEffectsWidth = static_cast<INT>(dwValue);
        }
        if (SUCCEEDED(cRegistry.ReadDWord(L"DevicesWidth", dwValue)))
        {
            m_iDevicesWidth = static_cast<INT>(dwValue);
        }
    }
}

VOID CFourPaneShell::SaveSplitterPositions() noexcept
{
    CWindowsRegistry cRegistry;

    if (SUCCEEDED(cRegistry.CreateKey(HKEY_CURRENT_USER, SPLITTER_REGISTRY_KEY)))
    {
        cRegistry.WriteDWord(L"EffectsWidth", static_cast<DWORD>(m_iEffectsWidth));
        cRegistry.WriteDWord(L"DevicesWidth", static_cast<DWORD>(m_iDevicesWidth));
    }
}

VOID CFourPaneShell::BeginSplitterDrag(_In_ INT iX, _In_ INT iY) noexcept
{
    RECT rcClient;

    UNREFERENCED_PARAMETER(iY);
    if (::GetClientRect(m_hWnd, &rcClient) == FALSE)
    {
        return;
    }
    if (iX >= m_iEffectsWidth && iX < m_iEffectsWidth + SPLITTER_WIDTH)
    {
        m_eDragSplitter = DragSplitter_t::Effects;
    }
    else if (iX >= rcClient.right - m_iDevicesWidth - SPLITTER_WIDTH && iX < rcClient.right - m_iDevicesWidth)
    {
        m_eDragSplitter = DragSplitter_t::Devices;
    }
    if (m_eDragSplitter != DragSplitter_t::None)
    {
        ::SetCapture(m_hWnd);
    }
}

VOID CFourPaneShell::UpdateSplitterDrag(_In_ INT iX, _In_ INT iY) noexcept
{
    RECT rcClient;

    UNREFERENCED_PARAMETER(iY);
    if (m_eDragSplitter == DragSplitter_t::None || ::GetClientRect(m_hWnd, &rcClient) == FALSE)
    {
        return;
    }
    switch (m_eDragSplitter)
    {
        case DragSplitter_t::Effects:
            m_iEffectsWidth = iX;
            break;

        case DragSplitter_t::Devices:
            m_iDevicesWidth = rcClient.right - iX;
            break;

        default:
            break;
    }
    LayoutPanes();
}

VOID CFourPaneShell::EndSplitterDrag() noexcept
{
    if (m_eDragSplitter != DragSplitter_t::None)
    {
        if (::GetCapture() == m_hWnd)
        {
            ::ReleaseCapture();
        }
        SaveSplitterPositions();
        m_eDragSplitter = DragSplitter_t::None;
    }
}
