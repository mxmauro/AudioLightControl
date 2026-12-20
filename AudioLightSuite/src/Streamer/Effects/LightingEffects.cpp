#include "LightingEffects.h"
#include "Utils\Exception2HR.h"
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <cstring>

// -----------------------------------------------------------------------------

static constexpr ULONGLONG TRANSITION_DURATION_MS = 350;
static constexpr float ONSET_OPPORTUNITY_THRESHOLD = 0.35f;
static constexpr float AUDIO_SILENCE_RMS_THRESHOLD = 0.003f;
static constexpr float BRIGHTNESS_ENHANCEMENT_MIN_PEAK = 0.50f;
static constexpr float BRIGHTNESS_ENHANCEMENT_MIN_CONTRAST = 0.30f;

// Keep this order aligned with CLightingEffect::Type.
static const char *const aKnownEffects[] = { "spectrum-color",
                                             "treble-strobe",
                                             "band-spectrum",
                                             "frequency-dominance",
                                             "musical-tension",
                                             "beat-step-color-sequencer",
                                             "rhythm-gate",
                                             "breathing-light",
                                             "palette-crossfade",
                                             "band-crossfade",
                                             "lightning-storm",
                                             "double-pulse",
                                             "neon-glitch",
                                             "elastic-progress-bar",
                                             "bass-pulse-center-ripple",
                                             "comet-chase",
                                             "frequency-color-flow",
                                             "beat-sparks",
                                             "beat-triggered-color-sweep",
                                             "moving-dark-gaps",
                                             "rotating-rainbow",
                                             "bouncing-light",
                                             "alternating-color-segments",
                                             "scanner",
                                             "ocean-waves",
                                             "twinkling-stars",
                                             "fire-flame-flicker",
                                             "breathing-gradient",
                                             "color-wipe",
                                             "particle-collision" };

typedef struct AnimationTiming_s {
    LPCSTR szId;
    LPCSTR szParameter;
    UINT uDefaultMs;
    float fLegacyCycleMs;
} AnimationTiming_t;

static const AnimationTiming_t aAnimationTimings[] = {
    { "scanner", "cycleMs", 3300, 3267.9739f },
    { "bouncing-light", "cycleMs", 7400, 7352.9412f },
    { "moving-dark-gaps", "cycleMs", 3100, 3141.5927f },
    { "double-pulse", "cycleMs", 1200, 1200.0f },
    { "elastic-progress-bar", "paletteCycleMs", 25000, 25000.0f },
    { "frequency-color-flow", "paletteCycleMs", 12500, 12500.0f },
    { "beat-triggered-color-sweep", "paletteCycleMs", 12500, 12500.0f },
    { "color-wipe", "cycleMs", 10000, 10000.0f },
    { "comet-chase", "cycleMs", 8300, 8333.3333f },
    { "bass-pulse-center-ripple", "cycleMs", 7900, 7853.9816f },
    { "beat-sparks", "cycleMs", 2000, 2000.0f },
    { "ocean-waves", "cycleMs", 14000, 13962.6340f },
    { "particle-collision", "cycleMs", 25100, 25132.7412f },
    { "twinkling-stars", "twinkleIntervalMs", 1300, 1290.3226f },
    { "fire-flame-flicker", "flickerIntervalMs", 200, 174.5117f },
};

// -----------------------------------------------------------------------------

static UINT32 NextRandom(_Inout_ UINT32 &ulState) noexcept;
static float ClampUnit(_In_ float fValue) noexcept;
static CBaseAudioProcessor::RGB MakeRgb(_In_ float fRed, _In_ float fGreen, _In_ float fBlue) noexcept;
static VOID Fill(_Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount,
                 _In_ const CBaseAudioProcessor::RGB &sColor) noexcept;
static float SmoothStep(_In_ float fValue) noexcept;
static float Approach(_In_ float fCurrent, _In_ float fTarget, _In_ float fDeltaSec, _In_ float fTimeSec) noexcept;
static CBaseAudioProcessor::RGB PaletteColor(_In_ float fPosition) noexcept;
static CBaseAudioProcessor::RGB DefaultEffectPaletteColor(_In_ CLightingEffect::Effect eType, _In_ float fPosition) noexcept;
static CBaseAudioProcessor::RGB SpectrumRainbowColor(_In_ float fPosition) noexcept;
static CBaseAudioProcessor::RGB BandPaletteColor(_In_ float fPosition) noexcept;
static CBaseAudioProcessor::RGB ScaleColor(_In_ const CBaseAudioProcessor::RGB &sColor, _In_ float fScale) noexcept;
static VOID EnhanceBrightness(_Inout_updates_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount) noexcept;
static CBaseAudioProcessor::RGB BlendColor(_In_ const CBaseAudioProcessor::RGB &sFrom, _In_ const CBaseAudioProcessor::RGB &sTo,
                                           _In_ float fAmount) noexcept;
static CBaseAudioProcessor::RGB ParseColor(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName,
                                           _In_ const CBaseAudioProcessor::RGB &sDefault) noexcept;
static UINT32 HashRandom(_In_ UINT32 ulValue) noexcept;
static float RandomUnit(_In_ UINT32 ulValue) noexcept;
static BOOL IsAudioDrivenEffect(_In_ const std::string &strId) noexcept;
static BOOL IsAllowedParameter(_In_ const std::string &strId, _In_ const std::string &strName) noexcept;

// -----------------------------------------------------------------------------

HRESULT CLightingEffectDirector::Initialize(_In_ const CConfig::EffectSelection &sSelection, _In_ const CAudioProcessors &cAudioProcessors,
                                            _In_ SIZE_T nStripLength, _In_ ULONGLONG ullSeed) noexcept
{
    try
    {
        if (sSelection.vecStacks.empty() || (sSelection.vecStacks.size() > 1 &&
                                             (sSelection.ulMinDurationMs == 0 || sSelection.ulMaxDurationMs < sSelection.ulMinDurationMs)))
        {
            return E_INVALIDARG;
        }

        // Give each director its own deterministic random sequence and prepare every effect stack.
        m_ulRandom = static_cast<UINT32>(ullSeed) ^ static_cast<UINT32>(ullSeed >> 32) ^ 0xA341316Cu;
        if (m_ulRandom == 0)
        {
            m_ulRandom = 1;
        }
        m_lpAudioProcessors = &cAudioProcessors;
        m_nStripLength = (nStripLength != 0) ? nStripLength : UNIFORM_VIRTUAL_STRIP_LENGTH;
        m_vecStacks.clear();
        m_vecStacks.reserve(sSelection.vecStacks.size());
        for (const CConfig::EffectStack &vecReferences : sSelection.vecStacks)
        {
            StackInstance sStack;
            HRESULT hRes;

            hRes = CreateStack(vecReferences, sStack);

            if (FAILED(hRes))
            {
                return hRes;
            }
            m_vecStacks.push_back(std::move(sStack));
        }
        m_vecCurrentColors.resize(m_nStripLength);
        m_vecNextColors.resize(m_nStripLength);
        m_sOutput = {};
        m_ulMinDurationMs = sSelection.ulMinDurationMs;
        m_ulMaxDurationMs = sSelection.ulMaxDurationMs;
        m_nCurrentStack = 0;
        m_nNextStack = SIZE_MAX;
        m_ullPlaybackStart = 0;
        m_ullTransitionStart = 0;
        m_sUniformColor = {};
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_INVALIDARG;
    }
    return S_OK;
}

BOOL CLightingEffectDirector::AdoptPlaybackState(_In_ const CLightingEffectDirector &cPrevious) noexcept
{
    if (m_nStripLength != cPrevious.m_nStripLength || m_vecStacks.size() != cPrevious.m_vecStacks.size())
    {
        return FALSE;
    }
    for (SIZE_T nStack = 0; nStack < m_vecStacks.size(); nStack++)
    {
        const StackInstance &sPrevious = cPrevious.m_vecStacks[nStack];
        const StackInstance &sCurrent = m_vecStacks[nStack];

        if (sCurrent.vecEffects.size() != sPrevious.vecEffects.size())
        {
            return FALSE;
        }
        for (SIZE_T nEffect = 0; nEffect < sCurrent.vecEffects.size(); nEffect++)
        {
            if (sCurrent.vecEffects[nEffect].m_strId != sPrevious.vecEffects[nEffect].m_strId)
            {
                return FALSE;
            }
        }
    }
    // Retain animation and the last rendered frame while new parameters await the next processing tick.
    for (SIZE_T nStack = 0; nStack < m_vecStacks.size(); nStack++)
    {
        for (SIZE_T nEffect = 0; nEffect < m_vecStacks[nStack].vecEffects.size(); nEffect++)
        {
            CLightingEffect &cEffect = m_vecStacks[nStack].vecEffects[nEffect];
            const CLightingEffect &cOld = cPrevious.m_vecStacks[nStack].vecEffects[nEffect];

            cEffect.m_fElapsedSec = cOld.m_fElapsedSec;
            cEffect.m_fAnimationOffset = cOld.m_fAnimationOffset +
                cOld.m_fElapsedSec * (cOld.m_aNumberValues[CLightingEffect::NumberSpeed] - cEffect.m_aNumberValues[CLightingEffect::NumberSpeed]);
            cEffect.m_fStateA = cOld.m_fStateA;
            cEffect.m_fStateB = cOld.m_fStateB;
            cEffect.m_fStateC = cOld.m_fStateC;
            cEffect.m_sSpectrumState = cOld.m_sSpectrumState;
            std::copy(std::begin(cOld.m_afBandLevels), std::end(cOld.m_afBandLevels), std::begin(cEffect.m_afBandLevels));
            cEffect.m_bPreviousOnset = cOld.m_bPreviousOnset;
            cEffect.m_ulRandom = cOld.m_ulRandom;
            std::copy(cOld.m_vecColors.begin(), cOld.m_vecColors.end(), cEffect.m_vecColors.begin());
        }
    }
    std::copy(cPrevious.m_vecCurrentColors.begin(), cPrevious.m_vecCurrentColors.end(), m_vecCurrentColors.begin());
    std::copy(cPrevious.m_vecNextColors.begin(), cPrevious.m_vecNextColors.end(), m_vecNextColors.begin());
    m_sOutput = cPrevious.m_sOutput;
    m_sUniformColor = cPrevious.m_sUniformColor;
    m_nCurrentStack = cPrevious.m_nCurrentStack;
    m_nNextStack = cPrevious.m_nNextStack;
    m_ullPlaybackStart = cPrevious.m_ullPlaybackStart;
    m_ullTransitionStart = cPrevious.m_ullTransitionStart;
    m_fLastEnergy = cPrevious.m_fLastEnergy;
    m_ulRandom = cPrevious.m_ulRandom;
    return TRUE;
}

VOID CLightingEffectDirector::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    float fDeltaSec;
    float fEnergy;

    fDeltaSec = (sFrame.fBlockTimeSec > 0.0f && sFrame.fBlockTimeSec < 0.25f) ? sFrame.fBlockTimeSec : 0.01f;
    fEnergy = ClampUnit((sFrame.fLowEnergyNorm + sFrame.fMidEnergyNorm + sFrame.fHighEnergyNorm) / 3.0f);
    if (m_vecStacks.empty())
    {
        return;
    }
    if (m_ullPlaybackStart == 0)
    {
        m_ullPlaybackStart = ullNow;
    }
    AdvanceStack(m_vecStacks[m_nCurrentStack], fDeltaSec);
    if (m_nNextStack != SIZE_MAX)
    {
        float fAlpha;
        Output sNextOutput;

        // Render both groups before blending continuous channels and switching strobe at the midpoint.
        AdvanceStack(m_vecStacks[m_nNextStack], fDeltaSec);
        RenderStack(m_vecStacks[m_nCurrentStack], sFrame, m_vecCurrentColors.data(), m_vecCurrentColors.size(), m_sOutput);
        RenderStack(m_vecStacks[m_nNextStack], sFrame, m_vecNextColors.data(), m_vecNextColors.size(), sNextOutput);
        fAlpha = SmoothStep(static_cast<float>(ullNow - m_ullTransitionStart) / static_cast<float>(TRANSITION_DURATION_MS));
        auto Blend = [fAlpha](_In_ float fFrom, _In_ float fTo)
        {
            return fFrom * (1.0f - fAlpha) + fTo * fAlpha;
        };

        m_sOutput.uWhite = static_cast<USHORT>(Blend(m_sOutput.uWhite, sNextOutput.uWhite));
        m_sOutput.uUV = static_cast<USHORT>(Blend(m_sOutput.uUV, sNextOutput.uUV));
        m_sOutput.uDimmer = static_cast<USHORT>(Blend(m_sOutput.uDimmer, sNextOutput.uDimmer));
        m_sOutput.sPan = static_cast<SHORT>(Blend(m_sOutput.sPan, sNextOutput.sPan));
        m_sOutput.sTilt = static_cast<SHORT>(Blend(m_sOutput.sTilt, sNextOutput.sTilt));
        m_sOutput.bStrobe = (fAlpha < 0.5f) ? m_sOutput.bStrobe : sNextOutput.bStrobe;
        if (fAlpha >= 1.0f)
        {
            m_sOutput.bHasColor = sNextOutput.bHasColor;
            m_sOutput.bHasWhite = sNextOutput.bHasWhite;
            m_sOutput.bHasUV = sNextOutput.bHasUV;
        }
        else if (fAlpha > 0.0f)
        {
            m_sOutput.bHasColor = m_sOutput.bHasColor || sNextOutput.bHasColor;
            m_sOutput.bHasWhite = m_sOutput.bHasWhite || sNextOutput.bHasWhite;
            m_sOutput.bHasUV = m_sOutput.bHasUV || sNextOutput.bHasUV;
        }
        for (SIZE_T n = 0; n < m_vecCurrentColors.size(); n++)
        {
            m_vecCurrentColors[n] =
                MakeRgb(m_vecCurrentColors[n].uRed / 65535.0f * (1.0f - fAlpha) + m_vecNextColors[n].uRed / 65535.0f * fAlpha,
                        m_vecCurrentColors[n].uGreen / 65535.0f * (1.0f - fAlpha) + m_vecNextColors[n].uGreen / 65535.0f * fAlpha,
                        m_vecCurrentColors[n].uBlue / 65535.0f * (1.0f - fAlpha) + m_vecNextColors[n].uBlue / 65535.0f * fAlpha);
        }
        if (ullNow - m_ullTransitionStart >= TRANSITION_DURATION_MS)
        {
            m_nCurrentStack = m_nNextStack;
            m_nNextStack = SIZE_MAX;
            m_ullPlaybackStart = ullNow;
        }
    }
    else
    {
        BOOL bOpportunity =
            (sFrame.fOnsetStrength >= ONSET_OPPORTUNITY_THRESHOLD || fabsf(fEnergy - m_fLastEnergy) >= 0.25f) ? TRUE : FALSE;

        if (m_vecStacks.size() > 1 && ullNow - m_ullPlaybackStart >= m_ulMinDurationMs &&
            (bOpportunity != FALSE || ullNow - m_ullPlaybackStart >= m_ulMaxDurationMs))
        {
            BeginTransition(ullNow);
        }
        RenderStack(m_vecStacks[m_nCurrentStack], sFrame, m_vecCurrentColors.data(), m_vecCurrentColors.size(), m_sOutput);
    }
    UpdateUniformColor();
    m_sOutput.sColor = m_sUniformColor;
    // White-only effects still need an RGB representation for strip and uniform previews.
    if (m_sOutput.bHasColor == FALSE && m_sOutput.bHasWhite != FALSE)
    {
        Fill(m_vecCurrentColors.data(), m_vecCurrentColors.size(), { m_sOutput.uWhite, m_sOutput.uWhite, m_sOutput.uWhite });
        UpdateUniformColor();
    }
    m_fLastEnergy = fEnergy;
}

BOOL CLightingEffectDirector::GetUniformColor(_Out_ CBaseAudioProcessor::RGB &sColor) const noexcept
{
    if (m_vecCurrentColors.empty())
    {
        return FALSE;
    }
    sColor = m_sUniformColor;
    return TRUE;
}

BOOL CLightingEffectDirector::GetStripColors(_Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors,
                                             _In_ SIZE_T nColorCount) const noexcept
{
    if ((!lpsColors) || nColorCount != m_vecCurrentColors.size())
    {
        return FALSE;
    }
    memcpy(lpsColors, m_vecCurrentColors.data(), nColorCount * sizeof(*lpsColors));
    return TRUE;
}

LPCSTR CLightingEffectDirector::GetActiveEffectName() const noexcept
{
    if (m_vecStacks.empty() || m_vecStacks[m_nCurrentStack].vecEffects.empty())
    {
        return "";
    }
    return m_vecStacks[m_nCurrentStack].vecEffects.front().m_strId.c_str();
}

BOOL CLightingEffectDirector::IsKnownEffectId(_In_ const std::string &strId) noexcept
{
    for (LPCSTR szKnownEffect : aKnownEffects)
    {
        if (strId == szKnownEffect)
        {
            return TRUE;
        }
    }
    return FALSE;
}

const LPCSTR *CLightingEffectDirector::GetKnownEffectIds(_Out_ SIZE_T &nEffectCount) noexcept
{
    nEffectCount = _countof(aKnownEffects);
    return aKnownEffects;
}

BOOL CLightingEffectDirector::IsAllowedEffectParameter(_In_ const std::string &strId, _In_ const std::string &strName) noexcept
{
    return IsAllowedParameter(strId, strName);
}

BOOL CLightingEffectDirector::GetAnimationTiming(_In_z_ LPCSTR szId, _Out_ LPCSTR &szParameter, _Out_ UINT &uDefaultMs,
                                                 _Out_ float &fLegacyCycleMs) noexcept
{
    for (const AnimationTiming_t &sTiming : aAnimationTimings)
    {
        if (strcmp(szId, sTiming.szId) == 0)
        {
            szParameter = sTiming.szParameter;
            uDefaultMs = sTiming.uDefaultMs;
            fLegacyCycleMs = sTiming.fLegacyCycleMs;
            return TRUE;
        }
    }
    szParameter = nullptr;
    uDefaultMs = 0;
    fLegacyCycleMs = 0.0f;
    return FALSE;
}

HRESULT CLightingEffectDirector::ValidateEffectParameters(_In_ const std::string &strId, _In_ const nlohmann::json &jParameters,
                                                          _Out_ std::string &strReason) noexcept
{
    try
    {
        if (IsKnownEffectId(strId) == FALSE)
        {
            strReason = "unknown effect id";
            return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
        }
        if (!jParameters.is_object())
        {
            strReason = "parameters must be an object";
            return E_INVALIDARG;
        }
        for (auto it = jParameters.begin(); it != jParameters.end(); ++it)
        {
            const std::string &strName = it.key();
            BOOL bPalette;
            auto IsColor = [](_In_ const nlohmann::json &jColor) -> bool
            {
                if (!jColor.is_string())
                {
                    return false;
                }
                const std::string &strColor = jColor.get_ref<const std::string &>();
                return strColor.size() == 7 && strColor[0] == '#' &&
                       std::all_of(strColor.begin() + 1, strColor.end(), [](_In_ char ch)
                {
                    return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
                });
            };

            bPalette = (strName.find("Palette") != std::string::npos || strName == "palette" || strName == "colors" ||
                        strName == "starColors" || strName == "particleColors")
                           ? TRUE
                           : FALSE;

            // Reject unsupported or malformed parameters before creating an effect.
            if ((strId == "spectrum-color" || strId == "band-spectrum") && strName == "hueSpeedCyclesPerSecond")
            {
                continue;
            }
            if (IsAllowedParameter(strId, it.key()) == FALSE)
            {
                strReason = "parameter \"" + it.key() + "\" is not supported by effect \"" + strId + "\"";
                return E_INVALIDARG;
            }
            if (strName == "direction")
            {
                BOOL bSpectrum;

                bSpectrum = strId == "spectrum-color" || strId == "band-spectrum";
                if (!it.value().is_string() ||
                    (it.value() != "forward" && it.value() != "reverse" && !(bSpectrum && it.value() == "stopped") &&
                     !(strId == "spectrum-color" && it.value() == "automatic")))
                {
                    strReason = "unsupported direction";
                    return E_INVALIDARG;
                }
                continue;
            }
            if (strName == "solid" || strName == "mirror")
            {
                if (!it.value().is_boolean())
                {
                    strReason = strName + " must be a boolean";
                    return E_INVALIDARG;
                }
                continue;
            }
            if (!(it.value().is_boolean() || it.value().is_number() || it.value().is_string() || it.value().is_array()))
            {
                strReason = "parameter \"" + it.key() + "\" must be a scalar or array";
                return E_INVALIDARG;
            }
            if ((strName == "color" || strName.ends_with("Color")) && !IsColor(it.value()))
            {
                strReason = "color parameter \"" + strName + "\" must use #RRGGBB";
                return E_INVALIDARG;
            }
            if (bPalette && (!it.value().is_array() || it.value().empty() || !std::all_of(it.value().begin(), it.value().end(), IsColor)))
            {
                strReason = "palette parameter \"" + strName + "\" must be an array of #RRGGBB colors";
                return E_INVALIDARG;
            }
            if (!bPalette && strName != "color" && !strName.ends_with("Color") &&
                (!it.value().is_number() || !std::isfinite(it.value().get<double>())))
            {
                strReason = "parameter \"" + strName + "\" must be a finite number";
                return E_INVALIDARG;
            }
            if (it.value().is_number())
            {
                double dValue;
                BOOL bPercent;

                dValue = it.value().get<double>();
                bPercent = strName == "brightnessFloor" || strName == "brightnessCeiling" || strName == "baseBrightness" ||
                           strName == "onBrightness" || strName == "offBrightness" || strName == "minBrightness" ||
                           strName == "maxBrightness" || strName == "brightness" || strName == "density" ||
                           strName == "flashBrightness" || strName == "ambientBrightness" || strName == "minFill" ||
                           strName == "maxFill" || strName == "backgroundBrightness" || strName == "gapWidth" ||
                           strName == "gapBrightness" || strName == "headWidth" || strName == "tailLength";
                if ((bPercent && (dValue < 0.0 || dValue > 100.0)) ||
                    ((strName == "headWidth" || strName == "tailLength") && dValue < 0.1) ||
                    (strName == "density" && (dValue < 1.0 || dValue > 75.0)) ||
                    (strName == "gapWidth" && (dValue < 1.0 || dValue > 99.0)) ||
                    (strName == "speed" && (dValue < 1.0 || dValue > 10000.0)) ||
                    (strName == "speed" && (strId == "scanner" || strId == "bouncing-light") && dValue > 5000.0) ||
                    ((strName == "cycleMs" || strName == "paletteCycleMs" || strName == "twinkleIntervalMs" ||
                      strName == "flickerIntervalMs") && (dValue < 0.0 || dValue > 3600000.0 || fmod(dValue, 100.0) != 0.0)) ||
                    ((strName == "brightenTimeSeconds" || strName == "dimTimeSeconds") && (dValue < 0.1 || dValue > 60.0)) ||
                    (strName == "colorCycleSeconds" && (dValue < 0.1 || dValue > 600.0)) ||
                    (strName == "hueCycleMs" && (dValue < 100.0 || dValue > 600000.0)) ||
                    (strName == "eventsPerMinute" && (dValue < 0.01 || dValue > 600.0)) ||
                    (strName == "movementCyclesPerMinute" && (dValue < 0.0 || dValue > 480.0)) ||
                    (strName == "rainbowCycles" && (dValue < 0.1 || dValue > 32.0)) ||
                    (strName == "gapSpacing" && (dValue < 1.0 || dValue > 64.0)) ||
                    (strName == "waveCount" && dValue != 1.0 && dValue != 2.0) ||
                    (strName == "transitionMs" && (dValue < 0.0 || dValue > 60000.0 || fmod(dValue, 100.0) != 0.0)) ||
                    ((strName == "tensionRiseMs" || strName == "tensionFallMs") && (dValue < 100.0 || dValue > 30000.0)) ||
                    (strName == "tempoFallbackBpm" && (dValue < 30.0 || dValue > 300.0)) ||
                    (strName == "stepsPerBeat" && (dValue < 1.0 || dValue > 16.0)))
                {
                    strReason = "parameter \"" + strName + "\" is outside its supported range";
                    return E_INVALIDARG;
                }
            }
        }
        if (jParameters.contains("minBrightness") && jParameters.contains("maxBrightness") &&
            jParameters["minBrightness"].get<double>() > jParameters["maxBrightness"].get<double>())
        {
            strReason = "minimum brightness must not exceed maximum brightness";
            return E_INVALIDARG;
        }
        if (jParameters.contains("minFill") && jParameters.contains("maxFill") &&
            jParameters["minFill"].get<double>() > jParameters["maxFill"].get<double>())
        {
            strReason = "minimum fill must not exceed maximum fill";
            return E_INVALIDARG;
        }
    }
    catch (...)
    {
        (void)TranslateToHresult([&]()
        {
            strReason = "invalid effect parameters";
        });
        return E_INVALIDARG;
    }
    strReason.clear();
    return S_OK;
}

HRESULT CLightingEffectDirector::CreateStack(_In_ const CConfig::EffectStack &vecReferences, _Out_ StackInstance &sStack) noexcept
{
    try
    {
        if (vecReferences.empty())
        {
            return E_INVALIDARG;
        }
        sStack.vecEffects.clear();
        sStack.vecEffects.reserve(vecReferences.size());
        for (const CConfig::EffectReference &sReference : vecReferences)
        {
            CLightingEffect sEffect;

            if (IsKnownEffectId(sReference.strId) == FALSE)
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            }
            sEffect.m_strId = sReference.strId;
            for (SIZE_T n = 0; n < _countof(aKnownEffects); n++)
            {
                if (sReference.strId == aKnownEffects[n])
                {
                    sEffect.m_eType = static_cast<CLightingEffect::Effect>(n);
                    break;
                }
            }
            sEffect.m_bAudioDriven = IsAudioDrivenEffect(sReference.strId);
            // Shared processors are owned and processed by the engine, not the effect instances.
            LPCSTR szProcessorType = sReference.strId == "treble-strobe" ? "TrebleStrobe" : nullptr;

            if (szProcessorType)
            {
                sEffect.m_lpSharedProcessor = m_lpAudioProcessors->FindByType(szProcessorType);
                if (!sEffect.m_lpSharedProcessor)
                {
                    return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
                }
            }
            nlohmann::json jParameters = nlohmann::json::parse(sReference.strParametersJson);
            {
                std::string strReason;

                if (FAILED(ValidateEffectParameters(sEffect.m_strId, jParameters, strReason)))
                {
                    return E_INVALIDARG;
                }
            }
            sEffect.CacheParameters(jParameters);
            sEffect.m_vecColors.resize(m_nStripLength);
            sEffect.m_ulRandom = NextRandom(m_ulRandom);
            sStack.vecEffects.push_back(std::move(sEffect));
        }
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_INVALIDARG;
    }
    return S_OK;
}

VOID CLightingEffectDirector::AdvanceStack(_Inout_ StackInstance &sStack, _In_ float fDeltaSec) noexcept
{
    for (CLightingEffect &sEffect : sStack.vecEffects)
    {
        sEffect.m_fElapsedSec += fDeltaSec;
    }
}

VOID CLightingEffectDirector::RenderStack(_Inout_ StackInstance &sStack, _In_ const CAudioAnalyzer::Frame_t &sFrame,
                                          _Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount,
                                          _Out_ Output &sOutput) noexcept
{
    BOOL bHasDimmer = FALSE, bHasPan = FALSE, bHasTilt = FALSE, bHasStrobe = FALSE;

    sOutput = {};
    Fill(lpsColors, nColorCount, {});
    // Advance every effect while retaining the first provider of each output channel.
    for (CLightingEffect &sEffect : sStack.vecEffects)
    {
        sEffect.Process(sFrame);
        if (sEffect.HasRGBStripColors() != FALSE && sOutput.bHasColor == FALSE)
        {
            sEffect.GetRGBStripColors(lpsColors, nColorCount);
            sOutput.bHasColor = TRUE;
        }
        if (!sOutput.bHasWhite && sEffect.HasWhiteColor())
        {
            sOutput.uWhite = sEffect.GetWhiteColor();
            sOutput.bHasWhite = TRUE;
        }
        if (!sOutput.bHasUV && sEffect.HasUVColor())
        {
            sOutput.uUV = sEffect.GetUVColor();
            sOutput.bHasUV = TRUE;
        }
        if (!bHasDimmer && sEffect.HasDimmer())
        {
            sOutput.uDimmer = sEffect.GetDimmer();
            bHasDimmer = TRUE;
        }
        if (!bHasPan && sEffect.HasPan())
        {
            sOutput.sPan = sEffect.GetPan();
            bHasPan = TRUE;
        }
        if (!bHasTilt && sEffect.HasTilt())
        {
            sOutput.sTilt = sEffect.GetTilt();
            bHasTilt = TRUE;
        }
        if (!bHasStrobe && sEffect.HasStrobe())
        {
            sOutput.bStrobe = sEffect.GetStrobe();
            bHasStrobe = TRUE;
        }
    }
}

VOID CLightingEffect::CacheParameters(_In_ const nlohmann::json &jParameters)
{
    // Keep this table aligned with CLightingEffect::Parameter.
    static const LPCSTR aNames[] = {
        "speed",
        "brightnessFloor",
        "brightnessCeiling",
        "bandPalette",
        "tensionRiseMs",
        "tensionFallMs",
        "baseColor",
        "accentColor",
        "palette",
        "baseBrightness",
        "tempoFallbackBpm",
        "stepsPerBeat",
        "color",
        "onBrightness",
        "offBrightness",
        "brightenTimeSeconds",
        "dimTimeSeconds",
        "minBrightness",
        "maxBrightness",
        "hueSpeedCyclesPerSecond",
        "transitionMs",
        "rainbowCycles",
        "brightness",
        "density",
        "starColors",
        "eventsPerMinute",
        "flashBrightness",
        "ambientBrightness",
        "firePalette",
        "flashColor",
        "ambientColor",
        "pulseColor",
        "movementCyclesPerMinute",
        "minFill",
        "maxFill",
        "backgroundBrightness",
        "headWidth",
        "tailLength",
        "gapSpacing",
        "gapWidth",
        "gapBrightness",
        "neonPalette",
        "direction",
        "solid",
        "mirror",
        "animationTimeMs",
        "waveCount",
    };
    const CBaseAudioProcessor::RGB sInvalid{ 1, 2, 3 };
    float fPeriodSec, fMinimum, fSpeed, fStepDurationSec;
    float fLegacyCycleMs;
    SIZE_T nPaletteColorCount;
    LPCSTR szAnimationParameter;
    UINT uDefaultAnimationMs;

    (void)CLightingEffectDirector::GetAnimationTiming(aKnownEffects[m_eType], szAnimationParameter, uDefaultAnimationMs, fLegacyCycleMs);

    // Parse configured values and palettes once, before audio processing begins.
    for (SIZE_T n = 0; n < ParamCount; n++)
    {
        CachedParameter &sParameter = m_aParameters[n];
        LPCSTR szName;

        szName = aNames[n];
        if (n == ParamAnimationTime && szAnimationParameter)
        {
            szName = szAnimationParameter;
        }
        if (n == ParamHueSpeedCyclesPerSecond &&
            (m_eType == EffectPaletteCrossfade || m_eType == EffectBandCrossfade || m_eType == EffectRotatingRainbow))
        {
            szName = "colorCycleSeconds";
        }
        else if (n == ParamHueSpeedCyclesPerSecond && (m_eType == EffectSpectrumColor || m_eType == EffectBandSpectrum))
        {
            szName = "hueCycleMs";
        }

        sParameter.bPresent = jParameters.contains(szName) ? TRUE : FALSE;
        if (!sParameter.bPresent)
        {
            continue;
        }
        const nlohmann::json &jValue = jParameters[szName];
        if ((n == ParamSolid || n == ParamMirror) && jValue.is_boolean())
        {
            sParameter.fNumber = jValue.get<bool>() ? 1.0f : 0.0f;
            sParameter.bNumber = TRUE;
            continue;
        }
        if (jValue.is_number())
        {
            sParameter.fNumber = jValue.get<float>();
            sParameter.bNumber = std::isfinite(sParameter.fNumber) ? TRUE : FALSE;
            if (n == ParamSpeed || n == ParamBrightnessFloor || n == ParamBrightnessCeiling || n == ParamBaseBrightness ||
                n == ParamOnBrightness || n == ParamOffBrightness || n == ParamMinBrightness || n == ParamMaxBrightness ||
                n == ParamBrightness || n == ParamDensity || n == ParamFlashBrightness || n == ParamAmbientBrightness ||
                n == ParamMinFill || n == ParamMaxFill || n == ParamBackgroundBrightness || n == ParamGapWidthPixels ||
                n == ParamGapBrightness)
            {
                sParameter.fNumber /= 100.0f;
            }
            if (n == ParamInhaleMs || n == ParamExhaleMs)
            {
                sParameter.fNumber *= 1000.0f;
            }
            if (n == ParamHueSpeedCyclesPerSecond &&
                (m_eType == EffectPaletteCrossfade || m_eType == EffectBandCrossfade || m_eType == EffectRotatingRainbow))
            {
                sParameter.fNumber = 1.0f / sParameter.fNumber;
            }
        }
        if (jValue.is_string())
        {
            if (n == ParamDirection)
            {
                sParameter.fNumber = jValue == "reverse" ? -1.0f : jValue == "stopped" ? 0.0f : jValue == "automatic" ? 2.0f : 1.0f;
                sParameter.bNumber = TRUE;
                continue;
            }
            sParameter.sColor.bString = TRUE;
            sParameter.sColor.sColor = ::ParseColor(jParameters, szName, sInvalid);
            sParameter.sColor.bValid = TRUE;
        }
        if (jValue.is_array())
        {
            sParameter.vecPalette.reserve(jValue.size());
            for (const nlohmann::json &jColor : jValue)
            {
                CachedColor sColor;

                if (jColor.is_string())
                {
                    nlohmann::json jWrapper = { { "color", jColor } };

                    sColor.bString = TRUE;
                    sColor.sColor = ::ParseColor(jWrapper, "color", sInvalid);
                    sColor.bValid = TRUE;
                }
                sParameter.vecPalette.push_back(sColor);
            }
        }
    }
    // Resolve bounds and dependent defaults for each numeric use.
    fPeriodSec = 4.0f;
    fMinimum = GetNumber(ParamMinBrightness, 0.04f, 0.0f, 1.0f);
    fSpeed = GetNumber(ParamHueSpeedCyclesPerSecond,
                       (m_eType == EffectPaletteCrossfade || m_eType == EffectBandCrossfade) ? 1.0f : 0.12f, -10.0f, 10.0f);
    nPaletteColorCount = m_aParameters[ParamPalette].vecPalette.empty() ? 4 : m_aParameters[ParamPalette].vecPalette.size();
    fStepDurationSec = fabsf(fSpeed) > MATH_EPSILON ? 1.0f / (fabsf(fSpeed) * static_cast<float>(nPaletteColorCount)) : 1.0f;
    m_aNumberValues[NumberSpeed] = GetNumber(ParamSpeed, 1.0f, 0.01f, 100.0f);
    if (szAnimationParameter && (m_aParameters[ParamAnimationTime].bNumber || !m_aParameters[ParamSpeed].bNumber))
    {
        float fDurationMs;

        fDurationMs = GetNumber(ParamAnimationTime, static_cast<float>(uDefaultAnimationMs), 0.0f, 3600000.0f);
        m_aNumberValues[NumberSpeed] = fDurationMs > 0.0f ? fLegacyCycleMs / fDurationMs : 0.0f;
    }
    m_aNumberValues[NumberBrightnessFloor] = GetNumber(ParamBrightnessFloor, 0.30f, 0.0f, 1.0f);
    m_aNumberValues[NumberBrightnessCeiling] = GetNumber(ParamBrightnessCeiling, 1.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberTensionRiseMs] = GetNumber(ParamTensionRiseMs, 600.0f, 100.0f, 30000.0f);
    m_aNumberValues[NumberTensionFallMs] = GetNumber(ParamTensionFallMs, 1300.0f, 100.0f, 30000.0f);
    m_aNumberValues[NumberBrightnessCeiling2] = GetNumber(ParamBrightnessCeiling, 0.85f, 0.0f, 1.0f);
    m_aNumberValues[NumberBaseBrightness] = GetNumber(ParamBaseBrightness, 1.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberTempoFallbackBpm] = GetNumber(ParamTempoFallbackBpm, 120.0f, 30.0f, 300.0f);
    m_aNumberValues[NumberStepsPerBeat] = GetNumber(ParamStepsPerBeat, 1.0f, 1.0f, 16.0f);
    m_aNumberValues[NumberOnBrightness] = GetNumber(ParamOnBrightness, 1.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberOffBrightness] = GetNumber(ParamOffBrightness, 0.12f, 0.0f, 1.0f);
    m_aNumberValues[NumberInhaleMs] = GetNumber(ParamInhaleMs, fPeriodSec * 650.0f, 100.0f, 60000.0f);
    m_aNumberValues[NumberExhaleMs] = GetNumber(ParamExhaleMs, fPeriodSec * 350.0f, 100.0f, 60000.0f);
    m_aNumberValues[NumberMinBrightness] = GetNumber(ParamMinBrightness, 0.04f, 0.0f, 1.0f);
    m_aNumberValues[NumberMaxBrightness] = GetNumber(ParamMaxBrightness, (std::max)(0.90f, fMinimum), fMinimum, 1.0f);
    m_aNumberValues[NumberHueSpeedCyclesPerSecond] = fSpeed;
    m_aNumberValues[NumberTransitionMs] = GetNumber(ParamTransitionMs,
        (m_eType == EffectPaletteCrossfade || m_eType == EffectBandCrossfade) ? 200.0f : fStepDurationSec * 650.0f, 0.0f, 60000.0f);
    m_aNumberValues[NumberRainbowCycles] = GetNumber(ParamRainbowCycles, 1.0f, 0.1f, 32.0f);
    m_aNumberValues[NumberBrightness] = GetNumber(ParamBrightness, 1.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberDensity] = GetNumber(ParamDensity, 0.20f, 0.01f, 0.75f);
    m_aNumberValues[NumberEventRate] = GetNumber(ParamEventRate, 40.0f, 0.01f, 600.0f);
    m_aNumberValues[NumberFlashBrightness] = GetNumber(ParamFlashBrightness, 1.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberAmbientBrightness] = GetNumber(ParamAmbientBrightness, 0.22f, 0.0f, 1.0f);
    m_aNumberValues[NumberEventRate2] = GetNumber(ParamEventRate, 32.0f, 0.01f, 600.0f);
    m_aNumberValues[NumberFlowSpeed] = GetNumber(ParamFlowSpeed, 30.0f, 0.0f, 480.0f) * 6.283185f / 60.0f;
    m_aNumberValues[NumberMinFill] = GetNumber(ParamMinFill, 0.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberMaxFill] = GetNumber(ParamMaxFill, 1.0f, 0.0f, 1.0f);
    m_aNumberValues[NumberBackgroundBrightness] = GetNumber(ParamBackgroundBrightness, 0.03f, 0.0f, 1.0f);
    m_aNumberValues[NumberHeadWidth] = 200.0f / GetNumber(ParamHeadWidth, 11.111f, 0.1f, 100.0f);
    m_aNumberValues[NumberSpeed2] = GetNumber(ParamSpeed, 1.7f, 0.01f, 50.0f);
    m_aNumberValues[NumberTailLength] = 100.0f / GetNumber(ParamTailLength, 7.143f, 0.1f, 100.0f);
    m_aNumberValues[NumberGapSpacing] = GetNumber(ParamGapSpacing, 9.0f, 1.0f, 64.0f);
    m_aNumberValues[NumberGapWidthPixels] = sinf(GetNumber(ParamGapWidthPixels, 0.14121f, 0.0f, 1.0f) * 1.5707963f);
    m_aNumberValues[NumberGapBrightness] = GetNumber(ParamGapBrightness, 0.0f, 0.0f, 1.0f);
}

float CLightingEffect::GetNumber(_In_ Parameter eParameter, _In_ float fDefault, _In_ float fMinimum, _In_ float fMaximum) const noexcept
{
    const CachedParameter &sParameter = m_aParameters[eParameter];
    return sParameter.bNumber ? (std::min)(fMaximum, (std::max)(fMinimum, sParameter.fNumber)) : fDefault;
}

CBaseAudioProcessor::RGB CLightingEffect::ParseColor(_In_ Parameter eParameter,
                                                     _In_ const CBaseAudioProcessor::RGB &sDefault) const noexcept
{
    const CachedColor &sColor = m_aParameters[eParameter].sColor;
    return sColor.bValid ? sColor.sColor : sDefault;
}

CBaseAudioProcessor::RGB CLightingEffect::GetPaletteColor(_In_ Parameter eParameter, _In_ float fPosition,
                                                          _In_ const CBaseAudioProcessor::RGB &sDefault) const noexcept
{
    const std::vector<CachedColor> &vecPalette = m_aParameters[eParameter].vecPalette;
    if (!vecPalette.empty())
    {
        float fWrapped, fScaled;
        SIZE_T nIndex;

        fWrapped = fPosition - floorf(fPosition);
        fScaled = fWrapped * static_cast<float>(vecPalette.size());
        nIndex = static_cast<SIZE_T>(fScaled) % vecPalette.size();
        const CachedColor &sColor = vecPalette[nIndex];
        const CachedColor &sNext = vecPalette[(nIndex + 1) % vecPalette.size()];

        if (sColor.bString && sNext.bString)
        {
            return BlendColor(sColor.bValid ? sColor.sColor : sDefault, sNext.bValid ? sNext.sColor : sDefault,
                              SmoothStep(fScaled - floorf(fScaled)));
        }
    }
    return sDefault;
}

VOID CLightingEffect::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept
{
    CBaseAudioProcessor::LPRGB lpsColors;
    SIZE_T nColorCount;
    float fT, fLow, fMid, fHigh, fEnergy;
    CBaseAudioProcessor::RGB sColor;
    BOOL bEnhanceBrightness;

    lpsColors = m_vecColors.data();
    nColorCount = m_vecColors.size();
    fT = m_fElapsedSec * m_aNumberValues[NumberSpeed] + m_fAnimationOffset;
    fLow = ClampUnit(sFrame.fLowEnergyNorm);
    fMid = ClampUnit(sFrame.fMidEnergyNorm);
    fHigh = ClampUnit(sFrame.fHighEnergyNorm);
    fEnergy = (fLow + fMid + fHigh) / 3.0f;

    if (m_eType == EffectBandSpectrum)
    {
        const SIZE_T nPaletteCount = m_aParameters[ParamPalette].vecPalette.size();
        const float fPaletteRange = nPaletteCount > 0 ? static_cast<float>(nPaletteCount - 1) / nPaletteCount : 0.0f;

        if (sFrame.ulSamplesCount > 0)
        {
            float fDirection, fDurationMs;

            std::copy(std::begin(sFrame.fBandRmsNorm), std::end(sFrame.fBandRmsNorm), std::begin(m_afBandLevels));
            fDirection = GetNumber(ParamDirection, 1.0f, -1.0f, 1.0f);
            fDurationMs = GetNumber(ParamHueSpeedCyclesPerSecond, 1000.0f, 100.0f, 600000.0f);
            m_fStateC -= fDirection * 1000.0f / fDurationMs * sFrame.fBlockTimeSec;
            m_fStateC -= floorf(m_fStateC);
        }
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            float fBand, fFirst, fSecond;
            SIZE_T nFirst, nSecond;
            RGB sFirst, sSecond;

            fBand = (nColorCount > 1) ? static_cast<float>(n) * (CAudioAnalyzer::BAND_COUNT - 1) / (nColorCount - 1) : 0.0f;
            nFirst = static_cast<SIZE_T>(fBand);
            nSecond = (std::min)(nFirst + 1, static_cast<SIZE_T>(CAudioAnalyzer::BAND_COUNT - 1));
            fFirst = static_cast<float>(nFirst) / (CAudioAnalyzer::BAND_COUNT - 1);
            fSecond = static_cast<float>(nSecond) / (CAudioAnalyzer::BAND_COUNT - 1);
            sFirst = GetPaletteColor(ParamPalette, m_fStateC + fFirst * fPaletteRange,
                                     SpectrumRainbowColor(m_fStateC + fFirst * (280.0f / 360.0f)));
            sSecond = GetPaletteColor(ParamPalette, m_fStateC + fSecond * fPaletteRange,
                                      SpectrumRainbowColor(m_fStateC + fSecond * (280.0f / 360.0f)));
            lpsColors[n] = BlendColor(ScaleColor(sFirst, ClampUnit(m_afBandLevels[nFirst])),
                                      ScaleColor(sSecond, ClampUnit(m_afBandLevels[nSecond])), fBand - nFirst);
        }
        return;
    }

    if (m_eType == EffectSpectrumColor)
    {
        SpectrumState &sState = m_sSpectrumState;
        float fSub, fBass, fMidBody, fHighBand, fPower, fHighPower, fValue, fOnset, fSparkIn, fRandom, fTwinkle, fWhite, fSpeed;
        float fRed, fGreen, fBlue;
        BOOL bMidPower = FALSE;
        BYTE uRed, uGreen, uBlue;

        if (sFrame.ulSamplesCount == 0)
        {
            return;
        }
        fSub = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_SUB_KICK_THUMP_INDEX];
        fBass = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_KICK_BASS_INDEX];
        fMidBody = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_MID_BODY_INDEX];
        fHighBand = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_HI_HATS_SPARKLE_AIR_INDEX];
        fPower = 0.0f;
        if (sState.fSubValidity > MATH_EPSILON)
        {
            fPower = sState.fSubDecay / 0.1f;
            sState.fSubValidity = (std::max)(0.0f, sState.fSubValidity - sFrame.fBlockTimeSec);
            sState.fSubDecay = (std::max)(0.0f, sState.fSubDecay - sFrame.fBlockTimeSec);
            if (fSub >= 0.8f)
            {
                fPower = 1.0f;
                sState.fSubValidity = 0.5f;
                sState.fSubDecay = 0.1f;
            }
        }
        else if (sState.fBassValidity > MATH_EPSILON)
        {
            fPower = sState.fBassDecay / 0.1f;
            sState.fBassValidity = (std::max)(0.0f, sState.fBassValidity - sFrame.fBlockTimeSec);
            sState.fBassDecay = (std::max)(0.0f, sState.fBassDecay - sFrame.fBlockTimeSec);
            if (fBass >= 0.8f)
            {
                fPower = 1.0f;
                sState.fBassValidity = 0.5f;
                sState.fBassDecay = 0.1f;
            }
        }
        else if (fSub >= 0.8f)
        {
            fPower = 1.0f;
            sState.fSubValidity = 0.5f;
            sState.fSubDecay = 0.1f;
        }
        else if (fBass >= 0.8f)
        {
            fPower = 1.0f;
            sState.fBassValidity = 0.5f;
            sState.fBassDecay = 0.1f;
        }
        if (sState.fSubValidity < MATH_EPSILON && sState.fBassValidity < MATH_EPSILON)
        {
            fPower = fMidBody;
            bMidPower = TRUE;
        }
        fHighPower = 0.0f;
        if (sState.fHighValidity > MATH_EPSILON)
        {
            fHighPower = sState.fHighDecay / 0.1f;
            sState.fHighValidity = (std::max)(0.0f, sState.fHighValidity - sFrame.fBlockTimeSec);
            sState.fHighDecay = (std::max)(0.0f, sState.fHighDecay - sFrame.fBlockTimeSec);
            if (bMidPower && fHighBand >= 0.8f)
            {
                fHighPower = 1.0f;
                sState.fHighValidity = 0.5f;
                sState.fHighDecay = 0.1f;
            }
        }
        else if (bMidPower && fHighBand >= 0.8f)
        {
            fHighPower = 1.0f;
            sState.fHighValidity = 0.5f;
            sState.fHighDecay = 0.1f;
        }
        fValue = powf(ClampUnit((fPower - 0.02f) / 0.93f), 0.8f);
        sState.fHighSmooth += (fHighPower - sState.fHighSmooth) * 0.12f;
        fOnset = (std::max)(0.0f, fHighPower - sState.fHighSmooth);
        fSparkIn = fHighPower > 0.08f ? ClampUnit(fOnset * 2.2f) : 0.0f;
        sState.ulRandom ^= sState.ulRandom << 13;
        sState.ulRandom ^= sState.ulRandom >> 17;
        sState.ulRandom ^= sState.ulRandom << 5;
        fRandom = static_cast<float>((sState.ulRandom >> 8) & 0xFFFFFFu) / 16777216.0f;
        fTwinkle = ClampUnit((fRandom - 0.6f) * 2.5f);
        fSparkIn = ClampUnit(fSparkIn + fTwinkle * fHighPower * 0.35f);
        sState.fSpark = ClampUnit(sState.fSpark + (fSparkIn - sState.fSpark) * (fSparkIn > sState.fSpark ? 0.65f : 0.18f));
        fWhite = ClampUnit(sState.fSpark * 0.85f);
        fSpeed = GetNumber(ParamDirection, m_aParameters[ParamHueSpeedCyclesPerSecond].bPresent ? 1.0f : 2.0f, -1.0f, 2.0f);
        fSpeed = fSpeed == 2.0f ? 0.02f + 0.09f * fMidBody :
                 fSpeed * 1000.0f / GetNumber(ParamHueSpeedCyclesPerSecond, 1000.0f, 100.0f, 600000.0f);
        m_fStateC += fSpeed * sFrame.fBlockTimeSec;
        m_fStateC -= floorf(m_fStateC);
        sColor = GetPaletteColor(ParamPalette, m_fStateC, SpectrumRainbowColor(m_fStateC));
        fRed = ClampUnit(sColor.uRed / 65535.0f * fValue + fWhite);
        fGreen = ClampUnit(sColor.uGreen / 65535.0f * fValue + fWhite);
        fBlue = ClampUnit(sColor.uBlue / 65535.0f * fValue + fWhite);
        uRed = static_cast<BYTE>(fRed * 255.0f + 0.5f);
        uGreen = static_cast<BYTE>(fGreen * 255.0f + 0.5f);
        uBlue = static_cast<BYTE>(fBlue * 255.0f + 0.5f);
        Fill(lpsColors, nColorCount, { static_cast<USHORT>(uRed * 257), static_cast<USHORT>(uGreen * 257), static_cast<USHORT>(uBlue * 257) });
        return;
    }

    if (m_eType == EffectTrebleStrobe)
    {
        IAudioEffectOutput *lpProcessor = m_lpSharedProcessor;

        if (!lpProcessor)
        {
            return;
        }
        if (m_eType == EffectTrebleStrobe && m_aParameters[ParamColor].bPresent && lpProcessor->HasWhiteColor() != FALSE)
        {
            sColor = ScaleColor(ParseColor(ParamColor, {}), lpProcessor->GetWhiteColor() / 65535.0f);
            Fill(lpsColors, nColorCount, sColor);
            return;
        }
        if (lpProcessor->HasRGBStripColors() != FALSE)
        {
            lpProcessor->GetRGBStripColors(lpsColors, nColorCount);
            return;
        }
        if (lpProcessor->HasRGBColor() != FALSE)
        {
            Fill(lpsColors, nColorCount, lpProcessor->GetRGBColor());
            return;
        }
        if (lpProcessor->HasWhiteColor() != FALSE)
        {
            sColor.uRed = sColor.uGreen = sColor.uBlue = lpProcessor->GetWhiteColor();
            Fill(lpsColors, nColorCount, sColor);
            return;
        }
        return;
    }

    if (sFrame.fBlockRms <= AUDIO_SILENCE_RMS_THRESHOLD && m_bAudioDriven != FALSE)
    {
        Fill(lpsColors, nColorCount, {});
        return;
    }

    if (m_eType == EffectFrequencyDominance)
    {
        float fTarget, fBrightness;

        fTarget = (fLow >= fMid && fLow >= fHigh) ? 0.0f : (fMid >= fHigh) ? 0.5f : 1.0f;
        m_fStateA = Approach(m_fStateA, fTarget, sFrame.fBlockTimeSec, 0.45f);
        m_fStateB = Approach(m_fStateB, fEnergy, sFrame.fBlockTimeSec, 0.12f);
        fBrightness = m_aNumberValues[NumberBrightnessFloor] +
                      m_fStateB * (m_aNumberValues[NumberBrightnessCeiling] - m_aNumberValues[NumberBrightnessFloor]);
        sColor = GetPaletteColor(ParamBandPalette, m_fStateA, BandPaletteColor(m_fStateA));
        Fill(lpsColors, nColorCount, ScaleColor(sColor, fBrightness));
        return;
    }
    if (m_eType == EffectMusicalTension)
    {
        float fRiseSec, fFallSec, fInstantEnergy, fTransient;
        float fBuild;
        float fTension;
        float fTime;
        CBaseAudioProcessor::RGB sBase, sAccent;
        float fBrightness;

        fRiseSec = m_aNumberValues[NumberTensionRiseMs] / 1000.0f;
        fFallSec = m_aNumberValues[NumberTensionFallMs] / 1000.0f;
        fInstantEnergy = fLow * 0.20f + fMid * 0.35f + fHigh * 0.45f;
        fTransient = ClampUnit(sFrame.fOnsetStrength * 0.85f + sFrame.fHighTransientStrength * 0.25f + sFrame.fSpectralFlux * 0.10f);
        sBase = ParseColor(ParamBaseColor, MakeRgb(0.06f, 0.04f, 0.35f));
        sAccent = ParseColor(ParamAccentColor, MakeRgb(0.86f, 0.04f, 0.90f));

        // Smooth the instantaneous energy and transient buildup into a slower tension envelope.
        if (m_fStateB <= 0.0f)
        {
            m_fStateB = fInstantEnergy;
        }
        m_fStateB = Approach(m_fStateB, fInstantEnergy, sFrame.fBlockTimeSec, (fInstantEnergy > m_fStateB) ? 2.5f : 4.0f);
        fBuild = ClampUnit((fInstantEnergy - m_fStateB) * 2.0f + fTransient);
        m_fStateC = Approach(m_fStateC, fBuild, sFrame.fBlockTimeSec, (fBuild > m_fStateC) ? 0.12f : 1.20f);
        fTension = ClampUnit(0.12f + fInstantEnergy * 0.20f + m_fStateC * 0.68f);
        fTime = (fTension > m_fStateA) ? fRiseSec : fFallSec;
        m_fStateA = Approach(m_fStateA, fTension, sFrame.fBlockTimeSec, fTime);
        fBrightness = m_aNumberValues[NumberBrightnessFloor] +
                      m_fStateA * (m_aNumberValues[NumberBrightnessCeiling2] - m_aNumberValues[NumberBrightnessFloor]);
        Fill(lpsColors, nColorCount, ScaleColor(BlendColor(sBase, sAccent, m_fStateA), fBrightness));
        return;
    }
    if (m_eType == EffectBeatStepColorSequencer)
    {
        BOOL bOnset;

        bOnset = (sFrame.fOnsetStrength >= ONSET_OPPORTUNITY_THRESHOLD) ? TRUE : FALSE;
        if (bOnset != FALSE && m_bPreviousOnset == FALSE)
        {
            m_fStateA += 1.0f;
        }
        m_bPreviousOnset = bOnset;
        m_fStateB = Approach(m_fStateB, fmodf(m_fStateA, 4.0f) / 4.0f, sFrame.fBlockTimeSec, 0.18f);
        Fill(lpsColors, nColorCount,
             ScaleColor(GetPaletteColor(ParamPalette, m_fStateB, DefaultEffectPaletteColor(m_eType, m_fStateB)),
                        m_aNumberValues[NumberBaseBrightness]));
        return;
    }
    if (m_eType == EffectRhythmGate)
    {
        float fBeatPhase;
        float fStepPhase;
        float fTargetBrightness;
        float fStepsPerBeat;

        if (sFrame.bBpmReady == FALSE || sFrame.bBeatReady == FALSE)
        {
            m_fStateB = 0.0f;
            Fill(lpsColors, nColorCount, {});
            return;
        }
        fBeatPhase = sFrame.fBeatPhase;
        fStepsPerBeat = m_aNumberValues[NumberStepsPerBeat];
        fStepPhase = fmodf(fBeatPhase * fStepsPerBeat, 1.0f);

        sColor = ParseColor(ParamColor, MakeRgb(1.0f, 0.55f, 0.05f));
        fTargetBrightness = (fStepPhase < 0.28f) ? m_aNumberValues[NumberOnBrightness] : m_aNumberValues[NumberOffBrightness];
        m_fStateB = Approach(m_fStateB, fTargetBrightness, sFrame.fBlockTimeSec, (fTargetBrightness > m_fStateB) ? 0.025f : 0.075f);
        Fill(lpsColors, nColorCount, ScaleColor(sColor, m_fStateB));
        return;
    }
    if (m_eType == EffectBreathingLight || m_eType == EffectBreathingGradient)
    {
        float fInhaleSec, fExhaleSec, fPhase, fBreath, fMinimum, fMaximum;

        fInhaleSec = m_aNumberValues[NumberInhaleMs] / 1000.0f;
        fExhaleSec = m_aNumberValues[NumberExhaleMs] / 1000.0f;
        fPhase = fmodf(fT, fInhaleSec + fExhaleSec);
        fBreath = (fPhase < fInhaleSec) ? SmoothStep(fPhase / fInhaleSec) : 1.0f - SmoothStep((fPhase - fInhaleSec) / fExhaleSec);
        fMinimum = m_aNumberValues[NumberMinBrightness];
        fMaximum = m_aNumberValues[NumberMaxBrightness];
        sColor = ParseColor(ParamColor, GetPaletteColor(ParamPalette, 0.0f, MakeRgb(0.25f, 0.85f, 0.40f)));
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            float fGradient;

            fGradient = (m_eType == EffectBreathingGradient) ? (0.65f + 0.35f * sinf(fT * 0.3f + n * 0.08f)) : 1.0f;
            lpsColors[n] = ScaleColor(sColor, (fMinimum + (fMaximum - fMinimum) * fBreath) * fGradient);
        }
        return;
    }
    if (m_eType == EffectPaletteCrossfade || m_eType == EffectBandCrossfade || m_eType == EffectRotatingRainbow)
    {
        SIZE_T nPaletteColorCount = 4;

        if (!m_aParameters[ParamPalette].vecPalette.empty())
        {
            nPaletteColorCount = m_aParameters[ParamPalette].vecPalette.size();
        }
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            float fSpeed, fPosition;

            fSpeed = m_aNumberValues[NumberHueSpeedCyclesPerSecond];
            if ((m_eType == EffectPaletteCrossfade || m_eType == EffectBandCrossfade) && fabsf(fSpeed) > MATH_EPSILON)
            {
                float fColorStep, fStepPhase, fHoldSec, fTransitionSec, fStepSec, fBlend;

                fHoldSec = 1.0f / fabsf(fSpeed);
                fTransitionSec = m_aNumberValues[NumberTransitionMs] / 1000.0f;
                fStepSec = fHoldSec + fTransitionSec;
                fColorStep = fT / fStepSec;
                fStepPhase = (fColorStep - floorf(fColorStep)) * fStepSec;
                fBlend = (fTransitionSec > 0.0f && fStepPhase > fHoldSec) ? SmoothStep((fStepPhase - fHoldSec) / fTransitionSec) : 0.0f;
                fPosition = (floorf(fColorStep) + fBlend) / static_cast<float>(nPaletteColorCount);
                if (m_eType == EffectBandCrossfade)
                {
                    fPosition *= -GetNumber(ParamDirection, 1.0f, -1.0f, 1.0f);
                }
            }
            else
            {
                fPosition =
                    fT * fSpeed + ((m_eType == EffectRotatingRainbow) ? static_cast<float>(n) * m_aNumberValues[NumberRainbowCycles] /
                                                                            static_cast<float>((std::max)(SIZE_T(1), nColorCount))
                                                                      : 0.0f);
            }
            if (m_eType == EffectBandCrossfade)
            {
                float fBand, fFirstPosition, fSecondPosition, fPaletteRange;
                SIZE_T nFirst, nSecond;
                RGB sFirst, sSecond;

                if (GetNumber(ParamSolid, 0.0f, 0.0f, 1.0f) != 0.0f)
                {
                    SIZE_T nBar;

                    nBar = n * nPaletteColorCount / nColorCount;
                    fFirstPosition = fPosition + static_cast<float>(nBar) / nPaletteColorCount;
                    sFirst = GetPaletteColor(ParamPalette, fFirstPosition, PaletteColor(fFirstPosition));
                    lpsColors[n] = ScaleColor(sFirst, m_aNumberValues[NumberBrightness]);
                    continue;
                }
                // Match Band Spectrum's band interpolation while keeping every band at full brightness.
                fBand = nColorCount > 1 ? static_cast<float>(n) * (CAudioAnalyzer::BAND_COUNT - 1) / (nColorCount - 1) : 0.0f;
                nFirst = static_cast<SIZE_T>(fBand);
                nSecond = (std::min)(nFirst + 1, static_cast<SIZE_T>(CAudioAnalyzer::BAND_COUNT - 1));
                fPaletteRange = static_cast<float>(nPaletteColorCount - 1) / nPaletteColorCount;
                fFirstPosition = fPosition + static_cast<float>(nFirst) * fPaletteRange / (CAudioAnalyzer::BAND_COUNT - 1);
                fSecondPosition = fPosition + static_cast<float>(nSecond) * fPaletteRange / (CAudioAnalyzer::BAND_COUNT - 1);
                sFirst = GetPaletteColor(ParamPalette, fFirstPosition, PaletteColor(fFirstPosition));
                sSecond = GetPaletteColor(ParamPalette, fSecondPosition, PaletteColor(fSecondPosition));
                lpsColors[n] = ScaleColor(BlendColor(sFirst, sSecond, fBand - nFirst), m_aNumberValues[NumberBrightness]);
            }
            else
            {
                lpsColors[n] =
                    ScaleColor(GetPaletteColor(ParamPalette, fPosition, PaletteColor(fPosition)), m_aNumberValues[NumberBrightness]);
            }
        }
        return;
    }
    if (m_eType == EffectTwinklingStars)
    {
        float fDensity;
        UINT32 ulCycle;

        fDensity = m_aNumberValues[NumberDensity];
        ulCycle = static_cast<UINT32>(floorf(fT * 0.35f));
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            UINT32 ulSeed;
            float fBrightness;

            ulSeed = HashRandom(m_ulRandom ^ static_cast<UINT32>(n * 0x9E3779B9u) ^ ulCycle * 0x85EBCA6Bu);
            fBrightness = 0.02f;
            if (RandomUnit(ulSeed) < fDensity)
            {
                float fRate, fPhase;

                fRate = 0.55f + RandomUnit(HashRandom(ulSeed ^ 0xC2B2AE35u)) * 0.90f;
                fPhase = fmodf(fT * fRate + RandomUnit(HashRandom(ulSeed ^ 0x27D4EB2Fu)), 1.0f);
                fBrightness += 0.98f * expf(-fPhase * 5.5f);
            }
            sColor = GetPaletteColor(ParamStarColors,
                                     static_cast<float>(n) / static_cast<float>((std::max)(SIZE_T(1), nColorCount)) + fT * 0.03f,
                                     GetPaletteColor(ParamPalette, 0.0f, MakeRgb(0.72f, 0.84f, 1.0f)));
            lpsColors[n] = ScaleColor(sColor, fBrightness * m_aNumberValues[NumberBrightness]);
        }
        return;
    }
    if (m_eType == EffectLightningStorm || m_eType == EffectNeonGlitch || m_eType == EffectFireFlameFlicker)
    {
        float fNoise;
        float fTargetBrightness;

        if (m_eType != EffectFireFlameFlicker)
        {
            float fRate;

            fRate = m_eType == EffectLightningStorm ? m_aNumberValues[NumberEventRate] : m_aNumberValues[NumberEventRate2];
            if (m_fStateC <= m_fElapsedSec)
            {
                float fRandom;

                fRandom = (static_cast<float>(NextRandom(m_ulRandom) & 0xFFFFu) + 1.0f) / 65537.0f;
                m_fStateB = m_fElapsedSec + 0.1f;
                m_fStateC = m_fElapsedSec - logf(fRandom) * 60.0f / fRate;
            }
            fNoise = static_cast<float>(m_ulRandom & 0xFFFFu) / 65535.0f;
            fTargetBrightness = (m_fElapsedSec < m_fStateB)
                                    ? (m_eType == EffectLightningStorm ? m_aNumberValues[NumberFlashBrightness] : 1.0f)
                                    : (m_eType == EffectLightningStorm ? m_aNumberValues[NumberAmbientBrightness] : 0.55f);
        }
        else
        {
            if (m_fStateC <= fT)
            {
                m_fStateB = static_cast<float>(NextRandom(m_ulRandom) & 0xFFFFu) / 65535.0f;
                m_fStateC = fT + 0.05f + static_cast<float>(NextRandom(m_ulRandom) & 0xFFu) / 1024.0f;
            }
            fNoise = m_fStateB;
            fTargetBrightness = 0.25f + fNoise * 0.55f;
        }
        m_fStateA = Approach(m_fStateA, fTargetBrightness, sFrame.fBlockTimeSec, 0.06f);

        sColor = (m_eType == EffectFireFlameFlicker)
                     ? GetPaletteColor(ParamFirePalette, fNoise, MakeRgb(1.0f, 0.15f + fNoise * 0.55f, 0.01f))
                 : (m_eType == EffectLightningStorm)
                     ? ((fTargetBrightness > m_aNumberValues[NumberAmbientBrightness])
                            ? ParseColor(ParamFlashColor, MakeRgb(0.65f, 0.85f, 1.0f))
                            : ParseColor(ParamAmbientColor, MakeRgb(0.10f, 0.16f, 0.55f)))
                     : GetPaletteColor(m_eType == EffectNeonGlitch ? ParamNeonPalette : ParamPalette, fT * 0.1f + fNoise,
                                       GetPaletteColor(ParamPalette, fT * 0.1f + fNoise,
                                                       DefaultEffectPaletteColor(m_eType, fT * 0.1f + fNoise)));
        Fill(lpsColors, nColorCount, ScaleColor(sColor, m_fStateA));
        return;
    }
    if (m_eType == EffectDoublePulse)
    {
        float fPhase, fPulse;

        fPhase = fmodf(fT, 1.2f);
        fPulse = expf(-fPhase * 16.0f) + expf(-fabsf(fPhase - 0.22f) * 16.0f);
        Fill(lpsColors, nColorCount,
             BlendColor(ParseColor(ParamBaseColor, {}), ParseColor(ParamPulseColor, ParseColor(ParamColor, MakeRgb(1.0f, 0.35f, 0.02f))),
                        (std::min)(1.0f, fPulse)));
        return;
    }

    if (m_eType == EffectBeatTriggeredColorSweep)
    {
        BOOL bOnset;

        bOnset = (sFrame.fOnsetStrength >= ONSET_OPPORTUNITY_THRESHOLD) ? TRUE : FALSE;
        if (bOnset != FALSE && m_bPreviousOnset == FALSE)
        {
            m_fStateA = 0.0f;
            m_fStateB = fmodf(m_fStateB + 0.18f + fHigh * 0.12f, 1.0f);
        }
        else
        {
            m_fStateA = (std::min)(1.0f, m_fStateA + sFrame.fBlockTimeSec * (0.80f + fEnergy * 1.60f));
        }
        m_bPreviousOnset = bOnset;
    }

    bEnhanceBrightness = (m_eType == EffectBassPulseCenterRipple || m_eType == EffectCometChase ||
                          m_eType == EffectParticleCollision)
                             ? TRUE
                             : FALSE;

    // Render position-dependent effects across the strip.
    for (SIZE_T n = 0; n < nColorCount; n++)
    {
        float fPosition, fFlowSpeed, fWave, fBrightness, fColorPosition;

        fPosition = static_cast<float>(n) / static_cast<float>((std::max)(SIZE_T(1), nColorCount - 1));
        fFlowSpeed = m_aNumberValues[NumberFlowSpeed];
        fWave = 0.5f + 0.5f * sinf(fPosition * 6.283185f + fT * fFlowSpeed + (fMid - fLow) * 0.8f);
        fBrightness = 0.08f + fWave * 0.92f;
        fColorPosition = fPosition + fT * 0.08f + fHigh * 0.20f;
        if (m_eType == EffectAlternatingColorSegments)
        {
            float fDirection;

            fDirection = GetNumber(ParamDirection, 1.0f, -1.0f, 1.0f);
            fColorPosition = fPosition - fDirection * m_fElapsedSec * fFlowSpeed / 6.283185f;
            fWave = 0.5f + 0.5f * sinf(fColorPosition * 6.283185f + (fMid - fLow) * 0.8f);
            fBrightness = 0.08f + fWave * 0.92f;
        }

        if (m_eType == EffectElasticProgressBar)
        {
            fBrightness =
                (fPosition <= m_aNumberValues[NumberMinFill] + (m_aNumberValues[NumberMaxFill] - m_aNumberValues[NumberMinFill]) * fLow)
                    ? 1.0f
                    : m_aNumberValues[NumberBackgroundBrightness];
        }
        else if (m_eType == EffectBassPulseCenterRipple)
        {
            float fHead;

            fHead = 0.5f + 0.32f * sinf(fT * (0.8f + fLow * 1.8f) + fMid * 0.7f);
            fBrightness = 0.16f + 0.84f * expf(-fabsf(fPosition - fHead) * m_aNumberValues[NumberHeadWidth]);
        }
        else if (m_eType == EffectScanner)
        {
            float fHead;

            fHead = fmodf(fT * 1.7f * 0.18f + fHigh * 0.14f, 1.0f);
            fBrightness = expf(-fabsf(fPosition - fHead) * m_aNumberValues[NumberHeadWidth]);
        }
        else if (m_eType == EffectBouncingLight)
        {
            float fPhase, fHead;

            fPhase = fmodf(fT * 1.7f * 0.16f + fLow * 0.11f - fHigh * 0.07f, 2.0f);
            fHead = 0.06f + 0.88f * (1.0f - fabsf(fPhase - 1.0f));
            fBrightness = 0.16f + 0.84f * expf(-fabsf(fPosition - fHead) * m_aNumberValues[NumberHeadWidth]);
        }
        else if (m_eType == EffectCometChase)
        {
            float fHead, fTail;

            fHead = fmodf(fT * (0.12f + fMid * 0.30f) + static_cast<float>(m_ulRandom & 0xFFu) / 255.0f, 1.0f);
            fTail = fPosition - fHead;
            if (fTail < 0.0f)
            {
                fTail += 1.0f;
            }
            fBrightness = 0.14f + 0.86f * expf(-fTail * m_aNumberValues[NumberTailLength]);
        }
        else if (m_eType == EffectOceanWaves)
        {
            float fOcean;

            if (GetNumber(ParamWaveCount, 2.0f, 1.0f, 2.0f) < 2.0f)
            {
                fOcean = 0.50f + 0.50f * sinf(fPosition * 6.283185f + fT * (0.45f + fLow));
            }
            else
            {
                fOcean = 0.50f + 0.28f * sinf(fPosition * 6.283185f + fT * (0.45f + fLow)) +
                         0.22f * sinf(fPosition * 18.849556f - fT * (0.70f + fMid));
            }
            fBrightness = 0.08f + 0.92f * ClampUnit(fOcean);
            fColorPosition += fOcean * 0.12f;
        }
        else if (m_eType == EffectMovingDarkGaps)
        {
            fBrightness = (fabsf(sinf(fPosition * m_aNumberValues[NumberGapSpacing] + fT)) > m_aNumberValues[NumberGapWidthPixels])
                              ? 1.0f
                              : m_aNumberValues[NumberGapBrightness];
        }
        else if (m_eType == EffectBeatSparks)
        {
            fBrightness = (sFrame.fOnsetStrength > ONSET_OPPORTUNITY_THRESHOLD && fWave > 0.7f) ? 1.0f : 0.12f;
        }
        else if (m_eType == EffectColorWipe)
        {
            float fEdge;

            fEdge = fmodf(fT * (0.10f + fEnergy * 0.24f) + fLow * 0.12f, 1.0f);
            fBrightness = 0.05f + 0.95f * SmoothStep((fEdge - fPosition + 0.14f) / 0.14f);
        }
        else if (m_eType == EffectBeatTriggeredColorSweep)
        {
            fBrightness = 0.14f + 0.86f * expf(-fabsf(fPosition - m_fStateA) * 20.0f);
            fColorPosition += m_fStateB;
        }
        else if (m_eType == EffectParticleCollision)
        {
            float fSeed, fCollisionCenter, fSeparation, fLeft, fRight;

            fSeed = static_cast<float>(m_ulRandom & 0xFFFFu) / 65535.0f;
            fCollisionCenter = 0.5f + 0.20f * sinf(fT * (0.25f + fHigh * 0.30f) + fSeed * 6.283185f);
            fSeparation = 0.06f + 0.40f * fabsf(sinf(fT * (0.75f + fMid * 0.85f) + fSeed * 3.141593f));
            fLeft = (std::max)(0.0f, fCollisionCenter - fSeparation);
            fRight = (std::min)(1.0f, fCollisionCenter + fSeparation);
            fBrightness = expf(-fabsf(fPosition - fLeft) * 18.0f) + expf(-fabsf(fPosition - fRight) * 18.0f) +
                          0.65f * expf(-fabsf(fPosition - fCollisionCenter) * 24.0f) * expf(-fSeparation * 10.0f);
        }
        else if (m_eType == EffectFrequencyColorFlow)
        {
            float fLocalEnergy;

            fLocalEnergy = (fPosition < 1.0f / 3.0f) ? fLow : (fPosition < 2.0f / 3.0f) ? fMid : fHigh;
            fBrightness = 0.28f + 0.72f * fLocalEnergy;
            fColorPosition += (fHigh - fLow) * 0.25f;
        }
        sColor = ParseColor(ParamColor, {});
        if (sColor.uRed == 0 && sColor.uGreen == 0 && sColor.uBlue == 0 && !m_aParameters[ParamColor].bPresent)
        {
            if (m_eType == EffectElasticProgressBar || m_eType == EffectColorWipe)
            {
                SIZE_T nPaletteCount;
                float fPalettePosition;

                // Travel back through the palette at its endpoints instead of blending the last color into the first.
                nPaletteCount = m_aParameters[ParamPalette].vecPalette.empty() ? 3 : m_aParameters[ParamPalette].vecPalette.size();
                fPalettePosition = fmodf(fColorPosition, 2.0f);
                if (fPalettePosition < 0.0f)
                {
                    fPalettePosition += 2.0f;
                }
                if (fPalettePosition > 1.0f)
                {
                    fPalettePosition = 2.0f - fPalettePosition;
                }
                fColorPosition = fPalettePosition * static_cast<float>(nPaletteCount - 1) / static_cast<float>(nPaletteCount);
            }
            sColor = GetPaletteColor(ParamPalette, fColorPosition, DefaultEffectPaletteColor(m_eType, fColorPosition));
        }
        lpsColors[n] = ScaleColor(sColor, fBrightness * (bEnhanceBrightness ? 1.0f : m_aNumberValues[NumberBrightness]));
    }
    if (bEnhanceBrightness != FALSE)
    {
        EnhanceBrightness(lpsColors, nColorCount);
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            lpsColors[n] = ScaleColor(lpsColors[n], m_aNumberValues[NumberBrightness]);
        }
    }
    return;
}

VOID CLightingEffectDirector::BeginTransition(_In_ ULONGLONG ullNow) noexcept
{
    SelectNextStack();
    m_ullTransitionStart = ullNow;
}

VOID CLightingEffectDirector::SelectNextStack() noexcept
{
    SIZE_T nOffset;

    nOffset = static_cast<SIZE_T>(NextRandom(m_ulRandom) % static_cast<UINT32>(m_vecStacks.size() - 1)) + 1;
    m_nNextStack = (m_nCurrentStack + nOffset) % m_vecStacks.size();
}

VOID CLightingEffectDirector::UpdateUniformColor() noexcept
{
    SIZE_T nWindowSize;
    SIZE_T nBegin;
    UINT64 ullRed = 0, ullGreen = 0, ullBlue = 0;

    if (m_vecCurrentColors.empty())
    {
        m_sUniformColor = {};
        return;
    }
    // Approximate a uniform lamp with the average of the strip's center window.
    nWindowSize = (std::max)(SIZE_T(1), (m_vecCurrentColors.size() + 9) / 10);
    nBegin = (m_vecCurrentColors.size() - nWindowSize) / 2;
    for (SIZE_T n = nBegin; n < nBegin + nWindowSize; n++)
    {
        ullRed += m_vecCurrentColors[n].uRed;
        ullGreen += m_vecCurrentColors[n].uGreen;
        ullBlue += m_vecCurrentColors[n].uBlue;
    }
    m_sUniformColor.uRed = static_cast<USHORT>(ullRed / nWindowSize);
    m_sUniformColor.uGreen = static_cast<USHORT>(ullGreen / nWindowSize);
    m_sUniformColor.uBlue = static_cast<USHORT>(ullBlue / nWindowSize);
}

// -----------------------------------------------------------------------------

static UINT32 NextRandom(_Inout_ UINT32 &ulState) noexcept
{
    ulState = ulState * 1664525u + 1013904223u;
    return ulState;
}

static float ClampUnit(_In_ float fValue) noexcept
{
    return (std::min)(1.0f, (std::max)(0.0f, std::isfinite(fValue) ? fValue : 0.0f));
}

static CBaseAudioProcessor::RGB MakeRgb(_In_ float fRed, _In_ float fGreen, _In_ float fBlue) noexcept
{
    CBaseAudioProcessor::RGB sColor;

    sColor.uRed = static_cast<USHORT>(ClampUnit(fRed) * 65535.0f + 0.5f);
    sColor.uGreen = static_cast<USHORT>(ClampUnit(fGreen) * 65535.0f + 0.5f);
    sColor.uBlue = static_cast<USHORT>(ClampUnit(fBlue) * 65535.0f + 0.5f);
    return sColor;
}

static VOID Fill(_Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount,
                 _In_ const CBaseAudioProcessor::RGB &sColor) noexcept
{
    for (SIZE_T n = 0; n < nColorCount; n++)
    {
        lpsColors[n] = sColor;
    }
}

static float SmoothStep(_In_ float fValue) noexcept
{
    float fClamped;

    fClamped = (std::min)(1.0f, (std::max)(0.0f, fValue));
    return fClamped * fClamped * (3.0f - 2.0f * fClamped);
}

static float Approach(_In_ float fCurrent, _In_ float fTarget, _In_ float fDeltaSec, _In_ float fTimeSec) noexcept
{
    float fAlpha;

    if (fTimeSec <= 0.0f)
    {
        return fTarget;
    }
    fAlpha = 1.0f - expf(-((std::max)(0.0f, fDeltaSec)) / fTimeSec);
    return fCurrent + (fTarget - fCurrent) * fAlpha;
}

static CBaseAudioProcessor::RGB PaletteColor(_In_ float fPosition) noexcept
{
    static const CBaseAudioProcessor::RGB aPalette[] = {
        { 0, 52428, 65535 }, { 65535, 0, 49151 }, { 8192, 12288, 65535 }, { 65535, 8192, 8192 }
    };
    float fWrapped, fScaled;
    SIZE_T nIndex, nNextIndex;

    fWrapped = fPosition - floorf(fPosition);
    fScaled = fWrapped * static_cast<float>(_countof(aPalette));
    nIndex = static_cast<SIZE_T>(fScaled) % _countof(aPalette);
    nNextIndex = (nIndex + 1) % _countof(aPalette);
    return BlendColor(aPalette[nIndex], aPalette[nNextIndex], SmoothStep(fScaled - floorf(fScaled)));
}

static CBaseAudioProcessor::RGB SpectrumRainbowColor(_In_ float fPosition) noexcept
{
    static const CBaseAudioProcessor::RGB aPalette[] = { { 65535, 0, 0 },     { 65535, 65535, 0 }, { 0, 65535, 0 },
                                                         { 0, 65535, 65535 }, { 0, 0, 65535 },     { 65535, 0, 65535 } };
    float fScaled;
    SIZE_T nIndex;

    fScaled = (fPosition - floorf(fPosition)) * static_cast<float>(_countof(aPalette));
    nIndex = static_cast<SIZE_T>(fScaled) % _countof(aPalette);
    return BlendColor(aPalette[nIndex], aPalette[(nIndex + 1) % _countof(aPalette)], fScaled - floorf(fScaled));
}

static CBaseAudioProcessor::RGB DefaultEffectPaletteColor(_In_ CLightingEffect::Effect eType, _In_ float fPosition) noexcept
{
    static const CBaseAudioProcessor::RGB aFire[] = { { 45000, 1500, 0 }, { 65535, 18000, 0 }, { 65535, 56000, 4000 } };
    static const CBaseAudioProcessor::RGB aForest[] = { { 2000, 26000, 4000 }, { 15000, 60000, 8000 }, { 52000, 65535, 12000 } };
    static const CBaseAudioProcessor::RGB aOcean[] = { { 0, 10000, 42000 }, { 0, 47000, 50000 }, { 8000, 65535, 30000 } };
    static const CBaseAudioProcessor::RGB aSunset[] = { { 38000, 2500, 26000 }, { 65535, 14000, 5000 }, { 65535, 48000, 4000 } };
    static const CBaseAudioProcessor::RGB aAurora[] = { { 3000, 50000, 22000 }, { 0, 38000, 52000 }, { 30000, 8000, 56000 } };
    static const CBaseAudioProcessor::RGB aWarmWhite[] = { { 65535, 22000, 2000 }, { 65535, 50000, 18000 }, { 65535, 65535, 48000 } };
    const CBaseAudioProcessor::RGB *lpPalette;
    float fScaled;
    SIZE_T nIndex;

    switch (eType)
    {
    case CLightingEffect::EffectCometChase:
    case CLightingEffect::EffectScanner:
        lpPalette = aFire;
        break;
    case CLightingEffect::EffectElasticProgressBar:
    case CLightingEffect::EffectBouncingLight:
    case CLightingEffect::EffectBassPulseCenterRipple:
        lpPalette = aForest;
        break;
    case CLightingEffect::EffectOceanWaves:
    case CLightingEffect::EffectFrequencyColorFlow:
        lpPalette = aOcean;
        break;
    case CLightingEffect::EffectBeatStepColorSequencer:
    case CLightingEffect::EffectBeatTriggeredColorSweep:
    case CLightingEffect::EffectColorWipe:
    case CLightingEffect::EffectAlternatingColorSegments:
        lpPalette = aSunset;
        break;
    case CLightingEffect::EffectMovingDarkGaps:
    case CLightingEffect::EffectNeonGlitch:
        lpPalette = aAurora;
        break;
    case CLightingEffect::EffectBeatSparks:
    case CLightingEffect::EffectParticleCollision:
        lpPalette = aWarmWhite;
        break;
    default:
        return PaletteColor(fPosition);
    }
    fScaled = (fPosition - floorf(fPosition)) * 3.0f;
    nIndex = static_cast<SIZE_T>(fScaled) % 3;
    return BlendColor(lpPalette[nIndex], lpPalette[(nIndex + 1) % 3], SmoothStep(fScaled - floorf(fScaled)));
}

static CBaseAudioProcessor::RGB BandPaletteColor(_In_ float fPosition) noexcept
{
    const CBaseAudioProcessor::RGB sLow{ 65535, 3277, 5243 };
    const CBaseAudioProcessor::RGB sMid{ 62258, 0, 45875 };
    const CBaseAudioProcessor::RGB sHigh{ 0, 55705, 65535 };
    float fClamped;

    fClamped = (std::min)(1.0f, (std::max)(0.0f, fPosition));
    if (fClamped <= 0.5f)
    {
        return BlendColor(sLow, sMid, SmoothStep(fClamped * 2.0f));
    }
    return BlendColor(sMid, sHigh, SmoothStep((fClamped - 0.5f) * 2.0f));
}

static CBaseAudioProcessor::RGB ScaleColor(_In_ const CBaseAudioProcessor::RGB &sColor, _In_ float fScale) noexcept
{
    CBaseAudioProcessor::RGB sResult;
    float fClamped;

    fClamped = (std::min)(1.0f, (std::max)(0.0f, fScale));
    sResult.uRed = static_cast<USHORT>(sColor.uRed * fClamped);
    sResult.uGreen = static_cast<USHORT>(sColor.uGreen * fClamped);
    sResult.uBlue = static_cast<USHORT>(sColor.uBlue * fClamped);
    return sResult;
}

static VOID EnhanceBrightness(_Inout_updates_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount) noexcept
{
    USHORT uMinimum = 65535, uMaximum = 0;

    for (SIZE_T n = 0; n < nColorCount; n++)
    {
        USHORT uValue;

        uValue = (std::max)(lpsColors[n].uRed, (std::max)(lpsColors[n].uGreen, lpsColors[n].uBlue));
        uMinimum = (std::min)(uMinimum, uValue);
        uMaximum = (std::max)(uMaximum, uValue);
    }
    if (nColorCount == 0 || uMaximum < 65535.0f * BRIGHTNESS_ENHANCEMENT_MIN_PEAK ||
        uMaximum - uMinimum <= 65535.0f * BRIGHTNESS_ENHANCEMENT_MIN_CONTRAST)
    {
        return;
    }
    for (SIZE_T n = 0; n < nColorCount; n++)
    {
        USHORT uValue;

        uValue = (std::max)(lpsColors[n].uRed, (std::max)(lpsColors[n].uGreen, lpsColors[n].uBlue));
        if (uValue > uMinimum)
        {
            float fTarget, fScale;

            fTarget = uMinimum + static_cast<float>(uValue - uMinimum) * (65535.0f - uMinimum) / (uMaximum - uMinimum);
            fScale = fTarget / uValue;
            lpsColors[n].uRed = static_cast<USHORT>((std::min)(65535.0f, lpsColors[n].uRed * fScale));
            lpsColors[n].uGreen = static_cast<USHORT>((std::min)(65535.0f, lpsColors[n].uGreen * fScale));
            lpsColors[n].uBlue = static_cast<USHORT>((std::min)(65535.0f, lpsColors[n].uBlue * fScale));
        }
    }
}

static CBaseAudioProcessor::RGB BlendColor(_In_ const CBaseAudioProcessor::RGB &sFrom, _In_ const CBaseAudioProcessor::RGB &sTo,
                                           _In_ float fAmount) noexcept
{
    CBaseAudioProcessor::RGB sResult;
    float fClamped;

    fClamped = (std::min)(1.0f, (std::max)(0.0f, fAmount));
    sResult.uRed = static_cast<USHORT>(sFrom.uRed * (1.0f - fClamped) + sTo.uRed * fClamped);
    sResult.uGreen = static_cast<USHORT>(sFrom.uGreen * (1.0f - fClamped) + sTo.uGreen * fClamped);
    sResult.uBlue = static_cast<USHORT>(sFrom.uBlue * (1.0f - fClamped) + sTo.uBlue * fClamped);
    return sResult;
}

static CBaseAudioProcessor::RGB ParseColor(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName,
                                           _In_ const CBaseAudioProcessor::RGB &sDefault) noexcept
{
    if (jParameters.contains(szName) && jParameters[szName].is_string())
    {
        std::string strColor = jParameters[szName].get<std::string>();

        if (strColor.length() == 7 && strColor[0] == '#')
        {
            UINT uRed, uGreen, uBlue;

            if (sscanf_s(strColor.c_str() + 1, "%02x%02x%02x", &uRed, &uGreen, &uBlue) == 3)
            {
                CBaseAudioProcessor::RGB sColor;

                sColor.uRed = static_cast<USHORT>(uRed * 257);
                sColor.uGreen = static_cast<USHORT>(uGreen * 257);
                sColor.uBlue = static_cast<USHORT>(uBlue * 257);
                return sColor;
            }
        }
    }
    return sDefault;
}

static UINT32 HashRandom(_In_ UINT32 ulValue) noexcept
{
    ulValue ^= ulValue >> 16;
    ulValue *= 0x7FEB352Du;
    ulValue ^= ulValue >> 15;
    ulValue *= 0x846CA68Bu;
    ulValue ^= ulValue >> 16;
    return ulValue;
}

static float RandomUnit(_In_ UINT32 ulValue) noexcept
{
    return static_cast<float>(ulValue & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

static BOOL IsAudioDrivenEffect(_In_ const std::string &strId) noexcept
{
    return (strId == "frequency-dominance" || strId == "musical-tension" || strId == "beat-step-color-sequencer" ||
            strId == "rhythm-gate" || strId == "elastic-progress-bar" || strId == "bass-pulse-center-ripple" || strId == "comet-chase" ||
            strId == "frequency-color-flow" || strId == "beat-sparks" || strId == "beat-triggered-color-sweep" || strId == "color-wipe")
               ? TRUE
               : FALSE;
}

static BOOL IsAllowedParameter(_In_ const std::string &strId, _In_ const std::string &strName) noexcept
{
    typedef struct AllowedParameters_s {
        LPCSTR szId;
        LPCSTR szParameters;
    } AllowedParameters_t;

    static const AllowedParameters_t aAllowed[] = {
        { "spectrum-color", " palette hueCycleMs direction " },
        { "band-spectrum", " palette hueCycleMs direction " },
        { "treble-strobe", " color " },
        { "frequency-dominance", " bandPalette brightnessFloor brightnessCeiling " },
        { "musical-tension", " tensionRiseMs tensionFallMs baseColor accentColor brightnessFloor brightnessCeiling " },
        { "beat-step-color-sequencer", " palette baseBrightness " },
        { "rhythm-gate", " speed tempoFallbackBpm stepsPerBeat color onBrightness offBrightness " },
        { "breathing-light", " color palette brightenTimeSeconds dimTimeSeconds minBrightness maxBrightness " },
        { "breathing-gradient", " color palette brightenTimeSeconds dimTimeSeconds minBrightness maxBrightness mirror " },
        { "palette-crossfade", " palette colorCycleSeconds transitionMs brightness " },
        { "band-crossfade", " palette colorCycleSeconds transitionMs brightness direction solid " },
        { "rotating-rainbow", " palette colorCycleSeconds rainbowCycles brightness mirror " },
        { "twinkling-stars", " speed density starColors palette brightness mirror " },
        { "lightning-storm", " eventsPerMinute flashBrightness ambientBrightness flashColor ambientColor " },
        { "neon-glitch", " eventsPerMinute neonPalette palette " },
        { "fire-flame-flicker", " speed firePalette " },
        { "double-pulse", " speed baseColor pulseColor color " },
        { "elastic-progress-bar", " speed color palette brightness minFill maxFill backgroundBrightness mirror " },
        { "bass-pulse-center-ripple", " speed color palette brightness headWidth mirror " },
        { "comet-chase", " speed color palette brightness tailLength mirror " },
        { "moving-dark-gaps", " speed color palette brightness gapSpacing gapWidth gapBrightness mirror " },
        { "scanner", " speed color palette brightness headWidth mirror " },
        { "bouncing-light", " speed color palette brightness headWidth mirror " },
        { "frequency-color-flow", " speed color palette brightness mirror " },
        { "beat-sparks", " speed color palette brightness movementCyclesPerMinute mirror " },
        { "beat-triggered-color-sweep", " speed color palette brightness mirror " },
        { "alternating-color-segments", " color palette brightness movementCyclesPerMinute direction " },
        { "ocean-waves", " speed color palette brightness mirror waveCount " },
        { "color-wipe", " speed color palette brightness mirror " },
        { "particle-collision", " speed color palette brightness mirror " },
    };

    LPCSTR szAnimationParameter;
    UINT uDefaultMs;
    float fLegacyCycleMs;

    if (CLightingEffectDirector::GetAnimationTiming(strId.c_str(), szAnimationParameter, uDefaultMs, fLegacyCycleMs) &&
        strName == szAnimationParameter)
    {
        return TRUE;
    }
    for (const AllowedParameters_t &sAllowed : aAllowed)
    {
        if (strId == sAllowed.szId)
        {
            LPCSTR szParameter;

            szParameter = sAllowed.szParameters;
            while (*szParameter)
            {
                if (*szParameter == ' ' && strncmp(szParameter + 1, strName.c_str(), strName.size()) == 0 &&
                    szParameter[1 + strName.size()] == ' ')
                {
                    return TRUE;
                }
                szParameter++;
            }
            return FALSE;
        }
    }
    return FALSE;
}
