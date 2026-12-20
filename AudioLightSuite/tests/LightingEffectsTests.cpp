#include "Effects/LightingEffects.h"
#include "Effects/EffectPreview.h"
#include "EffectBuilder/EffectBuilderModel.h"
#include "Utils/ReaderWriterLock.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

// Substitute a shared processor without starting the terminal or audio engine.
static CBaseAudioProcessor *g_lpSharedProcessor = nullptr;

ULONGLONG GetCurrentTimeMs()
{
    return 0;
}

CBaseAudioProcessor *CAudioProcessors::FindByType(_In_z_ LPCSTR szType) const noexcept
{
    return std::strcmp(szType, "TrebleStrobe") == 0    ? g_lpSharedProcessor
                                                       : nullptr;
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
    return { "palette-crossfade", std::string("{\"palette\":[\"") + szColor + "\"]}" };
}

class CFakeSharedOutput : public CBaseAudioProcessor
{
public:
    LPCSTR GetType() const noexcept override
    {
        return "TrebleStrobe";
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

int main()
{
    {
        CReaderWriterMutex cMutex;
        std::atomic<BOOL> bAcquired{ TRUE };
        {
            CReaderWriterMutex::CAutoExclusiveLock lock(cMutex);
            std::thread cReader([&]()
            {
                CReaderWriterMutex::CAutoTryExclusiveLock cTry(cMutex);

                bAcquired.store(cTry.Acquired());
            });
            cReader.join();
        }
        Check(!bAcquired.load(), "preview try-lock blocked or acquired while the lock was held");
        CReaderWriterMutex::CAutoTryExclusiveLock cTry(cMutex);

        Check(cTry.Acquired(), "preview try-lock did not acquire the released lock");
    }
    CAudioProcessors cProcessors;
    CAudioAnalyzer::Frame_t sFrame{};

    sFrame.fBlockTimeSec = 0.01f;
    sFrame.fBandRmsNorm[CAudioAnalyzer::BAND_MID_BODY_INDEX] = 0.95f;
    CConfig::EffectSelection sSpectrumDefault;

    sSpectrumDefault.vecStacks = { { { "spectrum-color", "{}" } } };
    CLightingEffectDirector cSpectrumDefault;

    Check(SUCCEEDED(cSpectrumDefault.Initialize(sSpectrumDefault, cProcessors, 8, 1)), "default spectrum initialization failed");
    sFrame.ulSamplesCount = 480;
    cSpectrumDefault.Process(sFrame, 100);
    Check(cSpectrumDefault.GetOutput().sColor.uRed > 0 && cSpectrumDefault.GetOutput().sColor.uBlue == 0,
          "default spectrum did not use the supplied frame");

    CConfig::EffectSelection sSpectrumRed;
    CConfig::EffectSelection sSpectrumBlue;

    sSpectrumRed.vecStacks = { { { "spectrum-color", "{\"palette\":[\"#ff0000\"],\"direction\":\"stopped\"}" } } };
    sSpectrumBlue.vecStacks = { { { "spectrum-color", "{\"palette\":[\"#0000ff\"],\"direction\":\"stopped\"}" } } };
    CLightingEffectDirector cSpectrumRed, cSpectrumBlue;
    Check(SUCCEEDED(cSpectrumRed.Initialize(sSpectrumRed, cProcessors, 8, 1)) &&
              SUCCEEDED(cSpectrumBlue.Initialize(sSpectrumBlue, cProcessors, 8, 1)),
          "configured spectrum initialization failed");
    cSpectrumRed.Process(sFrame, 100);
    cSpectrumBlue.Process(sFrame, 100);
    Check(cSpectrumRed.GetOutput().sColor.uRed == 65535 && cSpectrumRed.GetOutput().sColor.uBlue == 0 &&
              cSpectrumBlue.GetOutput().sColor.uBlue == 65535 && cSpectrumBlue.GetOutput().sColor.uRed == 0,
          "spectrum palettes were not independent or reprocessed the shared producer");
    {
        CLightingEffectDirector cSource, cAdopted;
        CAudioAnalyzer::Frame_t sTransient = sFrame;
        CBaseAudioProcessor::RGB aOriginal[8]{}, aAdopted[8]{};

        sTransient.fBandRmsNorm[CAudioAnalyzer::BAND_HI_HATS_SPARKLE_AIR_INDEX] = 1.0f;
        Check(SUCCEEDED(cSource.Initialize(sSpectrumRed, cProcessors, _countof(aOriginal), 1)),
              "spectrum state source initialization failed");
        cSource.Process(sTransient, 110);
        Check(SUCCEEDED(cAdopted.Initialize(sSpectrumRed, cProcessors, _countof(aAdopted), 1)) &&
                  cAdopted.AdoptPlaybackState(cSource),
              "spectrum state adoption failed");
        sTransient.fBandRmsNorm[CAudioAnalyzer::BAND_HI_HATS_SPARKLE_AIR_INDEX] = 0.0f;
        cSource.Process(sTransient, 120);
        cAdopted.Process(sTransient, 120);
        Check(cSource.GetStripColors(aOriginal, _countof(aOriginal)) &&
                  cAdopted.GetStripColors(aAdopted, _countof(aAdopted)) &&
                  memcmp(aOriginal, aAdopted, sizeof(aOriginal)) == 0,
              "spectrum state adoption changed the next frame");
    }
    CEffectPreview cSpectrumPreview("spectrum-color");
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
    cSpectrumPreview.ApplyConfiguration(std::move(cSpectrumPreviewDirector));
    cSpectrumPreview.Process(sFrame, 100);
    BYTE auPreview[72]{};

    Check(cSpectrumPreview.GetVisualization(auPreview) && auPreview[0] == 0 && auPreview[2] == 255 &&
              std::strcmp(cSpectrumPreview.GetEffectId(), "spectrum-color") == 0,
          "effect visualization snapshot is incorrect");
    CConfig::EffectSelection sSpectrumMoving;

    sSpectrumMoving.vecStacks = { { { "spectrum-color", "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"hueCycleMs\":1000}" } } };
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

    sSpectrumRainbow.vecStacks = { { { "spectrum-color", "{\"direction\":\"reverse\"}" } } };
    CLightingEffectDirector cSpectrumRainbow;

    Check(SUCCEEDED(cSpectrumRainbow.Initialize(sSpectrumRainbow, cProcessors, 8, 1)), "reverse spectrum initialization failed");
    cSpectrumRainbow.Process(sFrame, 100);
    Check(cSpectrumRainbow.GetOutput().sColor.uBlue == 65535 && cSpectrumRainbow.GetOutput().sColor.uRed > 0 &&
              cSpectrumRainbow.GetOutput().sColor.uGreen == 0,
          "reverse spectrum did not use the original rainbow");
    sFrame.fBlockTimeSec = 0.01f;
    std::string strSpectrumReason;

    Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("spectrum-color",
              nlohmann::json::parse(R"({"hueSpeedCyclesPerSecond":"ignored","direction":"automatic","hueCycleMs":1000})"),
              strSpectrumReason)) &&
              SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("band-spectrum",
                  nlohmann::json::parse(R"({"hueCycleMs":600000,"direction":"stopped"})"), strSpectrumReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("band-spectrum", nlohmann::json::parse(R"({"hueCycleMs":600001})"),
                                                                       strSpectrumReason)),
          "hue cycle parameter validation differs from the supported schema");
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("spectrum-color", nlohmann::json::parse(R"({"palette":[]})"),
                                                                   strSpectrumReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("spectrum-color", nlohmann::json::parse(R"({"hueCycleMs":99})"),
                                                                       strSpectrumReason)),
          "invalid spectrum parameters were accepted");
    for (float &fLevel : sFrame.fBandRmsNorm)
    {
        fLevel = 1.0f;
    }
    {
        CLightingEffect cRight, cLeft;
        CAudioAnalyzer::Frame_t sMotion = sFrame;

        cRight.m_eType = cLeft.m_eType = CLightingEffect::EffectBandSpectrum;
        cRight.m_vecColors.resize(4);
        cLeft.m_vecColors.resize(4);
        cRight.CacheParameters(nlohmann::json::parse(
            R"({"palette":["#ff0000","#00ff00","#0000ff","#ffffff"],"hueCycleMs":1000,"direction":"forward"})"));
        cLeft.CacheParameters(nlohmann::json::parse(
            R"({"palette":["#ff0000","#00ff00","#0000ff","#ffffff"],"hueCycleMs":1000,"direction":"reverse"})"));
        sMotion.fBlockTimeSec = 0.25f;
        cRight.Process(sMotion);
        cLeft.Process(sMotion);
        Check(cRight.m_vecColors[1].uRed > 60000 && cRight.m_vecColors[1].uGreen < 5000 && cRight.m_vecColors[1].uBlue < 5000 &&
                  cLeft.m_vecColors[1].uBlue > 60000 && cLeft.m_vecColors[1].uRed < 5000 && cLeft.m_vecColors[1].uGreen < 5000,
              "band spectrum direction did not move colors right for forward and left for reverse");
    }
    {
        CLightingEffect cForward, cReverse, cStopped, cAutomatic, cLegacy;
        CAudioAnalyzer::Frame_t sHueFrame = sFrame;

        sHueFrame.fBlockTimeSec = 0.25f;
        cForward.m_eType = cReverse.m_eType = cStopped.m_eType = CLightingEffect::EffectBandSpectrum;
        cForward.m_vecColors.resize(8);
        cReverse.m_vecColors.resize(8);
        cStopped.m_vecColors.resize(8);
        cForward.CacheParameters(nlohmann::json::object());
        cReverse.CacheParameters(nlohmann::json::parse(R"({"direction":"reverse"})"));
        cStopped.CacheParameters(nlohmann::json::parse(R"({"direction":"stopped"})"));
        cForward.Process(sHueFrame);
        cReverse.Process(sHueFrame);
        cStopped.Process(sHueFrame);
        Check(fabsf(cForward.m_fStateC - 0.75f) < 0.0001f && fabsf(cReverse.m_fStateC - 0.25f) < 0.0001f && cStopped.m_fStateC == 0.0f,
              "band hue direction or default cycle duration is incorrect");
        cAutomatic.m_eType = cLegacy.m_eType = CLightingEffect::EffectSpectrumColor;
        cAutomatic.m_vecColors.resize(1);
        cLegacy.m_vecColors.resize(1);
        cAutomatic.CacheParameters(nlohmann::json::parse(R"({"palette":["#ff0000"],"direction":"automatic"})"));
        cLegacy.CacheParameters(nlohmann::json::parse(R"({"palette":["#ff0000"],"hueSpeedCyclesPerSecond":-10})"));
        cAutomatic.Process(sHueFrame);
        cLegacy.Process(sHueFrame);
        Check(cAutomatic.m_fStateC > 0.0f && cAutomatic.m_fStateC == cLegacy.m_fStateC,
              "automatic spectrum speed changed or legacy hue speed was used");
    }
    CConfig::EffectSelection sBandDefault;

    sBandDefault.vecStacks = { { { "band-spectrum", "{}" } } };
    CLightingEffectDirector cBandDefault;

    Check(SUCCEEDED(cBandDefault.Initialize(sBandDefault, cProcessors, 8, 1)), "default band initialization failed");
    cBandDefault.Process(sFrame, 100);
    Check(cBandDefault.GetOutput().sColor.uRed != 12345, "default band spectrum did not rotate its colors");
    sFrame.fBandRmsNorm[0] = 0.0f;
    cBandDefault.Process(sFrame, 110);
    CBaseAudioProcessor::RGB aDefaultBandColors[8]{};

    Check(cBandDefault.GetStripColors(aDefaultBandColors, _countof(aDefaultBandColors)) && aDefaultBandColors[0].uRed == 0 &&
              aDefaultBandColors[0].uGreen == 0 && aDefaultBandColors[0].uBlue == 0,
          "default band preview did not reflect silent input");
    sFrame.fBandRmsNorm[0] = 1.0f;
    cBandDefault.Process(sFrame, 120);
    Check(cBandDefault.GetOutput().sColor.uRed > 0,
          "default band preview did not follow updated frame levels");
    CConfig::EffectSelection sBandPalette;

    sBandPalette.vecStacks = { { { "band-spectrum", "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"direction\":\"stopped\"}" } } };
    CLightingEffectDirector cBandPalette;
    CBaseAudioProcessor::RGB aBandColors[8]{};

    Check(SUCCEEDED(cBandPalette.Initialize(sBandPalette, cProcessors, _countof(aBandColors), 1)), "band palette initialization failed");
    cBandPalette.Process(sFrame, 100);
    Check(cBandPalette.GetStripColors(aBandColors, _countof(aBandColors)) && aBandColors[0].uRed == 65535 && aBandColors[0].uBlue == 0 &&
              aBandColors[7].uRed == 0 && aBandColors[7].uBlue == 65535,
          "band spectrum did not map the configured palette across the strip");
    {
        CAudioAnalyzer::Frame_t sIdle{};
        CBaseAudioProcessor::RGB aBeforeIdle[8]{};

        memcpy(aBeforeIdle, aBandColors, sizeof(aBeforeIdle));
        cBandPalette.Process(sIdle, 105);
        Check(cBandPalette.GetStripColors(aBandColors, _countof(aBandColors)) &&
                  memcmp(aBeforeIdle, aBandColors, sizeof(aBeforeIdle)) == 0,
              "band spectrum did not retain its levels on an idle frame");
    }
    sFrame.fBandRmsNorm[0] = 0.0f;
    cBandPalette.Process(sFrame, 110);
    Check(cBandPalette.GetStripColors(aBandColors, _countof(aBandColors)) && aBandColors[0].uRed == 0 && aBandColors[0].uBlue == 0,
          "band brightness did not follow the frame band level");
    sFrame.fBandRmsNorm[0] = 1.0f;
    sBandPalette.vecStacks = { { { "band-spectrum", "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"hueCycleMs\":1000}" } } };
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
                                                                       nlohmann::json::parse(R"({"direction":"automatic"})"),
                                                                       strSpectrumReason)),
          "invalid band parameters were accepted");
    {
        CLightingEffect cForward, cReverse, cSingle;
        CAudioAnalyzer::Frame_t sSilentFrame{};
        const nlohmann::json jParameters = nlohmann::json::parse(
            R"({"palette":["#ff0000","#00ff00","#0000ff","#ffffff"],"colorCycleSeconds":0.5,"transitionMs":500})");
        nlohmann::json jReverse = jParameters;

        jReverse["direction"] = "reverse";
        cForward.m_eType = cReverse.m_eType = cSingle.m_eType = CLightingEffect::EffectBandCrossfade;
        cForward.m_vecColors.resize(CAudioAnalyzer::BAND_COUNT);
        cReverse.m_vecColors.resize(CAudioAnalyzer::BAND_COUNT);
        cSingle.m_vecColors.resize(1);
        cForward.CacheParameters(jParameters);
        cReverse.CacheParameters(jReverse);
        cSingle.CacheParameters(jParameters);
        cForward.Process(sSilentFrame);
        cReverse.Process(sSilentFrame);
        cSingle.Process(sSilentFrame);
        Check(cForward.m_vecColors.front().uRed == 65535 && cForward.m_vecColors.back().uRed == 65535 &&
                  cForward.m_vecColors.back().uGreen == 65535 && cForward.m_vecColors.back().uBlue == 65535 &&
                  cSingle.m_vecColors.front().uRed == 65535,
              "band crossfade did not distribute the palette across the strip during silence");
        cForward.m_fElapsedSec = 0.25f;
        cForward.Process(sSilentFrame);
        Check(cForward.m_vecColors.front().uRed == 65535 && cForward.m_vecColors.front().uGreen == 0,
              "band crossfade did not hold its initial arrangement");
        cForward.m_fElapsedSec = cReverse.m_fElapsedSec = 0.75f;
        cForward.Process(sSilentFrame);
        cReverse.Process(sSilentFrame);
        Check(cReverse.m_vecColors.front().uRed > 0 && cReverse.m_vecColors.front().uGreen > 0 &&
                  cReverse.m_vecColors.front().uBlue == 0 && cForward.m_vecColors.front().uRed == 65535 &&
                  cForward.m_vecColors.front().uGreen > 0 && cForward.m_vecColors.front().uBlue > 0 &&
                  cReverse.m_vecColors.back().uRed == 65535 && cReverse.m_vecColors.back().uGreen > 0 &&
                  cReverse.m_vecColors.back().uGreen < 65535,
              "band crossfade did not blend in the requested direction");
        cForward.m_fElapsedSec = cReverse.m_fElapsedSec = 1.0f;
        cForward.Process(sSilentFrame);
        cReverse.Process(sSilentFrame);
        Check(cReverse.m_vecColors.front().uGreen == 65535 && cReverse.m_vecColors.front().uRed == 0 &&
                  cForward.m_vecColors.front().uRed == 65535 && cForward.m_vecColors.front().uBlue == 65535,
              "band crossfade did not advance by one palette color");
        cSingle.CacheParameters(nlohmann::json::parse(R"({"palette":["#ff0000"],"brightness":50})"));
        cSingle.Process(sSilentFrame);
        Check(cSingle.m_vecColors.front().uRed >= 32767 && cSingle.m_vecColors.front().uRed <= 32768 &&
                  cSingle.m_vecColors.front().uGreen == 0,
              "band crossfade did not apply brightness to a single-color palette");
        Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("band-crossfade", jReverse, strSpectrumReason)) &&
                  SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("band-crossfade",
                      nlohmann::json::parse(R"({"solid":true,"transitionMs":0})"), strSpectrumReason)) &&
                  FAILED(CLightingEffectDirector::ValidateEffectParameters("band-crossfade",
                      nlohmann::json::parse(R"({"solid":"true"})"), strSpectrumReason)) &&
                  FAILED(CLightingEffectDirector::ValidateEffectParameters("band-crossfade",
                      nlohmann::json::parse(R"({"transitionMs":150})"), strSpectrumReason)) &&
                  FAILED(CLightingEffectDirector::ValidateEffectParameters("band-crossfade",
                      nlohmann::json::parse(R"({"direction":"stopped"})"), strSpectrumReason)) &&
                  FAILED(CLightingEffectDirector::ValidateEffectParameters("band-crossfade",
                      nlohmann::json::parse(R"({"palette":[]})"), strSpectrumReason)),
              "band crossfade parameter validation is incorrect");
    }
    {
        CConfig::EffectSelection sSelection;
        CConfig sConfig;
        CConfig::Device sDevice;
        CConfig::Lighting sLighting;
        CEffectPreview cPreview("band-crossfade");
        BYTE auColors[72]{};
        CAudioAnalyzer::Frame_t sIdle{};

        sSelection.vecStacks = { { { "band-crossfade",
            R"({"palette":["#ff0000","#00ff00","#0000ff"],"colorCycleSeconds":0.5,"transitionMs":500})" } } };
        sLighting.sEffects = sSelection;
        sDevice.vecLighting.push_back(sLighting);
        sConfig.m_vecDevices.push_back(sDevice);
        Check(SUCCEEDED(cPreview.Initialize(cProcessors, sConfig, 1)), "band crossfade preview initialization failed");
        cPreview.Process(CAudioAnalyzer::Frame_t{}, 100);
        Check(cPreview.GetVisualization(auColors) && auColors[0] == 255 && auColors[1] == 0 && auColors[2] == 0 &&
                  auColors[69] == 0 && auColors[70] == 0 && auColors[71] == 255,
              "band crossfade preview did not show the configured palette without audio");
        sIdle.fBlockTimeSec = 0.1f;
        for (SIZE_T n = 0; n < 10; n++)
        {
            cPreview.Process(sIdle, 200 + n * 100);
        }
        Check(cPreview.GetVisualization(auColors) && auColors[0] == 0 && auColors[1] == 0 && auColors[2] == 255,
              "band crossfade preview did not advance during silence");
    }
    {
        for (CLightingEffect::Effect eType : { CLightingEffect::EffectPaletteCrossfade, CLightingEffect::EffectBandCrossfade })
        {
            CLightingEffect cDefault, cInstant;
            CAudioAnalyzer::Frame_t sSilentFrame{};

            cDefault.m_eType = cInstant.m_eType = eType;
            cDefault.m_vecColors.resize(1);
            cInstant.m_vecColors.resize(1);
            cDefault.CacheParameters(nlohmann::json::parse(R"({"palette":["#ff0000","#00ff00"]})"));
            cInstant.CacheParameters(nlohmann::json::parse(
                R"({"palette":["#ff0000","#00ff00"],"colorCycleSeconds":0.5,"transitionMs":0})"));
            cDefault.m_fElapsedSec = 0.999f;
            cDefault.Process(sSilentFrame);
            Check(cDefault.m_vecColors[0].uRed == 65535 && cDefault.m_vecColors[0].uGreen == 0,
                  "default crossfade hold is not 1000 ms");
            cDefault.m_fElapsedSec = 1.1f;
            cDefault.Process(sSilentFrame);
            Check(cDefault.m_vecColors[0].uRed > 0 && cDefault.m_vecColors[0].uGreen > 0,
                  "default crossfade transition did not start after the hold");
            cDefault.m_fElapsedSec = 1.201f;
            cDefault.Process(sSilentFrame);
            Check(cDefault.m_vecColors[0].uRed == 0 && cDefault.m_vecColors[0].uGreen == 65535,
                  "default crossfade transition is not 200 ms");
            cInstant.m_fElapsedSec = 0.499f;
            cInstant.Process(sSilentFrame);
            Check(cInstant.m_vecColors[0].uRed == 65535 && cInstant.m_vecColors[0].uGreen == 0,
                  "instant crossfade changed before the hold ended");
            cInstant.m_fElapsedSec = 0.5f;
            cInstant.Process(sSilentFrame);
            Check(cInstant.m_vecColors[0].uRed == 0 && cInstant.m_vecColors[0].uGreen == 65535,
                  "zero transition did not switch immediately");
        }
    }
    {
        CLightingEffect cSolid;
        CAudioAnalyzer::Frame_t sSilentFrame{};

        cSolid.m_eType = CLightingEffect::EffectBandCrossfade;
        cSolid.m_vecColors.resize(8);
        cSolid.CacheParameters(nlohmann::json::parse(
            R"({"palette":["#ff0000","#00ff00","#0000ff","#ffffff"],"solid":true,"colorCycleSeconds":0.5,"transitionMs":500})"));
        cSolid.Process(sSilentFrame);
        Check(cSolid.m_vecColors[0].uRed == 65535 && cSolid.m_vecColors[1].uRed == 65535 &&
                  cSolid.m_vecColors[2].uGreen == 65535 && cSolid.m_vecColors[3].uGreen == 65535 &&
                  cSolid.m_vecColors[4].uBlue == 65535 && cSolid.m_vecColors[5].uBlue == 65535,
              "solid band crossfade did not produce uniform color bars");
        cSolid.m_fElapsedSec = 0.75f;
        cSolid.Process(sSilentFrame);
        Check(cSolid.m_vecColors[0].uRed > 0 && cSolid.m_vecColors[0].uGreen > 0 &&
                  cSolid.m_vecColors[0].uRed == cSolid.m_vecColors[1].uRed &&
                  cSolid.m_vecColors[0].uGreen == cSolid.m_vecColors[1].uGreen,
              "solid bars did not crossfade together");
    }
    {
        CLightingEffect cRight, cLeft;
        CAudioAnalyzer::Frame_t sIdle{};

        cRight.m_eType = cLeft.m_eType = CLightingEffect::EffectBandCrossfade;
        cRight.m_vecColors.resize(8);
        cLeft.m_vecColors.resize(8);
        cRight.CacheParameters(nlohmann::json::parse(
            R"({"palette":["#ff0000","#00ff00","#0000ff","#ffffff"],"solid":true,"colorCycleSeconds":0.5,"transitionMs":0})"));
        cLeft.CacheParameters(nlohmann::json::parse(
            R"({"palette":["#ff0000","#00ff00","#0000ff","#ffffff"],"solid":true,"colorCycleSeconds":0.5,)"
            R"("transitionMs":0,"direction":"reverse"})"));
        cRight.m_fElapsedSec = cLeft.m_fElapsedSec = 0.5f;
        cRight.Process(sIdle);
        cLeft.Process(sIdle);
        Check(cRight.m_vecColors[2].uRed == 65535 && cRight.m_vecColors[2].uGreen == 0 && cRight.m_vecColors[2].uBlue == 0 &&
                  cLeft.m_vecColors[2].uRed == 0 && cLeft.m_vecColors[2].uGreen == 0 && cLeft.m_vecColors[2].uBlue == 65535,
              "band crossfade direction did not move colors right for forward and left for reverse");
    }
    {
        CConfig::EffectSelection sFull, sHalf, sDifferent;
        CLightingEffectDirector cFull, cHalf, cDifferent;
        CAudioAnalyzer::Frame_t sIdle{};
        CBaseAudioProcessor::RGB aBefore[8]{}, aAfter[8]{}, aExpected[8]{};

        sFull.vecStacks = { { { "band-crossfade", R"({"palette":["#ff0000","#00ff00"],"colorCycleSeconds":0.5})" } } };
        sHalf.vecStacks = { { { "band-crossfade", R"({"palette":["#ff0000","#00ff00"],"colorCycleSeconds":0.5,"brightness":50})" } } };
        sDifferent.vecStacks = { { { "palette-crossfade", "{}" } } };
        Check(SUCCEEDED(cFull.Initialize(sFull, cProcessors, _countof(aBefore), 1)) &&
                  SUCCEEDED(cHalf.Initialize(sHalf, cProcessors, _countof(aBefore), 1)) &&
                  SUCCEEDED(cDifferent.Initialize(sDifferent, cProcessors, _countof(aBefore), 1)),
              "preview state transfer initialization failed");
        sIdle.fBlockTimeSec = 0.1f;
        for (SIZE_T n = 0; n < 6; n++)
        {
            cFull.Process(sIdle, 100 + n * 100);
        }
        Check(cFull.GetStripColors(aBefore, _countof(aBefore)) && cHalf.AdoptPlaybackState(cFull) &&
                  cHalf.GetStripColors(aAfter, _countof(aAfter)) && memcmp(aBefore, aAfter, sizeof(aBefore)) == 0 &&
                  !cDifferent.AdoptPlaybackState(cFull),
              "preview update did not retain the rendered frame or rejected incompatible effects");
        cFull.Process(sIdle, 700);
        cHalf.Process(sIdle, 700);
        Check(cFull.GetStripColors(aExpected, _countof(aExpected)) && cHalf.GetStripColors(aAfter, _countof(aAfter)),
              "updated preview colors unavailable");
        for (SIZE_T n = 0; n < _countof(aAfter); n++)
        {
            Check(aAfter[n].uRed == aExpected[n].uRed / 2 && aAfter[n].uGreen == aExpected[n].uGreen / 2 &&
                      aAfter[n].uBlue == aExpected[n].uBlue / 2,
                  "preview update restarted the animation or failed to apply brightness");
        }
    }
    CEffectPreview cBandPreview("band-spectrum");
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
    Check(cBandPreviewDirector->GetStripColors(aBandPreviewColors, _countof(aBandPreviewColors)) && aBandPreviewColors[0].uRed > 60000 &&
              aBandPreviewColors[0].uGreen == 0,
          "band preview did not use configured parameters");
    sFrame.ulSamplesCount = 0;
    CConfig::EffectSelection sSelection;

    sSelection.vecStacks = { { Color("#ff0000"), Color("#0000ff") } };
    CLightingEffectDirector cDirector;

    Check(SUCCEEDED(cDirector.Initialize(sSelection, cProcessors, 8, 1)), "group initialization failed");
    cDirector.Process(sFrame, 100);
    const CLightingEffectDirector::Output &sFirst = cDirector.GetOutput();
    Check(sFirst.sColor.uRed == 65535 && sFirst.sColor.uBlue == 0, "first color provider did not win");
    Check(sFirst.uWhite == 0 && sFirst.uUV == 0 && sFirst.uDimmer == 65535 && sFirst.sPan == 0 && sFirst.sTilt == 0 && !sFirst.bStrobe,
          "missing channel defaults differ");

    CLightingEffectDirector cIndependent;
    CConfig::EffectSelection sBlue;

    sBlue.vecStacks = { { Color("#0000ff") } };
    Check(SUCCEEDED(cIndependent.Initialize(sBlue, cProcessors, 8, 1)), "independent initialization failed");
    cIndependent.Process(sFrame, 100);
    Check(cIndependent.GetOutput().sColor.uBlue == 65535 && cDirector.GetOutput().sColor.uRed == 65535,
          "effect parameters or output state are shared");

    // Preview configuration uses the first occurrence and creates fresh effect state for each load.
    CEffectPreview cPreview("palette-crossfade");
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

    sFirstLighting.sEffects.vecStacks = { { { "palette-crossfade", "{\"palette\":[\"#ff0000\",\"#0000ff\"],\"colorCycleSeconds\":1}" } } };
    sFirstDevice.vecLighting = { sFirstLighting };
    cPreviewConfig.m_vecDevices = { sFirstDevice };
    Check(SUCCEEDED(cPreview.PrepareConfiguration(cProcessors, cPreviewConfig, 1, cPrepared)), "animated preview preparation failed");
    cPrepared->Process(sFrame, 100);
    CBaseAudioProcessor::RGB sInitialPreview = cPrepared->GetOutput().sColor;

    for (SIZE_T n = 0; n < 110; n++)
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
    CLightingEffectDirector cInvalidRotation;

    Check(FAILED(cInvalidRotation.Initialize(sRotation, cProcessors, 8, 1)), "multi-stack rotation accepted missing durations");
    sRotation.ulMinDurationMs = sRotation.ulMaxDurationMs = 10;
    CLightingEffectDirector cRotation;

    Check(SUCCEEDED(cRotation.Initialize(sRotation, cProcessors, 8, 1)), "rotation initialization failed");
    cRotation.Process(sFrame, 100);
    cRotation.Process(sFrame, 110);
    cRotation.Process(sFrame, 285);
    const CLightingEffectDirector::Output &sMid = cRotation.GetOutput();
    Check(sMid.sColor.uRed >= 32767 && sMid.sColor.uRed <= 32768 && sMid.sColor.uBlue >= 32767 && sMid.sColor.uBlue <= 32768,
          "rotation midpoint differs");
    cRotation.Process(sFrame, 460);
    Check(cRotation.GetOutput().sColor.uBlue == 65535, "rotation did not reach target");

    CFakeSharedOutput cShared;
    CLightingEffect cWrapper;

    cWrapper.m_eType = CLightingEffect::EffectTrebleStrobe;
    cWrapper.m_lpSharedProcessor = &cShared;
    cWrapper.m_vecColors.resize(8);
    cWrapper.Process(sFrame);
    Check(cShared.m_nProcessCount == 0 && cWrapper.HasWhiteColor() && cWrapper.GetWhiteColor() == 12345 && cWrapper.HasStrobe() &&
              cWrapper.GetStrobe(),
          "shared output was processed or forwarded incorrectly");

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
    CEffectPreview cStrobePreview("treble-strobe");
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
              cColoredStrobe.GetOutput().sColor.uBlue == 0,
          "colored strobe did not turn off with the shared intensity");
    cShared.m_uWhite = 12345;
    CConfig::EffectSelection sWhiteStrobe;

    sWhiteStrobe.vecStacks = { { { "treble-strobe", "{\"color\":\"#ffffff\"}" } } };
    CLightingEffectDirector cWhiteStrobe;

    Check(SUCCEEDED(cWhiteStrobe.Initialize(sWhiteStrobe, cProcessors, 8, 1)), "white strobe initialization failed");
    cWhiteStrobe.Process(sFrame, 100);
    Check(cWhiteStrobe.GetOutput().bHasWhite && cWhiteStrobe.GetOutput().uWhite == 12345 && cWhiteStrobe.GetOutput().bStrobe,
          "explicit white strobe did not preserve the white and strobe channels");
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("treble-strobe", nlohmann::json::parse(R"({"color":"red"})"),
                                                                   strSpectrumReason)),
          "invalid strobe color was accepted");
    CConfig::EffectSelection sMixed;

    sMixed.vecStacks = { { Color("#ff0000"), { "treble-strobe", "{}" } } };
    CLightingEffectDirector cMixed;

    Check(SUCCEEDED(cMixed.Initialize(sMixed, cProcessors, 8, 1)), "mixed group initialization failed");
    cMixed.Process(sFrame, 100);
    Check(cMixed.GetOutput().sColor.uRed == 65535 && cMixed.GetOutput().uWhite == 12345 && cMixed.GetOutput().uUV == 23456 &&
              cMixed.GetOutput().uDimmer == 32768 && cMixed.GetOutput().sPan == -10000 && cMixed.GetOutput().sTilt == 12000 &&
              cMixed.GetOutput().bStrobe && cShared.m_nProcessCount == 0,
          "mixed group did not combine channels");

    CConfig::EffectSelection sMixedRotation;

    sMixedRotation.vecStacks = { { Color("#ff0000") }, { { "treble-strobe", "{}" } } };
    sMixedRotation.ulMinDurationMs = sMixedRotation.ulMaxDurationMs = 10;
    CLightingEffectDirector cMixedRotation;

    Check(SUCCEEDED(cMixedRotation.Initialize(sMixedRotation, cProcessors, 8, 1)), "mixed rotation initialization failed");
    cMixedRotation.Process(sFrame, 100);
    cMixedRotation.Process(sFrame, 110);
    cMixedRotation.Process(sFrame, 284);
    Check(!cMixedRotation.GetOutput().bStrobe, "strobe switched before transition midpoint");
    cMixedRotation.Process(sFrame, 285);
    Check(cMixedRotation.GetOutput().bStrobe && cMixedRotation.GetOutput().uWhite >= 6172 && cMixedRotation.GetOutput().uWhite <= 6173 &&
              cMixedRotation.GetOutput().uUV == 11728 && cMixedRotation.GetOutput().uDimmer == 49151 &&
              cMixedRotation.GetOutput().sPan == -5000 && cMixedRotation.GetOutput().sTilt == 6000,
          "mixed channel transition differs at midpoint");
    cMixedRotation.Process(sFrame, 460);
    Check(!cMixedRotation.GetOutput().bHasColor && cMixedRotation.GetOutput().bHasWhite && cMixedRotation.GetOutput().uWhite == 12345,
          "target channel availability differs at transition end");
    g_lpSharedProcessor = nullptr;

    CConfig::EffectSelection sUnavailable;

    sUnavailable.vecStacks = { { { "treble-strobe", "{}" } } };
    CLightingEffectDirector cUnavailable;

    Check(FAILED(cUnavailable.Initialize(sUnavailable, cProcessors, 8, 1)), "missing shared processor accepted");

    std::string strReason;
    CConfig cInvalidConfiguration;
    std::string strConfigurationError;

    Check(FAILED(ReadAppConfig(L"", cInvalidConfiguration, &strConfigurationError)) && !strConfigurationError.empty(),
          "configuration errors were not returned to the caller");
    if (GetFileAttributesW(L"data\\keys\\AudioLightStreamer.conf.json") != INVALID_FILE_ATTRIBUTES)
    {
        CConfig cSuppliedConfiguration;

        Check(SUCCEEDED(ReadAppConfig(L"data\\keys\\AudioLightStreamer.conf.json", cSuppliedConfiguration, &strConfigurationError)),
              "supplied configuration failed to load");
    }
    CConfig::EffectSelection sParsedPlaylist;
    nlohmann::json jMetadata = CreateEffectBuilderMetadata();

    Check(jMetadata["breathing-light"]["$outputs"]["channels"] == nlohmann::json::array({ "rgb" }) &&
              jMetadata["breathing-gradient"]["$outputs"]["channels"] == nlohmann::json::array({ "rgb-strip" }) &&
              jMetadata["treble-strobe"]["$outputs"]["channels"] == nlohmann::json::array({ "rgb", "white", "strobe" }),
          "effect output metadata is incorrect");
    Check(jMetadata.contains("band-crossfade") && jMetadata["band-crossfade"]["direction"]["default"] == "forward" &&
              jMetadata["band-crossfade"].contains("palette") && jMetadata["band-crossfade"].contains("colorCycleSeconds") &&
              jMetadata["band-crossfade"]["transitionMs"]["default"] == 200 &&
              jMetadata["band-crossfade"]["transitionMs"]["min"] == 0 &&
              jMetadata["band-crossfade"]["colorCycleSeconds"]["default"] == 1 &&
              jMetadata["band-crossfade"]["solid"]["default"] == false && jMetadata["band-crossfade"].contains("brightness"),
          "band crossfade builder metadata is incomplete");
    Check(jMetadata["palette-crossfade"]["colorCycleSeconds"]["default"] == 1 &&
              jMetadata["palette-crossfade"]["transitionMs"]["default"] == 200 &&
              jMetadata["palette-crossfade"]["transitionMs"]["min"] == 0 &&
              SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("palette-crossfade",
                  nlohmann::json::parse(R"({"transitionMs":0})"), strReason)),
          "palette crossfade defaults or instant transition are incorrect");
    Check(jMetadata["elastic-progress-bar"]["mirror"]["type"] == "boolean" &&
              jMetadata["elastic-progress-bar"]["mirror"]["default"] == false &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("elastic-progress-bar",
                  nlohmann::json::parse(R"({"mirror":1})"), strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("palette-crossfade",
                  nlohmann::json::parse(R"({"mirror":true})"), strReason)),
          "mirror metadata or validation is incorrect");
    {
        LPCSTR szParameter;
        UINT uDefaultMs;
        float fLegacyMs;

        Check(CLightingEffectDirector::GetAnimationTiming("scanner", szParameter, uDefaultMs, fLegacyMs) &&
                  std::strcmp(szParameter, "cycleMs") == 0 && uDefaultMs == 3300 &&
                  jMetadata["scanner"]["cycleMs"]["default"] == 3300 &&
                  SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("scanner",
                      nlohmann::json::parse(R"({"cycleMs":0})"), strReason)) &&
                  FAILED(CLightingEffectDirector::ValidateEffectParameters("scanner",
                      nlohmann::json::parse(R"({"cycleMs":150})"), strReason)) &&
                  FAILED(CLightingEffectDirector::ValidateEffectParameters("scanner",
                      nlohmann::json::parse(R"({"cycleMs":-100})"), strReason)),
              "animation timing metadata or validation is incorrect");
        CLightingEffect cLegacy, cNew;

        cLegacy.m_eType = cNew.m_eType = CLightingEffect::EffectScanner;
        cLegacy.CacheParameters(nlohmann::json::parse(R"({"speed":200})"));
        cNew.CacheParameters(nlohmann::json::parse(R"({"speed":200,"cycleMs":0})"));
        Check(cLegacy.m_aNumberValues[CLightingEffect::NumberSpeed] == 2.0f &&
                  cNew.m_aNumberValues[CLightingEffect::NumberSpeed] == 0.0f,
              "legacy speed or explicit animation timing precedence is incorrect");
    }
    {
        SIZE_T nEffectCount, nTimingCount = 0;
        const LPCSTR *lpszIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);

        for (SIZE_T n = 0; n < nEffectCount; n++)
        {
            LPCSTR szParameter;
            UINT uDefaultMs;
            float fLegacyMs;

            if (!CLightingEffectDirector::GetAnimationTiming(lpszIds[n], szParameter, uDefaultMs, fLegacyMs))
            {
                continue;
            }
            nTimingCount++;
            Check(uDefaultMs >= 100 && uDefaultMs % 100 == 0 && fLegacyMs > 0.0f &&
                      jMetadata[lpszIds[n]][szParameter]["default"] == uDefaultMs && !jMetadata[lpszIds[n]].contains("speed") &&
                      SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters(lpszIds[n], { { szParameter, 0 } }, strReason)) &&
                      SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters(lpszIds[n], { { szParameter, 100 } }, strReason)) &&
                      FAILED(CLightingEffectDirector::ValidateEffectParameters(lpszIds[n], { { szParameter, 50 } }, strReason)),
                  "effect timing metadata or validation differs from its timing definition");
        }
        Check(nTimingCount == 15, "not all animation speed controls were converted");
    }
    {
        CConfig::EffectSelection sMoving, sStatic;
        CLightingEffectDirector cMoving, cStatic;
        CAudioAnalyzer::Frame_t sMotion{};
        CBaseAudioProcessor::RGB aBefore[8]{}, aAfter[8]{};

        sMoving.vecStacks = { { { "scanner", R"({"cycleMs":3300,"color":"#ff0000"})" } } };
        sStatic.vecStacks = { { { "scanner", R"({"cycleMs":0,"color":"#ff0000"})" } } };
        Check(SUCCEEDED(cMoving.Initialize(sMoving, cProcessors, _countof(aBefore), 1)) &&
                  SUCCEEDED(cStatic.Initialize(sStatic, cProcessors, _countof(aAfter), 1)),
              "animation timing preview initialization failed");
        sMotion.fBlockTimeSec = 0.1f;
        sMotion.fBlockRms = 0.1f;
        for (SIZE_T n = 0; n < 5; n++)
        {
            cMoving.Process(sMotion, 100 + n * 100);
        }
        Check(cMoving.GetStripColors(aBefore, _countof(aBefore)) && cStatic.AdoptPlaybackState(cMoving),
              "unable to retain animation phase while freezing");
        for (SIZE_T n = 0; n < 5; n++)
        {
            cStatic.Process(sMotion, 600 + n * 100);
        }
        Check(cStatic.GetStripColors(aAfter, _countof(aAfter)) && memcmp(aBefore, aAfter, sizeof(aBefore)) == 0,
              "zero cycle did not freeze at the current animation phase");
    }
    Check(jMetadata["elastic-progress-bar"]["mirror"]["type"] == "boolean" &&
              jMetadata["elastic-progress-bar"]["mirror"]["default"] == false &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("elastic-progress-bar",
                  nlohmann::json::parse(R"({"mirror":1})"), strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("palette-crossfade",
                  nlohmann::json::parse(R"({"mirror":true})"), strReason)),
          "mirror metadata or validation is incorrect");
    Check(SUCCEEDED(ValidateEffectBuilderDraft(nlohmann::json::parse(R"({"type":"auto","effects":["band-crossfade"]})"),
                                              sParsedPlaylist, strReason)),
          "band crossfade builder draft was rejected");
    Check(jMetadata.contains("band-spectrum") && jMetadata["band-spectrum"].is_object() && jMetadata.contains("scanner") &&
              jMetadata["scanner"].contains("cycleMs") && !jMetadata["scanner"].contains("speed"),
          "builder metadata is incomplete");
    Check(SUCCEEDED(ValidateEffectBuilderDraft(nlohmann::json::parse(R"({"type":"auto","effects":[]})"), sParsedPlaylist, strReason)) &&
              sParsedPlaylist.vecStacks.empty(),
          "empty builder draft was rejected");
    Check(FAILED(ValidateEffectBuilderDraft(nlohmann::json::parse(R"({"type":"auto","effects":[],"rotation":{}})"), sParsedPlaylist,
                                            strReason)),
          "empty builder draft with rotation was accepted");
    Check(FAILED(ValidateEffectBuilderDraft(nlohmann::json::parse(R"({"type":"auto","effects":["unknown"]})"), sParsedPlaylist, strReason)),
          "unknown builder effect was accepted");
    nlohmann::json jPlaylist =
        nlohmann::json::parse(R"({"effects":[["ocean-waves"],["scanner"]],"rotation":{"minDurationMs":100,"maxDurationMs":200}})");

    Check(SUCCEEDED(ParseLightingEffects(jPlaylist, sParsedPlaylist, strReason)) && sParsedPlaylist.vecStacks.size() == 2 &&
              sParsedPlaylist.ulMinDurationMs == 100 && sParsedPlaylist.ulMaxDurationMs == 200,
          "playlist without rotation flag was rejected");
    jPlaylist["rotation"]["enabled"] = true;
    Check(SUCCEEDED(ParseLightingEffects(jPlaylist, sParsedPlaylist, strReason)), "legacy rotation flag was rejected");
    jPlaylist["rotation"]["enabled"] = false;
    Check(SUCCEEDED(ParseLightingEffects(jPlaylist, sParsedPlaylist, strReason)), "legacy disabled flag changed playlist behavior");
    jPlaylist["rotation"]["maxDurationMs"] = 99;
    Check(FAILED(ParseLightingEffects(jPlaylist, sParsedPlaylist, strReason)), "invalid rotation durations were accepted");
    jPlaylist.erase("rotation");
    Check(FAILED(ParseLightingEffects(jPlaylist, sParsedPlaylist, strReason)), "playlist without durations was accepted");
    Check(CLightingEffectDirector::IsAllowedEffectParameter("twinkling-stars", "starColors") != FALSE &&
              CLightingEffectDirector::IsAllowedEffectParameter("twinkling-stars", "notAParameter") == FALSE &&
              CLightingEffectDirector::IsAllowedEffectParameter("unknown-effect", "color") == FALSE,
          "effect parameter discovery differs from the supported parameter table");
    Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("twinkling-stars",
                                                                      nlohmann::json::parse(R"({"starColors":["#123456","#aBcDeF"]})"),
                                                                      strReason)),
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
    Check(!CLightingEffectDirector::IsKnownEffectId("traveling-wave") &&
              SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("ocean-waves", nlohmann::json::parse(R"({"waveCount":1})"), strReason)) &&
              SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("ocean-waves", nlohmann::json::parse(R"({"waveCount":2})"), strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("ocean-waves", nlohmann::json::parse(R"({"waveCount":1.5})"), strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("ocean-waves", nlohmann::json::parse(R"({"waveCount":3})"), strReason)) &&
              jMetadata["ocean-waves"]["waveCount"]["default"] == 2,
          "ocean wave count validation or metadata is incorrect");
    {
        CLightingEffect cDefault, cOne, cTwo;

        cDefault.m_eType = cOne.m_eType = cTwo.m_eType = CLightingEffect::EffectOceanWaves;
        cDefault.m_vecColors.resize(16);
        cOne.m_vecColors.resize(16);
        cTwo.m_vecColors.resize(16);
        cDefault.CacheParameters(nlohmann::json::object());
        cOne.CacheParameters(nlohmann::json::parse(R"({"waveCount":1})"));
        cTwo.CacheParameters(nlohmann::json::parse(R"({"waveCount":2})"));
        cDefault.m_fElapsedSec = cOne.m_fElapsedSec = cTwo.m_fElapsedSec = 1.0f;
        cDefault.Process(sFrame);
        cOne.Process(sFrame);
        cTwo.Process(sFrame);
        Check(memcmp(cDefault.m_vecColors.data(), cTwo.m_vecColors.data(), 16 * sizeof(CBaseAudioProcessor::RGB)) == 0 &&
                  memcmp(cOne.m_vecColors.data(), cTwo.m_vecColors.data(), 16 * sizeof(CBaseAudioProcessor::RGB)) != 0,
              "ocean wave count did not preserve the default or change the output");
    }
    Check(!CLightingEffectDirector::IsKnownEffectId("aurora-flow") &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("aurora-flow", nlohmann::json::object(), strReason)),
          "removed aurora flow effect is still accepted");
    Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("alternating-color-segments",
              nlohmann::json::parse(R"({"movementCyclesPerMinute":12,"direction":"reverse","brightness":30})"), strReason)),
          "redesigned movement parameters rejected");
    Check(FAILED(CLightingEffectDirector::ValidateEffectParameters("alternating-color-segments", nlohmann::json::parse(R"({"direction":"sideways"})"),
                                                                   strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("alternating-color-segments", nlohmann::json::parse(R"({"brightness":101})"),
                                                                       strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("lightning-storm", nlohmann::json::parse(R"({"eventRate":0.1})"),
                                                                       strReason)) &&
              FAILED(CLightingEffectDirector::ValidateEffectParameters("breathing-light",
                                                                       nlohmann::json::parse(R"({"brightenTimeSeconds":0})"), strReason)),
          "invalid or legacy parameters accepted");
    Check(jMetadata["scanner"]["brightness"]["default"] == 100 && jMetadata["alternating-color-segments"]["direction"]["default"] == "forward",
          "redesigned metadata defaults differ from renderer units");
    {
        const LPCSTR aMirrorEffects[] = { "elastic-progress-bar", "bass-pulse-center-ripple", "scanner", "bouncing-light", "comet-chase",
                                          "moving-dark-gaps", "frequency-color-flow", "beat-sparks", "ocean-waves",
                                          "beat-triggered-color-sweep", "color-wipe", "particle-collision",
                                          "rotating-rainbow", "breathing-gradient", "twinkling-stars" };
        CAudioAnalyzer::Frame_t sMirrorFrame{};

        sMirrorFrame.fBlockTimeSec = 0.1f;
        sMirrorFrame.fBlockRms = 0.1f;
        sMirrorFrame.fLowEnergyNorm = 0.4f;
        sMirrorFrame.fMidEnergyNorm = 0.2f;
        for (LPCSTR szEffect : aMirrorEffects)
        {
            CConfig::EffectSelection sNormal, sMirror;
            CLightingEffectDirector cNormal, cMirror;
            CBaseAudioProcessor::RGB aNormal[8]{}, aMirror[8]{};

            sNormal.vecStacks = { { { szEffect, "{}" } } };
            sMirror.vecStacks = { { { szEffect, R"({"mirror":true})" } } };
            Check(jMetadata[szEffect]["mirror"]["default"] == false &&
                      SUCCEEDED(cNormal.Initialize(sNormal, cProcessors, _countof(aNormal), 7)) &&
                      SUCCEEDED(cMirror.Initialize(sMirror, cProcessors, _countof(aMirror), 7)),
                  "mirror effect initialization failed");
            cNormal.Process(sMirrorFrame, 100);
            cMirror.Process(sMirrorFrame, 100);
            Check(cNormal.GetStripColors(aNormal, _countof(aNormal)) && cMirror.GetStripColors(aMirror, _countof(aMirror)),
                  "mirror effect colors unavailable");
            for (SIZE_T n = 0; n < _countof(aNormal); n++)
            {
                Check(aNormal[n].uRed == aMirror[7 - n].uRed && aNormal[n].uGreen == aMirror[7 - n].uGreen &&
                          aNormal[n].uBlue == aMirror[7 - n].uBlue,
                      "mirror did not reverse the complete RGB output");
            }
            if (std::strcmp(szEffect, "elastic-progress-bar") == 0)
            {
                Check(aNormal[0].uRed > aNormal[7].uRed && aMirror[0].uRed < aMirror[7].uRed,
                      "mirrored progress bar did not fill from the right");
            }
        }
    }
    {
        const LPCSTR aMirrorEffects[] = { "elastic-progress-bar", "bass-pulse-center-ripple", "scanner", "bouncing-light", "comet-chase",
                                          "moving-dark-gaps", "frequency-color-flow", "beat-sparks", "ocean-waves",
                                          "beat-triggered-color-sweep", "color-wipe", "particle-collision",
                                          "rotating-rainbow", "breathing-gradient", "twinkling-stars" };
        CAudioAnalyzer::Frame_t sMirrorFrame{};

        sMirrorFrame.fBlockTimeSec = 0.1f;
        sMirrorFrame.fBlockRms = 0.1f;
        sMirrorFrame.fLowEnergyNorm = 0.4f;
        sMirrorFrame.fMidEnergyNorm = 0.2f;
        for (LPCSTR szEffect : aMirrorEffects)
        {
            CConfig::EffectSelection sNormal, sMirror;
            CLightingEffectDirector cNormal, cMirror;
            CBaseAudioProcessor::RGB aNormal[8]{}, aMirror[8]{};

            sNormal.vecStacks = { { { szEffect, "{}" } } };
            sMirror.vecStacks = { { { szEffect, R"({"mirror":true})" } } };
            Check(jMetadata[szEffect]["mirror"]["default"] == false &&
                      SUCCEEDED(cNormal.Initialize(sNormal, cProcessors, _countof(aNormal), 7)) &&
                      SUCCEEDED(cMirror.Initialize(sMirror, cProcessors, _countof(aMirror), 7)),
                  "mirror effect initialization failed");
            cNormal.Process(sMirrorFrame, 100);
            cMirror.Process(sMirrorFrame, 100);
            Check(cNormal.GetStripColors(aNormal, _countof(aNormal)) && cMirror.GetStripColors(aMirror, _countof(aMirror)),
                  "mirror effect colors unavailable");
            for (SIZE_T n = 0; n < _countof(aNormal); n++)
            {
                Check(aNormal[n].uRed == aMirror[7 - n].uRed && aNormal[n].uGreen == aMirror[7 - n].uGreen &&
                          aNormal[n].uBlue == aMirror[7 - n].uBlue,
                      "mirror did not reverse the complete RGB output");
            }
            if (std::strcmp(szEffect, "elastic-progress-bar") == 0)
            {
                Check(aNormal[0].uRed > aNormal[7].uRed && aMirror[0].uRed < aMirror[7].uRed,
                      "mirrored progress bar did not fill from the right");
            }
        }
    }
    Check(!jMetadata["beat-sparks"].contains("movementCyclesPerMinute") && !jMetadata["rhythm-gate"].contains("speed") &&
              !jMetadata["rhythm-gate"].contains("tempoFallbackBpm") && !jMetadata["twinkling-stars"].contains("palette") &&
              !jMetadata["neon-glitch"].contains("palette") && !jMetadata["double-pulse"].contains("color"),
          "redundant controls are still exposed");
    for (CLightingEffect::Effect eType : { CLightingEffect::EffectElasticProgressBar, CLightingEffect::EffectColorWipe })
    {
        CLightingEffect cEffect;
        CAudioAnalyzer::Frame_t sPaletteFrame{};

        cEffect.m_eType = eType;
        cEffect.m_vecColors.resize(9);
        cEffect.CacheParameters(nlohmann::json::parse(R"({"palette":["#ff0000","#00ff00","#0000ff"]})"));
        sPaletteFrame.fLowEnergyNorm = 0.5f;
        cEffect.Process(sPaletteFrame);
        Check(cEffect.m_vecColors.front().uRed > 0 && cEffect.m_vecColors.front().uBlue == 0 &&
                  cEffect.m_vecColors.back().uRed == 0 && cEffect.m_vecColors.back().uBlue > 0,
              "spatial palette wrapped from its last color to its first");
        cEffect.m_fElapsedSec = 12.5f;
        cEffect.Process(sPaletteFrame);
        Check(cEffect.m_vecColors.front().uRed == 0 && cEffect.m_vecColors.front().uBlue > 0 &&
                  cEffect.m_vecColors.back().uRed > 0 && cEffect.m_vecColors.back().uBlue == 0,
              "spatial palette did not reverse smoothly at its endpoints");
    }
    for (LPCSTR szEffect : { "alternating-color-segments" })
    {
        CLightingEffect cDefault, cExplicit;

        cDefault.CacheParameters(nlohmann::json::object());
        cExplicit.CacheParameters(nlohmann::json::parse(R"({"movementCyclesPerMinute":30})"));
        Check(jMetadata[szEffect]["movementCyclesPerMinute"]["default"] == 30 &&
                  cDefault.m_aNumberValues[CLightingEffect::NumberFlowSpeed] == cExplicit.m_aNumberValues[CLightingEffect::NumberFlowSpeed],
              "movement speed default differs between builder and renderer");
    }
    {
        CLightingEffect cGate;
        CAudioAnalyzer::Frame_t sBeatFrame = {};

        cGate.m_eType = CLightingEffect::EffectRhythmGate;
        cGate.m_vecColors.resize(1);
        cGate.CacheParameters(nlohmann::json::parse(R"({"color":"#ffffff","tempoFallbackBpm":120,"speed":200})"));
        sBeatFrame.fBlockRms = 0.1f;
        sBeatFrame.fBlockTimeSec = 0.1f;
        cGate.Process(sBeatFrame);
        Check(cGate.m_vecColors[0].uRed == 0, "rhythm gate lit without detected BPM");
        sBeatFrame.bBpmReady = TRUE;
        cGate.Process(sBeatFrame);
        Check(cGate.m_vecColors[0].uRed == 0, "rhythm gate lit without beat phase");
        sBeatFrame.bBeatReady = TRUE;
        cGate.Process(sBeatFrame);
        Check(cGate.m_vecColors[0].uRed > 0, "rhythm gate did not react to detected beat");
        sBeatFrame.bBpmReady = FALSE;
        cGate.Process(sBeatFrame);
        Check(cGate.m_vecColors[0].uRed == 0, "rhythm gate remained lit after BPM was lost");
    }
    for (CLightingEffect::Effect eType : { CLightingEffect::EffectScanner, CLightingEffect::EffectBouncingLight })
    {
        CLightingEffect cNormal, cFast;

        cNormal.m_eType = cFast.m_eType = eType;
        cNormal.m_vecColors.resize(16);
        cFast.m_vecColors.resize(16);
        cNormal.CacheParameters(nlohmann::json::parse(R"({"speed":100,"color":"#ffffff"})"));
        cFast.CacheParameters(nlohmann::json::parse(R"({"speed":200,"color":"#ffffff"})"));
        cNormal.m_fElapsedSec = 2.0f;
        cFast.m_fElapsedSec = 1.0f;
        cNormal.Process(sFrame);
        cFast.Process(sFrame);
        Check(memcmp(cNormal.m_vecColors.data(), cFast.m_vecColors.data(), 16 * sizeof(CBaseAudioProcessor::RGB)) == 0,
              "scanner or bouncing light speed is not linear");
    }
    Check(SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("scanner",
              nlohmann::json::parse(R"({"palette":["#001133","#0066ff","#00d9ff"],"headWidth":8.333,"speed":140,"brightness":90})"),
              strReason)) &&
              SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("alternating-color-segments",
                  nlohmann::json::parse(R"({"movementCyclesPerMinute":11.459,"brightness":75})"), strReason)) &&
              SUCCEEDED(CLightingEffectDirector::ValidateEffectParameters("fire-flame-flicker",
                  nlohmann::json::parse(R"({"firePalette":["#120000","#7a0800"],"speed":80})"), strReason)),
          "migrated example parameters rejected");
    {
        CLightingEffect cEvents;
        CAudioAnalyzer::Frame_t sEventFrame = sFrame;
        unsigned int uEvents = 0;
        float fPreviousEnd = 0.0f;

        cEvents.m_eType = CLightingEffect::EffectLightningStorm;
        cEvents.m_ulRandom = 12345;
        cEvents.m_vecColors.resize(1);
        cEvents.CacheParameters(nlohmann::json::parse(R"({"eventsPerMinute":30})"));
        sEventFrame.fBlockTimeSec = 0.01f;
        for (unsigned int n = 0; n < 12000; n++)
        {
            cEvents.m_fElapsedSec = n * 0.01f;
            cEvents.Process(sEventFrame);
            if (cEvents.m_fStateB != fPreviousEnd)
            {
                uEvents++;
                fPreviousEnd = cEvents.m_fStateB;
            }
        }
        Check(uEvents > 35 && uEvents < 85, "event scheduling did not follow the requested average rate");
    }
    {
        CLightingEffect cForward, cReverse;
        CAudioAnalyzer::Frame_t sMovementFrame = sFrame;

        cForward.m_eType = cReverse.m_eType = CLightingEffect::EffectAlternatingColorSegments;
        cForward.m_vecColors.resize(8);
        cReverse.m_vecColors.resize(8);
        cForward.CacheParameters(nlohmann::json::parse(R"({"movementCyclesPerMinute":15,"direction":"forward"})"));
        cReverse.CacheParameters(nlohmann::json::parse(R"({"movementCyclesPerMinute":15,"direction":"reverse"})"));
        cForward.m_fElapsedSec = cReverse.m_fElapsedSec = 1.0f;
        cForward.Process(sMovementFrame);
        cReverse.Process(sMovementFrame);
        Check(memcmp(cForward.m_vecColors.data(), cReverse.m_vecColors.data(), 8 * sizeof(CBaseAudioProcessor::RGB)) != 0,
              "movement direction did not change the rendered colors");
    }
    for (CLightingEffect::Effect eType : { CLightingEffect::EffectAlternatingColorSegments })
    {
        CLightingEffect cRight, cLeft;
        CAudioAnalyzer::Frame_t sMovementFrame = sFrame;
        CBaseAudioProcessor::RGB aInitial[9]{};

        cRight.m_eType = cLeft.m_eType = eType;
        cRight.m_vecColors.resize(_countof(aInitial));
        cLeft.m_vecColors.resize(_countof(aInitial));
        cRight.CacheParameters(nlohmann::json::parse(R"({"movementCyclesPerMinute":15})"));
        cLeft.CacheParameters(nlohmann::json::parse(R"({"movementCyclesPerMinute":15,"direction":"reverse"})"));
        cRight.Process(sMovementFrame);
        memcpy(aInitial, cRight.m_vecColors.data(), sizeof(aInitial));
        cRight.m_fElapsedSec = cLeft.m_fElapsedSec = 1.0f;
        cRight.Process(sMovementFrame);
        cLeft.Process(sMovementFrame);
        Check(cRight.m_vecColors[2].uRed == aInitial[0].uRed && cRight.m_vecColors[2].uGreen == aInitial[0].uGreen &&
                  cRight.m_vecColors[2].uBlue == aInitial[0].uBlue && cLeft.m_vecColors[0].uRed == aInitial[2].uRed &&
                  cLeft.m_vecColors[0].uGreen == aInitial[2].uGreen && cLeft.m_vecColors[0].uBlue == aInitial[2].uBlue,
              "spatial direction did not move colors right for forward and left for reverse");
    }

    // The three spatial effects expand contrast before applying the configured brightness.
    for (LPCSTR szEffect : { "bass-pulse-center-ripple", "comet-chase", "particle-collision" })
    {
        CConfig::EffectSelection sFullSelection, sHalfSelection, sDarkSelection, sBlackSelection;
        CLightingEffectDirector cFull, cHalf, cDark, cBlack;
        CAudioAnalyzer::Frame_t sBrightFrame = sFrame;
        CBaseAudioProcessor::RGB aFull[64]{}, aHalf[64]{}, aDark[64]{}, aBlack[64]{};
        USHORT uPeak = 0, uDarkPeak = 0;

        sFullSelection.vecStacks = { { { szEffect, R"({"color":"#ff8040"})" } } };
        sHalfSelection.vecStacks = { { { szEffect, R"({"color":"#ff8040","brightness":50})" } } };
        sDarkSelection.vecStacks = { { { szEffect, R"({"color":"#402010"})" } } };
        sBlackSelection.vecStacks = { { { szEffect, R"({"color":"#000000"})" } } };
        Check(SUCCEEDED(cFull.Initialize(sFullSelection, cProcessors, _countof(aFull), 7)) &&
                  SUCCEEDED(cHalf.Initialize(sHalfSelection, cProcessors, _countof(aHalf), 7)) &&
                  SUCCEEDED(cDark.Initialize(sDarkSelection, cProcessors, _countof(aDark), 7)) &&
                  SUCCEEDED(cBlack.Initialize(sBlackSelection, cProcessors, _countof(aBlack), 7)),
              "brightness enhancement initialization failed");
        sBrightFrame.fBlockRms = 0.1f;
        cFull.Process(sBrightFrame, 100);
        cHalf.Process(sBrightFrame, 100);
        cDark.Process(sBrightFrame, 100);
        cBlack.Process(sBrightFrame, 100);
        Check(cFull.GetStripColors(aFull, _countof(aFull)) && cHalf.GetStripColors(aHalf, _countof(aHalf)) &&
                  cDark.GetStripColors(aDark, _countof(aDark)) && cBlack.GetStripColors(aBlack, _countof(aBlack)),
              "brightness enhancement output unavailable");
        for (SIZE_T n = 0; n < _countof(aFull); n++)
        {
            uPeak = (std::max)(uPeak, aFull[n].uRed);
            uDarkPeak = (std::max)(uDarkPeak, aDark[n].uRed);
            Check(aHalf[n].uRed == aFull[n].uRed / 2 && aHalf[n].uGreen == aFull[n].uGreen / 2 && aHalf[n].uBlue == aFull[n].uBlue / 2,
                  "brightness setting did not scale enhanced colors");
            Check(std::abs(static_cast<int>(aFull[n].uGreen) * 255 - static_cast<int>(aFull[n].uRed) * 128) <= 510 &&
                      std::abs(static_cast<int>(aFull[n].uBlue) * 255 - static_cast<int>(aFull[n].uRed) * 64) <= 510,
                  "brightness enhancement changed color proportions");
            Check(aBlack[n].uRed == 0 && aBlack[n].uGreen == 0 && aBlack[n].uBlue == 0, "brightness enhancement changed black");
        }
        Check(uPeak >= 65534, "brightness enhancement did not reach full brightness");
        Check(uDarkPeak <= 64 * 257, "dark frame was incorrectly brightened");
    }

    // Exercise deterministic output for every non-shared effect and several strip lengths.
    SIZE_T nEffectCount = 0;
    const LPCSTR *lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);

    for (SIZE_T nEffect = 0; nEffect < nEffectCount; nEffect++)
    {
        if (CLightingEffectDirector::IsAllowedEffectParameter(lpszEffectIds[nEffect], "color") == FALSE ||
            CLightingEffectDirector::IsAllowedEffectParameter(lpszEffectIds[nEffect], "palette") == FALSE)
        {
            continue;
        }
        for (LPCSTR szColor : { "#112233", "#000000" })
        {
            CConfig::EffectSelection sColorSelection, sPaletteSelection;
            std::string strColorJson = nlohmann::json({ { "color", szColor } }).dump();
            std::string strPaletteJson = nlohmann::json({ { "palette", nlohmann::json::array({ szColor }) } }).dump();
            CLightingEffectDirector cColor, cPalette;
            CBaseAudioProcessor::RGB aColor[8]{}, aPalette[8]{};

            sColorSelection.vecStacks = { { { lpszEffectIds[nEffect], strColorJson } } };
            sPaletteSelection.vecStacks = { { { lpszEffectIds[nEffect], strPaletteJson } } };
            Check(SUCCEEDED(cColor.Initialize(sColorSelection, cProcessors, _countof(aColor), 7)) &&
                      SUCCEEDED(cPalette.Initialize(sPaletteSelection, cProcessors, _countof(aPalette), 7)),
                  "single-color comparison initialization failed");
            for (SIZE_T nFrame = 0; nFrame < 4; nFrame++)
            {
                cColor.Process(sFrame, 100 + nFrame * 10);
                cPalette.Process(sFrame, 100 + nFrame * 10);
                Check(cColor.GetStripColors(aColor, _countof(aColor)) && cPalette.GetStripColors(aPalette, _countof(aPalette)),
                      "single-color comparison output unavailable");
                for (SIZE_T n = 0; n < _countof(aColor); n++)
                {
                    // Palette interpolation can differ by one 16-bit unit due to floating-point rounding.
                    Check(std::abs(static_cast<int>(aColor[n].uRed) - static_cast<int>(aPalette[n].uRed)) <= 1 &&
                              std::abs(static_cast<int>(aColor[n].uGreen) - static_cast<int>(aPalette[n].uGreen)) <= 1 &&
                              std::abs(static_cast<int>(aColor[n].uBlue) - static_cast<int>(aPalette[n].uBlue)) <= 1,
                          "single palette color differs from color parameter");
                }
            }
        }
    }
    for (SIZE_T nEffect = 3; nEffect < nEffectCount; nEffect++)
    {
        for (SIZE_T nLength : { SIZE_T(1), SIZE_T(8), SIZE_T(64) })
        {
            CConfig::EffectSelection sEffect;

            sEffect.vecStacks = { { { lpszEffectIds[nEffect], "{}" } } };
            CLightingEffectDirector cFirst, cSecond;
            Check(SUCCEEDED(cFirst.Initialize(sEffect, cProcessors, nLength, 7)) &&
                      SUCCEEDED(cSecond.Initialize(sEffect, cProcessors, nLength, 7)),
                  "effect initialization failed");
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
                              vecFirst[n].uBlue == vecSecond[n].uBlue,
                          "effect output is not deterministic");
                }
            }
        }
    }
    std::puts("Lighting effects tests passed");
    return 0;
}
