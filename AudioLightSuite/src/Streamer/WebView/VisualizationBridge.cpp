#include "VisualizationBridge.h"
#include <algorithm>
#include <cstddef>
#include <cstring>

using Microsoft::WRL::ComPtr;

// -----------------------------------------------------------------------------

HRESULT CVisualizationBridge::Initialize(_In_ ICoreWebView2Environment *lpEnvironment, _In_ ICoreWebView2 *lpWebView) noexcept
{
    ComPtr<ICoreWebView2Environment12> spEnvironment;
    ComPtr<ICoreWebView2_17> spWebView;
    BYTE *lpBuffer = nullptr;
    HRESULT hRes;

    Finalize();
    if (!lpEnvironment || !lpWebView)
    {
        return E_INVALIDARG;
    }
    // The frontend decodes this shared buffer by byte offset; catch layout drift at build time.
    static_assert(offsetof(WireFrame, afBands) == 48);
    static_assert(offsetof(WireFrame, afFftRaw) == 104);
    static_assert(offsetof(WireFrame, afFftNormalized) == 32876);
    static_assert(offsetof(WireFrame, auPreview) == 65648);
    static_assert(offsetof(WireFrame, ulEffectsCount) == 65720);
    static_assert(offsetof(WireFrame, auEffectsValid) == 65724);
    static_assert(offsetof(WireFrame, auEffectsColors) == 65788);
    static_assert(offsetof(WireFrame, ulHistoryCount) == 70396);
    static_assert(offsetof(WireFrame, aHistorySampleEnds) == 70408);
    static_assert(offsetof(WireFrame, afHistory) == 70472);
    static_assert(offsetof(WireFrame, ulDevicesCount) == 332648);
    static_assert(offsetof(WireFrame, auDevicesValid) == 332652);
    static_assert(offsetof(WireFrame, auDevicesColors) == 332908);
    static_assert(offsetof(WireFrame, afDiagnostics) == 351340);
    static_assert(offsetof(WireFrame, afProcessorDetails) == 351372);
    static_assert(offsetof(WireFrame, auProcessorValid) == 351564);
    static_assert(offsetof(WireFrame, ullTrebleSample) == 351576);
    static_assert(sizeof(WireFrame) == 351584);
    hRes = lpEnvironment->QueryInterface(IID_PPV_ARGS(&spEnvironment));
    if (SUCCEEDED(hRes))
    {
        hRes = lpWebView->QueryInterface(IID_PPV_ARGS(&spWebView));
    }
    if (SUCCEEDED(hRes))
    {
        hRes = spEnvironment->CreateSharedBuffer(sizeof(WireFrame), &m_spBuffer);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = m_spBuffer->get_Buffer(&lpBuffer);
    }
    if (SUCCEEDED(hRes))
    {
        m_lpFrame = reinterpret_cast<WireFrame *>(lpBuffer);
        ZeroMemory(m_lpFrame, sizeof(WireFrame));
        m_lpFrame->ulVersion = 8;
        hRes = spWebView->PostSharedBufferToScript(m_spBuffer.Get(), COREWEBVIEW2_SHARED_BUFFER_ACCESS_READ_ONLY,
                                                   L"{\"kind\":\"audio-visualization\",\"version\":8}");
    }
    if (SUCCEEDED(hRes))
    {
        m_spWebView = lpWebView;
    }
    else
    {
        Finalize();
    }
    return hRes;
}

HRESULT CVisualizationBridge::RequestFrame(_In_ CAudioVisualizationSnapshot &cSnapshot, _In_ BOOL bAcknowledge,
                                           _In_opt_ const PreviewFrame *lpPreview, _In_opt_ const EffectsFrame *lpEffects,
                                           _In_opt_ const DevicesFrame *lpDevices) noexcept
{
    BOOL bHasFrame;
    HRESULT hRes;

    if (!m_spWebView || !m_lpFrame || (m_bAwaitingAcknowledgement != bAcknowledge))
    {
        return E_UNEXPECTED;
    }
    // The script acknowledges its previous read before the host overwrites the shared frame.
    m_bAwaitingAcknowledgement = FALSE;
    m_sHistory.ulCount = 0;
    cSnapshot.TryReadHistory(m_ullHistorySequence, m_sHistory);
    bHasFrame = (cSnapshot.TryCopy(m_sSnapshot) && m_sSnapshot.ullSequence != m_ullLastSequence) || lpPreview != nullptr ||
                lpEffects != nullptr || lpDevices != nullptr || m_sHistory.ulCount != 0;
    if (bHasFrame)
    {
        m_lpFrame->ulFftCount = m_sSnapshot.ulFftCount;
        m_lpFrame->ulFlags = (m_sSnapshot.bBpmReady ? 1U : 0U) | (m_sSnapshot.bSpectralReady ? 2U : 0U);
        if (lpPreview)
        {
            m_lpFrame->ulFlags |=
                (lpPreview->bAvailable ? 4U : 0U) | (lpPreview->bAudioActive ? 8U : 0U) | (lpPreview->bTemporary ? 16U : 0U);
            std::copy(std::begin(lpPreview->auColors), std::end(lpPreview->auColors), m_lpFrame->auPreview);
        }
        m_lpFrame->ulEffectsCount = lpEffects ? (std::min)(lpEffects->ulCount, static_cast<UINT32>(MAX_EFFECT_PREVIEWS)) : 0;
        if (lpEffects)
        {
            memcpy(m_lpFrame->auEffectsValid, lpEffects->auValid, sizeof(m_lpFrame->auEffectsValid));
            memcpy(m_lpFrame->auEffectsColors, lpEffects->auColors, sizeof(m_lpFrame->auEffectsColors));
            memcpy(m_lpFrame->afProcessorDetails, lpEffects->afProcessorDetails, sizeof(m_lpFrame->afProcessorDetails));
            memcpy(m_lpFrame->auProcessorValid, lpEffects->auProcessorValid, sizeof(m_lpFrame->auProcessorValid));
            m_lpFrame->ullTrebleSample = lpEffects->ullTrebleSample;
        }
        m_lpFrame->ulDevicesCount = lpDevices ? (std::min)(lpDevices->ulCount, static_cast<UINT32>(MAX_DEVICE_PREVIEWS)) : 0;
        if (lpDevices)
        {
            memcpy(m_lpFrame->auDevicesValid, lpDevices->auValid, sizeof(m_lpFrame->auDevicesValid));
            memcpy(m_lpFrame->auDevicesColors, lpDevices->auColors, sizeof(m_lpFrame->auDevicesColors));
        }
        m_lpFrame->ulHistoryCount = m_sHistory.ulCount;
        m_lpFrame->ulHistoryBins = m_sHistory.ulBins;
        m_lpFrame->fFftFullScale = m_sHistory.fFullScale;
        for (UINT32 n = 0; n < m_sHistory.ulCount; n++)
        {
            m_lpFrame->aHistorySampleEnds[n] = m_sHistory.aSampleEnds[n];
            std::copy_n(m_sHistory.aMagnitudes[n].begin(), m_sHistory.ulBins, m_lpFrame->afHistory[n]);
        }
        m_lpFrame->ullSequence = m_sSnapshot.ullSequence;
        m_lpFrame->ullEndSampleIndex = m_sSnapshot.ullEndSampleIndex;
        m_lpFrame->fPeak = m_sSnapshot.fPeak;
        m_lpFrame->fRms = m_sSnapshot.fRms;
        m_lpFrame->fBpm = m_sSnapshot.fBpm;
        m_lpFrame->afDiagnostics[0] = m_sSnapshot.fLow;
        m_lpFrame->afDiagnostics[1] = m_sSnapshot.fMid;
        m_lpFrame->afDiagnostics[2] = m_sSnapshot.fHigh;
        m_lpFrame->afDiagnostics[3] = m_sSnapshot.fOnset;
        m_lpFrame->afDiagnostics[4] = m_sSnapshot.fBpmConfidence;
        m_lpFrame->afDiagnostics[5] = m_sSnapshot.fDetectedBpm;
        m_lpFrame->afDiagnostics[6] = m_sSnapshot.fDetectedBpmConfidence;
        m_lpFrame->afDiagnostics[7] = m_sSnapshot.bOnsetTriggered ? 1.0f : 0.0f;
        std::copy(m_sSnapshot.aBands.begin(), m_sSnapshot.aBands.end(), m_lpFrame->afBands);
        std::copy_n(m_sSnapshot.aFftRaw.begin(), m_sSnapshot.ulFftCount, m_lpFrame->afFftRaw);
        std::copy_n(m_sSnapshot.aFftNormalized.begin(), m_sSnapshot.ulFftCount, m_lpFrame->afFftNormalized);
    }

    // Notify the frontend only after the shared frame is complete.
    hRes = m_spWebView->PostWebMessageAsJson(bHasFrame ? L"{\"kind\":\"audio-frame\",\"available\":true}"
                                                       : L"{\"kind\":\"audio-frame\",\"available\":false}");
    if (SUCCEEDED(hRes))
    {
        if (bHasFrame)
        {
            m_ullLastSequence = m_sSnapshot.ullSequence;
            if (m_sHistory.ulCount)
            {
                m_ullHistorySequence = m_sHistory.ullLastSequence;
            }
        }
        m_bAwaitingAcknowledgement = TRUE;
    }
    return hRes;
}

VOID CVisualizationBridge::Finalize() noexcept
{
    m_lpFrame = nullptr;
    m_spBuffer.Reset();
    m_spWebView.Reset();
    m_ullLastSequence = 0;
    m_ullHistorySequence = 0;
    m_bAwaitingAcknowledgement = FALSE;
}
