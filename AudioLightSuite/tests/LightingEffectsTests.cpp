#include "Effects/LightingEffects.h"
#include "Effects/EffectPreviewWindow.h"
#include "TUI/TUiFrameWindow.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

// Substitute a shared processor without starting the terminal or audio engine.
static CBaseAudioProcessor *g_lpSharedProcessor = nullptr;
static CBaseAudioProcessor *g_lpSpectrumProcessor = nullptr;
static CBaseAudioProcessor *g_lpBandProcessor = nullptr;

ULONGLONG GetCurrentTimeMs()
{
    return 0;
}

VOID GuiTerminal::Control::PrintRegion(_In_opt_ GuiTerminal::RegionHandle, _In_z_ LPCWSTR, ...) noexcept
{
}

HRESULT CTUiFrameWindow::SetCaption(_In_opt_z_ LPCWSTR) noexcept
{
    return S_OK;
}

CBaseAudioProcessor *CAudioProcessors::FindByType(_In_z_ LPCSTR szType) const noexcept
{
    return std::strcmp(szType, "TrebleStrobe") == 0 ? g_lpSharedProcessor
           : std::strcmp(szType, "SpectrumColor") == 0 ? g_lpSpectrumProcessor
           : std::strcmp(szType, "BandSpectrum") == 0 ? g_lpBandProcessor : nullptr;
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

static void Check(_In_ bool bCondition, _In_z_ const char *szMessage)
{
    if (!bCondition)
    {
        std::fprintf(stderr, "%s\n", szMessage);
        std::exit(1);
    }
}

static CConfig::EffectReference Color(_In_z_ const char *szColor)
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
        m_nProcessCount++;
    }

    BOOL HasWhiteColor() const noexcept override
    {
        return TRUE;
    }

    USHORT GetWhiteColor() const noexcept override
    {
        return m_uWhite;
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

    int m_nProcessCount{ 0 };
    USHORT m_uWhite{ 12345 };
};

class CFakeSpectrumOutput : public CBaseAudioProcessor
{
public:
    LPCSTR GetType() const noexcept override
    {
        return "SpectrumColor";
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
        m_nProcessCount++;
    }
    BOOL HasRGBColor() const noexcept override
    {
        return TRUE;
    }
    RGB GetRGBColor() const noexcept override
    {
        return { 12345, 23456, 34567 };
    }
    BOOL GetSpectrumColorLevels(_Out_ float &fValue, _Out_ float &fWhite, _Out_ float &fMaster) const noexcept override
    {
        fValue = 1.0f;
        fWhite = 0.0f;
        fMaster = 1.0f;
        return TRUE;
    }
    int m_nProcessCount{ 0 };
};

class CFakeBandOutput : public CBaseAudioProcessor
{
public:
    LPCSTR GetType() const noexcept override
    {
        return "BandSpectrum";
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
        m_nProcessCount++;
    }
    BOOL HasRGBStripColors() const noexcept override
    {
        return TRUE;
    }
    VOID GetRGBStripColors(_Out_writes_(nColorCount) LPRGB lpsColors, _In_ SIZE_T nColorCount) const noexcept override
    {
        for (SIZE_T n = 0; n < nColorCount; n++)
        {
            lpsColors[n] = { 12345, 23456, 34567 };
        }
    }
    BOOL GetBandSpectrumLevels(_Out_writes_(CAudioAnalyzer::BAND_COUNT) float afLevels[]) const noexcept override
    {
        for (SIZE_T n = 0; n < CAudioAnalyzer::BAND_COUNT; n++)
        {
            afLevels[n] = m_afLevels[n];
        }
        return TRUE;
    }
    float m_afLevels[CAudioAnalyzer::BAND_COUNT]{};
    int m_nProcessCount{ 0 };
};

int main()
{
    CAudioProcessors cProcessors;
    CAudioAnalyzer::Frame_t sFrame{};
    sFrame.fBlockTimeSec = 0.01f;
    CFakeSpectrumOutput cSpectrum;
    g_lpSpectrumProcessor = &cSpectrum;
    CConfig::EffectSelection sSpectrumDefault;
    sSpectrumDefault.vecStacks = { { { "spectrum-color", "{}" } } };
    CLightingEffectDirector cSpectrumDefault;
    Check(SUCCEEDED(cSpectrumDefault.Initialize(sSpectrumDefault, cProcessors, 8, 1)), "default spectrum initialization failed");
    sFrame.ulSamplesCount = 480;
    cSpectrumDefault.Process(sFrame, 100);
    Check(cSpectrumDefault.GetOutput().sColor.uRed == 12345 && cSpectrumDefault.GetOutput().sColor.uBlue == 34567,
          "default spectrum no longer uses the shared output");

    CConfig::EffectSelection sSpectrumRed;
    CConfig::EffectSelection sSpectrumBlue;
    sSpectrumRed.vecStacks = { { { "spectrum-color", "{\"palette\":[\"#ff0000\"],\"hueSpeedCyclesPerSecond\":0}" } } };
    sSpectrumBlue.vecStacks = { { { "spectrum-color", "{\"palette\":[\"#0000ff\"],\"hueSpeedCyclesPerSecond\":0}" } } };
    CLightingEffectDirector cSpectrumRed, cSpectrumBlue;
    Check(SUCCEEDED(cSpectrumRed.Initialize(sSpectrumRed, cProcessors, 8, 1)) &&
          SUCCEEDED(cSpectrumBlue.Initialize(sSpectrumBlue, cProcessors, 8, 1)), "configured spectrum initialization failed");
    cSpectrumRed.Process(sFrame, 100);
    cSpectrumBlue.Process(sFrame, 100);
    Check(cSpectrumRed.GetOutput().sColor.uRed == 65535 && cSpectrumRed.GetOutput().sColor.uBlue == 0 &&
          cSpectrumBlue.GetOutput().sColor.uBlue == 65535 && cSpectrumBlue.GetOutput().sColor.uRed == 0 && cSpectrum.m_nProcessCount == 0,
          "spectrum palettes were not independent or reprocessed the shared producer");
    CEffectPreviewWindow cSpectrumPreview("spectrum-color");
    CConfig cSpectrumPreviewConfig;
    CConfig::Device sSpectrumDevice;
    CConfig::Lighting sSpectrumLighting;
    std::unique_ptr<CLightingEffectDirector> cSpectrumPreviewDirector;
    sSpectrumLighting.sEffects = sSpectrumBlue;
    sSpectrumDevice.vecLighting.push_back(sSpectrumLighting);
    cSpectrumPreviewConfig.m_vecDevices.push_back(sSpectrumDevice);
    Check(SUCCEEDED(cSpectrumPreview.PrepareConfiguration(cProcessors, cSpectrumPreviewConfig, 1, cSpectrumPreviewDirector)),
          "spectrum preview preparation failed");
    cSpectrumPreviewDirector->Process(sFrame, 100);
    Check(cSpectrumPreviewDirector->GetOutput().sColor.uBlue == 65535 && cSpectrumPreviewDirector->GetOutput().sColor.uRed == 0,
          "spectrum preview did not use configured parameters");
    CConfig::EffectSelection sSpectrumMoving;
    sSpectrumMoving.vecStacks = { { { "spectrum-color",
        "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"hueSpeedCyclesPerSecond\":1}" } } };
    CLightingEffectDirector cSpectrumMoving;
    Check(SUCCEEDED(cSpectrumMoving.Initialize(sSpectrumMoving, cProcessors, 8, 1)), "moving spectrum initialization failed");
    sFrame.fBlockTimeSec = 0.25f;
    cSpectrumMoving.Process(sFrame, 100);
    Check(cSpectrumMoving.GetOutput().sColor.uRed > 0 && cSpectrumMoving.GetOutput().sColor.uBlue > 0,
          "configured spectrum rotation did not advance through its palette");
    cSpectrumRed.Process(sFrame, 350);
    Check(cSpectrumRed.GetOutput().sColor.uRed == 65535 && cSpectrumRed.GetOutput().sColor.uBlue == 0,
          "zero spectrum speed did not hold its color");
    CConfig::EffectSelection sSpectrumRainbow;
    sSpectrumRainbow.vecStacks = { { { "spectrum-color", "{\"hueSpeedCyclesPerSecond\":-1}" } } };
    CLightingEffectDirector cSpectrumRainbow;
    Check(SUCCEEDED(cSpectrumRainbow.Initialize(sSpectrumRainbow, cProcessors, 8, 1)), "reverse spectrum initialization failed");
    cSpectrumRainbow.Process(sFrame, 100);
    Check(cSpectrumRainbow.GetOutput().sColor.uBlue == 65535 && cSpectrumRainbow.GetOutput().sColor.uRed > 0 &&
          cSpectrumRainbow.GetOutput().sColor.uGreen == 0, "reverse spectrum did not use the original rainbow");
    sFrame.fBlockTimeSec = 0.01f;
    std::string strSpectrumReason;
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("spectrum-color", nlohmann::json::parse(R"({"palette":[]})"),
                                                                    strSpectrumReason)) &&
          FAILED(CLightingEffectDirector::ValidateEffectParameters("spectrum-color",
                                                                    nlohmann::json::parse(R"({"hueSpeedCyclesPerSecond":"fast"})"),
                                                                    strSpectrumReason)),
          "invalid spectrum parameters were accepted");
    CFakeBandOutput cBand;
    for (float &fLevel : cBand.m_afLevels)
    {
        fLevel = 1.0f;
    }
    g_lpBandProcessor = &cBand;
    CConfig::EffectSelection sBandDefault;
    sBandDefault.vecStacks = { { { "band-spectrum", "{}" } } };
    CLightingEffectDirector cBandDefault;
    Check(SUCCEEDED(cBandDefault.Initialize(sBandDefault, cProcessors, 8, 1)), "default band initialization failed");
    cBandDefault.Process(sFrame, 100);
    Check(cBandDefault.GetOutput().sColor.uRed == 12345 && cBandDefault.GetOutput().sColor.uBlue == 34567,
          "default band spectrum did not use the shared output");
    CConfig::EffectSelection sBandPalette;
    sBandPalette.vecStacks = { { { "band-spectrum", "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"hueSpeedCyclesPerSecond\":0}" } } };
    CLightingEffectDirector cBandPalette;
    CBaseAudioProcessor::RGB aBandColors[8]{};
    Check(SUCCEEDED(cBandPalette.Initialize(sBandPalette, cProcessors, _countof(aBandColors), 1)), "band palette initialization failed");
    cBandPalette.Process(sFrame, 100);
    Check(cBandPalette.GetStripColors(aBandColors, _countof(aBandColors)) && aBandColors[0].uRed == 65535 &&
          aBandColors[0].uBlue == 0 && aBandColors[7].uRed == 0 && aBandColors[7].uBlue == 65535 && cBand.m_nProcessCount == 0,
          "band spectrum did not map the configured palette across the strip");
    cBand.m_afLevels[0] = 0.0f;
    cBandPalette.Process(sFrame, 110);
    Check(cBandPalette.GetStripColors(aBandColors, _countof(aBandColors)) && aBandColors[0].uRed == 0 && aBandColors[0].uBlue == 0,
          "band brightness did not follow the shared band level");
    cBand.m_afLevels[0] = 1.0f;
    sBandPalette.vecStacks = { { { "band-spectrum", "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"hueSpeedCyclesPerSecond\":1}" } } };
    CLightingEffectDirector cBandRotating;
    Check(SUCCEEDED(cBandRotating.Initialize(sBandPalette, cProcessors, 8, 1)), "rotating band initialization failed");
    sFrame.fBlockTimeSec = 0.25f;
    cBandRotating.Process(sFrame, 100);
    Check(cBandRotating.GetStripColors(aBandColors, _countof(aBandColors)) && aBandColors[0].uRed > 0 && aBandColors[0].uBlue > 0,
          "band palette rotation did not advance");
    sFrame.fBlockTimeSec = 0.01f;
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("band-spectrum", nlohmann::json::parse(R"({"palette":[]})"),
                                                                    strSpectrumReason)) &&
          FAILED(CLightingEffectDirector::ValidateEffectParameters("band-spectrum",
                                                                    nlohmann::json::parse(R"({"hueSpeedCyclesPerSecond":"fast"})"),
                                                                    strSpectrumReason)), "invalid band parameters were accepted");
    CEffectPreviewWindow cBandPreview("band-spectrum");
    CConfig cBandConfig;
    CConfig::Device sBandDevice;
    CConfig::Lighting sBandLighting;
    std::unique_ptr<CLightingEffectDirector> cBandPreviewDirector;
    CBaseAudioProcessor::RGB aBandPreviewColors[24]{};
    sBandLighting.sEffects = sBandPalette;
    sBandDevice.vecLighting.push_back(sBandLighting);
    cBandConfig.m_vecDevices.push_back(sBandDevice);
    Check(SUCCEEDED(cBandPreview.PrepareConfiguration(cProcessors, cBandConfig, 1, cBandPreviewDirector)),
          "band preview preparation failed");
    cBandPreviewDirector->Process(sFrame, 100);
    Check(cBandPreviewDirector->GetStripColors(aBandPreviewColors, _countof(aBandPreviewColors)) &&
          aBandPreviewColors[0].uRed > 60000 && aBandPreviewColors[0].uGreen == 0,
          "band preview did not use configured parameters");
    sFrame.ulSamplesCount = 0;
    CConfig::EffectSelection sTravelingWave;
    sTravelingWave.vecStacks = { { { "traveling-wave", "{}" } } };
    CLightingEffectDirector cTravelingWave;
    CBaseAudioProcessor::RGB aTravelingColors[8]{};
    Check(SUCCEEDED(cTravelingWave.Initialize(sTravelingWave, cProcessors, _countof(aTravelingColors), 1)),
          "traveling-wave initialization failed");
    cTravelingWave.Process(sFrame, 100);
    Check(cTravelingWave.GetStripColors(aTravelingColors, _countof(aTravelingColors)) != FALSE,
          "traveling-wave colors unavailable");
    for (const CBaseAudioProcessor::RGB &sColor : aTravelingColors)
    {
        Check(sColor.uRed >= sColor.uGreen && sColor.uGreen >= sColor.uBlue, "traveling-wave default is not fire-colored");
    }
    sTravelingWave.vecStacks = { { { "traveling-wave", "{\"palette\":[\"#0000ff\"]}" } } };
    CLightingEffectDirector cBlueWave;
    Check(SUCCEEDED(cBlueWave.Initialize(sTravelingWave, cProcessors, _countof(aTravelingColors), 1)),
          "traveling-wave override initialization failed");
    cBlueWave.Process(sFrame, 100);
    Check(cBlueWave.GetStripColors(aTravelingColors, _countof(aTravelingColors)) != FALSE &&
          aTravelingColors[0].uRed == 0 && aTravelingColors[0].uGreen == 0 && aTravelingColors[0].uBlue > 0,
          "traveling-wave palette override did not take precedence");
    CConfig::EffectSelection sSelection;
    sSelection.vecStacks = { { Color("#ff0000"), Color("#0000ff") } };
    CLightingEffectDirector cDirector;
    Check(SUCCEEDED(cDirector.Initialize(sSelection, cProcessors, 8, 1)), "group initialization failed");
    cDirector.Process(sFrame, 100);
    const CLightingEffectDirector::Output &sFirst = cDirector.GetOutput();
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

    // Preview configuration uses the first occurrence and creates fresh effect state for each load.
    CEffectPreviewWindow cPreview("palette-crossfade");
    CConfig cPreviewConfig;
    CConfig::Device sFirstDevice;
    CConfig::Device sSecondDevice;
    CConfig::Lighting sFirstLighting;
    CConfig::Lighting sSecondLighting;
    std::unique_ptr<CLightingEffectDirector> cPrepared;

    sFirstLighting.sEffects.vecStacks = { { Color("#ff0000") } };
    sSecondLighting.sEffects.vecStacks = { { Color("#0000ff") } };
    sFirstDevice.vecLighting.push_back(sFirstLighting);
    sSecondDevice.vecLighting.push_back(sSecondLighting);
    cPreviewConfig.m_vecDevices.push_back(sFirstDevice);
    cPreviewConfig.m_vecDevices.push_back(sSecondDevice);
    Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "preview preparation failed");
    cPrepared->Process(sFrame, 100);
    Check(cPrepared->GetOutput().sColor.uRed == 65535 && cPrepared->GetOutput().sColor.uBlue == 0,
          "preview did not use the first configured occurrence");
    cPreviewConfig.m_vecDevices.erase(cPreviewConfig.m_vecDevices.begin());
    Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "preview replacement failed");
    cPrepared->Process(sFrame, 100);
    Check(cPrepared->GetOutput().sColor.uBlue == 65535 && cPrepared->GetOutput().sColor.uRed == 0,
          "preview did not use replacement parameters");
    cPreviewConfig.m_vecDevices.clear();
    Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "default preview preparation failed");

    sFirstLighting.sEffects.vecStacks = { { { "palette-crossfade",
        "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"hueSpeedCyclesPerSecond\":1}" } } };
    sFirstDevice.vecLighting = { sFirstLighting };
    cPreviewConfig.m_vecDevices = { sFirstDevice };
    Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "animated preview preparation failed");
    cPrepared->Process(sFrame, 100);
    CBaseAudioProcessor::RGB sInitialPreview = cPrepared->GetOutput().sColor;
    for (SIZE_T n = 0; n < 25; n++)
    {
        cPrepared->Process(sFrame, 110 + n * 10);
    }
    Check(cPrepared->GetOutput().sColor.uRed != sInitialPreview.uRed || cPrepared->GetOutput().sColor.uBlue != sInitialPreview.uBlue,
          "animated preview did not advance");
    Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "preview reset preparation failed");
    cPrepared->Process(sFrame, 100);
    Check(cPrepared->GetOutput().sColor.uRed == sInitialPreview.uRed && cPrepared->GetOutput().sColor.uBlue == sInitialPreview.uBlue,
          "preview state was not reset");

    Check(SUCCEEDED(cPreview.Initialize(cProcessors, cPreviewConfig, 1)), "preview initialization failed");
    std::atomic<BOOL> bStopPreview{ FALSE };
    std::thread cPreviewThread([&]()
    {
        while (bStopPreview.load() == FALSE)
        {
            cPreview.Process(sFrame, 100);
        }
    });
    for (SIZE_T n = 0; n < 100; n++)
    {
        Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "concurrent preview preparation failed");
        cPreview.ApplyConfiguration(std::move(cPrepared));
    }
    bStopPreview.store(TRUE);
    cPreviewThread.join();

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
    const CLightingEffectDirector::Output &sMid = cRotation.GetOutput();
    Check(sMid.sColor.uRed >= 32767 && sMid.sColor.uRed <= 32768 &&
          sMid.sColor.uBlue >= 32767 && sMid.sColor.uBlue <= 32768, "rotation midpoint differs");
    cRotation.Process(sFrame, 460);
    Check(cRotation.GetOutput().sColor.uBlue == 65535, "rotation did not reach target");

    CFakeSharedOutput cShared;
    CLightingEffect cWrapper;
    cWrapper.m_eType = CLightingEffect::EffectTrebleStrobe;
    cWrapper.m_lpSharedProcessor = &cShared;
    cWrapper.m_vecColors.resize(8);
    cWrapper.Process(sFrame);
    Check(cShared.m_nProcessCount == 0 && cWrapper.HasWhiteColor() && cWrapper.GetWhiteColor() == 12345 &&
          cWrapper.HasStrobe() && cWrapper.GetStrobe(), "shared output was processed or forwarded incorrectly");

    g_lpSharedProcessor = &cShared;
    CConfig::EffectSelection sColoredStrobe;
    sColoredStrobe.vecStacks = { { { "treble-strobe", "{\"color\":\"#ff0000\"}" } } };
    CLightingEffectDirector cColoredStrobe;
    Check(SUCCEEDED(cColoredStrobe.Initialize(sColoredStrobe, cProcessors, 8, 1)), "colored strobe initialization failed");
    cColoredStrobe.Process(sFrame, 100);
    Check(cColoredStrobe.GetOutput().bHasColor && !cColoredStrobe.GetOutput().bHasWhite && cColoredStrobe.GetOutput().bStrobe &&
          cColoredStrobe.GetOutput().sColor.uRed >= 12344 && cColoredStrobe.GetOutput().sColor.uGreen == 0 &&
          cColoredStrobe.GetOutput().sColor.uBlue == 0 && cShared.m_nProcessCount == 0,
          "colored strobe did not preserve intensity and strobe without emitting white");
    CEffectPreviewWindow cStrobePreview("treble-strobe");
    CConfig cStrobeConfig;
    CConfig::Device sStrobeDevice;
    CConfig::Lighting sStrobeLighting;
    std::unique_ptr<CLightingEffectDirector> cStrobePreviewDirector;
    sStrobeLighting.sEffects = sColoredStrobe;
    sStrobeDevice.vecLighting.push_back(sStrobeLighting);
    cStrobeConfig.m_vecDevices.push_back(sStrobeDevice);
    Check(SUCCEEDED(cStrobePreview.PrepareConfiguration(cProcessors, cStrobeConfig, 1, cStrobePreviewDirector)),
          "strobe preview preparation failed");
    cStrobePreviewDirector->Process(sFrame, 100);
    Check(cStrobePreviewDirector->GetOutput().sColor.uRed >= 12344 && cStrobePreviewDirector->GetOutput().sColor.uGreen == 0,
          "strobe preview did not use the configured color");
    cShared.m_uWhite = 0;
    cColoredStrobe.Process(sFrame, 110);
    Check(cColoredStrobe.GetOutput().sColor.uRed == 0 && cColoredStrobe.GetOutput().sColor.uGreen == 0 &&
          cColoredStrobe.GetOutput().sColor.uBlue == 0, "colored strobe did not turn off with the shared intensity");
    cShared.m_uWhite = 12345;
    CConfig::EffectSelection sWhiteStrobe;
    sWhiteStrobe.vecStacks = { { { "treble-strobe", "{\"color\":\"#ffffff\"}" } } };
    CLightingEffectDirector cWhiteStrobe;
    Check(SUCCEEDED(cWhiteStrobe.Initialize(sWhiteStrobe, cProcessors, 8, 1)), "white strobe initialization failed");
    cWhiteStrobe.Process(sFrame, 100);
    Check(cWhiteStrobe.GetOutput().bHasWhite && cWhiteStrobe.GetOutput().uWhite == 12345 && cWhiteStrobe.GetOutput().bStrobe,
          "explicit white strobe did not preserve the white and strobe channels");
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("treble-strobe", nlohmann::json::parse(R"({"color":"red"})"),
                                                                    strSpectrumReason)), "invalid strobe color was accepted");
    CConfig::EffectSelection sMixed;
    sMixed.vecStacks = { { Color("#ff0000"), { "treble-strobe", "{}" } } };
    CLightingEffectDirector cMixed;
    Check(SUCCEEDED(cMixed.Initialize(sMixed, cProcessors, 8, 1)), "mixed group initialization failed");
    cMixed.Process(sFrame, 100);
    Check(cMixed.GetOutput().sColor.uRed == 65535 && cMixed.GetOutput().uWhite == 12345 &&
          cMixed.GetOutput().uUV == 23456 && cMixed.GetOutput().uDimmer == 32768 &&
          cMixed.GetOutput().sPan == -10000 && cMixed.GetOutput().sTilt == 12000 &&
          cMixed.GetOutput().bStrobe && cShared.m_nProcessCount == 0, "mixed group did not combine channels");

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
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("color-wipe",
          nlohmann::json::parse(R"({"colorSelectionMode":"random"})"), strReason)),
          "unsupported color selection mode accepted");
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("alternating-color-segments",
          nlohmann::json::parse(R"({"colors":["#ff0000"]})"), strReason)),
          "unused colors parameter accepted");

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
