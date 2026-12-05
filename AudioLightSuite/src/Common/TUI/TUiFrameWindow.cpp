#include "TUiFrameWindow.h"
#include "Utils\Exception2HR.h"

// -----------------------------------------------------------------------------

CTUiFrameWindow::CTUiFrameWindow(_In_ CTUiWindow *lpContentWindow) noexcept : m_lpContentWindow(lpContentWindow) {}

INT CTUiFrameWindow::GetDefaultWidth() const noexcept
{
    return (m_lpContentWindow) ? m_lpContentWindow->GetDefaultWidth() : 0;
}

INT CTUiFrameWindow::GetDefaultHeight() const noexcept
{
    return (m_lpContentWindow) ? m_lpContentWindow->GetDefaultHeight() : 0;
}

HRESULT CTUiFrameWindow::OnPostAttachEvent() noexcept
{
    HRESULT hRes;

    if (!m_lpContentWindow)
    {
        return E_UNEXPECTED;
    }

    m_lpContentWindow->SetPendingAttachSize(GetWidth() - 2, GetHeight() - 2);
    hRes = m_lpWindowManager->AttachWindow(m_lpContentWindow, 1, 1, this);
    m_lpContentWindow->ClearPendingAttachSize();
    if (FAILED(hRes))
    {
        return hRes;
    }

    RenderFrame();
    return S_OK;
}

VOID CTUiFrameWindow::OnPreDetachEvent() noexcept
{
    if (m_lpContentWindow && m_lpContentWindow->Manager() == m_lpWindowManager && m_lpContentWindow->IsAttached())
    {
        m_lpWindowManager->DetachWindow(m_lpContentWindow);
    }
}

HRESULT CTUiFrameWindow::SetCaption(_In_opt_z_ LPCWSTR szCaptionW) noexcept
{
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        m_strCaptionW = (szCaptionW) ? szCaptionW : L"";
    });
    if (FAILED(hRes))
    {
        return E_OUTOFMEMORY;
    }

    RenderFrame();
    return S_OK;
}

HRESULT CTUiFrameWindow::SetBorderStroke(_In_ GuiTerminal::Control::StrokeType strokeType) noexcept
{
    m_strokeType = strokeType;
    RenderFrame();
    return S_OK;
}

HRESULT CTUiFrameWindow::SetBorderColors(_In_ COLORREF crForeground, _In_ COLORREF crBackground) noexcept
{
    m_crBorderForeground = crForeground;
    m_crBorderBackground = crBackground;
    RenderFrame();
    return S_OK;
}

HRESULT CTUiFrameWindow::SetBorderTextStyle(_In_ DWORD dwStyleFlags) noexcept
{
    m_dwBorderTextStyle = dwStyleFlags;
    RenderFrame();
    return S_OK;
}

HRESULT CTUiFrameWindow::ValidateAttachSize(_In_ INT iWidth, _In_ INT iHeight) const noexcept
{
    if (iWidth < 3 || iHeight < 3)
    {
        return E_INVALIDARG;
    }
    return S_OK;
}

VOID CTUiFrameWindow::RenderFrame() noexcept
{
    size_t nCaptionLen;

    if ((!m_lpTerminalControl) || (!m_regionH))
    {
        return;
    }

    m_lpTerminalControl->DrawRegionBox(m_regionH, 0, 0, GetWidth(), GetHeight(), m_strokeType, m_crBorderForeground, m_crBorderBackground,
                                       m_dwBorderTextStyle);

    nCaptionLen = m_strCaptionW.length();
    if (nCaptionLen == 0 || GetWidth() < 3)
    {
        return;
    }

    if (nCaptionLen <= static_cast<size_t>(GetWidth() - 2))
    {
        m_lpTerminalControl->PrintRegion(m_regionH, L"\x1b[1;%dH\x1b[97;44m%s\x1b[0m",
                                         2 + (GetWidth() - 2 - static_cast<INT>(nCaptionLen)) / 2, m_strCaptionW.c_str());
    }
    else
    {
        m_lpTerminalControl->PrintRegion(m_regionH, L"\x1b[1;2H\x1b[97;44m%.*s\x1b[0m", GetWidth() - 2, m_strCaptionW.c_str());
    }
}
