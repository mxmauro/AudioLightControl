#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "..\AppConfig.h"
#include "..\Processors\BaseAudioProcessor.h"
#include "Audio\AudioAnalysis.h"
#include "ThirdParty\nlohmann_json\json.hpp"
#include <string>
#include <vector>

// -----------------------------------------------------------------------------

class CLightingEffectDirector
{
public:
    static constexpr SIZE_T UNIFORM_VIRTUAL_STRIP_LENGTH = 100;

    CLightingEffectDirector() noexcept = default;
    CLightingEffectDirector(_In_ const CLightingEffectDirector &) = delete;
    CLightingEffectDirector(_Inout_ CLightingEffectDirector &&) = delete;
    ~CLightingEffectDirector() noexcept = default;

    CLightingEffectDirector &operator=(_In_ const CLightingEffectDirector &) = delete;
    CLightingEffectDirector &operator=(_Inout_ CLightingEffectDirector &&) = delete;

    HRESULT Initialize(_In_ const CConfig::EffectSelection &sSelection, _In_ const CAudioProcessors &cAudioProcessors,
                       _In_ SIZE_T nStripLength, _In_ ULONGLONG ullSeed) noexcept;
    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;

    BOOL GetUniformColor(_Out_ CBaseAudioProcessor::RGB &sColor) const noexcept;
    BOOL GetStripColors(_Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount) const noexcept;
    LPCSTR GetActiveEffectName() const noexcept;

    static BOOL IsKnownEffectId(_In_ const std::string &strId) noexcept;
    static const LPCSTR *GetKnownEffectIds(_Out_ SIZE_T &nEffectCount) noexcept;
    static HRESULT ValidateEffectParameters(_In_ const std::string &strId, _In_ const nlohmann::json &jParameters,
                                            _Out_ std::string &strReason) noexcept;

private:
    typedef struct EffectInstance_s {
        std::string strId;
        nlohmann::json jParameters;
        float fElapsedSec{ 0.0f };
        float fStateA{ 0.0f };
        float fStateB{ 0.0f };
        float fStateC{ 0.0f };
        BOOL bPreviousOnset{ FALSE };
        UINT32 ulRandom{ 1 };
    } EffectInstance;

    typedef struct StackInstance_s {
        std::vector<EffectInstance> vecEffects;
    } StackInstance;

private:
    static UINT32 NextRandom(_Inout_ UINT32 &ulState) noexcept;
    static float ClampUnit(_In_ float fValue) noexcept;
    static CBaseAudioProcessor::RGB MakeRgb(_In_ float fRed, _In_ float fGreen, _In_ float fBlue) noexcept;

    HRESULT CreateStack(_In_ const CConfig::EffectStack &vecReferences, _Out_ StackInstance &sStack) noexcept;
    VOID AdvanceStack(_Inout_ StackInstance &sStack, _In_ float fDeltaSec) noexcept;
    BOOL RenderStack(_Inout_ StackInstance &sStack, _In_ const CAudioAnalyzer::Frame_t &sFrame,
                     _Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount) noexcept;
    BOOL RenderEffect(_Inout_ EffectInstance &sEffect, _In_ const CAudioAnalyzer::Frame_t &sFrame,
                      _Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount) noexcept;
    VOID BeginTransition(_In_ ULONGLONG ullNow) noexcept;
    VOID SelectNextStack() noexcept;
    VOID UpdateUniformColor() noexcept;

private:
    const CAudioProcessors *m_lpAudioProcessors{ nullptr };
    std::vector<StackInstance> m_vecStacks;
    std::vector<CBaseAudioProcessor::RGB> m_vecCurrentColors;
    std::vector<CBaseAudioProcessor::RGB> m_vecNextColors;
    CBaseAudioProcessor::RGB m_sUniformColor{};
    SIZE_T m_nStripLength{ 0 };
    SIZE_T m_nCurrentStack{ 0 };
    SIZE_T m_nNextStack{ SIZE_MAX };
    ULONGLONG m_ullPlaybackStart{ 0 };
    ULONGLONG m_ullTransitionStart{ 0 };
    float m_fLastEnergy{ 0.0f };
    BOOL m_bRotationEnabled{ FALSE };
    UINT32 m_ulMinDurationMs{ 0 };
    UINT32 m_ulMaxDurationMs{ 0 };
    UINT32 m_ulRandom{ 1 };
};
