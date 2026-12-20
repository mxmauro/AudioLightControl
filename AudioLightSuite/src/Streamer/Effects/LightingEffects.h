#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "..\Config\AppConfig.h"
#include "..\Processors\BaseAudioProcessor.h"
#include "Audio\AudioAnalysis.h"
#include "ThirdParty\nlohmann_json\json.hpp"
#include <string>
#include <vector>

// -----------------------------------------------------------------------------

class CLightingEffect : public IAudioEffectOutput
{
public:
    // Effect IDs follow the configuration name table used during initialization.
    typedef enum Effect_e {
        EffectSpectrumColor,
        EffectTrebleStrobe,
        EffectBandSpectrum,
        EffectFrequencyDominance,
        EffectMusicalTension,
        EffectBeatStepColorSequencer,
        EffectRhythmGate,
        EffectBreathingLight,
        EffectPaletteCrossfade,
        EffectBandCrossfade,
        EffectLightningStorm,
        EffectDoublePulse,
        EffectNeonGlitch,
        EffectElasticProgressBar,
        EffectBassPulseCenterRipple,
        EffectCometChase,
        EffectFrequencyColorFlow,
        EffectBeatSparks,
        EffectBeatTriggeredColorSweep,
        EffectMovingDarkGaps,
        EffectRotatingRainbow,
        EffectBouncingLight,
        EffectAlternatingColorSegments,
        EffectScanner,
        EffectOceanWaves,
        EffectTwinklingStars,
        EffectFireFlameFlicker,
        EffectBreathingGradient,
        EffectColorWipe,
        EffectParticleCollision,
    } Effect;

    // Numeric values are cached separately when their defaults or bounds differ.
    typedef enum NumberValue_e {
        NumberSpeed,
        NumberBrightnessFloor,
        NumberBrightnessCeiling,
        NumberTensionRiseMs,
        NumberTensionFallMs,
        NumberBrightnessCeiling2,
        NumberBaseBrightness,
        NumberTempoFallbackBpm,
        NumberStepsPerBeat,
        NumberOnBrightness,
        NumberOffBrightness,
        NumberInhaleMs,
        NumberExhaleMs,
        NumberMinBrightness,
        NumberMaxBrightness,
        NumberHueSpeedCyclesPerSecond,
        NumberTransitionMs,
        NumberRainbowCycles,
        NumberBrightness,
        NumberDensity,
        NumberEventRate,
        NumberFlashBrightness,
        NumberAmbientBrightness,
        NumberEventRate2,
        NumberFlowSpeed,
        NumberMinFill,
        NumberMaxFill,
        NumberBackgroundBrightness,
        NumberHeadWidth,
        NumberSpeed2,
        NumberTailLength,
        NumberGapSpacing,
        NumberGapWidthPixels,
        NumberGapBrightness,
        NumberCount
    } NumberValue;

    // Parameter indexes follow the name table used to parse each effect instance.
    typedef enum Parameter_e {
        ParamSpeed,
        ParamBrightnessFloor,
        ParamBrightnessCeiling,
        ParamBandPalette,
        ParamTensionRiseMs,
        ParamTensionFallMs,
        ParamBaseColor,
        ParamAccentColor,
        ParamPalette,
        ParamBaseBrightness,
        ParamTempoFallbackBpm,
        ParamStepsPerBeat,
        ParamColor,
        ParamOnBrightness,
        ParamOffBrightness,
        ParamInhaleMs,
        ParamExhaleMs,
        ParamMinBrightness,
        ParamMaxBrightness,
        ParamHueSpeedCyclesPerSecond,
        ParamTransitionMs,
        ParamRainbowCycles,
        ParamBrightness,
        ParamDensity,
        ParamStarColors,
        ParamEventRate,
        ParamFlashBrightness,
        ParamAmbientBrightness,
        ParamFirePalette,
        ParamFlashColor,
        ParamAmbientColor,
        ParamPulseColor,
        ParamFlowSpeed,
        ParamMinFill,
        ParamMaxFill,
        ParamBackgroundBrightness,
        ParamHeadWidth,
        ParamTailLength,
        ParamGapSpacing,
        ParamGapWidthPixels,
        ParamGapBrightness,
        ParamNeonPalette,
        ParamDirection,
        ParamSolid,
        ParamMirror,
        ParamAnimationTime,
        ParamWaveCount,
        ParamCount
    } Parameter;

    typedef struct CachedColor_s {
        CBaseAudioProcessor::RGB sColor{};
        BOOL bString{ FALSE };
        BOOL bValid{ FALSE };
    } CachedColor;

    typedef struct CachedParameter_s {
        float fNumber{ 0.0f };
        BOOL bNumber{ FALSE };
        BOOL bPresent{ FALSE };
        CachedColor sColor;
        std::vector<CachedColor> vecPalette;
    } CachedParameter;

public:
    VOID CacheParameters(_In_ const nlohmann::json &jParameters);
    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept override;

    BOOL HasRGBStripColors() const noexcept override
    {
        return !m_lpSharedProcessor || m_lpSharedProcessor->HasRGBColor() || m_lpSharedProcessor->HasRGBStripColors() ||
               (m_eType == EffectTrebleStrobe && m_aParameters[ParamColor].bPresent);
    }

    VOID GetRGBStripColors(_Out_writes_(nColorCount) LPRGB lpsColors, _In_ SIZE_T nColorCount) const noexcept override
    {
        if (lpsColors && nColorCount == m_vecColors.size())
        {
            if (GetNumber(ParamMirror, 0.0f, 0.0f, 1.0f) != 0.0f)
            {
                for (SIZE_T n = 0; n < nColorCount; n++)
                {
                    lpsColors[n] = m_vecColors[nColorCount - 1 - n];
                }
            }
            else
            {
                memcpy(lpsColors, m_vecColors.data(), nColorCount * sizeof(*lpsColors));
            }
        }
    }

    BOOL HasWhiteColor() const noexcept override
    {
        if (m_eType == EffectTrebleStrobe && m_aParameters[ParamColor].bPresent)
        {
            const RGB &sColor = m_aParameters[ParamColor].sColor.sColor;

            if (sColor.uRed != USHRT_MAX || sColor.uGreen != USHRT_MAX || sColor.uBlue != USHRT_MAX)
            {
                return FALSE;
            }
        }
        return m_lpSharedProcessor && m_lpSharedProcessor->HasWhiteColor();
    }

    USHORT GetWhiteColor() const noexcept override
    {
        return m_lpSharedProcessor ? m_lpSharedProcessor->GetWhiteColor() : 0;
    }

    BOOL HasUVColor() const noexcept override
    {
        return m_lpSharedProcessor && m_lpSharedProcessor->HasUVColor();
    }

    USHORT GetUVColor() const noexcept override
    {
        return m_lpSharedProcessor ? m_lpSharedProcessor->GetUVColor() : 0;
    }

    BOOL HasDimmer() const noexcept override
    {
        return m_lpSharedProcessor && m_lpSharedProcessor->HasDimmer();
    }

    USHORT GetDimmer() const noexcept override
    {
        return m_lpSharedProcessor ? m_lpSharedProcessor->GetDimmer() : 0;
    }

    BOOL HasPan() const noexcept override
    {
        return m_lpSharedProcessor && m_lpSharedProcessor->HasPan();
    }

    SHORT GetPan() const noexcept override
    {
        return m_lpSharedProcessor ? m_lpSharedProcessor->GetPan() : 0;
    }

    BOOL HasTilt() const noexcept override
    {
        return m_lpSharedProcessor && m_lpSharedProcessor->HasTilt();
    }

    SHORT GetTilt() const noexcept override
    {
        return m_lpSharedProcessor ? m_lpSharedProcessor->GetTilt() : 0;
    }

    BOOL HasStrobe() const noexcept override
    {
        return m_lpSharedProcessor && m_lpSharedProcessor->HasStrobe();
    }

    BOOL GetStrobe() const noexcept override
    {
        return m_lpSharedProcessor && m_lpSharedProcessor->GetStrobe();
    }

    float GetNumber(_In_ Parameter eParameter, _In_ float fDefault, _In_ float fMinimum, _In_ float fMaximum) const noexcept;
    CBaseAudioProcessor::RGB ParseColor(_In_ Parameter eParameter, _In_ const CBaseAudioProcessor::RGB &sDefault) const noexcept;
    CBaseAudioProcessor::RGB GetPaletteColor(_In_ Parameter eParameter, _In_ float fPosition,
                                             _In_ const CBaseAudioProcessor::RGB &sDefault) const noexcept;

public:
    std::string m_strId;
    Effect m_eType{ EffectSpectrumColor };
    BOOL m_bAudioDriven{ FALSE };

    CachedParameter m_aParameters[ParamCount];

    float m_aNumberValues[NumberCount]{};
    typedef struct SpectrumState_s {
        float fSubValidity{ 0.0f }, fSubDecay{ 0.0f }, fBassValidity{ 0.0f }, fBassDecay{ 0.0f };
        float fHighValidity{ 0.0f }, fHighDecay{ 0.0f }, fHighSmooth{ 0.0f }, fSpark{ 0.0f };
        UINT32 ulRandom{ 0xC0FFEEu };
    } SpectrumState;

    SpectrumState m_sSpectrumState{};
    float m_afBandLevels[CAudioAnalyzer::BAND_COUNT]{};
    IAudioEffectOutput *m_lpSharedProcessor{ nullptr };
    std::vector<RGB> m_vecColors;
    float m_fElapsedSec{ 0.0f };
    float m_fAnimationOffset{ 0.0f };
    float m_fStateA{ 0.0f };
    float m_fStateB{ 0.0f };
    float m_fStateC{ 0.0f };
    BOOL m_bPreviousOnset{ FALSE };
    UINT32 m_ulRandom{ 1 };
};

// -----------------------------------------------------------------------------

class CLightingEffectDirector
{
public:
    static constexpr SIZE_T UNIFORM_VIRTUAL_STRIP_LENGTH = 100;

    typedef struct Output_s {
        CBaseAudioProcessor::RGB sColor{};
        USHORT uWhite{ 0 };
        USHORT uUV{ 0 };
        USHORT uDimmer{ USHRT_MAX };
        SHORT sPan{ 0 };
        SHORT sTilt{ 0 };
        BOOL bStrobe{ FALSE };
        BOOL bHasColor{ FALSE };
        BOOL bHasWhite{ FALSE };
        BOOL bHasUV{ FALSE };
    } Output;

    CLightingEffectDirector() noexcept = default;
    CLightingEffectDirector(_In_ const CLightingEffectDirector &) = delete;
    CLightingEffectDirector(_Inout_ CLightingEffectDirector &&) = delete;
    ~CLightingEffectDirector() noexcept = default;

    CLightingEffectDirector &operator=(_In_ const CLightingEffectDirector &) = delete;
    CLightingEffectDirector &operator=(_Inout_ CLightingEffectDirector &&) = delete;

    HRESULT Initialize(_In_ const CConfig::EffectSelection &sSelection, _In_ const CAudioProcessors &cAudioProcessors,
                       _In_ SIZE_T nStripLength, _In_ ULONGLONG ullSeed) noexcept;
    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;
    BOOL AdoptPlaybackState(_In_ const CLightingEffectDirector &cPrevious) noexcept;

    BOOL GetUniformColor(_Out_ CBaseAudioProcessor::RGB &sColor) const noexcept;
    BOOL GetStripColors(_Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount) const noexcept;
    LPCSTR GetActiveEffectName() const noexcept;
    const Output &GetOutput() const noexcept
    {
        return m_sOutput;
    }

    static BOOL IsKnownEffectId(_In_ const std::string &strId) noexcept;
    static BOOL IsAllowedEffectParameter(_In_ const std::string &strId, _In_ const std::string &strName) noexcept;
    static BOOL GetAnimationTiming(_In_z_ LPCSTR szId, _Out_ LPCSTR &szParameter, _Out_ UINT &uDefaultMs,
                                   _Out_ float &fLegacyCycleMs) noexcept;
    static const LPCSTR *GetKnownEffectIds(_Out_ SIZE_T &nEffectCount) noexcept;
    static HRESULT ValidateEffectParameters(_In_ const std::string &strId, _In_ const nlohmann::json &jParameters,
                                            _Out_ std::string &strReason) noexcept;

private:
    typedef struct StackInstance_s {
        std::vector<CLightingEffect> vecEffects;
    } StackInstance;

private:
    HRESULT CreateStack(_In_ const CConfig::EffectStack &vecReferences, _Out_ StackInstance &sStack) noexcept;
    VOID AdvanceStack(_Inout_ StackInstance &sStack, _In_ float fDeltaSec) noexcept;
    VOID RenderStack(_Inout_ StackInstance &sStack, _In_ const CAudioAnalyzer::Frame_t &sFrame,
                     _Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount,
                     _Out_ Output &sOutput) noexcept;
    VOID BeginTransition(_In_ ULONGLONG ullNow) noexcept;
    VOID SelectNextStack() noexcept;
    VOID UpdateUniformColor() noexcept;

private:
    const CAudioProcessors *m_lpAudioProcessors{ nullptr };
    std::vector<StackInstance> m_vecStacks;
    std::vector<CBaseAudioProcessor::RGB> m_vecCurrentColors;
    std::vector<CBaseAudioProcessor::RGB> m_vecNextColors;
    Output m_sOutput{};
    CBaseAudioProcessor::RGB m_sUniformColor{};
    SIZE_T m_nStripLength{ 0 };
    SIZE_T m_nCurrentStack{ 0 };
    SIZE_T m_nNextStack{ SIZE_MAX };
    ULONGLONG m_ullPlaybackStart{ 0 };
    ULONGLONG m_ullTransitionStart{ 0 };
    float m_fLastEnergy{ 0.0f };
    UINT32 m_ulMinDurationMs{ 0 };
    UINT32 m_ulMaxDurationMs{ 0 };
    UINT32 m_ulRandom{ 1 };
};
