#include "Effects/LightingEffects.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Substitute a shared processor without starting the terminal or audio engine.
static CBaseAudioProcessor *g_lpSharedProcessor = nullptr;

CBaseAudioProcessor *CAudioProcessors::FindByType(_In_z_ LPCSTR szType) const noexcept
{
    return std::strcmp(szType, "TrebleStrobe") == 0 ? g_lpSharedProcessor : nullptr;
}

CTUiWindow::~CTUiWindow() noexcept = default;

INT CTUiWindow::GetWidth() const noexcept
{
    return 0;
}

INT CTUiWindow::GetHeight() const noexcept
{
    return 0;
}

HRESULT CTUiWindow::OnPostAttachEvent() noexcept
{
    return S_OK;
}

VOID CTUiWindow::OnPreDetachEvent() noexcept
{
}

VOID CTUiWindow::OnMouseEvent(_In_ CTUiWindowManager::MouseEvent_t &) noexcept
{
}

VOID CTUiWindow::OnReleaseCaptureEvent() noexcept
{
}

HRESULT CTUiWindow::ValidateAttachSize(_In_ INT, _In_ INT) const noexcept
{
    return S_OK;
}

ULONGLONG CBaseAudioProcessor::GetID() const noexcept
{
    return 0;
}

VOID CBaseAudioProcessor::TimerTick() noexcept
{
}

static void Check(bool bCondition, const char *szMessage)
{
    if (!bCondition)
    {
        std::fprintf(stderr, "%s\n", szMessage);
        std::exit(1);
    }
}

static CConfig::EffectReference Color(const char *szColor)
{
    return { "palette-crossfade", std::string("{\"palette\":[\"") + szColor +
             "\"],\"hueSpeedCyclesPerSecond\":0}" };
}

class CFakeSharedOutput : public CBaseAudioProcessor
{
public:
    LPCSTR GetType() const noexcept override
    {
        return "TrebleStrobe";
    }

    VOID FirstRender() noexcept override
    {
    }

    INT GetDefaultWidth() const noexcept override
    {
        return 1;
    }

    INT GetDefaultHeight() const noexcept override
    {
        return 1;
    }

    VOID Process(_In_ const CAudioAnalyzer::Frame_t &) noexcept override
    {
        nProcessCount++;
    }

    BOOL HasWhiteColor() const noexcept override
    {
        return TRUE;
    }

    USHORT GetWhiteColor() const noexcept override
    {
        return 12345;
    }

    BOOL HasUVColor() const noexcept override
    {
        return TRUE;
    }

    USHORT GetUVColor() const noexcept override
    {
        return 23456;
    }

    BOOL HasDimmer() const noexcept override
    {
        return TRUE;
    }

    USHORT GetDimmer() const noexcept override
    {
        return 32768;
    }

    BOOL HasPan() const noexcept override
    {
        return TRUE;
    }

    SHORT GetPan() const noexcept override
    {
        return -10000;
    }

    BOOL HasTilt() const noexcept override
    {
        return TRUE;
    }

    SHORT GetTilt() const noexcept override
    {
        return 12000;
    }

    BOOL HasStrobe() const noexcept override
    {
        return TRUE;
    }

    BOOL GetStrobe() const noexcept override
    {
        return TRUE;
    }

    int nProcessCount{ 0 };
};

int main()
{
    CAudioProcessors cProcessors;
    CAudioAnalyzer::Frame_t sFrame{};
    sFrame.fBlockTimeSec = 0.01f;
    CConfig::EffectSelection sSelection;
    sSelection.vecStacks = { { Color("#ff0000"), Color("#0000ff") } };
    CLightingEffectDirector cDirector;
    Check(SUCCEEDED(cDirector.Initialize(sSelection, cProcessors, 8, 1)), "group initialization failed");
    cDirector.Process(sFrame, 100);
    const auto &sFirst = cDirector.GetOutput();
    Check(sFirst.sColor.uRed == 65535 && sFirst.sColor.uBlue == 0, "first color provider did not win");
    Check(sFirst.uWhite == 0 && sFirst.uUV == 0 && sFirst.uDimmer == 65535 &&
          sFirst.sPan == 0 && sFirst.sTilt == 0 && !sFirst.bStrobe, "missing channel defaults differ");

    CLightingEffectDirector cIndependent;
    CConfig::EffectSelection sBlue;
    sBlue.vecStacks = { { Color("#0000ff") } };
    Check(SUCCEEDED(cIndependent.Initialize(sBlue, cProcessors, 8, 1)), "independent initialization failed");
    cIndependent.Process(sFrame, 100);
    Check(cIndependent.GetOutput().sColor.uBlue == 65535 && cDirector.GetOutput().sColor.uRed == 65535,
          "effect parameters or output state are shared");

    // Check crossfades between independently configured groups.
    CConfig::EffectSelection sRotation;
    sRotation.vecStacks = { { Color("#ff0000") }, { Color("#0000ff") } };
    sRotation.bRotationEnabled = TRUE;
    sRotation.ulMinDurationMs = sRotation.ulMaxDurationMs = 10;
    CLightingEffectDirector cRotation;
    Check(SUCCEEDED(cRotation.Initialize(sRotation, cProcessors, 8, 1)), "rotation initialization failed");
    cRotation.Process(sFrame, 100);
    cRotation.Process(sFrame, 110);
    cRotation.Process(sFrame, 285);
    const auto &sMid = cRotation.GetOutput();
    Check(sMid.sColor.uRed >= 32767 && sMid.sColor.uRed <= 32768 &&
          sMid.sColor.uBlue >= 32767 && sMid.sColor.uBlue <= 32768, "rotation midpoint differs");
    cRotation.Process(sFrame, 460);
    Check(cRotation.GetOutput().sColor.uBlue == 65535, "rotation did not reach target");

    CFakeSharedOutput cShared;
    CLightingEffect cWrapper;
    cWrapper.eType = CLightingEffect::EffectTrebleStrobe;
    cWrapper.lpSharedProcessor = &cShared;
    cWrapper.vecColors.resize(8);
    cWrapper.Process(sFrame);
    Check(cShared.nProcessCount == 0 && cWrapper.HasWhiteColor() && cWrapper.GetWhiteColor() == 12345 &&
          cWrapper.HasStrobe() && cWrapper.GetStrobe(), "shared output was processed or forwarded incorrectly");

    g_lpSharedProcessor = &cShared;
    CConfig::EffectSelection sMixed;
    sMixed.vecStacks = { { Color("#ff0000"), { "treble-strobe", "{}" } } };
    CLightingEffectDirector cMixed;
    Check(SUCCEEDED(cMixed.Initialize(sMixed, cProcessors, 8, 1)), "mixed group initialization failed");
    cMixed.Process(sFrame, 100);
    Check(cMixed.GetOutput().sColor.uRed == 65535 && cMixed.GetOutput().uWhite == 12345 &&
          cMixed.GetOutput().uUV == 23456 && cMixed.GetOutput().uDimmer == 32768 &&
          cMixed.GetOutput().sPan == -10000 && cMixed.GetOutput().sTilt == 12000 &&
          cMixed.GetOutput().bStrobe && cShared.nProcessCount == 0, "mixed group did not combine channels");

    CConfig::EffectSelection sMixedRotation;
    sMixedRotation.vecStacks = { { Color("#ff0000") }, { { "treble-strobe", "{}" } } };
    sMixedRotation.bRotationEnabled = TRUE;
    sMixedRotation.ulMinDurationMs = sMixedRotation.ulMaxDurationMs = 10;
    CLightingEffectDirector cMixedRotation;
    Check(SUCCEEDED(cMixedRotation.Initialize(sMixedRotation, cProcessors, 8, 1)), "mixed rotation initialization failed");
    cMixedRotation.Process(sFrame, 100);
    cMixedRotation.Process(sFrame, 110);
    cMixedRotation.Process(sFrame, 284);
    Check(!cMixedRotation.GetOutput().bStrobe, "strobe switched before transition midpoint");
    cMixedRotation.Process(sFrame, 285);
    Check(cMixedRotation.GetOutput().bStrobe && cMixedRotation.GetOutput().uWhite >= 6172 &&
          cMixedRotation.GetOutput().uWhite <= 6173 && cMixedRotation.GetOutput().uUV == 11728 &&
          cMixedRotation.GetOutput().uDimmer == 49151 && cMixedRotation.GetOutput().sPan == -5000 &&
          cMixedRotation.GetOutput().sTilt == 6000, "mixed channel transition differs at midpoint");
    cMixedRotation.Process(sFrame, 460);
    Check(!cMixedRotation.GetOutput().bHasColor && cMixedRotation.GetOutput().bHasWhite &&
          cMixedRotation.GetOutput().uWhite == 12345, "target channel availability differs at transition end");
    g_lpSharedProcessor = nullptr;

    CConfig::EffectSelection sUnavailable;
    sUnavailable.vecStacks = { { { "treble-strobe", "{}" } } };
    CLightingEffectDirector cUnavailable;
    Check(FAILED(cUnavailable.Initialize(sUnavailable, cProcessors, 8, 1)), "missing shared processor accepted");

    std::string strReason;
    Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("twinkling-stars",
          nlohmann::json::parse(R"({"starColors":["#123456","#aBcDeF"]})"), strReason)),
          "valid star color palette rejected");
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("twinkling-stars",
          nlohmann::json::parse(R"({"starColors":["#12345z"]})"), strReason)),
          "invalid palette color accepted");
    Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("color-wipe",
          nlohmann::json::parse(R"({"colorSelectionMode":"random"})"), strReason)),
          "color selection mode rejected as a color");

    // Exercise deterministic output for every non-shared effect and several strip lengths.
    SIZE_T nEffectCount = 0;
    const LPCSTR *lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    for (SIZE_T nEffect = 3; nEffect < nEffectCount; nEffect++)
    {
        for (SIZE_T nLength : { SIZE_T(1), SIZE_T(8), SIZE_T(64) })
        {
            CConfig::EffectSelection sEffect;
            sEffect.vecStacks = { { { lpszEffectIds[nEffect], "{}" } } };
            CLightingEffectDirector cFirst, cSecond;
            Check(SUCCEEDED(cFirst.Initialize(sEffect, cProcessors, nLength, 7)) &&
                  SUCCEEDED(cSecond.Initialize(sEffect, cProcessors, nLength, 7)), "effect initialization failed");
            std::vector<CBaseAudioProcessor::RGB> vecFirst(nLength), vecSecond(nLength);
            for (SIZE_T nFrame = 0; nFrame < 8; nFrame++)
            {
                sFrame.fBlockRms = nFrame < 2 ? 0.0f : 0.1f;
                sFrame.fLowEnergyNorm = static_cast<float>(nFrame) / 8.0f;
                sFrame.fMidEnergyNorm = 0.4f;
                sFrame.fHighEnergyNorm = 0.7f;
                sFrame.fOnsetStrength = nFrame == 3 ? 0.8f : 0.0f;
                cFirst.Process(sFrame, 100 + nFrame * 10);
                cSecond.Process(sFrame, 100 + nFrame * 10);
                cFirst.GetStripColors(vecFirst.data(), nLength);
                cSecond.GetStripColors(vecSecond.data(), nLength);
                for (SIZE_T n = 0; n < nLength; n++)
                {
                    Check(vecFirst[n].uRed == vecSecond[n].uRed && vecFirst[n].uGreen == vecSecond[n].uGreen &&
                          vecFirst[n].uBlue == vecSecond[n].uBlue, "effect output is not deterministic");
                }
            }
        }
    }
    std::puts("Lighting effects tests passed");
    return 0;
}
