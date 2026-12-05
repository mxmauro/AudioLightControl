#pragma once

#include "TUI\TUiWindow.h"

// -----------------------------------------------------------------------------

// The application layout owns regions; the window manager owns the terminal.
class CStreamerWindowLayout
{
public:
    class Pane
    {
    public:
        HRESULT AttachWindow(_In_ CTUiWindow *lpWindow, _In_ INT iX, _In_ INT iY) noexcept;
        HRESULT Initialize(_Inout_ CTUiWindowManager &cManager, _In_ INT iX, _In_ INT iY, _In_ INT iWidth, _In_ INT iHeight,
                           _In_ INT iContentHeight) noexcept;
        VOID Finalize() noexcept;
        HRESULT SetContentHeight(_In_ INT iContentHeight) noexcept;
        VOID ScrollTo(_In_ INT iOffset) noexcept;
        VOID OnWheel(_In_ const CTUiWindowManager::MouseEvent_t &sEvent) noexcept;

    private:
        class ScrollBar : public CTUiWindow
        {
        public:
            explicit ScrollBar(_Inout_ Pane &cPane) noexcept : m_cPane(cPane)
            {
            }

            INT GetDefaultWidth() const noexcept final
            {
                return 1;
            }

            INT GetDefaultHeight() const noexcept final
            {
                return m_cPane.m_iHeight;
            }

            VOID OnMouseEvent(_Inout_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept final;

            VOID OnReleaseCaptureEvent() noexcept final
            {
                m_bDragging = FALSE;
            }

            VOID Render() noexcept;

        private:
            Pane &m_cPane;
            BOOL m_bDragging{ FALSE };
            INT m_iDragRow{ 0 };
            INT m_iDragOffset{ 0 };
        };

    private:
        VOID GetThumb(_Out_ INT &iStart, _Out_ INT &iLength) const noexcept;
        CTUiWindowManager *m_lpManager{ nullptr };
        GuiTerminal::RegionHandle m_hViewport{ nullptr };
        GuiTerminal::RegionHandle m_hContent{ nullptr };
        INT m_iX{ 0 }, m_iY{ 0 }, m_iWidth{ 0 }, m_iHeight{ 0 };
        INT m_iContentHeight{ 0 }, m_iOffset{ 0 }, m_iWheelRemainder{ 0 };
        ScrollBar m_cScrollBar{ *this };
    };

public:
    ~CStreamerWindowLayout() noexcept;

    HRESULT Initialize(_Inout_ CTUiWindowManager &cManager) noexcept;
    VOID Finalize() noexcept;

    VOID ConfigureEffectsTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID ConfigureAudioTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID ConfigureColorTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID ConfigureDevicesTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept;
    VOID GetTerminalSize(_Out_ INT &iColumns, _Out_ INT &iRows) const noexcept;

    Pane &EffectsPane() noexcept
    {
        return m_cEffects;
    }

    Pane &AudioPane() noexcept
    {
        return m_cAudio;
    }

    Pane &ColorPane() noexcept
    {
        return m_cColor;
    }

    Pane &DevicesPane() noexcept
    {
        return m_cDevices;
    }

    Pane &ConfigPane() noexcept
    {
        return m_cConfig;
    }

    Pane &SourcePane() noexcept
    {
        return m_cSource;
    }

    VOID OnSourceWheel(_In_ std::function<VOID(_In_ const CTUiWindowManager::MouseEvent_t &)> cCallback) noexcept
    {
        m_cSourceWheel = std::move(cCallback);
    }

private:
    CTUiWindowManager *m_lpManager{ nullptr };
    Pane m_cEffects;
    Pane m_cAudio;
    Pane m_cColor;
    Pane m_cDevices;
    Pane m_cConfig;
    Pane m_cSource;
    std::function<VOID(_In_ const CTUiWindowManager::MouseEvent_t &)> m_cSourceWheel;
    INT m_iEffectsColumns{ 44 };
    INT m_iEffectsRows{ 1 };
    INT m_iAudioColumns{ 82 };
    INT m_iAudioRows{ 1 };
    INT m_iColorColumns{ 61 };
    INT m_iColorRows{ 1 };
    INT m_iDevicesColumns{ 44 };
    INT m_iDevicesRows{ 1 };
};
