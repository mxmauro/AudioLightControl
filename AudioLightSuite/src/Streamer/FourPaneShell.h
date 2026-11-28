#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "TUI\TUiWindowManager.h"
#include <functional>

// -----------------------------------------------------------------------------

class CFourPaneShell
{
public:
    typedef std::function<VOID ()> DestroyEventCallback_t;

    CFourPaneShell() noexcept = default;
    CFourPaneShell(_In_ const CFourPaneShell &) = delete;
    CFourPaneShell(_Inout_ CFourPaneShell &&) = delete;
    ~CFourPaneShell() noexcept;

    CFourPaneShell &operator=(_In_ const CFourPaneShell &) = delete;
    CFourPaneShell &operator=(_Inout_ CFourPaneShell &&) = delete;

    HRESULT Initialize(_In_ HINSTANCE hInstance, _In_z_ LPCWSTR szCaptionW, _In_opt_ HICON hIcon, _In_opt_ HICON hSmallIcon) noexcept;
    VOID Finalize() noexcept;
    HRESULT ProcessMessages(_In_opt_ BOOL bWaitForMessage = TRUE) noexcept;
    VOID Show(_In_opt_ WORD wShowWindow = SW_SHOWDEFAULT) noexcept;
    VOID RequestShutdown(_In_ HRESULT hRes) noexcept;
    VOID OnDestroy(_In_ DestroyEventCallback_t cDestroyEventCallback) noexcept;
    VOID ConfigureEffectsTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID ConfigureAudioTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID ConfigureColorTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID ConfigureDevicesTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;

    HWND GetHwnd() const noexcept
    {
        return m_hWnd;
    }

    CTUiWindowManager &EffectsPane() noexcept
    {
        return m_cEffectsPane;
    }

    CTUiWindowManager &AudioPane() noexcept
    {
        return m_cAudioPane;
    }

    CTUiWindowManager &ColorPane() noexcept
    {
        return m_cColorPane;
    }

    CTUiWindowManager &DevicesPane() noexcept
    {
        return m_cDevicesPane;
    }

private:
    typedef enum class DragSplitter_e {
        None,
        Effects,
        Devices,
    } DragSplitter_t;

    static LRESULT CALLBACK StaticWndProc(_In_ HWND hWnd, _In_ UINT uMessage, _In_ WPARAM wParam, _In_ LPARAM lParam) noexcept;
    LRESULT WndProc(_In_ HWND hWnd, _In_ UINT uMessage, _In_ WPARAM wParam, _In_ LPARAM lParam) noexcept;
    HRESULT CreatePanes() noexcept;
    VOID FitColumnWidths(_In_ INT iHeight) noexcept;
    BOOL GetMinimumWindowSize(_In_ HWND hWnd, _Out_ LPSIZE lpSize) noexcept;
    VOID ResizeToMinimumWindowSize() noexcept;
    VOID SetMinimumTrackSize(_In_ HWND hWnd, _Inout_ LPMINMAXINFO lpMinMaxInfo) noexcept;
    VOID LayoutPanes() noexcept;
    VOID PaintSplitters(_In_ HDC hDc) noexcept;
    VOID LoadSplitterPositions() noexcept;
    VOID SaveSplitterPositions() noexcept;
    VOID BeginSplitterDrag(_In_ INT iX, _In_ INT iY) noexcept;
    VOID UpdateSplitterDrag(_In_ INT iX, _In_ INT iY) noexcept;
    VOID EndSplitterDrag() noexcept;

private:
    WCHAR m_szClassNameW[40]{};
    HINSTANCE m_hInstance{ nullptr };
    HWND m_hWnd{ nullptr };
    HICON m_hIcon{ nullptr };
    HICON m_hSmallIcon{ nullptr };
    CTUiWindowManager m_cEffectsPane;
    CTUiWindowManager m_cAudioPane;
    CTUiWindowManager m_cColorPane;
    CTUiWindowManager m_cDevicesPane;
    INT m_iEffectsWidth{ 0 };
    INT m_iDevicesWidth{ 0 };
    INT m_iAudioHeight{ 0 };
    INT m_iEffectsColumns{ 44 };
    INT m_iEffectsRows{ 256 };
    INT m_iAudioColumns{ 82 };
    INT m_iAudioRows{ 40 };
    INT m_iColorColumns{ 61 };
    INT m_iColorRows{ 10 };
    INT m_iDevicesColumns{ 48 };
    INT m_iDevicesRows{ 256 };
    DragSplitter_t m_eDragSplitter{ DragSplitter_t::None };
    DestroyEventCallback_t m_cDestroyEventCallback{ nullptr };
};
