#include "EffectPreviewWindow.h"
#include "TUI\TUiFrameWindow.h"
#include "Utils\Exception2HR.h"
#include "Utils\Timer.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>

// -----------------------------------------------------------------------------

CEffectPreviewWindow::CEffectPreviewWindow(_In_ LPCSTR szEffectId) : m_strEffectId(szEffectId)
{
    m_eDecisionType = GetDecisionType(m_strEffectId.c_str());
}

HRESULT CEffectPreviewWindow::Initialize(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig,
                                         _In_ ULONGLONG ullSeed) noexcept
{
    CConfig::EffectReference sReference;
    CConfig::EffectSelection sSelection;

    if (m_strEffectId.empty())
    {
        return E_INVALIDARG;
    }
    sReference.strId = m_strEffectId;
    sReference.strParametersJson = "{}";
    FindConfiguredReference(sConfig, m_strEffectId, sReference);
    try
    {
        sSelection.vecStacks.push_back({ sReference });
        m_vecColors.resize(24);
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    return m_cEffectDirector.Initialize(sSelection, cAudioProcessors, m_vecColors.size(), ullSeed);
}

VOID CEffectPreviewWindow::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    CRwMutex::CAutoExclusiveLock lock(m_cEffectRwMutex);
    BOOL bOnset = (sFrame.fOnsetStrength >= 0.35f) ? TRUE : FALSE;

    m_cEffectDirector.Process(sFrame, ullNow);
    m_fLowEnergy = sFrame.fLowEnergyNorm;
    m_fMidEnergy = sFrame.fMidEnergyNorm;
    m_fHighEnergy = sFrame.fHighEnergyNorm;
    m_fEnergy = (m_fLowEnergy + m_fMidEnergy + m_fHighEnergy) / 3.0f;
    m_fOnset = sFrame.fOnsetStrength;
    m_fBpm = sFrame.fBpm;
    m_fBpmConfidence = sFrame.fBpmConfidence;
    m_fDetectedBpm = sFrame.fDetectedBpm;
    m_fDetectedBpmConfidence = sFrame.fDetectedBpmConfidence;
    m_bBpmReady = sFrame.bBpmReady;
    m_bTriggered = (bOnset != FALSE && m_bPreviousOnset == FALSE) ? TRUE : FALSE;
    m_bPreviousOnset = bOnset;
    m_ullLastAudioMs.store(ullNow, std::memory_order_relaxed);
}

VOID CEffectPreviewWindow::TimerTick() noexcept
{
    ULONGLONG ullNow = GetCurrentTimeMs();

    if (ullNow - m_ullLastAudioMs.load(std::memory_order_relaxed) >= 200)
    {
        CAudioAnalyzer::Frame_t sIdleFrame{};

        sIdleFrame.fBlockTimeSec = 0.02f;
        Process(sIdleFrame, ullNow);
    }
    Render();
}

INT CEffectPreviewWindow::GetDefaultWidth() const noexcept
{
    return GetFrameWidth();
}

INT CEffectPreviewWindow::GetDefaultHeight() const noexcept
{
    return GetFrameHeight(m_strEffectId.c_str());
}

INT CEffectPreviewWindow::GetFrameWidth() noexcept
{
    return CARD_BODY_WIDTH + 2;
}

INT CEffectPreviewWindow::GetFrameHeight(_In_z_ LPCSTR szEffectId) noexcept
{
    return GetOutputRow(GetDecisionType(szEffectId)) + 2;
}

CEffectPreviewWindow::DecisionType_t CEffectPreviewWindow::GetDecisionType(_In_z_ LPCSTR szEffectId) noexcept
{
    if (szEffectId && strcmp(szEffectId, "frequency-dominance") == 0)
    {
        return DecisionType_t::DominantBand;
    }
    if (szEffectId && strcmp(szEffectId, "beat-step-color-sequencer") == 0)
    {
        return DecisionType_t::OnsetEdge;
    }
    if (szEffectId && strcmp(szEffectId, "beat-sparks") == 0)
    {
        return DecisionType_t::OnsetLevel;
    }
    if (szEffectId && strcmp(szEffectId, "rhythm-gate") == 0)
    {
        return DecisionType_t::Tempo;
    }
    if (szEffectId && (strcmp(szEffectId, "musical-tension") == 0 || strcmp(szEffectId, "elastic-progress-bar") == 0 ||
                       strcmp(szEffectId, "beat-triggered-color-sweep") == 0 || strcmp(szEffectId, "color-wipe") == 0 ||
                       strcmp(szEffectId, "frequency-color-flow") == 0))
    {
        return DecisionType_t::Energy;
    }
    if (szEffectId && (strcmp(szEffectId, "lightning-storm") == 0 || strcmp(szEffectId, "neon-glitch") == 0 ||
                       strcmp(szEffectId, "twinkling-stars") == 0 || strcmp(szEffectId, "fire-flame-flicker") == 0))
    {
        return DecisionType_t::Random;
    }
    return DecisionType_t::Time;
}

INT CEffectPreviewWindow::GetOutputRow(_In_ DecisionType_t eDecisionType) noexcept
{
    switch (eDecisionType)
    {
        case DecisionType_t::DominantBand:
            return 2;

        case DecisionType_t::OnsetEdge:
        case DecisionType_t::OnsetLevel:
        case DecisionType_t::Energy:
            return 3;

        case DecisionType_t::Tempo:
            return 4;

        case DecisionType_t::Random:
        case DecisionType_t::Time:
        default:
            return 1;
    }
}

HRESULT CEffectPreviewWindow::OnPostAttachEvent() noexcept
{
    CTUiFrameWindow *lpFrameWindow = dynamic_cast<CTUiFrameWindow *>(ParentWindow());
    WCHAR szCaptionW[64]{};

    if (!lpFrameWindow)
    {
        return S_OK;
    }
    if (::MultiByteToWideChar(CP_UTF8, 0, m_strEffectId.c_str(), -1, szCaptionW, _countof(szCaptionW)) == 0)
    {
        wcsncpy_s(szCaptionW, L"Effect", _TRUNCATE);
    }
    for (INT i = 0; szCaptionW[i] != L'\0'; i++)
    {
        if (szCaptionW[i] == L'-')
        {
            szCaptionW[i] = L' ';
        }
        else if (i == 0 || szCaptionW[i - 1] == L' ')
        {
            szCaptionW[i] = static_cast<WCHAR>(towupper(szCaptionW[i]));
        }
    }
    return lpFrameWindow->SetCaption(szCaptionW);
}

BOOL CEffectPreviewWindow::FindConfiguredReference(_In_ const CConfig &sConfig, _In_ const std::string &strEffectId,
                                                   _Out_ CConfig::EffectReference &sReference) noexcept
{
    for (const CConfig::Device &sDevice : sConfig.m_vecDevices)
    {
        for (const CConfig::Lighting &sLighting : sDevice.vecLighting)
        {
            if (FindConfiguredReference(sLighting.sEffects, strEffectId, sReference) != FALSE)
            {
                return TRUE;
            }
            for (const CConfig::DmxFixture &sFixture : sLighting.vecDmxFixtures)
            {
                if (FindConfiguredReference(sFixture.sEffects, strEffectId, sReference) != FALSE)
                {
                    return TRUE;
                }
            }
        }
    }
    return FALSE;
}

BOOL CEffectPreviewWindow::FindConfiguredReference(_In_ const CConfig::EffectSelection &sSelection,
                                                   _In_ const std::string &strEffectId,
                                                   _Out_ CConfig::EffectReference &sReference) noexcept
{
    for (const CConfig::EffectStack &vecStack : sSelection.vecStacks)
    {
        for (const CConfig::EffectReference &sCandidate : vecStack)
        {
            if (sCandidate.strId == strEffectId)
            {
                sReference = sCandidate;
                return TRUE;
            }
        }
    }
    return FALSE;
}

VOID CEffectPreviewWindow::Render() noexcept
{
    DecisionType_t eDecisionType;
    float fLowEnergy;
    float fMidEnergy;
    float fHighEnergy;
    float fEnergy;
    float fOnset;
    float fBpm;
    float fBpmConfidence;
    float fDetectedBpm;
    float fDetectedBpmConfidence;
    BOOL bBpmReady;
    BOOL bTriggered;
    INT iOutputRow;
    INT iColorCount;
    INT iColorStart;
    INT iColorWidth;

    if ((!m_lpTerminalControl) || (!m_regionH))
    {
        return;
    }
    {
        CRwMutex::CAutoSharedLock lock(m_cEffectRwMutex);

        m_cEffectDirector.GetStripColors(m_vecColors.data(), m_vecColors.size());
        eDecisionType = m_eDecisionType;
        fLowEnergy = m_fLowEnergy;
        fMidEnergy = m_fMidEnergy;
        fHighEnergy = m_fHighEnergy;
        fEnergy = m_fEnergy;
        fOnset = m_fOnset;
        fBpm = m_fBpm;
        fBpmConfidence = m_fBpmConfidence;
        fDetectedBpm = m_fDetectedBpm;
        fDetectedBpmConfidence = m_fDetectedBpmConfidence;
        bBpmReady = m_bBpmReady;
        bTriggered = m_bTriggered;
    }
    switch (eDecisionType)
    {
        case DecisionType_t::DominantBand:
            {
                LPCWSTR szBandW = (fLowEnergy >= fMidEnergy && fLowEnergy >= fHighEnergy) ? L"Low" :
                                   (fMidEnergy >= fHighEnergy) ? L"Mid" : L"High";
                float fBandEnergy = (fLowEnergy >= fMidEnergy && fLowEnergy >= fHighEnergy) ? fLowEnergy :
                                    (fMidEnergy >= fHighEnergy) ? fMidEnergy : fHighEnergy;

                m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[1;1H\x1b[97mSelected:\x1b[0m %-4ls %5.3f",
                                                 szBandW, fBandEnergy);
            }
            break;

        case DecisionType_t::OnsetEdge:
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[1;1H\x1b[97mState:\x1b[0m %-8ls onset %5.3f",
                                             (bTriggered != FALSE) ? L"FIRED" : L"waiting", fOnset);
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[2;1H\x1b[97mEvent:\x1b[0m %-24ls",
                                             (bTriggered != FALSE) ? L"new threshold crossing" : L"no new crossing");
            break;

        case DecisionType_t::OnsetLevel:
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[1;1H\x1b[97mState:\x1b[0m %-8ls onset %5.3f",
                                             (fOnset > 0.35f) ? L"active" : L"waiting", fOnset);
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[2;1H\x1b[97mEvent:\x1b[0m %-24ls",
                                             (fOnset > 0.35f) ? L"above spark threshold" : L"below spark threshold");
            break;

        case DecisionType_t::Tempo:
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(),
                                             L"\x1b[1;1H\x1b[97mCurrent:\x1b[0m  %5.1f BPM  confidence %4.2f", fBpm,
                                             fBpmConfidence);
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(),
                                             L"\x1b[2;1H\x1b[97mRealtime:\x1b[0m %5.1f BPM  confidence %4.2f", fDetectedBpm,
                                             fDetectedBpmConfidence);
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[3;1H\x1b[97mState:\x1b[0m %-8ls",
                                             (bBpmReady != FALSE) ? L"locked" : L"fallback");
            break;

        case DecisionType_t::Energy:
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[1;1H\x1b[97mEnergy:\x1b[0m %5.3f", fEnergy);
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(),
                                             L"\x1b[2;1H\x1b[97mBands:\x1b[0m low %5.3f  mid %5.3f  high %5.3f",
                                             fLowEnergy, fMidEnergy, fHighEnergy);
            break;

        case DecisionType_t::Random:
            break;

        case DecisionType_t::Time:
        default:
            break;
    }
    iOutputRow = GetOutputRow(eDecisionType);
    m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[%d;1H\x1b[38;2;255;200;120mOutput:\x1b[0m", iOutputRow);
    iColorCount = (std::min)(OUTPUT_STRIP_WIDTH, static_cast<INT>(m_vecColors.size()));
    for (INT i = 0; i < iColorCount; i++)
    {
        const CBaseAudioProcessor::RGB &sColor = m_vecColors[static_cast<SIZE_T>(i)];

        iColorStart = i * OUTPUT_STRIP_WIDTH / iColorCount;
        iColorWidth = (i + 1) * OUTPUT_STRIP_WIDTH / iColorCount - iColorStart;

        m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[%d;%dH\x1b[48;2;%u;%u;%um%*ls\x1b[0m", iOutputRow,
                                         iColorStart + 9, sColor.uRed / 257, sColor.uGreen / 257, sColor.uBlue / 257,
                                         iColorWidth, L"");
    }
}
