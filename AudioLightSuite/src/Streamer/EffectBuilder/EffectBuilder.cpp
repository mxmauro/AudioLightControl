#include "EffectBuilder.h"
#include "EffectBuilderModel.h"
#include "Audio\AudioSourceController.h"
#include "Config\AppConfig.h"
#include "Effects\LightingEffects.h"
#include "Processors\BaseAudioProcessor.h"
#include "Processors\BandSpectrum.h"
#include "Processors\SpectrumColor.h"
#include "Processors\TrebleStrobe.h"
#include "Utils\Exception2HR.h"
#include "Utils\Timer.h"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

using json = nlohmann::json;

static constexpr SIZE_T MAX_MESSAGE_CHARS = 1024 * 1024;
static constexpr SIZE_T PREVIEW_PIXELS = 24;

struct CEffectBuilder::SmallPreview {
    std::string strKey;
    std::string strEffect;
    std::unique_ptr<CLightingEffectDirector> cDirector;
};

struct CEffectBuilder::TemporaryAudio {
    CEffectBuilder &builder;
    CAudioAnalyzer analyzer;
    CAudioProcessors processors;
    std::unique_ptr<CAudioSourceController> source;

    explicit TemporaryAudio(_Inout_ CEffectBuilder &owner) noexcept : builder(owner)
    {
    }

    ~TemporaryAudio() noexcept
    {
        if (source)
        {
            source->Stop();
        }
    }

    HRESULT Initialize() noexcept
    {
        HRESULT hRes;
        std::shared_ptr<CSpectrumColorAudioProcessor> spectrum;
        std::shared_ptr<CBandSpectrumAudioProcessor> band;
        std::shared_ptr<CTrebleStrobeAudioProcessor> treble;

        hRes = analyzer.Initialize(48000.0f);
        if (FAILED(hRes))
        {
            return hRes;
        }
        hRes = TranslateToHresult([&]()
        {
            spectrum = std::make_shared<CSpectrumColorAudioProcessor>();
            band = std::make_shared<CBandSpectrumAudioProcessor>();
            treble = std::make_shared<CTrebleStrobeAudioProcessor>();
            source = std::make_unique<CAudioSourceController>([this](_In_reads_(nCount) const float *lpfSamples, _In_ UINT32 nCount,
                                                                     _In_ UINT64, _In_ UINT64)
            {
                CAudioAnalyzer::Frame_t sFrame;

                analyzer.Analyze(lpfSamples, nCount, sFrame);
                for (const std::shared_ptr<CBaseAudioProcessor> &processor : processors.All())
                {
                    processor->Process(sFrame);
                }
                builder.ProcessTemporary(sFrame, GetCurrentTimeMs());
            });
        });
        if (FAILED(hRes))
        {
            return hRes;
        }
        CSpectrumColorAudioProcessor::Config sSpectrum = CSpectrumColorAudioProcessor::GetDefaultConfig();
        CTrebleStrobeAudioProcessor::Config sTreble = CTrebleStrobeAudioProcessor::GetDefaultConfig();

        sSpectrum.ulSampleRate = 48000;
        spectrum->Initialize(sSpectrum);
        hRes = treble->Initialize(sTreble, 48000);
        if (SUCCEEDED(hRes))
        {
            hRes = processors.Add(spectrum);
        }
        if (SUCCEEDED(hRes))
        {
            hRes = processors.Add(band);
        }
        if (SUCCEEDED(hRes))
        {
            hRes = processors.Add(treble);
        }
        if (SUCCEEDED(hRes))
        {
            hRes = source->Start();
        }
        if (SUCCEEDED(hRes))
        {
            CAudioSourceController::Source sLoopback;

            hRes = TranslateToHresult([&]()
            {
                sLoopback = { CAudioSourceController::Kind::Loopback, 0, 0, L"", L"Temporary loopback" };
            });
            if (SUCCEEDED(hRes))
            {
                hRes = source->Select(sLoopback);
            }
        }
        return hRes;
    }
};

CEffectBuilder::CEffectBuilder() noexcept = default;

CEffectBuilder::~CEffectBuilder() noexcept
{
    EndEmbedded();
}

HRESULT CEffectBuilder::BeginEmbedded(_In_ const CAudioProcessors &cProcessors, _Inout_ CAudioSourceController &cAudioSource) noexcept
{
    std::vector<CAudioSourceController::Source> vecSources;
    CAudioSourceController::Source sSelected;
    CAudioSourceController::Status eStatus{};

    if (m_bEmbedded || m_lpProcessors)
    {
        return E_UNEXPECTED;
    }
    // Supply temporary audio for previews when the user has no capture source selected.
    if (SUCCEEDED(cAudioSource.GetSnapshot(vecSources, sSelected, eStatus)) && sSelected.eKind == CAudioSourceController::Kind::None)
    {
        HRESULT hRes;

        hRes = TranslateToHresult([&]()
        {
            m_cEmbeddedTemporary = std::make_unique<TemporaryAudio>(*this);
        });
        if (SUCCEEDED(hRes))
        {
            hRes = m_cEmbeddedTemporary->Initialize();
        }
        if (FAILED(hRes))
        {
            m_cEmbeddedTemporary.reset();
        }
    }
    m_lpEmbeddedSource = &cAudioSource;
    m_lpProcessors = m_cEmbeddedTemporary ? &m_cEmbeddedTemporary->processors : &cProcessors;
    m_bUseTemporary.store(m_cEmbeddedTemporary ? TRUE : FALSE);
    m_bEmbedded = TRUE;
    return S_OK;
}

HRESULT CEffectBuilder::ConfigureEmbedded(_In_ const std::string &strJson, _In_ SIZE_T nSelected, _In_ BOOL bPlaylist,
                                          _Out_ std::string &strReason) noexcept
{
    HRESULT hRes;

    if (!m_bEmbedded || !m_lpProcessors || strJson.size() > MAX_MESSAGE_CHARS)
    {
        return E_UNEXPECTED;
    }
    hRes = TranslateToHresult([&]()
    {
        json jLighting = json::parse(strJson);
        CConfig::EffectSelection sSelection;
        HRESULT hr;
        BOOL bPreviewable;
        std::unique_ptr<CLightingEffectDirector> cDirector;

        hr = ValidateEffectBuilderDraft(jLighting, sSelection, strReason);
        if (FAILED(hr))
        {
            throw hr;
        }
        // Empty stacks are valid drafts, but cannot initialize a preview director.
        const json &jEffects = jLighting.at("effects");
        bPreviewable = !jEffects.is_array() || !jEffects.empty();

        if (jEffects.is_array() && !jEffects.empty() && jEffects[0].is_array())
        {
            if (bPlaylist)
            {
                for (const json &jStack : jEffects)
                {
                    if (jStack.is_array() && jStack.empty())
                    {
                        bPreviewable = FALSE;
                    }
                }
            }
            else if (nSelected >= jEffects.size() || jEffects[nSelected].empty())
            {
                bPreviewable = FALSE;
            }
        }
        if (bPreviewable && !sSelection.vecStacks.empty())
        {
            if (!bPlaylist)
            {
                if (nSelected >= sSelection.vecStacks.size())
                {
                    strReason = "Selected stack is unavailable.";
                    throw E_INVALIDARG;
                }
                CConfig::EffectStack cStack = std::move(sSelection.vecStacks[nSelected]);

                sSelection = {};
                sSelection.vecStacks.push_back(std::move(cStack));
            }
            cDirector = std::make_unique<CLightingEffectDirector>();
            hr = cDirector->Initialize(sSelection, *m_lpProcessors, PREVIEW_PIXELS, 1);
            if (FAILED(hr))
            {
                strReason = "Unable to initialize the effect preview.";
                throw hr;
            }
        }
        // Build the replacement before taking the lock so audio processing is blocked briefly.
        CReaderWriterMutex::CAutoExclusiveLock lock(m_cPreviewLock);

        if (cDirector && m_cDirector && m_bPreviewPlaylist == bPlaylist && (bPlaylist || m_nPreviewSelected == nSelected) &&
            cDirector->AdoptPlaybackState(*m_cDirector))
        {
            m_cDirector.swap(cDirector);
            return;
        }
        m_cDirector.swap(cDirector);
        m_nPreviewSelected = nSelected;
        m_bPreviewPlaylist = bPlaylist;
        m_ullLastAudioMs = 0;
        m_ullLastEmbeddedTickMs = 0;
    });
    if (FAILED(hRes) && strReason.empty())
    {
        (void)TranslateToHresult([&]()
        {
            strReason = "Invalid effect preview data.";
        });
    }
    return hRes;
}

BOOL CEffectBuilder::GetEmbeddedPreview(_Out_writes_bytes_(72) BYTE *lpColors, _Out_ std::string &strLabel, _Out_ BOOL &bAudioActive,
                                        _Out_ BOOL &bTemporary) noexcept
{
    CAudioSourceController *lpSource;
    BOOL bAvailable = FALSE;
    HRESULT hRes;

    if (!m_bEmbedded || !lpColors)
    {
        return FALSE;
    }
    bTemporary = m_cEmbeddedTemporary ? TRUE : FALSE;
    lpSource = m_cEmbeddedTemporary ? m_cEmbeddedTemporary->source.get() : m_lpEmbeddedSource;

    bAudioActive = lpSource ? lpSource->IsCaptureActive() : FALSE;
    hRes = TranslateToHresult([&]()
    {
        std::array<CBaseAudioProcessor::RGB, PREVIEW_PIXELS> aColors{};
        CReaderWriterMutex::CAutoExclusiveLock lock(m_cPreviewLock);

        if (m_cDirector || !m_vecSmallPreviews.empty())
        {
            ULONGLONG ullNow;

            ullNow = GetCurrentTimeMs();

            // Advance time-driven effects when capture is inactive, without advancing them twice during audio.
            if (ullNow >= m_ullLastAudioMs && ullNow - m_ullLastAudioMs >= 200)
            {
                if (m_ullLastEmbeddedTickMs && ullNow >= m_ullLastEmbeddedTickMs)
                {
                    CAudioAnalyzer::Frame_t sFrame{};

                    sFrame.fBlockTimeSec = static_cast<float>((std::min)(ullNow - m_ullLastEmbeddedTickMs, 100ULL)) / 1000.0f;
                    if (m_cDirector)
                    {
                        m_cDirector->Process(sFrame, ullNow);
                    }
                    for (const auto &cPreview : m_vecSmallPreviews)
                    {
                        cPreview->cDirector->Process(sFrame, ullNow);
                    }
                }
                m_ullLastEmbeddedTickMs = ullNow;
            }
            else
            {
                m_ullLastEmbeddedTickMs = 0;
            }
            if (m_cDirector)
            {
                bAvailable = m_cDirector->GetStripColors(aColors.data(), aColors.size());
                strLabel = m_cDirector->GetActiveEffectName();
            }
            if (bAvailable)
            {
                for (SIZE_T n = 0; n < aColors.size(); n++)
                {
                    lpColors[n * 3] = static_cast<BYTE>(aColors[n].uRed >> 8);
                    lpColors[n * 3 + 1] = static_cast<BYTE>(aColors[n].uGreen >> 8);
                    lpColors[n * 3 + 2] = static_cast<BYTE>(aColors[n].uBlue >> 8);
                }
            }
        }
    });
    return SUCCEEDED(hRes) ? bAvailable : FALSE;
}

VOID CEffectBuilder::EndEmbedded() noexcept
{
    std::unique_ptr<CLightingEffectDirector> cPrevious;
    std::vector<std::unique_ptr<SmallPreview>> vecPrevious;

    if (!m_bEmbedded)
    {
        return;
    }
    {
        CReaderWriterMutex::CAutoExclusiveLock lock(m_cPreviewLock);

        m_cDirector.swap(cPrevious);
        m_vecSmallPreviews.swap(vecPrevious);
        m_lpProcessors = nullptr;
        m_bUseTemporary.store(FALSE);
    }
    cPrevious.reset();
    vecPrevious.clear();
    m_cEmbeddedTemporary.reset();
    m_lpEmbeddedSource = nullptr;
    m_bEmbedded = FALSE;
}

VOID CEffectBuilder::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    if (m_bUseTemporary.load() != FALSE)
    {
        return;
    }
    CReaderWriterMutex::CAutoTryExclusiveLock lock(m_cPreviewLock);

    if (lock.Acquired() && m_bUseTemporary.load() == FALSE)
    {
        if (m_cDirector)
        {
            m_cDirector->Process(sFrame, ullNow);
        }
        for (const auto &cPreview : m_vecSmallPreviews)
        {
            cPreview->cDirector->Process(sFrame, ullNow);
        }
        m_ullLastAudioMs = ullNow;
    }
}

VOID CEffectBuilder::ProcessTemporary(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    if (m_bUseTemporary.load() == FALSE)
    {
        return;
    }
    CReaderWriterMutex::CAutoTryExclusiveLock lock(m_cPreviewLock);

    if (lock.Acquired() && m_bUseTemporary.load() != FALSE)
    {
        if (m_cDirector)
        {
            m_cDirector->Process(sFrame, ullNow);
        }
        for (const auto &cPreview : m_vecSmallPreviews)
        {
            cPreview->cDirector->Process(sFrame, ullNow);
        }
        m_ullLastAudioMs = ullNow;
    }
}

HRESULT CEffectBuilder::ConfigureSmallPreviews(_In_ const std::string &strJson) noexcept
{
    if (!m_bEmbedded || !m_lpProcessors || strJson.size() > MAX_MESSAGE_CHARS)
    {
        return E_INVALIDARG;
    }
    return TranslateToHresult([&]()
    {
        json jItems = json::parse(strJson);
        std::vector<std::unique_ptr<SmallPreview>> vecNew;
        std::vector<std::pair<std::string, std::string>> vecExisting;
        if (!jItems.is_array() || jItems.size() > 128)
        {
            throw E_INVALIDARG;
        }
        {
            CReaderWriterMutex::CAutoSharedLock lock(m_cPreviewLock);

            for (const auto &cPreview : m_vecSmallPreviews)
            {
                vecExisting.emplace_back(cPreview->strKey, cPreview->strEffect);
            }
        }
        for (const json &jItem : jItems)
        {
            if (!jItem.is_object() || !jItem.contains("key") || !jItem["key"].is_string() || !jItem.contains("effect"))
            {
                throw E_INVALIDARG;
            }
            std::unique_ptr<SmallPreview> cPreview = std::make_unique<SmallPreview>();

            cPreview->strKey = jItem["key"].get<std::string>();
            cPreview->strEffect = jItem["effect"].dump();
            if (cPreview->strKey.size() > 4096)
            {
                throw E_INVALIDARG;
            }
            for (const auto &cPrior : vecNew)
            {
                if (cPrior->strKey == cPreview->strKey)
                {
                    throw E_INVALIDARG;
                }
            }
            if (std::find(vecExisting.begin(), vecExisting.end(), std::make_pair(cPreview->strKey, cPreview->strEffect)) !=
                vecExisting.end())
            {
                vecNew.push_back(std::move(cPreview));
                continue;
            }
            CConfig::EffectSelection sSelection;
            std::string strReason;
            json jLighting = { { "type", "auto" }, { "effects", json::array({ jItem["effect"] }) } };
            HRESULT hr;

            hr = ValidateEffectBuilderDraft(jLighting, sSelection, strReason);
            if (FAILED(hr))
            {
                throw hr;
            }
            cPreview->cDirector = std::make_unique<CLightingEffectDirector>();
            hr = cPreview->cDirector->Initialize(sSelection, *m_lpProcessors, PREVIEW_PIXELS, 1);
            if (FAILED(hr))
            {
                throw hr;
            }
            vecNew.push_back(std::move(cPreview));
        }
        {
            CReaderWriterMutex::CAutoExclusiveLock lock(m_cPreviewLock);

            for (auto &cNew : vecNew)
            {
                BOOL bReused = FALSE;

                for (auto &cOld : m_vecSmallPreviews)
                {
                    if (cOld && cOld->strKey == cNew->strKey && cOld->strEffect == cNew->strEffect)
                    {
                        cNew.swap(cOld);
                        bReused = TRUE;
                        break;
                    }
                }
                if (!bReused && cNew->cDirector && cNew->strKey.starts_with("effect:"))
                {
                    SIZE_T nStackEnd, nPositionEnd;

                    nStackEnd = cNew->strKey.find(':', 7);
                    nPositionEnd = nStackEnd == std::string::npos ? std::string::npos : cNew->strKey.find(':', nStackEnd + 1);
                    if (nPositionEnd != std::string::npos)
                    {
                        for (const auto &cOld : m_vecSmallPreviews)
                        {
                            if (cOld && cOld->cDirector && cOld->strKey.size() > nPositionEnd &&
                                cOld->strKey.compare(0, nPositionEnd + 1, cNew->strKey, 0, nPositionEnd + 1) == 0 &&
                                cNew->cDirector->AdoptPlaybackState(*cOld->cDirector))
                            {
                                break;
                            }
                        }
                    }
                }
            }
            m_vecSmallPreviews.swap(vecNew);
        }
    });
}

std::string CEffectBuilder::GetSmallPreviews() noexcept
{
    std::string strResult;
    (void)TranslateToHresult([&]()
    {
        typedef struct SmallFrame_s {
            std::string strKey;
            std::array<CBaseAudioProcessor::RGB, PREVIEW_PIXELS> aColors{};
        } SmallFrame;
        std::vector<SmallFrame> vecFrames;

        vecFrames.reserve(128);
        {
            CReaderWriterMutex::CAutoSharedLock lock(m_cPreviewLock);

            for (const auto &cPreview : m_vecSmallPreviews)
            {
                SmallFrame sFrame;

                if (cPreview->cDirector->GetStripColors(sFrame.aColors.data(), sFrame.aColors.size()))
                {
                    sFrame.strKey = cPreview->strKey;
                    vecFrames.push_back(std::move(sFrame));
                }
            }
        }
        json jResult = json::object();

        for (const SmallFrame &sFrame : vecFrames)
        {
            json jColors = json::array();

            for (const auto &sColor : sFrame.aColors)
            {
                jColors.push_back(sColor.uRed >> 8);
                jColors.push_back(sColor.uGreen >> 8);
                jColors.push_back(sColor.uBlue >> 8);
            }
            jResult[sFrame.strKey] = std::move(jColors);
        }
        strResult = jResult.dump();
    });
    return strResult;
}
