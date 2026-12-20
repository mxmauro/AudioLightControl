#include "SpectrumColor.h"
#include <cstring>

// -----------------------------------------------------------------------------

VOID CSpectrumColorAudioProcessor::Initialize(_In_ Config &sConfig) noexcept
{
    m_sConfig = sConfig;
}

VOID CSpectrumColorAudioProcessor::Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept
{
    float fBlockTime;
    float fSubKickThumpRMS, fKickBassRMS, fMidBodyRMS, fHiHatsSparkleAirRMS;
    float fPowerRMS, fHiHatsSparkleAirPowerRMS;
    float fBaseR, fBaseG, fBaseB;
    float fPowerN, fValue, fGray, fR, fG, fB;
    float fOnset, fRand, fTwinkle, fWhite;
    float fSparkIn;
    BOOL bUsingMidBodyAsPower = FALSE;

    if (sFrame.ulSamplesCount == 0)
    {
        return;
    }

    fBlockTime = sFrame.fBlockTimeSec;

    fSubKickThumpRMS = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_SUB_KICK_THUMP_INDEX];
    fKickBassRMS = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_KICK_BASS_INDEX];
    fMidBodyRMS = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_MID_BODY_INDEX];
    fHiHatsSparkleAirRMS = sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_HI_HATS_SPARKLE_AIR_INDEX];
    fPowerRMS = 0.0f;

    if (m_fSubKickThumpValidityTimer > MATH_EPSILON)
    {
        fPowerRMS = m_fSubKickThumpDecayTimer / m_sConfig.fInitialDecayTimer;

        m_fSubKickThumpValidityTimer = MathHelpers::SubstractWithMin(m_fSubKickThumpValidityTimer, fBlockTime, 0.0f);
        m_fSubKickThumpDecayTimer = MathHelpers::SubstractWithMin(m_fSubKickThumpDecayTimer, fBlockTime, 0.0f);

        if (fSubKickThumpRMS >= m_sConfig.fSubKickThumpPowerThreshold)
        {
            fPowerRMS = 1.0f;
            m_fSubKickThumpValidityTimer = m_sConfig.fInitialValidityTimer;
            m_fSubKickThumpDecayTimer = m_sConfig.fInitialDecayTimer;
        }
    }
    else if (m_fKickBassValidityTimer > MATH_EPSILON)
    {
        fPowerRMS = m_fKickBassDecayTimer / m_sConfig.fInitialDecayTimer;

        m_fKickBassValidityTimer = MathHelpers::SubstractWithMin(m_fKickBassValidityTimer, fBlockTime, 0.0f);
        m_fKickBassDecayTimer = MathHelpers::SubstractWithMin(m_fKickBassDecayTimer, fBlockTime, 0.0f);

        if (fKickBassRMS >= m_sConfig.fKickBassPowerThreshold)
        {
            fPowerRMS = 1.0f;
            m_fKickBassValidityTimer = m_sConfig.fInitialValidityTimer;
            m_fKickBassDecayTimer = m_sConfig.fInitialDecayTimer;
        }
    }
    else
    {
        if (fSubKickThumpRMS >= m_sConfig.fSubKickThumpPowerThreshold)
        {
            fPowerRMS = 1.0f;
            m_fSubKickThumpValidityTimer = m_sConfig.fInitialValidityTimer;
            m_fSubKickThumpDecayTimer = m_sConfig.fInitialDecayTimer;
        }
        else if (fKickBassRMS >= m_sConfig.fKickBassPowerThreshold)
        {
            fPowerRMS = 1.0f;
            m_fKickBassValidityTimer = m_sConfig.fInitialValidityTimer;
            m_fKickBassDecayTimer = m_sConfig.fInitialDecayTimer;
        }
    }

    if (m_fSubKickThumpValidityTimer < MATH_EPSILON && m_fKickBassValidityTimer < MATH_EPSILON)
    {
        fPowerRMS = fMidBodyRMS;
        bUsingMidBodyAsPower = TRUE;
    }

    fHiHatsSparkleAirPowerRMS = 0.0f;
    if (m_fHiHatsSparkleAirValidityTimer > MATH_EPSILON)
    {
        fHiHatsSparkleAirPowerRMS = m_fHiHatsSparkleAirDecayTimer / m_sConfig.fInitialDecayTimer;

        m_fHiHatsSparkleAirValidityTimer = MathHelpers::SubstractWithMin(m_fHiHatsSparkleAirValidityTimer, fBlockTime, 0.0f);
        m_fHiHatsSparkleAirDecayTimer = MathHelpers::SubstractWithMin(m_fHiHatsSparkleAirDecayTimer, fBlockTime, 0.0f);

        if (bUsingMidBodyAsPower && fHiHatsSparkleAirRMS >= m_sConfig.fHiHatsSparkleAirPowerThreshold)
        {
            fHiHatsSparkleAirPowerRMS = 1.0f;
            m_fHiHatsSparkleAirValidityTimer = m_sConfig.fInitialValidityTimer;
            m_fHiHatsSparkleAirDecayTimer = m_sConfig.fInitialDecayTimer;
        }
    }
    else
    {
        if (bUsingMidBodyAsPower && fHiHatsSparkleAirRMS >= m_sConfig.fHiHatsSparkleAirPowerThreshold)
        {
            fHiHatsSparkleAirPowerRMS = 1.0f;
            m_fHiHatsSparkleAirValidityTimer = m_sConfig.fInitialValidityTimer;
            m_fHiHatsSparkleAirDecayTimer = m_sConfig.fInitialDecayTimer;
        }
    }

    // Update hue rotation; mid drives speed
    const float fSpeed = MathHelpers::Lerp(m_sConfig.fHueSpeedMin, m_sConfig.fHueSpeedMax, fMidBodyRMS);

    m_fLightsHuePhase += fSpeed * fBlockTime;
    m_fLightsHuePhase = MathHelpers::Frac(m_fLightsHuePhase);

    // Base color from rotating palette
    PaletteColor(m_fLightsHuePhase, fBaseR, fBaseG, fBaseB); // 0..1

    // Bass -> brightness (value) with gamma + clamp range
    fPowerN = MathHelpers::RemapClamp(fPowerRMS, m_sConfig.fPowerMin, m_sConfig.fPowerMax);

    fPowerN = powf(fPowerN, m_sConfig.fPowerGamma); // "gamma" shaping

    // Mid body slightly boosts brightness/saturation so the body feels alive
    fValue = MathHelpers::Clamp(fPowerN);
    // float fSatBoost = MathHelpers::Clamp(fMidBodyRMS * m_sConfig.fMidBodySaturationBoost);

    // Apply "saturation boost" by pulling color away from gray
    fGray = (fBaseR + fBaseG + fBaseB) * (1.0f / 3.0f);

    fBaseR = MathHelpers::Clamp(fGray + (fBaseR - fGray));
    fBaseG = MathHelpers::Clamp(fGray + (fBaseG - fGray));
    fBaseB = MathHelpers::Clamp(fGray + (fBaseB - fGray));

    fR = fBaseR * fValue;
    fG = fBaseG * fValue;
    fB = fBaseB * fValue;

    // Treble -> white sparks (fast, glittery)
    // Smooth treble a bit, then use "excess" as an onset measure
    m_fLightsHiHatsSparkleAirSmooth =
        m_fLightsHiHatsSparkleAirSmooth + (fHiHatsSparkleAirPowerRMS - m_fLightsHiHatsSparkleAirSmooth) * 0.12f;

    fOnset =
        (fHiHatsSparkleAirPowerRMS > m_fLightsHiHatsSparkleAirSmooth) ? fHiHatsSparkleAirPowerRMS - m_fLightsHiHatsSparkleAirSmooth : 0.0f;

    // Gate + gain
    fSparkIn = 0.0f;
    if (fHiHatsSparkleAirPowerRMS > m_sConfig.fSparkThreshold)
    {
        fSparkIn = MathHelpers::Clamp(fOnset * m_sConfig.fSparkGain);
    }

    // Add some randomness so it "sparks" instead of turning uniformly white
    // (random only matters when treble is present)
    fRand = NextRand();
    fTwinkle = MathHelpers::Clamp((fRand - 0.6f) * 2.5f); // mostly 0, sometimes >0
    fSparkIn = MathHelpers::Clamp(fSparkIn + fTwinkle * fHiHatsSparkleAirPowerRMS * 0.35f);

    // Attack/release for spark envelope
    if (fSparkIn > m_fLightsSpark)
    {
        m_fLightsSpark = m_fLightsSpark + (fSparkIn - m_fLightsSpark) * m_sConfig.fSparkAttack;
    }
    else
    {
        m_fLightsSpark = m_fLightsSpark + (fSparkIn - m_fLightsSpark) * m_sConfig.fSparkDecay;
    }

    m_fLightsSpark = MathHelpers::Clamp(m_fLightsSpark);

    fWhite = MathHelpers::Clamp(m_fLightsSpark * m_sConfig.fSparkWhiteMax);

    // Additive white overlay, then clamp
    fR = MathHelpers::Clamp(fR + fWhite);
    fG = MathHelpers::Clamp(fG + fWhite);
    fB = MathHelpers::Clamp(fB + fWhite);

    // Master
    fR = MathHelpers::Clamp(fR * m_sConfig.fMaster);
    fG = MathHelpers::Clamp(fG * m_sConfig.fMaster);
    fB = MathHelpers::Clamp(fB * m_sConfig.fMaster);

    // Convert to 8-bit
    {
        CRwMutex::CAutoExclusiveLock lock(m_cCurrentStateMutex);

        m_sCurrentState.sOutputRGB.r = (BYTE)(fR * 255.0f + 0.5f);
        m_sCurrentState.sOutputRGB.g = (BYTE)(fG * 255.0f + 0.5f);
        m_sCurrentState.sOutputRGB.b = (BYTE)(fB * 255.0f + 0.5f);

        m_sCurrentState.fSubKickThumpRMS = fSubKickThumpRMS;
        m_sCurrentState.fKickBassRMS = fKickBassRMS;
        m_sCurrentState.fMidBodyRMS = fMidBodyRMS;
        m_sCurrentState.fHiHatsSparkleAirRMS = fHiHatsSparkleAirRMS;
        m_sCurrentState.fPowerRMS = fPowerRMS;
        m_sCurrentState.fSubKickThumpValidityTimer = m_fSubKickThumpValidityTimer;
        m_sCurrentState.fSubKickThumpDecayTimer = m_fSubKickThumpDecayTimer;
        m_sCurrentState.fKickBassValidityTimer = m_fKickBassValidityTimer;
        m_sCurrentState.fKickBassDecayTimer = m_fKickBassDecayTimer;
        m_sCurrentState.fHuePhase = m_fLightsHuePhase;
        m_sCurrentState.fHueSpeed = fSpeed;
        m_sCurrentState.fBaseRed = fBaseR;
        m_sCurrentState.fBaseGreen = fBaseG;
        m_sCurrentState.fBaseBlue = fBaseB;
        m_sCurrentState.fValue = fValue;
        m_sCurrentState.fWhite = fWhite;
        m_sCurrentState.fMaster = m_sConfig.fMaster;
        m_sCurrentState.fHiHatsSparkleAirPowerRMS = fHiHatsSparkleAirPowerRMS;
        m_sCurrentState.fSparkSmooth = m_fLightsHiHatsSparkleAirSmooth;
        m_sCurrentState.fOnset = fOnset;
        m_sCurrentState.fSparkIn = fSparkIn;
        m_sCurrentState.fSpark = m_fLightsSpark;
        m_sCurrentState.fTwinkle = fTwinkle;
        m_sCurrentState.bUsingMidBodyAsPower = bUsingMidBodyAsPower;
    }
}

BOOL CSpectrumColorAudioProcessor::GetDiagnostics(_Out_writes_(24) float *lpfValues) const noexcept
{
    if (!lpfValues)
    {
        return FALSE;
    }
    CRwMutex::CAutoTrySharedLock lock(m_cCurrentStateMutex);

    if (!lock.Acquired())
    {
        return FALSE;
    }
    const CurrentState_t &sCurrentState = m_sCurrentState;
    const float aValues[24] = { sCurrentState.fSubKickThumpRMS,
                                sCurrentState.fKickBassRMS,
                                sCurrentState.fMidBodyRMS,
                                sCurrentState.fHiHatsSparkleAirRMS,
                                sCurrentState.fPowerRMS,
                                static_cast<float>(sCurrentState.bUsingMidBodyAsPower),
                                sCurrentState.fSubKickThumpValidityTimer,
                                sCurrentState.fSubKickThumpDecayTimer,
                                sCurrentState.fKickBassValidityTimer,
                                sCurrentState.fKickBassDecayTimer,
                                sCurrentState.fBaseRed,
                                sCurrentState.fBaseGreen,
                                sCurrentState.fBaseBlue,
                                sCurrentState.fHuePhase,
                                sCurrentState.fHueSpeed,
                                sCurrentState.fValue,
                                sCurrentState.fWhite,
                                sCurrentState.fHiHatsSparkleAirPowerRMS,
                                sCurrentState.fSparkSmooth,
                                sCurrentState.fOnset,
                                sCurrentState.fSparkIn,
                                sCurrentState.fSpark,
                                sCurrentState.fTwinkle,
                                sCurrentState.fMaster };
    memcpy(lpfValues, aValues, sizeof(aValues));
    return TRUE;
}

BOOL CSpectrumColorAudioProcessor::GetVisualization(_Out_writes_bytes_(72) BYTE *lpColors) const noexcept
{
    if (!lpColors)
    {
        return FALSE;
    }
    CRwMutex::CAutoTrySharedLock lock(m_cCurrentStateMutex);

    if (!lock.Acquired())
    {
        return FALSE;
    }
    for (SIZE_T n = 0; n < 24; n++)
    {
        lpColors[n * 3] = m_sCurrentState.sOutputRGB.r;
        lpColors[n * 3 + 1] = m_sCurrentState.sOutputRGB.g;
        lpColors[n * 3 + 2] = m_sCurrentState.sOutputRGB.b;
    }
    return TRUE;
}

// Rotating palette: red->yellow->green->cyan->blue->magenta->red
void CSpectrumColorAudioProcessor::PaletteColor(_In_ float t, _Out_ float &r, _Out_ float &g, _Out_ float &b) noexcept
{
    // 6 segments
    const float seg = t * 6.0f;
    int i;
    float f;

    // Anchor colors
    // 0: R(1,0,0)
    // 1: Y(1,1,0)
    // 2: G(0,1,0)
    // 3: C(0,1,1)
    // 4: B(0,0,1)
    // 5: M(1,0,1)
    // 6: R(1,0,0)
    float r0 = 0, g0 = 0, b0 = 0, r1 = 0, g1 = 0, b1 = 0;

    i = (int)seg;
    f = seg - (float)i;
    switch (i)
    {
    default:
    case 0:
        r0 = 1.0f;
        g0 = 0.0f;
        b0 = 0.0f;
        r1 = 1.0f;
        g1 = 1.0f;
        b1 = 0.0f;
        break;
    case 1:
        r0 = 1.0f;
        g0 = 1.0f;
        b0 = 0.0f;
        r1 = 0.0f;
        g1 = 1.0f;
        b1 = 0.0f;
        break;
    case 2:
        r0 = 0.0f;
        g0 = 1.0f;
        b0 = 0.0f;
        r1 = 0.0f;
        g1 = 1.0f;
        b1 = 1.0f;
        break;
    case 3:
        r0 = 0.0f;
        g0 = 1.0f;
        b0 = 1.0f;
        r1 = 0.0f;
        g1 = 0.0f;
        b1 = 1.0f;
        break;
    case 4:
        r0 = 0.0f;
        g0 = 0.0f;
        b0 = 1.0f;
        r1 = 1.0f;
        g1 = 0.0f;
        b1 = 1.0f;
        break;
    case 5:
        r0 = 1.0f;
        g0 = 0.0f;
        b0 = 1.0f;
        r1 = 1.0f;
        g1 = 0.0f;
        b1 = 0.0f;
        break;
    }

    r = MathHelpers::Clamp(MathHelpers::Lerp(r0, r1, f));
    g = MathHelpers::Clamp(MathHelpers::Lerp(g0, g1, f));
    b = MathHelpers::Clamp(MathHelpers::Lerp(b0, b1, f));
}

float CSpectrumColorAudioProcessor::NextRand() noexcept
{
    // xorshift32
    UINT32 x, v;

    x = m_ulRng;
    x ^= (x << 13);
    x ^= (x >> 17);
    x ^= (x << 5);
    m_ulRng = x;

    // Convert top 24 bits to [0,1)
    v = (x >> 8) & 0x00FFFFFFu;

    return (float)v * (1.0f / 16777216.0f);
}
