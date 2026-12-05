#include "StreamerWindowLayout.h"
#include <algorithm>

// -----------------------------------------------------------------------------

CStreamerWindowLayout::~CStreamerWindowLayout() noexcept
{
    Finalize();
}

VOID CStreamerWindowLayout::ConfigureEffectsTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    m_iEffectsColumns = (std::max)(1, iColumns);
    m_iEffectsRows = (std::max)(1, iRows);
}

VOID CStreamerWindowLayout::ConfigureAudioTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    m_iAudioColumns = (std::max)(1, iColumns);
    m_iAudioRows = (std::max)(1, iRows);
}

VOID CStreamerWindowLayout::ConfigureColorTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    m_iColorColumns = (std::max)(1, iColumns);
    m_iColorRows = (std::max)(1, iRows);
}

VOID CStreamerWindowLayout::ConfigureDevicesTerminal(_In_ INT iColumns, _In_ INT iRows) noexcept
{
    m_iDevicesColumns = (std::max)(1, iColumns);
    m_iDevicesRows = (std::max)(1, iRows);
}

VOID CStreamerWindowLayout::GetTerminalSize(_Out_ INT &iColumns, _Out_ INT &iRows) const noexcept
{
    iColumns = m_iEffectsColumns + (std::max)(m_iAudioColumns, m_iColorColumns) + m_iDevicesColumns + 2;
    iRows = (std::max)((std::max)(m_iEffectsRows, m_iDevicesRows + 15), m_iAudioRows + m_iColorRows + 1);
}

HRESULT CStreamerWindowLayout::Initialize(_Inout_ CTUiWindowManager &cManager) noexcept
{
    INT iCols, iRows;
    INT iCenterWidth;
    INT iColorHeight, iAudioHeight;
    GuiTerminal::Control *lpTerminal;
    HRESULT hRes;

    Finalize();
    if (!cManager.Terminal())
    {
        return E_UNEXPECTED;
    }

    iCenterWidth = (std::max)(m_iAudioColumns, m_iColorColumns);

    cManager.Terminal()->GetTerminalSize(&iCols, &iRows);
    if (iRows < 16 || iCols < m_iEffectsColumns + iCenterWidth + m_iDevicesColumns + 2)
    {
        return E_INVALIDARG;
    }

    m_lpManager = &cManager;
    iColorHeight = (std::min)(m_iColorRows, iRows - 2);
    iAudioHeight = iRows - iColorHeight - 1;
    hRes = m_cEffects.Initialize(cManager, 0, 0, m_iEffectsColumns, iRows, m_iEffectsRows);
    if (SUCCEEDED(hRes))
    {
        hRes = m_cAudio.Initialize(cManager, m_iEffectsColumns + 1, 0, iCenterWidth, iAudioHeight, m_iAudioRows);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = m_cColor.Initialize(cManager, m_iEffectsColumns + 1, iAudioHeight + 1, iCenterWidth, iColorHeight, m_iColorRows);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = m_cSource.Initialize(cManager, m_iEffectsColumns + iCenterWidth + 2, 0, m_iDevicesColumns, 12, 12);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = m_cConfig.Initialize(cManager, m_iEffectsColumns + iCenterWidth + 2, 13, m_iDevicesColumns, 2, 2);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = m_cDevices.Initialize(cManager, m_iEffectsColumns + iCenterWidth + 2, 15, m_iDevicesColumns, iRows - 15, m_iDevicesRows);
    }
    if (FAILED(hRes))
    {
        Finalize();
        return hRes;
    }

    lpTerminal = cManager.Terminal();
    lpTerminal->DrawRegionVerticalLine(nullptr, m_iEffectsColumns, 0, iRows, GuiTerminal::Control::StrokeSingleLine, RGB(128, 128, 128),
                                       RGB(0, 0, 0), 0);
    lpTerminal->DrawRegionVerticalLine(nullptr, m_iEffectsColumns + iCenterWidth + 1, 0, iRows, GuiTerminal::Control::StrokeSingleLine,
                                       RGB(128, 128, 128), RGB(0, 0, 0), 0);
    lpTerminal->DrawRegionHorizontalLine(nullptr, m_iEffectsColumns + 1, iAudioHeight, iCenterWidth, GuiTerminal::Control::StrokeSingleLine,
                                         RGB(128, 128, 128), RGB(0, 0, 0), 0);
    lpTerminal->DrawRegionHorizontalLine(nullptr, m_iEffectsColumns + iCenterWidth + 2, 12, m_iDevicesColumns,
                                         GuiTerminal::Control::StrokeSingleLine, RGB(128, 128, 128), RGB(0, 0, 0), 0);
    lpTerminal->FillRegion(nullptr, m_iEffectsColumns + iCenterWidth + 1, 12, 1, 1, L'\u251c', RGB(128, 128, 128), RGB(0, 0, 0), 0);
    lpTerminal->FillRegion(nullptr, m_iEffectsColumns, iAudioHeight, 1, 1, L'\u251c', RGB(128, 128, 128), RGB(0, 0, 0), 0);
    lpTerminal->FillRegion(nullptr, m_iEffectsColumns + iCenterWidth + 1, iAudioHeight, 1, 1, L'\u2524', RGB(128, 128, 128), RGB(0, 0, 0),
                           0);
    cManager.OnMouse([this](_Inout_ CTUiWindowManager::MouseEvent_t &sEvent)
    {
        if (sEvent.nType == CTUiWindowManager::MouseEventType_t::Wheel)
        {
            m_cEffects.OnWheel(sEvent);
            m_cAudio.OnWheel(sEvent);
            m_cColor.OnWheel(sEvent);
            m_cDevices.OnWheel(sEvent);
            if (m_cSourceWheel)
            {
                m_cSourceWheel(sEvent);
            }
        }
    });

    // Done
    return S_OK;
}

VOID CStreamerWindowLayout::Finalize() noexcept
{
    if (m_lpManager)
    {
        m_lpManager->OnMouse(nullptr);
    }
    m_cDevices.Finalize();
    m_cConfig.Finalize();
    m_cSource.Finalize();
    m_cColor.Finalize();
    m_cAudio.Finalize();
    m_cEffects.Finalize();
    if (m_lpManager && m_lpManager->Terminal())
    {
        m_lpManager->Terminal()->Clear();
    }
    m_lpManager = nullptr;
}

// -----------------------------------------------------------------------------

HRESULT CStreamerWindowLayout::Pane::Initialize(_Inout_ CTUiWindowManager &cManager, _In_ INT iX, _In_ INT iY, _In_ INT iWidth,
                                                _In_ INT iHeight, _In_ INT iContentHeight) noexcept
{
    HRESULT hRes;

    Finalize();

    m_lpManager = &cManager;
    m_iX = iX;
    m_iY = iY;
    m_iWidth = iWidth;
    m_iHeight = iHeight;
    m_iContentHeight = (std::max)(iHeight, iContentHeight);
    m_iOffset = 0;
    m_iWheelRemainder = 0;

    // The viewport clips the taller content region while the scrollbar remains fixed above it.
    hRes = cManager.Terminal()->CreateRegion(iX, iY, iWidth, iHeight, &m_hViewport);
    if (SUCCEEDED(hRes))
    {
        hRes = cManager.Terminal()->CreateRegion(0, 0, iWidth, m_iContentHeight, &m_hContent, m_hViewport);
    }
    if (SUCCEEDED(hRes) && m_iContentHeight > iHeight)
    {
        hRes = cManager.AttachWindow(&m_cScrollBar, iWidth - 1, 0, m_hViewport);
        if (SUCCEEDED(hRes))
        {
            m_cScrollBar.Render();
        }
    }
    if (FAILED(hRes))
    {
        Finalize();
    }
    return hRes;
}

VOID CStreamerWindowLayout::Pane::Finalize() noexcept
{
    if (m_lpManager && m_lpManager->Terminal() && m_hViewport)
    {
        m_lpManager->DetachRegionWindows(m_hViewport);
        m_lpManager->Terminal()->DestroyRegion(m_hViewport);
    }
    m_hViewport = nullptr;
    m_hContent = nullptr;
    m_lpManager = nullptr;
}

HRESULT CStreamerWindowLayout::Pane::AttachWindow(_In_ CTUiWindow *lpWindow, _In_ INT iX, _In_ INT iY) noexcept
{
    if (!m_lpManager || !m_hContent)
    {
        return E_UNEXPECTED;
    }
    return m_lpManager->AttachWindow(lpWindow, iX, iY, m_hContent);
}

HRESULT CStreamerWindowLayout::Pane::SetContentHeight(_In_ INT iContentHeight) noexcept
{
    INT iNewHeight;
    HRESULT hRes;

    if (!m_lpManager || !m_lpManager->Terminal() || !m_hContent)
    {
        return E_UNEXPECTED;
    }
    iNewHeight = (std::max)(m_iHeight, iContentHeight);
    hRes = m_lpManager->Terminal()->RelocateRegion(m_hContent, 0, 0, m_iWidth, iNewHeight);
    if (FAILED(hRes))
    {
        return hRes;
    }
    m_iContentHeight = iNewHeight;
    m_lpManager->Terminal()->ClearRegion(m_hContent);
    m_iOffset = 0;
    m_iWheelRemainder = 0;
    if (m_iContentHeight > m_iHeight && !m_cScrollBar.IsAttached())
    {
        hRes = m_lpManager->AttachWindow(&m_cScrollBar, m_iWidth - 1, 0, m_hViewport);
    }
    else if (m_iContentHeight <= m_iHeight && m_cScrollBar.IsAttached())
    {
        hRes = m_lpManager->DetachWindow(&m_cScrollBar);
    }
    if (SUCCEEDED(hRes) && m_cScrollBar.IsAttached())
    {
        m_cScrollBar.Render();
    }
    return hRes;
}

VOID CStreamerWindowLayout::Pane::GetThumb(_Out_ INT &iStart, _Out_ INT &iLength) const noexcept
{
    INT iTrack = (std::max)(0, m_iHeight - 2);
    INT iRange = m_iContentHeight - m_iHeight;

    iLength = iTrack ? (std::max)(1, static_cast<INT>(static_cast<LONGLONG>(iTrack) * m_iHeight / m_iContentHeight)) : 0;
    iStart = 1 + ((iRange > 0) ? static_cast<INT>(static_cast<LONGLONG>(m_iOffset) * (iTrack - iLength) / iRange) : 0);
}

VOID CStreamerWindowLayout::Pane::ScrollTo(_In_ INT iOffset) noexcept
{
    INT iNewOffset;

    if (!m_lpManager || !m_lpManager->Terminal() || !m_hContent)
    {
        return;
    }

    iNewOffset = (std::clamp)(iOffset, 0, m_iContentHeight - m_iHeight);
    if (iNewOffset != m_iOffset &&
        SUCCEEDED(m_lpManager->Terminal()->RelocateRegion(m_hContent, 0, -iNewOffset, m_iWidth, m_iContentHeight)))
    {
        m_iOffset = iNewOffset;
        m_cScrollBar.Render();
    }
}

VOID CStreamerWindowLayout::Pane::OnWheel(_In_ const CTUiWindowManager::MouseEvent_t &sEvent) noexcept
{
    if (sEvent.iCol >= m_iX && sEvent.iCol < m_iX + m_iWidth && sEvent.iRow >= m_iY && sEvent.iRow < m_iY + m_iHeight)
    {
        INT iSteps;

        m_iWheelRemainder += sEvent.iWheelDelta;
        iSteps = m_iWheelRemainder / WHEEL_DELTA;
        m_iWheelRemainder %= WHEEL_DELTA;
        ScrollTo(m_iOffset - iSteps * 3);
    }
}

VOID CStreamerWindowLayout::Pane::ScrollBar::Render() noexcept
{
    INT iStart, iLength;

    if (!IsAttached())
    {
        return;
    }

    m_cPane.GetThumb(iStart, iLength);
    GuiTerminal::Control *lpTerminal = Terminal();
    lpTerminal->FillRegion(RegionHandle(), 0, 0, 1, GetHeight(), L'\u2591', RGB(160, 160, 160), RGB(0, 0, 0), 0);
    lpTerminal->FillRegion(RegionHandle(), 0, 0, 1, 1, L'\u25b2', RGB(220, 220, 220), RGB(0, 0, 0), 0);
    if (GetHeight() > 1)
    {
        lpTerminal->FillRegion(RegionHandle(), 0, GetHeight() - 1, 1, 1, L'\u25bc', RGB(220, 220, 220), RGB(0, 0, 0), 0);
    }
    if (iLength > 0)
    {
        lpTerminal->FillRegion(RegionHandle(), 0, iStart, 1, iLength, L'\u2588', RGB(220, 220, 220), RGB(0, 0, 0), 0);
    }
}

VOID CStreamerWindowLayout::Pane::ScrollBar::OnMouseEvent(_Inout_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept
{
    INT iRow, iStart, iLength;

    Terminal()->ConvertToRegionCoordinates(RegionHandle(), sEvent.iCol, sEvent.iRow, nullptr, &iRow);
    m_cPane.GetThumb(iStart, iLength);
    switch (sEvent.nType)
    {
    case CTUiWindowManager::MouseEventType_t::LeftButtonDown:
        if (iRow == 0)
        {
            m_cPane.ScrollTo(m_cPane.m_iOffset - 1);
        }
        else if (iRow == GetHeight() - 1)
        {
            m_cPane.ScrollTo(m_cPane.m_iOffset + 1);
        }
        else if (iRow >= iStart && iRow < iStart + iLength)
        {
            m_bDragging = TRUE;
            m_iDragRow = sEvent.iRow;
            m_iDragOffset = m_cPane.m_iOffset;
            if (FAILED(Manager()->SetMouseCapture(RegionHandle())))
            {
                m_bDragging = FALSE;
            }
        }
        else
        {
            m_cPane.ScrollTo(m_cPane.m_iOffset + ((iRow < iStart) ? -m_cPane.m_iHeight : m_cPane.m_iHeight));
        }
        break;

    case CTUiWindowManager::MouseEventType_t::Move:
        if (m_bDragging)
        {
            INT iTravel = GetHeight() - 2 - iLength;
            if (iTravel > 0)
            {
                INT iRange = m_cPane.m_iContentHeight - m_cPane.m_iHeight;
                m_cPane.ScrollTo(m_iDragOffset + static_cast<INT>(static_cast<LONGLONG>(sEvent.iRow - m_iDragRow) * iRange / iTravel));
            }
        }
        break;

    case CTUiWindowManager::MouseEventType_t::LeftButtonUp:
        if (m_bDragging)
        {
            m_bDragging = FALSE;
            Manager()->ReleaseMouseCapture();
        }
        break;
    }
}
