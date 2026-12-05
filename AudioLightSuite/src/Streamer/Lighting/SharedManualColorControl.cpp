#include "SharedManualColorControl.h"
#include "TUI\TUiFrameWindow.h"
#include "Utils\FNV.h"
#include <algorithm>

// -----------------------------------------------------------------------------

static const BYTE aFixedColorButtonsPalette[6][4][3] = {
    { { 0xFF, 0x00, 0x00 }, { 0x00, 0xFF, 0x00 }, { 0x00, 0x00, 0xFF }, { 0xFF, 0xFF, 0xFF } },
    { { 0xFF, 0x5A, 0x00 }, { 0x7F, 0xFF, 0x00 }, { 0x00, 0x80, 0xFF }, { 0xFF, 0x66, 0xCC } },
    { { 0xFF, 0xAA, 0x00 }, { 0xCC, 0xFF, 0x00 }, { 0x00, 0xD5, 0xFF }, { 0xCC, 0x00, 0xFF } },
    { { 0xFF, 0xD5, 0x00 }, { 0x00, 0xFF, 0xAA }, { 0x00, 0x66, 0xFF }, { 0x80, 0x00, 0xFF } },
    { { 0xAA, 0x55, 0x00 }, { 0x00, 0xAA, 0x55 }, { 0x00, 0x40, 0xAA }, { 0xAA, 0x00, 0xAA } },
    { { 0x55, 0x22, 0x00 }, { 0x00, 0x55, 0x22 }, { 0x00, 0x11, 0x44 }, { 0x44, 0x00, 0x44 } },
};

static const BYTE aExtraColorButtonsPalette[3][5][3] = {
    { { 0x80, 0x80, 0x80 }, { 0xC0, 0xC0, 0xC0 }, { 0xFF, 0xE4, 0xB5 }, { 0xFF, 0xC0, 0xCB }, { 0x00, 0x00, 0x00 } },
    { { 0x80, 0x00, 0x00 }, { 0x80, 0x80, 0x00 }, { 0x00, 0x80, 0x80 }, { 0x00, 0x00, 0x80 }, { 0x80, 0x00, 0x80 } },
    { { 0xFF, 0x80, 0x80 }, { 0x80, 0xFF, 0x80 }, { 0x80, 0xFF, 0xFF }, { 0x80, 0x80, 0xFF }, { 0xFF, 0x80, 0xFF } },
};

// -----------------------------------------------------------------------------

static constexpr INT FIXED_BUTTONS_ROWS = 3;
static constexpr INT ORIGINAL_BUTTONS_COLS = 8;
static constexpr INT FIXED_BUTTONS_COLS = 13;
static constexpr INT PALETTE_BUTTON_HEIGHT = 2;
static constexpr INT PALETTE_BUTTON_WIDTH = 3;
static constexpr INT PALETTE_ROW_STEP = 3;
static constexpr INT PALETTE_COL_STEP = 4;
static constexpr INT PALETTE_TOP_ROW = 1;
static constexpr INT PALETTE_WIDTH = FIXED_BUTTONS_COLS * PALETTE_BUTTON_WIDTH + (FIXED_BUTTONS_COLS - 1);
static constexpr INT DEVICE_COLUMN_WIDTH = 21;
static constexpr INT DEVICE_PALETTE_GAP = 3;
static constexpr INT PALETTE_CONTROL_GAP = 2;
static constexpr INT CONTROL_WIDTH = 3;
static constexpr INT PANEL_CONTENT_HEIGHT = 8;
static constexpr INT VISIBLE_DEVICE_ROWS = 6;
static constexpr INT SCROLL_UP_ROW = 1;
static constexpr INT FIRST_VISIBLE_DEVICE_ROW = SCROLL_UP_ROW + 1;
static constexpr INT SCROLL_DOWN_ROW = PANEL_CONTENT_HEIGHT;

static const BYTE *GetPaletteColor(_In_ INT iRow, _In_ INT iCol) noexcept
{
    if (iCol < ORIGINAL_BUTTONS_COLS)
    {
        INT iPaletteIndex = iRow * ORIGINAL_BUTTONS_COLS + iCol;
        return aFixedColorButtonsPalette[iPaletteIndex / 4][iPaletteIndex % 4];
    }
    return aExtraColorButtonsPalette[iRow][iCol - ORIGINAL_BUTTONS_COLS];
}

// -----------------------------------------------------------------------------

CSharedManualColorControlWindow::CSharedManualColorControlWindow(_In_ const std::vector<CBaseLighting *> &vecDevices)
{
    m_vecDevices.reserve(vecDevices.size());
    for (CBaseLighting *lpDevice : vecDevices)
    {
        if (lpDevice)
        {
            m_vecDevices.push_back({ lpDevice, TRUE });
        }
    }
}

ULONGLONG CSharedManualColorControlWindow::GetID() const noexcept
{
    static constexpr CHAR WINDOW_ID_A[] = "SharedManualColorControl";

    return Hash::Fnv1A64(WINDOW_ID_A, ARRAYSIZE(WINDOW_ID_A) - 1);
}

VOID CSharedManualColorControlWindow::FirstRender() noexcept
{
    RenderPalette();
    RenderDeviceList();
}

INT CSharedManualColorControlWindow::GetFrameWidth() noexcept
{
    return GetPaletteLeftColumn() + PALETTE_WIDTH + PALETTE_CONTROL_GAP + CONTROL_WIDTH + 1;
}

INT CSharedManualColorControlWindow::GetFrameHeight() noexcept
{
    return PANEL_CONTENT_HEIGHT + 2;
}

INT CSharedManualColorControlWindow::GetDefaultWidth() const noexcept
{
    return GetFrameWidth();
}

INT CSharedManualColorControlWindow::GetDefaultHeight() const noexcept
{
    return GetFrameHeight();
}

HRESULT CSharedManualColorControlWindow::OnPostAttachEvent() noexcept
{
    CTUiFrameWindow *lpFrameWindow;
    HRESULT hRes;

    lpFrameWindow = dynamic_cast<CTUiFrameWindow *>(ParentWindow());
    if (lpFrameWindow)
    {
        hRes = lpFrameWindow->SetCaption(L"Color Control Override");
        if (FAILED(hRes))
        {
            return hRes;
        }
    }

    return S_OK;
}

VOID CSharedManualColorControlWindow::OnMouseEvent(_In_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept
{
    ManualColorAction_t sAction;
    INT iLocalCol, iLocalRow;
    INT iHitCol, iHitRow;

    if (sEvent.nType != CTUiWindowManager::MouseEventType_t::LeftButtonDown)
    {
        return;
    }
    if (!HitTest(sEvent.iCol, sEvent.iRow, &iLocalCol, &iLocalRow))
    {
        return;
    }

    iHitCol = iLocalCol + 1;
    iHitRow = iLocalRow + 1;

    for (INT iRow = 0; iRow < FIXED_BUTTONS_ROWS; iRow++)
    {
        for (INT iCol = 0; iCol < FIXED_BUTTONS_COLS; iCol++)
        {
            if (iHitRow >= PALETTE_TOP_ROW + iRow * PALETTE_ROW_STEP &&
                iHitRow < PALETTE_TOP_ROW + iRow * PALETTE_ROW_STEP + PALETTE_BUTTON_HEIGHT &&
                iHitCol >= GetPaletteLeftColumn() + iCol * PALETTE_COL_STEP &&
                iHitCol < GetPaletteLeftColumn() + iCol * PALETTE_COL_STEP + PALETTE_BUTTON_WIDTH)
            {
                const BYTE *lpColor = GetPaletteColor(iRow, iCol);

                sAction.eType = ManualColorActionType_t::SetFixedPaletteColor;
                sAction.uRed = lpColor[0];
                sAction.uGreen = lpColor[1];
                sAction.uBlue = lpColor[2];

                BroadcastAction(sAction);
                return;
            }
        }
    }

    if (iHitCol >= GetControlLeftColumn() && iHitCol < GetControlLeftColumn() + CONTROL_WIDTH)
    {
        if (iHitRow >= PALETTE_TOP_ROW && iHitRow < PALETTE_TOP_ROW + PALETTE_BUTTON_HEIGHT)
        {
            sAction.eType = ManualColorActionType_t::DecreaseBrightness;
        }
        else if (iHitRow >= PALETTE_TOP_ROW + PALETTE_ROW_STEP && iHitRow < PALETTE_TOP_ROW + PALETTE_ROW_STEP + PALETTE_BUTTON_HEIGHT)
        {
            sAction.eType = ManualColorActionType_t::IncreaseBrightness;
        }
        else if (iHitRow >= PALETTE_TOP_ROW + PALETTE_ROW_STEP * 2 &&
                 iHitRow < PALETTE_TOP_ROW + PALETTE_ROW_STEP * 2 + PALETTE_BUTTON_HEIGHT)
        {
            sAction.eType = ManualColorActionType_t::ReturnToAutomaticMode;
        }
        else
        {
            return;
        }
        BroadcastAction(sAction);
        return;
    }

    if (iHitCol < 1 || iHitCol > DEVICE_COLUMN_WIDTH)
    {
        return;
    }
    if (HasDeviceListOverflow() != FALSE)
    {
        if (iHitRow == SCROLL_UP_ROW && m_iDeviceOffset > 0)
        {
            m_iDeviceOffset--;
            RenderDeviceList();
            return;
        }
        if (iHitRow == SCROLL_DOWN_ROW && m_iDeviceOffset < GetLastDeviceOffset())
        {
            m_iDeviceOffset++;
            RenderDeviceList();
            return;
        }
        if (iHitRow >= FIRST_VISIBLE_DEVICE_ROW && iHitRow < FIRST_VISIBLE_DEVICE_ROW + VISIBLE_DEVICE_ROWS)
        {
            INT iDeviceIndex = m_iDeviceOffset + iHitRow - FIRST_VISIBLE_DEVICE_ROW;

            if (iDeviceIndex < static_cast<INT>(m_vecDevices.size()))
            {
                m_vecDevices[iDeviceIndex].bChecked = (m_vecDevices[iDeviceIndex].bChecked == FALSE) ? TRUE : FALSE;
                RenderDeviceLine(iDeviceIndex, iHitRow);
            }
        }
        return;
    }
    if (iHitRow >= 1 && iHitRow <= static_cast<INT>(m_vecDevices.size()))
    {
        INT iDeviceIndex = iHitRow - 1;

        m_vecDevices[iDeviceIndex].bChecked = (m_vecDevices[iDeviceIndex].bChecked == FALSE) ? TRUE : FALSE;
        RenderDeviceLine(iDeviceIndex, iHitRow);
    }
}

VOID CSharedManualColorControlWindow::RenderPalette() noexcept
{
    for (INT iRow = 0; iRow < FIXED_BUTTONS_ROWS; iRow++)
    {
        for (INT h = 0; h < PALETTE_BUTTON_HEIGHT; h++)
        {
            for (INT iCol = 0; iCol < FIXED_BUTTONS_COLS; iCol++)
            {
                const BYTE *lpColor = GetPaletteColor(iRow, iCol);
                BOOL bBlack = (lpColor[0] == 0 && lpColor[1] == 0 && lpColor[2] == 0) ? TRUE : FALSE;

                m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[%d;%dH\x1b[48;2;%u;%u;%um\x1b[38;2;220;220;220m%s\x1b[0m",
                                                 PALETTE_TOP_ROW + iRow * PALETTE_ROW_STEP + h,
                                                 GetPaletteLeftColumn() + PALETTE_COL_STEP * iCol, lpColor[0], lpColor[1], lpColor[2],
                                                 (bBlack != FALSE && h == 0) ? L" \u25a1 " : L"   ");
            }
        }
    }
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[1;%dH\x1b[48;2;18;92;165m\x1b[38;2;210;240;255m - \x1b[0m",
                                     GetControlLeftColumn());
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[2;%dH\x1b[48;2;18;92;165m   \x1b[0m", GetControlLeftColumn());
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[4;%dH\x1b[48;2;28;125;195m\x1b[38;2;225;245;255m + \x1b[0m",
                                     GetControlLeftColumn());
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[5;%dH\x1b[48;2;28;125;195m   \x1b[0m", GetControlLeftColumn());
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[7;%dH\x1b[48;2;30;136;229m\x1b[38;2;235;250;255m A \x1b[0m",
                                     GetControlLeftColumn());
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[8;%dH\x1b[48;2;30;136;229m   \x1b[0m", GetControlLeftColumn());
}

VOID CSharedManualColorControlWindow::RenderDeviceList() noexcept
{
    for (INT iRow = 1; iRow <= PANEL_CONTENT_HEIGHT; iRow++)
    {
        m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[%d;1H%*ls", iRow, DEVICE_COLUMN_WIDTH, L"");
    }
    if (HasDeviceListOverflow() != FALSE)
    {
        RenderDeviceScrollButton(SCROLL_UP_ROW, TRUE, (m_iDeviceOffset > 0) ? TRUE : FALSE);
        for (INT iVisibleRow = 0; iVisibleRow < VISIBLE_DEVICE_ROWS; iVisibleRow++)
        {
            INT iDeviceIndex = m_iDeviceOffset + iVisibleRow;

            if (iDeviceIndex < static_cast<INT>(m_vecDevices.size()))
            {
                RenderDeviceLine(iDeviceIndex, FIRST_VISIBLE_DEVICE_ROW + iVisibleRow);
            }
        }
        RenderDeviceScrollButton(SCROLL_DOWN_ROW, FALSE, (m_iDeviceOffset < GetLastDeviceOffset()) ? TRUE : FALSE);
        return;
    }
    for (INT iDeviceIndex = 0; iDeviceIndex < static_cast<INT>(m_vecDevices.size()); iDeviceIndex++)
    {
        RenderDeviceLine(iDeviceIndex, iDeviceIndex + 1);
    }
}

VOID CSharedManualColorControlWindow::RenderDeviceLine(_In_ INT iDeviceIndex, _In_ INT iRow) noexcept
{
    const DeviceEntry_t &sDeviceEntry = m_vecDevices[iDeviceIndex];
    LPCWSTR szDeviceNameW = sDeviceEntry.lpDevice->GetDeviceName() ? sDeviceEntry.lpDevice->GetDeviceName() : L"(Unnamed)";
    INT iMaxChars = DEVICE_COLUMN_WIDTH - 4;
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[%d;1H[%lc] %.*ls", iRow,
                                     ((sDeviceEntry.bChecked != FALSE) ? L'X' : L' '), iMaxChars, szDeviceNameW);
}

VOID CSharedManualColorControlWindow::RenderDeviceScrollButton(_In_ INT iRow, _In_ BOOL bUp, _In_ BOOL bEnabled) noexcept
{
    const WCHAR *szStyleW =
        (bEnabled != FALSE) ? L"\x1b[48;2;18;92;165m\x1b[38;2;210;240;255m" : L"\x1b[48;2;13;42;74m\x1b[38;2;82;132;173m";
    const WCHAR chArrow = (bUp != FALSE) ? L'\u25B2' : L'\u25BC';

    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[%d;1H%s%*ls%lc%*ls\x1b[0m", iRow, szStyleW,
                                     (DEVICE_COLUMN_WIDTH - 1) / 2, L"", chArrow, DEVICE_COLUMN_WIDTH / 2, L"");
}

BOOL CSharedManualColorControlWindow::HasDeviceListOverflow() const noexcept
{
    return (m_vecDevices.size() > VISIBLE_DEVICE_ROWS) ? TRUE : FALSE;
}

INT CSharedManualColorControlWindow::GetLastDeviceOffset() const noexcept
{
    return (std::max)(static_cast<INT>(m_vecDevices.size()) - VISIBLE_DEVICE_ROWS, 0);
}

INT CSharedManualColorControlWindow::GetPaletteLeftColumn() noexcept
{
    return DEVICE_COLUMN_WIDTH + DEVICE_PALETTE_GAP + 1;
}

INT CSharedManualColorControlWindow::GetControlLeftColumn() noexcept
{
    return GetPaletteLeftColumn() + PALETTE_WIDTH + PALETTE_CONTROL_GAP;
}

VOID CSharedManualColorControlWindow::BroadcastAction(_In_ const ManualColorAction_t &sAction) noexcept
{
    for (const DeviceEntry_t &sDeviceEntry : m_vecDevices)
    {
        if (sDeviceEntry.bChecked != FALSE && sDeviceEntry.lpDevice)
        {
            sDeviceEntry.lpDevice->OnManualColorAction(sAction);
        }
    }
}
