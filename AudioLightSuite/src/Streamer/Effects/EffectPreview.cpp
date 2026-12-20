#include "EffectPreview.h"
#include "Utils\Exception2HR.h"
#include "Utils\Timer.h"
#include <algorithm>
#include <array>

// -----------------------------------------------------------------------------

CEffectPreview::CEffectPreview(_In_ LPCSTR szEffectId) : m_strEffectId(szEffectId)
{
}

HRESULT CEffectPreview::Initialize(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig,
                                   _In_ ULONGLONG ullSeed) noexcept
{
    std::unique_ptr<CLightingEffectDirector> cDirector;
    HRESULT hRes;

    // Prepare a replacement before publishing it to audio and visualization readers.
    hRes = PrepareConfiguration(cAudioProcessors, sConfig, ullSeed, cDirector);
    if (SUCCEEDED(hRes))
    {
        ApplyConfiguration(std::move(cDirector));
    }
    return hRes;
}

HRESULT CEffectPreview::PrepareConfiguration(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig,
                                             _In_ ULONGLONG ullSeed,
                                             _Out_ std::unique_ptr<CLightingEffectDirector> &cDirector) const noexcept
{
    CConfig::EffectReference sReference;
    CConfig::EffectSelection sSelection;
    HRESULT hRes;

    cDirector.reset();
    if (m_strEffectId.empty())
    {
        return E_INVALIDARG;
    }
    hRes = TranslateToHresult([&]()
    {
        sReference.strId = m_strEffectId;
        sReference.strParametersJson = "{}";
        FindConfiguredReference(sConfig, m_strEffectId, sReference);
        sSelection.vecStacks.push_back({ sReference });
        cDirector = std::make_unique<CLightingEffectDirector>();
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    hRes = cDirector->Initialize(sSelection, cAudioProcessors, 24, ullSeed);
    if (FAILED(hRes))
    {
        cDirector.reset();
    }
    return hRes;
}

VOID CEffectPreview::ApplyConfiguration(_In_ std::unique_ptr<CLightingEffectDirector> cDirector) noexcept
{
    CRwMutex::CAutoExclusiveLock lock(m_cEffectRwMutex);

    m_cEffectDirector.swap(cDirector);
    m_ullLastAudioMs.store(0, std::memory_order_relaxed);
    m_ullLastIdleMs = 0;
}

VOID CEffectPreview::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    CRwMutex::CAutoTryExclusiveLock lock(m_cEffectRwMutex);

    if (lock.Acquired())
    {
        ProcessNoLock(sFrame, ullNow);
        m_ullLastAudioMs.store(ullNow, std::memory_order_relaxed);
        m_ullLastIdleMs = ullNow;
    }
}

BOOL CEffectPreview::GetVisualization(_Out_writes_bytes_(72) BYTE *lpColors) noexcept
{
    std::array<CBaseAudioProcessor::RGB, 24> aColors{};

    if (!lpColors)
    {
        return FALSE;
    }
    CRwMutex::CAutoTrySharedLock lock(m_cEffectRwMutex);

    if (!lock.Acquired() || !m_cEffectDirector)
    {
        return FALSE;
    }
    if (!m_cEffectDirector->GetStripColors(aColors.data(), aColors.size()))
    {
        return FALSE;
    }
    for (SIZE_T n = 0; n < aColors.size(); n++)
    {
        lpColors[n * 3] = static_cast<BYTE>(aColors[n].uRed >> 8);
        lpColors[n * 3 + 1] = static_cast<BYTE>(aColors[n].uGreen >> 8);
        lpColors[n * 3 + 2] = static_cast<BYTE>(aColors[n].uBlue >> 8);
    }
    return TRUE;
}

VOID CEffectPreview::ProcessNoLock(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    if (!m_cEffectDirector)
    {
        return;
    }
    m_cEffectDirector->Process(sFrame, ullNow);
}

VOID CEffectPreview::TimerTick() noexcept
{
    ULONGLONG ullNow;

    ullNow = GetCurrentTimeMs();
    {
        CRwMutex::CAutoExclusiveLock lock(m_cEffectRwMutex);
        ULONGLONG ullLastAudioMs;

        // Advance time-based effects while audio callbacks are idle.
        ullLastAudioMs = m_ullLastAudioMs.load(std::memory_order_relaxed);
        if (ullNow >= ullLastAudioMs && ullNow - ullLastAudioMs >= 200)
        {
            CAudioAnalyzer::Frame_t sIdleFrame{};
            ULONGLONG ullPrevious;

            ullPrevious = m_ullLastIdleMs ? m_ullLastIdleMs : ullNow;
            sIdleFrame.fBlockTimeSec = static_cast<float>((std::min)(ullNow - ullPrevious, 100ULL)) / 1000.0f;
            ProcessNoLock(sIdleFrame, ullNow);
            m_ullLastIdleMs = ullNow;
        }
    }
}

BOOL CEffectPreview::FindConfiguredReference(_In_ const CConfig &sConfig, _In_ const std::string &strEffectId,
                                             _Out_ CConfig::EffectReference &sReference)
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

BOOL CEffectPreview::FindConfiguredReference(_In_ const CConfig::EffectSelection &sSelection, _In_ const std::string &strEffectId,
                                             _Out_ CConfig::EffectReference &sReference)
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
