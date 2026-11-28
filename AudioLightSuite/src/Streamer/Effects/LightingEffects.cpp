#include "LightingEffects.h"
#include <algorithm>
#include <cstdio>
#include <cmath>

// -----------------------------------------------------------------------------

static constexpr ULONGLONG TRANSITION_DURATION_MS = 350;
static constexpr float ONSET_OPPORTUNITY_THRESHOLD = 0.35f;
static constexpr float AUDIO_SILENCE_RMS_THRESHOLD = 0.003f;

static VOID Fill(_Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors, _In_ SIZE_T nColorCount,
                 _In_ const CBaseAudioProcessor::RGB &sColor) noexcept;
static float SmoothStep(_In_ float fValue) noexcept;
static float Approach(_In_ float fCurrent, _In_ float fTarget, _In_ float fDeltaSec, _In_ float fTimeSec) noexcept;
static CBaseAudioProcessor::RGB PaletteColor(_In_ float fPosition) noexcept;
static CBaseAudioProcessor::RGB BandPaletteColor(_In_ float fPosition) noexcept;
static CBaseAudioProcessor::RGB ScaleColor(_In_ const CBaseAudioProcessor::RGB &sColor, _In_ float fScale) noexcept;
static CBaseAudioProcessor::RGB BlendColor(_In_ const CBaseAudioProcessor::RGB &sFrom,
                                           _In_ const CBaseAudioProcessor::RGB &sTo, _In_ float fAmount) noexcept;
static CBaseAudioProcessor::RGB ParseColor(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName,
                                           _In_ const CBaseAudioProcessor::RGB &sDefault) noexcept;
static float GetNumber(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName, _In_ float fDefault,
                       _In_ float fMinimum, _In_ float fMaximum) noexcept;
static CBaseAudioProcessor::RGB GetPaletteColor(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName,
                                                _In_ float fPosition, _In_ const CBaseAudioProcessor::RGB &sDefault) noexcept;
static UINT32 HashRandom(_In_ UINT32 ulValue) noexcept;
static float RandomUnit(_In_ UINT32 ulValue) noexcept;
static BOOL IsAudioDrivenEffect(_In_ const std::string &strId) noexcept;
static BOOL IsAllowedParameter(_In_ const std::string &strId, _In_ const std::string &strName) noexcept;

static const char *const aKnownEffects[] = {
    "spectrum-color", "treble-strobe", "band-spectrum", "frequency-dominance", "musical-tension",
    "beat-step-color-sequencer", "rhythm-gate", "breathing-light", "palette-crossfade", "lightning-storm",
    "double-pulse", "neon-glitch", "elastic-progress-bar", "bass-pulse-center-ripple", "comet-chase",
    "frequency-color-flow", "beat-sparks", "traveling-wave", "beat-triggered-color-sweep", "moving-dark-gaps",
    "rotating-rainbow", "bouncing-light", "alternating-color-segments", "scanner", "ocean-waves",
    "twinkling-stars", "fire-flame-flicker", "breathing-gradient", "color-wipe", "aurora-flow", "particle-collision"
};

// -----------------------------------------------------------------------------

HRESULT CLightingEffectDirector::Initialize(_In_ const CConfig::EffectSelection &sSelection,
                                            _In_ const CAudioProcessors &cAudioProcessors, _In_ SIZE_T nStripLength,
                                            _In_ ULONGLONG ullSeed) noexcept
{
    try
    {
        if (sSelection.vecStacks.empty())
        {
            return E_INVALIDARG;
        }

        m_ulRandom = static_cast<UINT32>(ullSeed) ^ static_cast<UINT32>(ullSeed >> 32) ^ 0xA341316Cu;
        if (m_ulRandom == 0)
        {
            m_ulRandom = 1;
        }
        m_vecStacks.clear();
        m_vecStacks.reserve(sSelection.vecStacks.size());
        for (const CConfig::EffectStack &vecReferences : sSelection.vecStacks)
        {
            StackInstance sStack;
            HRESULT hRes = CreateStack(vecReferences, sStack);

            if (FAILED(hRes))
            {
                return hRes;
            }
            m_vecStacks.push_back(std::move(sStack));
        }
        m_nStripLength = (nStripLength != 0) ? nStripLength : UNIFORM_VIRTUAL_STRIP_LENGTH;
        m_vecCurrentColors.resize(m_nStripLength);
        m_vecNextColors.resize(m_nStripLength);
        m_lpAudioProcessors = &cAudioProcessors;
        m_bRotationEnabled = sSelection.bRotationEnabled;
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

VOID CLightingEffectDirector::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept
{
    float fDeltaSec = (sFrame.fBlockTimeSec > 0.0f && sFrame.fBlockTimeSec < 0.25f) ? sFrame.fBlockTimeSec : 0.01f;
    float fEnergy = ClampUnit((sFrame.fLowEnergyNorm + sFrame.fMidEnergyNorm + sFrame.fHighEnergyNorm) / 3.0f);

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

        AdvanceStack(m_vecStacks[m_nNextStack], fDeltaSec);
        RenderStack(m_vecStacks[m_nCurrentStack], sFrame, m_vecCurrentColors.data(), m_vecCurrentColors.size());
        RenderStack(m_vecStacks[m_nNextStack], sFrame, m_vecNextColors.data(), m_vecNextColors.size());
        fAlpha = SmoothStep(static_cast<float>(ullNow - m_ullTransitionStart) / static_cast<float>(TRANSITION_DURATION_MS));
        for (SIZE_T n = 0; n < m_vecCurrentColors.size(); n++)
        {
            m_vecCurrentColors[n] = MakeRgb(m_vecCurrentColors[n].uRed / 65535.0f * (1.0f - fAlpha) +
                                            m_vecNextColors[n].uRed / 65535.0f * fAlpha,
                                            m_vecCurrentColors[n].uGreen / 65535.0f * (1.0f - fAlpha) +
                                            m_vecNextColors[n].uGreen / 65535.0f * fAlpha,
                                            m_vecCurrentColors[n].uBlue / 65535.0f * (1.0f - fAlpha) +
                                            m_vecNextColors[n].uBlue / 65535.0f * fAlpha);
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

        if (m_bRotationEnabled != FALSE && m_vecStacks.size() > 1 && ullNow - m_ullPlaybackStart >= m_ulMinDurationMs &&
            (bOpportunity != FALSE || ullNow - m_ullPlaybackStart >= m_ulMaxDurationMs))
        {
            BeginTransition(ullNow);
        }
        RenderStack(m_vecStacks[m_nCurrentStack], sFrame, m_vecCurrentColors.data(), m_vecCurrentColors.size());
    }
    UpdateUniformColor();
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
    return m_vecStacks[m_nCurrentStack].vecEffects.front().strId.c_str();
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

HRESULT CLightingEffectDirector::ValidateEffectParameters(_In_ const std::string &strId,
                                                          _In_ const nlohmann::json &jParameters,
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

            if (IsAllowedParameter(strId, it.key()) == FALSE)
            {
                strReason = "parameter \"" + it.key() + "\" is not supported by effect \"" + strId + "\"";
                return E_INVALIDARG;
            }
            if (!(it.value().is_boolean() || it.value().is_number() || it.value().is_string() || it.value().is_array()))
            {
                strReason = "parameter \"" + it.key() + "\" must be a scalar or array";
                return E_INVALIDARG;
            }
            if ((strName == "color" || strName.find("Color") != std::string::npos) &&
                (!it.value().is_string() || it.value().get<std::string>().length() != 7 || it.value().get<std::string>()[0] != '#'))
            {
                strReason = "color parameter \"" + strName + "\" must use #RRGGBB";
                return E_INVALIDARG;
            }
            if ((strName.find("Palette") != std::string::npos || strName == "palette" || strName == "colors" ||
                 strName == "starColors" || strName == "particleColors") && !it.value().is_array())
            {
                strReason = "palette parameter \"" + strName + "\" must be an array of #RRGGBB colors";
                return E_INVALIDARG;
            }
        }
    }
    catch (...)
    {
        strReason = "invalid effect parameters";
        return E_INVALIDARG;
    }
    strReason.clear();
    return S_OK;
}

UINT32 CLightingEffectDirector::NextRandom(_Inout_ UINT32 &ulState) noexcept
{
    ulState = ulState * 1664525u + 1013904223u;
    return ulState;
}

float CLightingEffectDirector::ClampUnit(_In_ float fValue) noexcept
{
    return (std::min)(1.0f, (std::max)(0.0f, std::isfinite(fValue) ? fValue : 0.0f));
}

CBaseAudioProcessor::RGB CLightingEffectDirector::MakeRgb(_In_ float fRed, _In_ float fGreen, _In_ float fBlue) noexcept
{
    CBaseAudioProcessor::RGB sColor;

    sColor.uRed = static_cast<USHORT>(ClampUnit(fRed) * 65535.0f + 0.5f);
    sColor.uGreen = static_cast<USHORT>(ClampUnit(fGreen) * 65535.0f + 0.5f);
    sColor.uBlue = static_cast<USHORT>(ClampUnit(fBlue) * 65535.0f + 0.5f);
    return sColor;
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
            EffectInstance sEffect;

            if (IsKnownEffectId(sReference.strId) == FALSE)
            {
                return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
            }
            sEffect.strId = sReference.strId;
            sEffect.jParameters = nlohmann::json::parse(sReference.strParametersJson);
            {
                std::string strReason;

                if (FAILED(ValidateEffectParameters(sEffect.strId, sEffect.jParameters, strReason)))
                {
                    return E_INVALIDARG;
                }
            }
            sEffect.ulRandom = NextRandom(m_ulRandom);
            sStack.vecEffects.push_back(std::move(sEffect));
        }
    }
    catch (...)
    {
        return E_INVALIDARG;
    }
    return S_OK;
}

VOID CLightingEffectDirector::AdvanceStack(_Inout_ StackInstance &sStack, _In_ float fDeltaSec) noexcept
{
    for (EffectInstance &sEffect : sStack.vecEffects)
    {
        sEffect.fElapsedSec += fDeltaSec;
    }
}

BOOL CLightingEffectDirector::RenderStack(_Inout_ StackInstance &sStack, _In_ const CAudioAnalyzer::Frame_t &sFrame,
                                          _Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors,
                                          _In_ SIZE_T nColorCount) noexcept
{
    for (EffectInstance &sEffect : sStack.vecEffects)
    {
        if (RenderEffect(sEffect, sFrame, lpsColors, nColorCount) != FALSE)
        {
            return TRUE;
        }
    }
    Fill(lpsColors, nColorCount, {});
    return FALSE;
}

BOOL CLightingEffectDirector::RenderEffect(_Inout_ EffectInstance &sEffect, _In_ const CAudioAnalyzer::Frame_t &sFrame,
                                           _Out_writes_(nColorCount) CBaseAudioProcessor::LPRGB lpsColors,
                                           _In_ SIZE_T nColorCount) noexcept
{
    float fT = sEffect.fElapsedSec * GetNumber(sEffect.jParameters, "speed", 1.0f, 0.01f, 100.0f);
    float fLow = ClampUnit(sFrame.fLowEnergyNorm);
    float fMid = ClampUnit(sFrame.fMidEnergyNorm);
    float fHigh = ClampUnit(sFrame.fHighEnergyNorm);
    float fEnergy = (fLow + fMid + fHigh) / 3.0f;
    CBaseAudioProcessor::RGB sColor;

    if (sEffect.strId == "spectrum-color" || sEffect.strId == "band-spectrum" || sEffect.strId == "treble-strobe")
    {
        CBaseAudioProcessor *lpProcessor = nullptr;

        if (m_lpAudioProcessors)
        {
            lpProcessor = m_lpAudioProcessors->FindByType(sEffect.strId == "spectrum-color" ? "SpectrumColor" :
                                                          sEffect.strId == "band-spectrum" ? "BandSpectrum" : "TrebleStrobe");
        }
        if (!lpProcessor)
        {
            return FALSE;
        }
        if (lpProcessor->HasRGBStripColors() != FALSE)
        {
            lpProcessor->GetRGBStripColors(lpsColors, nColorCount);
            return TRUE;
        }
        if (lpProcessor->HasRGBColor() != FALSE)
        {
            Fill(lpsColors, nColorCount, lpProcessor->GetRGBColor());
            return TRUE;
        }
        if (lpProcessor->HasWhiteColor() != FALSE)
        {
            sColor.uRed = sColor.uGreen = sColor.uBlue = lpProcessor->GetWhiteColor();
            Fill(lpsColors, nColorCount, sColor);
            return TRUE;
        }
        return FALSE;
    }

    if (sFrame.fBlockRms <= AUDIO_SILENCE_RMS_THRESHOLD && IsAudioDrivenEffect(sEffect.strId) != FALSE)
    {
        Fill(lpsColors, nColorCount, {});
        return TRUE;
    }

    if (sEffect.strId == "frequency-dominance")
    {
        float fTarget = (fLow >= fMid && fLow >= fHigh) ? 0.0f : (fMid >= fHigh) ? 0.5f : 1.0f;
        float fBrightness;

        sEffect.fStateA = Approach(sEffect.fStateA, fTarget, sFrame.fBlockTimeSec, 0.45f);
        sEffect.fStateB = Approach(sEffect.fStateB, fEnergy, sFrame.fBlockTimeSec, 0.12f);
        fBrightness = GetNumber(sEffect.jParameters, "brightnessFloor", 0.30f, 0.0f, 1.0f) +
                      sEffect.fStateB * (GetNumber(sEffect.jParameters, "brightnessCeiling", 1.0f, 0.0f, 1.0f) -
                                         GetNumber(sEffect.jParameters, "brightnessFloor", 0.30f, 0.0f, 1.0f));
        sColor = GetPaletteColor(sEffect.jParameters, "bandPalette", sEffect.fStateA, BandPaletteColor(sEffect.fStateA));
        Fill(lpsColors, nColorCount, ScaleColor(sColor, fBrightness));
        return TRUE;
    }
    if (sEffect.strId == "musical-tension")
    {
        float fRiseSec = GetNumber(sEffect.jParameters, "tensionRiseMs", 600.0f, 100.0f, 30000.0f) / 1000.0f;
        float fFallSec = GetNumber(sEffect.jParameters, "tensionFallMs", 1300.0f, 100.0f, 30000.0f) / 1000.0f;
        float fInstantEnergy = fLow * 0.20f + fMid * 0.35f + fHigh * 0.45f;
        float fTransient = ClampUnit(sFrame.fOnsetStrength * 0.85f + sFrame.fHighTransientStrength * 0.25f +
                                     sFrame.fSpectralFlux * 0.10f);
        float fBuild;
        float fTension;
        float fTime;
        CBaseAudioProcessor::RGB sBase = ParseColor(sEffect.jParameters, "baseColor", MakeRgb(0.06f, 0.04f, 0.35f));
        CBaseAudioProcessor::RGB sAccent = ParseColor(sEffect.jParameters, "accentColor", MakeRgb(0.86f, 0.04f, 0.90f));
        float fBrightness;

        if (sEffect.fStateB <= 0.0f)
        {
            sEffect.fStateB = fInstantEnergy;
        }
        sEffect.fStateB = Approach(sEffect.fStateB, fInstantEnergy, sFrame.fBlockTimeSec,
                                   (fInstantEnergy > sEffect.fStateB) ? 2.5f : 4.0f);
        fBuild = ClampUnit((fInstantEnergy - sEffect.fStateB) * 2.0f + fTransient);
        sEffect.fStateC = Approach(sEffect.fStateC, fBuild, sFrame.fBlockTimeSec,
                                   (fBuild > sEffect.fStateC) ? 0.12f : 1.20f);
        fTension = ClampUnit(0.12f + fInstantEnergy * 0.20f + sEffect.fStateC * 0.68f);
        fTime = (fTension > sEffect.fStateA) ? fRiseSec : fFallSec;
        sEffect.fStateA = Approach(sEffect.fStateA, fTension, sFrame.fBlockTimeSec, fTime);
        fBrightness = GetNumber(sEffect.jParameters, "brightnessFloor", 0.30f, 0.0f, 1.0f) + sEffect.fStateA *
                      (GetNumber(sEffect.jParameters, "brightnessCeiling", 0.85f, 0.0f, 1.0f) -
                       GetNumber(sEffect.jParameters, "brightnessFloor", 0.30f, 0.0f, 1.0f));
        Fill(lpsColors, nColorCount, ScaleColor(BlendColor(sBase, sAccent, sEffect.fStateA), fBrightness));
        return TRUE;
    }
    if (sEffect.strId == "beat-step-color-sequencer")
    {
        BOOL bOnset = (sFrame.fOnsetStrength >= ONSET_OPPORTUNITY_THRESHOLD) ? TRUE : FALSE;

        if (bOnset != FALSE && sEffect.bPreviousOnset == FALSE)
        {
            sEffect.fStateA += 1.0f;
        }
        sEffect.bPreviousOnset = bOnset;
        sEffect.fStateB = Approach(sEffect.fStateB, fmodf(sEffect.fStateA, 4.0f) / 4.0f, sFrame.fBlockTimeSec, 0.18f);
        Fill(lpsColors, nColorCount, ScaleColor(GetPaletteColor(sEffect.jParameters, "palette", sEffect.fStateB,
                                                                PaletteColor(sEffect.fStateB)),
                                                GetNumber(sEffect.jParameters, "baseBrightness", 1.0f, 0.0f, 1.0f)));
        return TRUE;
    }
    if (sEffect.strId == "rhythm-gate")
    {
        float fFallbackBpm = GetNumber(sEffect.jParameters, "tempoFallbackBpm", 120.0f, 30.0f, 300.0f);
        float fBpm;
        float fBeatPhase;
        float fStepPhase;
        float fTargetBrightness;
        float fStepsPerBeat;

        if (sEffect.fStateA <= 0.0f)
        {
            sEffect.fStateA = fFallbackBpm;
        }
        if (sFrame.bBpmReady != FALSE)
        {
            sEffect.fStateA = Approach(sEffect.fStateA, sFrame.fBpm, sFrame.fBlockTimeSec, 2.50f);
        }
        fBpm = sEffect.fStateA;
        fBeatPhase = (sFrame.bBeatReady != FALSE) ? sFrame.fBeatPhase : fmodf(fT * fBpm / 60.0f, 1.0f);
        fStepsPerBeat = GetNumber(sEffect.jParameters, "stepsPerBeat", 1.0f, 1.0f, 16.0f);
        fStepPhase = fmodf(fBeatPhase * fStepsPerBeat, 1.0f);

        sColor = ParseColor(sEffect.jParameters, "color", MakeRgb(0.0f, 0.8f, 1.0f));
        fTargetBrightness = (fStepPhase < 0.28f) ?
                                GetNumber(sEffect.jParameters, "onBrightness", 1.0f, 0.0f, 1.0f) :
                                GetNumber(sEffect.jParameters, "offBrightness", 0.12f, 0.0f, 1.0f);
        sEffect.fStateB = Approach(sEffect.fStateB, fTargetBrightness, sFrame.fBlockTimeSec,
                                   (fTargetBrightness > sEffect.fStateB) ? 0.025f : 0.075f);
        Fill(lpsColors, nColorCount, ScaleColor(sColor, sEffect.fStateB));
        return TRUE;
    }
    if (sEffect.strId == "breathing-light" || sEffect.strId == "breathing-gradient")
    {
        float fPeriodSec = (GetNumber(sEffect.jParameters, "periodMs", 0.0f, 0.0f, 60000.0f) > 0.0f) ?
                               GetNumber(sEffect.jParameters, "periodMs", 4000.0f, 100.0f, 60000.0f) / 1000.0f :
                               GetNumber(sEffect.jParameters, "periodSeconds", 4.0f, 0.1f, 60.0f);
        float fInhaleSec = GetNumber(sEffect.jParameters, "inhaleMs", fPeriodSec * 650.0f, 100.0f, 60000.0f) / 1000.0f;
        float fExhaleSec = GetNumber(sEffect.jParameters, "exhaleMs", fPeriodSec * 350.0f, 100.0f, 60000.0f) / 1000.0f;
        float fPhase = fmodf(fT, fInhaleSec + fExhaleSec);
        float fBreath = (fPhase < fInhaleSec) ? SmoothStep(fPhase / fInhaleSec) :
                                                 1.0f - SmoothStep((fPhase - fInhaleSec) / fExhaleSec);
        float fMinimum = GetNumber(sEffect.jParameters, "minBrightness", 0.04f, 0.0f, 1.0f);
        float fMaximum = GetNumber(sEffect.jParameters, "maxBrightness", 0.90f, fMinimum, 1.0f);

        sColor = ParseColor(sEffect.jParameters, "color",
                            GetPaletteColor(sEffect.jParameters, "palette", 0.0f, MakeRgb(0.0f, 0.75f, 1.0f)));
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            float fGradient = (sEffect.strId == "breathing-gradient") ? (0.65f + 0.35f * sinf(fT * 0.3f + n * 0.08f)) : 1.0f;
            lpsColors[n] = ScaleColor(sColor, (fMinimum + (fMaximum - fMinimum) * fBreath) * fGradient);
        }
        return TRUE;
    }
    if (sEffect.strId == "palette-crossfade" || sEffect.strId == "rotating-rainbow")
    {
        SIZE_T nPaletteColorCount = 4;

        if (sEffect.jParameters.contains("palette") && sEffect.jParameters["palette"].is_array() &&
            !sEffect.jParameters["palette"].empty())
        {
            nPaletteColorCount = sEffect.jParameters["palette"].size();
        }
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            float fSpeed = GetNumber(sEffect.jParameters, "hueSpeedCyclesPerSecond", 0.12f, -10.0f, 10.0f);
            float fPosition;

            if (sEffect.strId == "palette-crossfade" && fabsf(fSpeed) > MATH_EPSILON)
            {
                float fColorStep = fT * fSpeed * static_cast<float>(nPaletteColorCount);
                float fStepPhase = fColorStep - floorf(fColorStep);
                float fStepDurationSec = 1.0f / (fabsf(fSpeed) * static_cast<float>(nPaletteColorCount));
                float fTransitionFraction = GetNumber(sEffect.jParameters, "transitionMs", fStepDurationSec * 650.0f,
                                                      50.0f, 60000.0f) / 1000.0f / fStepDurationSec;
                float fTransitionStart = 1.0f - ClampUnit(fTransitionFraction);
                float fBlend = (fStepPhase > fTransitionStart) ?
                                   SmoothStep((fStepPhase - fTransitionStart) / (1.0f - fTransitionStart)) : 0.0f;

                fPosition = (floorf(fColorStep) + fBlend) / static_cast<float>(nPaletteColorCount);
            }
            else
            {
                fPosition = fT * fSpeed + ((sEffect.strId == "rotating-rainbow") ? static_cast<float>(n) *
                            GetNumber(sEffect.jParameters, "rainbowCycles", 1.0f, 0.1f, 32.0f) /
                            static_cast<float>((std::max)(SIZE_T(1), nColorCount)) : 0.0f);
            }
            lpsColors[n] = ScaleColor(GetPaletteColor(sEffect.jParameters, "palette", fPosition, PaletteColor(fPosition)),
                                      GetNumber(sEffect.jParameters, "brightness", 1.0f, 0.0f, 1.0f));
        }
        return TRUE;
    }
    if (sEffect.strId == "twinkling-stars")
    {
        float fDensity = GetNumber(sEffect.jParameters, "density", 0.20f, 0.01f, 0.75f);
        UINT32 ulCycle = static_cast<UINT32>(floorf(fT * 0.35f));

        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            UINT32 ulSeed = HashRandom(sEffect.ulRandom ^ static_cast<UINT32>(n * 0x9E3779B9u) ^ ulCycle * 0x85EBCA6Bu);
            float fBrightness = 0.02f;

            if (RandomUnit(ulSeed) < fDensity)
            {
                float fRate = 0.55f + RandomUnit(HashRandom(ulSeed ^ 0xC2B2AE35u)) * 0.90f;
                float fPhase = fmodf(fT * fRate + RandomUnit(HashRandom(ulSeed ^ 0x27D4EB2Fu)), 1.0f);

                fBrightness += 0.98f * expf(-fPhase * 5.5f);
            }
            sColor = GetPaletteColor(sEffect.jParameters, "starColors",
                                     static_cast<float>(n) / static_cast<float>((std::max)(SIZE_T(1), nColorCount)) + fT * 0.03f,
                                     GetPaletteColor(sEffect.jParameters, "palette", 0.0f, MakeRgb(0.72f, 0.84f, 1.0f)));
            lpsColors[n] = ScaleColor(sColor, fBrightness * GetNumber(sEffect.jParameters, "brightness", 1.0f, 0.0f, 1.0f));
        }
        return TRUE;
    }
    if (sEffect.strId == "lightning-storm" || sEffect.strId == "neon-glitch" || sEffect.strId == "fire-flame-flicker")
    {
        float fNoise;
        float fTargetBrightness;

        if (sEffect.fStateC <= fT)
        {
            sEffect.fStateB = static_cast<float>(NextRandom(sEffect.ulRandom) & 0xFFFFu) / 65535.0f;
            sEffect.fStateC = fT + 0.05f + static_cast<float>(NextRandom(sEffect.ulRandom) & 0xFFu) / 1024.0f;
        }
        fNoise = sEffect.fStateB;
        fTargetBrightness = (sEffect.strId == "lightning-storm") ?
                                ((fNoise > 1.0f - GetNumber(sEffect.jParameters, "eventRate", 0.10f, 0.0001f, 0.5f)) ?
                                 GetNumber(sEffect.jParameters, "flashBrightness", 1.0f, 0.0f, 1.0f) :
                                 GetNumber(sEffect.jParameters, "ambientBrightness", 0.22f, 0.0f, 1.0f)) :
                            (sEffect.strId == "neon-glitch") ?
                                ((fNoise > 1.0f - GetNumber(sEffect.jParameters, "eventRate", 0.08f, 0.0001f, 0.5f)) ? 1.0f : 0.55f) :
                            (0.25f + fNoise * 0.55f);
        sEffect.fStateA = Approach(sEffect.fStateA, fTargetBrightness, sFrame.fBlockTimeSec, 0.06f);

        sColor = (sEffect.strId == "fire-flame-flicker") ?
                     GetPaletteColor(sEffect.jParameters, "firePalette", fNoise, MakeRgb(1.0f, 0.15f + fNoise * 0.55f, 0.01f)) :
                 (sEffect.strId == "lightning-storm") ?
                     ((fTargetBrightness > GetNumber(sEffect.jParameters, "ambientBrightness", 0.22f, 0.0f, 1.0f)) ?
                      ParseColor(sEffect.jParameters, "flashColor", MakeRgb(0.65f, 0.85f, 1.0f)) :
                      ParseColor(sEffect.jParameters, "ambientColor", MakeRgb(0.10f, 0.16f, 0.55f))) :
                     GetPaletteColor(sEffect.jParameters, sEffect.strId == "neon-glitch" ? "neonPalette" : "palette", fT * 0.1f + fNoise,
                                     GetPaletteColor(sEffect.jParameters, "palette", fT * 0.1f + fNoise, PaletteColor(fT * 0.1f + fNoise)));
        Fill(lpsColors, nColorCount, ScaleColor(sColor, sEffect.fStateA));
        return TRUE;
    }
    if (sEffect.strId == "double-pulse")
    {
        float fPhase = fmodf(fT, 1.2f);
        float fPulse = expf(-fPhase * 16.0f) + expf(-fabsf(fPhase - 0.22f) * 16.0f);

        Fill(lpsColors, nColorCount, BlendColor(ParseColor(sEffect.jParameters, "baseColor", {}),
                                                ParseColor(sEffect.jParameters, "pulseColor", ParseColor(sEffect.jParameters, "color",
                                                                                                         MakeRgb(1.0f, 0.0f, 0.45f))),
                                                (std::min)(1.0f, fPulse)));
        return TRUE;
    }

    if (sEffect.strId == "beat-triggered-color-sweep")
    {
        BOOL bOnset = (sFrame.fOnsetStrength >= ONSET_OPPORTUNITY_THRESHOLD) ? TRUE : FALSE;

        if (bOnset != FALSE && sEffect.bPreviousOnset == FALSE)
        {
            sEffect.fStateA = 0.0f;
            sEffect.fStateB = fmodf(sEffect.fStateB + 0.18f + fHigh * 0.12f, 1.0f);
        }
        else
        {
            sEffect.fStateA = (std::min)(1.0f, sEffect.fStateA +
                                         sFrame.fBlockTimeSec * (0.80f + fEnergy * 1.60f));
        }
        sEffect.bPreviousOnset = bOnset;
    }

    for (SIZE_T n = 0; n < nColorCount; n++)
    {
        float fPosition = static_cast<float>(n) / static_cast<float>((std::max)(SIZE_T(1), nColorCount - 1));
        float fFlowSpeed = GetNumber(sEffect.jParameters, "flowSpeed", 3.0f, -50.0f, 50.0f);
        float fWave = 0.5f + 0.5f * sinf(fPosition * 6.283185f + fT * fFlowSpeed + (fMid - fLow) * 0.8f);
        float fBrightness = 0.08f + fWave * 0.92f;
        float fColorPosition = fPosition + fT * 0.08f + fHigh * 0.20f;

        if (sEffect.strId == "elastic-progress-bar")
        {
            fBrightness = (fPosition <= GetNumber(sEffect.jParameters, "minFill", 0.0f, 0.0f, 1.0f) +
                           (GetNumber(sEffect.jParameters, "maxFill", 1.0f, 0.0f, 1.0f) -
                            GetNumber(sEffect.jParameters, "minFill", 0.0f, 0.0f, 1.0f)) * fLow) ? 1.0f :
                          GetNumber(sEffect.jParameters, "backgroundBrightness", 0.03f, 0.0f, 1.0f);
        }
        else if (sEffect.strId == "bass-pulse-center-ripple")
        {
            float fHead = 0.5f + 0.32f * sinf(fT * (0.8f + fLow * 1.8f) + fMid * 0.7f);

            fBrightness = 0.16f + 0.84f * expf(-fabsf(fPosition - fHead) *
                                                GetNumber(sEffect.jParameters, "headWidth", 18.0f, 1.0f, 100.0f));
        }
        else if (sEffect.strId == "scanner")
        {
            float fHead = fmodf(fT * GetNumber(sEffect.jParameters, "speed", 1.7f, 0.01f, 50.0f) * 0.18f + fHigh * 0.14f,
                                1.0f);

            fBrightness = expf(-fabsf(fPosition - fHead) *
                               GetNumber(sEffect.jParameters, "headWidth", 18.0f, 1.0f, 100.0f));
        }
        else if (sEffect.strId == "bouncing-light")
        {
            float fPhase = fmodf(fT * GetNumber(sEffect.jParameters, "speed", 1.7f, 0.01f, 50.0f) * 0.16f +
                                 fLow * 0.11f - fHigh * 0.07f, 2.0f);
            float fHead = 0.06f + 0.88f * (1.0f - fabsf(fPhase - 1.0f));

            fBrightness = 0.16f + 0.84f * expf(-fabsf(fPosition - fHead) *
                                                GetNumber(sEffect.jParameters, "headWidth", 18.0f, 1.0f, 100.0f));
        }
        else if (sEffect.strId == "comet-chase")
        {
            float fHead = fmodf(fT * (0.12f + fMid * 0.30f) +
                                static_cast<float>(sEffect.ulRandom & 0xFFu) / 255.0f, 1.0f);
            float fTail = fPosition - fHead;

            if (fTail < 0.0f)
            {
                fTail += 1.0f;
            }
            fBrightness = 0.14f + 0.86f * expf(-fTail * GetNumber(sEffect.jParameters, "tailLength", 14.0f, 1.0f, 100.0f));
        }
        else if (sEffect.strId == "traveling-wave")
        {
            fWave = 0.5f + 0.5f * sinf(fPosition * 9.424778f + fT * (1.2f + fHigh * 2.4f) + fLow * 0.9f);
            fBrightness = 0.05f + 0.95f * fWave * fWave;
        }
        else if (sEffect.strId == "ocean-waves")
        {
            float fOcean = 0.50f + 0.28f * sinf(fPosition * 6.283185f + fT * (0.45f + fLow)) +
                           0.22f * sinf(fPosition * 18.849556f - fT * (0.70f + fMid));

            fBrightness = 0.08f + 0.92f * ClampUnit(fOcean);
            fColorPosition += fOcean * 0.12f;
        }
        else if (sEffect.strId == "moving-dark-gaps")
        {
            fBrightness = (fabsf(sinf(fPosition * GetNumber(sEffect.jParameters, "gapSpacing", 9.0f, 1.0f, 64.0f) + fT)) >
                           GetNumber(sEffect.jParameters, "gapWidthPixels", 0.22f, 0.01f, 0.99f)) ? 1.0f :
                          GetNumber(sEffect.jParameters, "gapBrightness", 0.0f, 0.0f, 1.0f);
        }
        else if (sEffect.strId == "beat-sparks")
        {
            fBrightness = (sFrame.fOnsetStrength > ONSET_OPPORTUNITY_THRESHOLD && fWave > 0.7f) ? 1.0f : 0.12f;
        }
        else if (sEffect.strId == "color-wipe")
        {
            float fEdge = fmodf(fT * (0.10f + fEnergy * 0.24f) + fLow * 0.12f, 1.0f);

            fBrightness = 0.05f + 0.95f * SmoothStep((fEdge - fPosition + 0.14f) / 0.14f);
        }
        else if (sEffect.strId == "beat-triggered-color-sweep")
        {
            fBrightness = 0.14f + 0.86f * expf(-fabsf(fPosition - sEffect.fStateA) * 20.0f);
            fColorPosition += sEffect.fStateB;
        }
        else if (sEffect.strId == "particle-collision")
        {
            float fSeed = static_cast<float>(sEffect.ulRandom & 0xFFFFu) / 65535.0f;
            float fCollisionCenter = 0.5f + 0.20f * sinf(fT * (0.25f + fHigh * 0.30f) + fSeed * 6.283185f);
            float fSeparation = 0.06f + 0.40f * fabsf(sinf(fT * (0.75f + fMid * 0.85f) + fSeed * 3.141593f));
            float fLeft = (std::max)(0.0f, fCollisionCenter - fSeparation);
            float fRight = (std::min)(1.0f, fCollisionCenter + fSeparation);

            fBrightness = expf(-fabsf(fPosition - fLeft) * 18.0f) + expf(-fabsf(fPosition - fRight) * 18.0f) +
                          0.65f * expf(-fabsf(fPosition - fCollisionCenter) * 24.0f) *
                              expf(-fSeparation * 10.0f);
        }
        else if (sEffect.strId == "frequency-color-flow")
        {
            float fLocalEnergy = (fPosition < 1.0f / 3.0f) ? fLow : (fPosition < 2.0f / 3.0f) ? fMid : fHigh;

            fBrightness = 0.28f + 0.72f * fLocalEnergy;
            fColorPosition += (fHigh - fLow) * 0.25f;
        }
        sColor = ParseColor(sEffect.jParameters, "color", {});
        if (sColor.uRed == 0 && sColor.uGreen == 0 && sColor.uBlue == 0 && !sEffect.jParameters.contains("color"))
        {
            sColor = GetPaletteColor(sEffect.jParameters, "palette", fColorPosition, PaletteColor(fColorPosition));
        }
        lpsColors[n] = ScaleColor(sColor, fBrightness * GetNumber(sEffect.jParameters, "brightness", 1.0f, 0.0f, 1.0f));
    }
    return TRUE;
}

VOID CLightingEffectDirector::BeginTransition(_In_ ULONGLONG ullNow) noexcept
{
    SelectNextStack();
    m_ullTransitionStart = ullNow;
}

VOID CLightingEffectDirector::SelectNextStack() noexcept
{
    SIZE_T nOffset = static_cast<SIZE_T>(NextRandom(m_ulRandom) % static_cast<UINT32>(m_vecStacks.size() - 1)) + 1;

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
    float fClamped = (std::min)(1.0f, (std::max)(0.0f, fValue));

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
    float fWrapped = fPosition - floorf(fPosition);
    float fScaled = fWrapped * static_cast<float>(_countof(aPalette));
    SIZE_T nIndex = static_cast<SIZE_T>(fScaled) % _countof(aPalette);
    SIZE_T nNextIndex = (nIndex + 1) % _countof(aPalette);

    return BlendColor(aPalette[nIndex], aPalette[nNextIndex], SmoothStep(fScaled - floorf(fScaled)));
}

static CBaseAudioProcessor::RGB BandPaletteColor(_In_ float fPosition) noexcept
{
    const CBaseAudioProcessor::RGB sLow{ 65535, 3277, 5243 };
    const CBaseAudioProcessor::RGB sMid{ 62258, 0, 45875 };
    const CBaseAudioProcessor::RGB sHigh{ 0, 55705, 65535 };
    float fClamped = (std::min)(1.0f, (std::max)(0.0f, fPosition));

    if (fClamped <= 0.5f)
    {
        return BlendColor(sLow, sMid, SmoothStep(fClamped * 2.0f));
    }
    return BlendColor(sMid, sHigh, SmoothStep((fClamped - 0.5f) * 2.0f));
}

static CBaseAudioProcessor::RGB ScaleColor(_In_ const CBaseAudioProcessor::RGB &sColor, _In_ float fScale) noexcept
{
    CBaseAudioProcessor::RGB sResult;
    float fClamped = (std::min)(1.0f, (std::max)(0.0f, fScale));

    sResult.uRed = static_cast<USHORT>(sColor.uRed * fClamped);
    sResult.uGreen = static_cast<USHORT>(sColor.uGreen * fClamped);
    sResult.uBlue = static_cast<USHORT>(sColor.uBlue * fClamped);
    return sResult;
}

static CBaseAudioProcessor::RGB BlendColor(_In_ const CBaseAudioProcessor::RGB &sFrom, _In_ const CBaseAudioProcessor::RGB &sTo,
                                           _In_ float fAmount) noexcept
{
    CBaseAudioProcessor::RGB sResult;
    float fClamped = (std::min)(1.0f, (std::max)(0.0f, fAmount));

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

static float GetNumber(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName, _In_ float fDefault,
                       _In_ float fMinimum, _In_ float fMaximum) noexcept
{
    if (jParameters.contains(szName) && jParameters[szName].is_number())
    {
        float fValue = jParameters[szName].get<float>();

        if (std::isfinite(fValue))
        {
            return (std::min)(fMaximum, (std::max)(fMinimum, fValue));
        }
    }
    return fDefault;
}

static CBaseAudioProcessor::RGB GetPaletteColor(_In_ const nlohmann::json &jParameters, _In_z_ LPCSTR szName,
                                                _In_ float fPosition, _In_ const CBaseAudioProcessor::RGB &sDefault) noexcept
{
    if (jParameters.contains(szName) && jParameters[szName].is_array() && !jParameters[szName].empty())
    {
        const nlohmann::json &jPalette = jParameters[szName];
        float fWrapped = fPosition - floorf(fPosition);
        float fScaled = fWrapped * static_cast<float>(jPalette.size());
        SIZE_T nIndex = static_cast<SIZE_T>(fScaled) % jPalette.size();
        SIZE_T nNextIndex = (nIndex + 1) % jPalette.size();

        if (jPalette[nIndex].is_string() && jPalette[nNextIndex].is_string())
        {
            nlohmann::json jColor = { { "color", jPalette[nIndex] } };
            nlohmann::json jNextColor = { { "color", jPalette[nNextIndex] } };

            return BlendColor(ParseColor(jColor, "color", sDefault), ParseColor(jNextColor, "color", sDefault),
                              SmoothStep(fScaled - floorf(fScaled)));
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
    return (strId == "frequency-dominance" || strId == "musical-tension" ||
            strId == "beat-step-color-sequencer" || strId == "rhythm-gate" ||
            strId == "elastic-progress-bar" || strId == "bass-pulse-center-ripple" ||
            strId == "comet-chase" || strId == "frequency-color-flow" || strId == "beat-sparks" ||
            strId == "beat-triggered-color-sweep" || strId == "color-wipe") ? TRUE : FALSE;
}

static BOOL IsAllowedParameter(_In_ const std::string &strId, _In_ const std::string &strName) noexcept
{
    static const char *const aLegacyEffects[] = { "spectrum-color", "treble-strobe", "band-spectrum" };
    static const char *const aParameters[] = {
        "accentColor", "accentDurationMs", "amplitudes", "ambientBrightness", "ambientColor", "attackMs", "backgroundColor",
        "backgroundBrightness", "bandPalette", "baseBrightness", "baseColor", "beatsPerStep", "blackoutDurationMs",
        "blackoutProbability", "brightness", "brightnessCeiling", "brightnessFloor", "brightnessRange", "buildMs",
        "burstCount", "burstLength", "changeIntervalMs", "collisionFlashColor", "collisionMode", "color", "colorSelectionMode",
        "colors", "cooldownMs", "crossfadeMs", "decayMs", "density", "direction", "directionMode", "dotColor", "dotWidth",
        "edgeSoftness", "eventRate", "eventsPerSecond", "fillOrigin", "firePalette", "firstAttackMs", "firstDecayMs",
        "firePreset", "flashBrightness", "flashColor", "flashDurationMs", "flashLifetimeMs", "flowSpeed", "gapBrightness",
        "gapCount", "gapSpacing", "gapWidthPixels", "gradientDriftSpeed", "headColor", "headWidth", "holdMs", "hueSpeedCyclesPerSecond",
        "exhaleMs", "inhaleMs", "inhaleRatio", "kickBoost", "lifetimeRangeMs", "maxActiveStars", "maxBrightness",
        "maxEventsPerSecond",
        "maxFill", "minBrightness", "minDwellMs", "minFill", "minSeparationMs", "neonPalette", "noiseAmount", "offBrightness",
        "onBrightness", "palette", "particleColors", "particleCount", "particleWidth", "peakBrightnessRange", "periodMs",
        "periodSeconds", "preset", "pulseColor", "pulseTimingMs", "rainbowCycles", "releaseMs", "secondAttackMs", "secondDecayMs",
        "seed", "segmentWidths", "saturation", "scrollSpeed", "size", "softness", "spatialScale", "speed", "speedPixelsPerSecond",
        "stableHoldMaxMs", "stableHoldMinMs", "starColors", "stepsPerBeat", "tailDecay", "tailLength", "tempoFallbackBpm",
        "tensionRiseMs", "tensionFallMs", "trailHalfLifeMs", "transitionMs", "transitionSoftness", "turbulence", "waveSpeeds",
        "wavelengths", "whiteAccentProbability", "wipeDurationMs", "wrapOrBounce"
    };

    for (LPCSTR szLegacyEffect : aLegacyEffects)
    {
        if (strId == szLegacyEffect)
        {
            return FALSE;
        }
    }
    for (LPCSTR szParameter : aParameters)
    {
        if (strName == szParameter)
        {
            return TRUE;
        }
    }
    return FALSE;
}
