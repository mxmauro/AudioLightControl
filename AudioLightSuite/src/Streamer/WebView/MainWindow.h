#pragma once

#include <windows.h>
#include <functional>
#include <utility>

// Own the native window and forward lifecycle events to the dashboard runtime.
class CStreamerMainWindow
{
public:
    static constexpr UINT CONFIGURATION_FINISHED = WM_APP + 31;
    HRESULT Initialize(_In_ HINSTANCE hInstance) noexcept;
    VOID Show() const noexcept;
    VOID Finalize() noexcept;
    HWND GetHwnd() const noexcept
    {
        return m_hWnd;
    }
    VOID SetCloseHandler(_In_ std::function<BOOL()> cHandler)
    {
        m_cClose = std::move(cHandler);
    }
    VOID SetResizeHandler(_In_ std::function<void()> cHandler)
    {
        m_cResize = std::move(cHandler);
    }
    VOID SetConfigurationFinishedHandler(_In_ std::function<void()> cHandler)
    {
        m_cConfigurationFinished = std::move(cHandler);
    }

private:
    static LRESULT CALLBACK WindowProc(_In_ HWND hWnd, _In_ UINT uMessage, _In_ WPARAM wParam, _In_ LPARAM lParam) noexcept;
    HWND m_hWnd{ nullptr };
    std::function<BOOL()> m_cClose;
    std::function<void()> m_cResize;
    std::function<void()> m_cConfigurationFinished;
};
