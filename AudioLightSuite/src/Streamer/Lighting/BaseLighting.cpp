#include "BaseLighting.h"
#include "Utils\Timer.h"

// -----------------------------------------------------------------------------

CBaseLighting::CBaseLighting(_In_ const CAudioProcessors &cAudioProcessors) noexcept : m_cAudioProcessors(cAudioProcessors)
{
    SetDeviceStatus(L"Not initialized", 0);
}

CBaseLighting::~CBaseLighting() noexcept
{
    if (m_szDeviceNameW)
    {
        memset(m_szDeviceNameW, 0, wcslen(m_szDeviceNameW) * sizeof(WCHAR));
        free(m_szDeviceNameW);
    }
}

HRESULT CBaseLighting::SetupDeviceInfo(_In_z_ LPCWSTR szDeviceNameW) noexcept
{
    if ((!szDeviceNameW) || *szDeviceNameW == 0)
    {
        return E_INVALIDARG;
    }

    m_szDeviceNameW = _wcsdup(szDeviceNameW);
    if (!m_szDeviceNameW)
    {
        return E_OUTOFMEMORY;
    }

    // Done
    return S_OK;
}

HRESULT CBaseLighting::GetDeviceStatus(_Out_writes_(nSize) LPWSTR szStatusW, _In_ SIZE_T nSize, _Out_opt_ INT *lpiColor) noexcept
{
    if (!szStatusW || !nSize)
    {
        return E_INVALIDARG;
    }
    CMutex::CAutoLock lock(m_sDeviceStatus.cMutex);

    if (wcsncpy_s(szStatusW, nSize, m_sDeviceStatus.szTextW, _TRUNCATE) == STRUNCATE)
    {
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    }
    if (lpiColor)
    {
        *lpiColor = m_sDeviceStatus.iTextColor;
    }
    return S_OK;
}

BOOL CBaseLighting::GetVisualization(_Out_writes_bytes_(72) BYTE *lpColors) noexcept
{
    if (!lpColors)
    {
        return FALSE;
    }
    // Skip this frame instead of blocking the thread that publishes lighting output.
    CRwMutex::CAutoTrySharedLock lock(m_cVisualizationLock);

    if (!lock.Acquired() || !m_bVisualizationAvailable)
    {
        return FALSE;
    }
    memcpy(lpColors, m_auVisualization, sizeof(m_auVisualization));
    return TRUE;
}

VOID CBaseLighting::PublishVisualization(_In_reads_(nColors) const CBaseAudioProcessor::RGB *lpColors, _In_ SIZE_T nColors) noexcept
{
    if (!lpColors || !nColors)
    {
        return;
    }
    CRwMutex::CAutoTryExclusiveLock lock(m_cVisualizationLock);

    if (!lock.Acquired())
    {
        return;
    }
    // Resample any strip length to the dashboard's fixed 24-pixel preview.
    for (SIZE_T n = 0; n < 24; n++)
    {
        const CBaseAudioProcessor::RGB &sColor = lpColors[n * nColors / 24];
        m_auVisualization[n * 3] = static_cast<BYTE>(sColor.uRed >> 8);
        m_auVisualization[n * 3 + 1] = static_cast<BYTE>(sColor.uGreen >> 8);
        m_auVisualization[n * 3 + 2] = static_cast<BYTE>(sColor.uBlue >> 8);
    }
    m_bVisualizationAvailable = TRUE;
}

VOID CBaseLighting::TimerTick() noexcept
{
}

BOOL CBaseLighting::SupportsManualColorActions() const noexcept
{
    return FALSE;
}

HRESULT CBaseLighting::OnManualColorAction(_In_ const ManualColorAction_t &sAction) noexcept
{
    UNREFERENCED_PARAMETER(sAction);

    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
}

VOID CBaseLighting::SetDeviceStatus(_In_z_ LPCWSTR szReasonW, _In_ INT iColor) noexcept
{
    CMutex::CAutoLock lock(m_sDeviceStatus.cMutex);

    wcsncpy_s(m_sDeviceStatus.szTextW, szReasonW, _TRUNCATE);
    m_sDeviceStatus.iTextColor = iColor;
}
