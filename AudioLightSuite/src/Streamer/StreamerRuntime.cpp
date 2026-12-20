#define _CRT_SECURE_NO_WARNINGS
#include "Config\AppConfig.h"
#include "Audio\AudioAnalysis.h"
#include "Config\StartupOptions.h"
#include "Config\ConfigFileSelector.h"
#include "Devices\AudioLightNodeDevice.h"
#include "Devices\GoveeStripDevice.h"
#include "Lighting\BaseLighting.h"
#include "Lighting\DmxLighting.h"
#include "Lighting\GoveeStripLighting.h"
#include "Lighting\Rgb5050Lighting.h"
#include "Lighting\Ws281xLighting.h"
#include "StreamerRuntime.h"
#include "Effects\EffectPreview.h"
#include "EffectBuilder\EffectBuilder.h"
#include "EffectBuilder\EffectBuilderModel.h"
#include "WebView\AudioSnapshot.h"
#include "WebView\DashboardHost.h"
#include "WebView\MainWindow.h"
#include "Audio\AudioCapture.h"
#include "Audio\AudioSourceController.h"
#include "Processors\BaseAudioProcessor.h"
#include "Processors\BandSpectrum.h"
#include "Processors\SpectrumColor.h"
#include "Processors\TrebleStrobe.h"
#include "Utils\ComStart.h"
#include "Utils\Exception2HR.h"
#include "Utils\MessageBoxUtils.h"
#include "Utils\ReaderWriterLock.h"
#include "Utils\Timer.h"
#include "Utils\WinsockStart.h"
#include <algorithm>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include "resource.h"

// -----------------------------------------------------------------------------

typedef struct ConfiguredRuntime_s {
    CLightingList vecLighting;
    std::vector<std::unique_ptr<CAudioLightNodeDevice>> vecNodes;
    std::vector<std::unique_ptr<CGoveeStripDevice>> vecGovee;

    ~ConfiguredRuntime_s() noexcept
    {
        for (const std::unique_ptr<CAudioLightNodeDevice> &node : vecNodes)
        {
            node->Deinit();
        }
        vecLighting.clear();
        vecNodes.clear();
        vecGovee.clear();
    }
} ConfiguredRuntime_t;

// -----------------------------------------------------------------------------

static constexpr ULONG ulProcessingSampleRate = 48000;
static std::unique_ptr<CAudioSourceController> cWebAudioSource;
static CAudioAnalyzer cAudioAnalyzer;
static CAudioVisualizationSnapshot cVisualizationSnapshot;
static CDashboardHost cDashboardHost;
static CStreamerMainWindow cWebWindow;
static CAudioProcessors cAudioProcessors;
static std::unique_ptr<ConfiguredRuntime_t> cActiveState;
static CReaderWriterMutex cConfiguredLock;
static CEffectBuilder cEffectBuilder;
static CConfig cActiveConfig;
static std::wstring strDashboardPathW;
static UINT64 ullDashboardGeneration = 0;
static constexpr GUID STREAMER_GUID = { 0x8d93b6c8, 0xc642, 0x4d5e, { 0x8e, 0x9a, 0xfd, 0x78, 0x02, 0x88, 0xb6, 0x76 } };
static std::vector<std::unique_ptr<CEffectPreview>> vecEffectPreviews;
static CThread cTickThread;
static std::thread cConfigDialogThread;
static HANDLE hConfigDialogCancel = nullptr;
static HRESULT hrConfigDialog = E_UNEXPECTED;
static std::wstring strConfigDialogPathW;
static BOOL bCloseAfterConfigDialog = FALSE;

// -----------------------------------------------------------------------------

static HRESULT InitializeWebWindow(_In_ HINSTANCE hInstance) noexcept;
static VOID Finalize() noexcept;

static VOID TimerTick() noexcept;

static VOID OnAudioData(_In_ const float *lpfPCM, _In_ UINT32 ulSamplesCount, _In_ UINT64 ullDevicePosition,
                        _In_ UINT64 ullCaptureQpcPosition);

static HRESULT CreateSpectrumColorAudioProcessor();
static HRESULT CreateBandSpectrumAudioProcessor();
static HRESULT CreateTrebleStrobeAudioProcessor();
static HRESULT PrepareDevices(_In_ const CConfig &sConfig, _Inout_ ConfiguredRuntime_t &sState) noexcept;
static HRESULT LoadConfiguration(_In_z_ LPCWSTR szPathW, _Out_opt_ std::string *lpstrError = nullptr) noexcept;
static HRESULT CreateEffectPreviews() noexcept;
static HRESULT InitializeDashboard(_In_ HINSTANCE hInstance, _In_ HWND hParent) noexcept;
static HRESULT InitializeDashboardImpl(_In_ HINSTANCE hInstance, _In_ HWND hParent);
static VOID ConfigurationDialogFinished() noexcept;

// -----------------------------------------------------------------------------

HRESULT RunStreamerRuntime(_In_ HINSTANCE hInstance, _In_opt_z_ LPCSTR szStartupError) noexcept
{
    CComStart cComStart(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    CWinsockStart cWinsockStart;
    HRESULT hRes;

    if (!cComStart.Succeeded())
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize COM.", L"Audio Light Streamer", cComStart.HResult());
        return cComStart.HResult();
    }
    if (!cWinsockStart.Succeeded())
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize Winsock.", L"Audio Light Streamer", cWinsockStart.HResult());
        return cWinsockStart.HResult();
    }

    // Create the dashboard before reporting startup errors or loading a configuration.
    hRes = InitializeWebWindow(hInstance);
    if (SUCCEEDED(hRes))
    {
        if (szStartupError)
        {
            (void)TranslateToHresult([&]()
            {
                cDashboardHost.ReportError(szStartupError);
            });
        }
        else if (!GetStartupOptions().strConfigPathW.empty())
        {
            std::string strError;

            if (FAILED(LoadConfiguration(GetStartupOptions().strConfigPathW.c_str(), &strError)))
            {
                (void)TranslateToHresult([&]()
                {
                    cDashboardHost.ReportError(strError.empty() ? "Unable to load configuration." : strError);
                });
            }
        }

        // Keep dispatching window and WebView events until the dashboard closes.
        MSG sMessage{};
        INT iResult;

        while ((iResult = GetMessageW(&sMessage, nullptr, 0, 0)) > 0)
        {
            TranslateMessage(&sMessage);
            DispatchMessageW(&sMessage);
        }
        hRes = iResult < 0 ? HRESULT_FROM_WIN32(GetLastError()) : S_OK;
    }
    Finalize();
    return hRes;
}

// -----------------------------------------------------------------------------

static HRESULT InitializeWebWindow(_In_ HINSTANCE hInstance) noexcept
{
    HRESULT hRes;

    // Prepare the analyzer and its visualization history before starting audio capture.
    hRes = cAudioAnalyzer.Initialize(static_cast<float>(ulProcessingSampleRate));
    if (SUCCEEDED(hRes))
    {
        hRes = cVisualizationSnapshot.InitializeHistory(cAudioAnalyzer.GetFftMagnitudeCount(), cAudioAnalyzer.GetFftMagnitudeFullScale());
    }
    if (SUCCEEDED(hRes))
    {
        hRes = cWebWindow.Initialize(hInstance);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = TranslateToHresult([&]()
        {
            cWebAudioSource = std::make_unique<CAudioSourceController>(OnAudioData);
            cActiveState = std::make_unique<ConfiguredRuntime_t>();
        });
    }
    if (SUCCEEDED(hRes))
    {
        hRes = CreateSpectrumColorAudioProcessor();
    }
    if (SUCCEEDED(hRes))
    {
        hRes = CreateBandSpectrumAudioProcessor();
    }
    if (SUCCEEDED(hRes))
    {
        hRes = CreateTrebleStrobeAudioProcessor();
    }
    if (SUCCEEDED(hRes))
    {
        hRes = CreateEffectPreviews();
    }

    // Start periodic updates only after the processors and previews are ready.
    if (SUCCEEDED(hRes))
    {
        hRes = cTickThread.Start([](_In_ CThread &thread) -> DWORD
        {
            while (thread.CheckForAbort(10) == HRESULT_FROM_WIN32(ERROR_TIMEOUT))
            {
                TimerTick();
            }
            return 0;
        });
    }
    if (SUCCEEDED(hRes))
    {
        hRes = cWebAudioSource->Start();
    }
    if (SUCCEEDED(hRes))
    {
        hRes = InitializeDashboard(hInstance, cWebWindow.GetHwnd());
    }
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize the Streamer window.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    // Defer window shutdown until an outstanding native file dialog has closed.
    hRes = TranslateToHresult([]()
    {
        cWebWindow.SetCloseHandler([]()
        {
            if (cConfigDialogThread.joinable())
            {
                bCloseAfterConfigDialog = TRUE;
                SetEvent(hConfigDialogCancel);
                return FALSE;
            }
            return cDashboardHost.RequestClose();
        });
        cWebWindow.SetConfigurationFinishedHandler(ConfigurationDialogFinished);
        cWebWindow.SetResizeHandler([]()
        {
            cDashboardHost.Resize();
        });
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    cWebWindow.Show();
    return S_OK;
}

static HRESULT PrepareDevices(_In_ const CConfig &sConfig, _Inout_ ConfiguredRuntime_t &sState) noexcept
{
    HRESULT hRes;

    try
    {
        // Instantiate all lighting panels before starting a shared AudioLight Node connection.
        for (const CConfig::Device &dev : sConfig.m_vecDevices)
        {
            CAudioLightNodeDevice *lpNodeDevice = nullptr;
            CGoveeStripDevice *lpGoveeStripDevice = nullptr;
            BOOL bGovee;

            bGovee = (dev.vecLighting[0].eType == CConfig::DeviceType::GoveeStrip) ? TRUE : FALSE;
            if (bGovee != FALSE)
            {
                std::unique_ptr<CGoveeStripDevice> goveeStripDevice;

                hRes = TranslateToHresult([&]()
                {
                    goveeStripDevice = std::make_unique<CGoveeStripDevice>();
                });
                if (SUCCEEDED(hRes))
                {
                    hRes = goveeStripDevice->SetupEndpoint(dev.strHost.c_str());
                }
                if (FAILED(hRes))
                {
                    return hRes;
                }
                lpGoveeStripDevice = goveeStripDevice.get();
                hRes = TranslateToHresult([&]()
                {
                    sState.vecGovee.push_back(std::move(goveeStripDevice));
                });
                if (FAILED(hRes))
                {
                    return hRes;
                }
            }
            else
            {
                std::unique_ptr<CAudioLightNodeDevice> nodeDevice;

                hRes = TranslateToHresult([&]()
                {
                    nodeDevice = std::make_unique<CAudioLightNodeDevice>();
                });
                if (SUCCEEDED(hRes))
                {
                    hRes = nodeDevice->SetupCommInfo(dev.strHost.c_str(), dev.strUserName.c_str(), dev.aPrivateKey,
                                                     dev.strFingerprint.c_str(), static_cast<BYTE>(dev.vecLighting.size()));
                }
                if (FAILED(hRes))
                {
                    return hRes;
                }

                lpNodeDevice = nodeDevice.get();
                hRes = TranslateToHresult([&]()
                {
                    sState.vecNodes.push_back(std::move(nodeDevice));
                });
                if (FAILED(hRes))
                {
                    return hRes;
                }
            }

            for (SIZE_T nLightingIndex = 0; const CConfig::Lighting &lighting : dev.vecLighting)
            {
                std::unique_ptr<CBaseLighting> lightingDevice;
                std::wstring strPanelName = dev.strName;

                if (dev.vecLighting.size() > 1)
                {
                    strPanelName += L" - Light #";
                    strPanelName += std::to_wstring(nLightingIndex + 1);
                }

                switch (lighting.eType)
                {
                case CConfig::DeviceType::Rgb5050:
                {
                    std::unique_ptr<CRgb5050Lighting> rgbLighting;

                    hRes = TranslateToHresult([&]()
                    {
                        rgbLighting = std::make_unique<CRgb5050Lighting>(cAudioProcessors);
                    });
                    if (SUCCEEDED(hRes))
                    {
                        hRes = rgbLighting->SetupEffects(lighting.sEffects);
                    }
                    if (SUCCEEDED(hRes))
                    {
                        hRes = rgbLighting->SetupNodeDevice(lpNodeDevice, static_cast<BYTE>(nLightingIndex));
                    }
                    lightingDevice = std::move(rgbLighting);
                }
                break;

                case CConfig::DeviceType::Dmx:
                {
                    std::unique_ptr<CDmxLighting> dmxLighting;

                    hRes = TranslateToHresult([&]()
                    {
                        dmxLighting = std::make_unique<CDmxLighting>(cAudioProcessors);
                    });
                    if (SUCCEEDED(hRes))
                    {
                        hRes = dmxLighting->SetupFixtures(lighting.vecDmxFixtures);
                    }
                    if (SUCCEEDED(hRes))
                    {
                        hRes = dmxLighting->SetupNodeDevice(lpNodeDevice, static_cast<BYTE>(nLightingIndex));
                    }
                    lightingDevice = std::move(dmxLighting);
                }
                break;

                case CConfig::DeviceType::Ws281x:
                {
                    std::unique_ptr<CWs281xLighting> wsLighting;

                    hRes = TranslateToHresult([&]()
                    {
                        wsLighting = std::make_unique<CWs281xLighting>(cAudioProcessors);
                    });
                    if (SUCCEEDED(hRes))
                    {
                        hRes = wsLighting->SetupEffects(lighting.sEffects);
                    }
                    if (SUCCEEDED(hRes))
                    {
                        hRes = wsLighting->SetupNodeDevice(lpNodeDevice, static_cast<BYTE>(nLightingIndex));
                    }
                    lightingDevice = std::move(wsLighting);
                }
                break;

                case CConfig::DeviceType::GoveeStrip:
                {
                    std::unique_ptr<CGoveeStripLighting> goveeLighting;

                    hRes = TranslateToHresult([&]()
                    {
                        goveeLighting = std::make_unique<CGoveeStripLighting>(cAudioProcessors);
                    });
                    if (SUCCEEDED(hRes))
                    {
                        hRes = goveeLighting->SetupSupportsRazer(lighting.bSupportsRazer);
                    }
                    if (SUCCEEDED(hRes) && lighting.bSupportsRazer != FALSE)
                    {
                        hRes = goveeLighting->SetupStripLength(lighting.nStripLength);
                    }
                    if (SUCCEEDED(hRes))
                    {
                        hRes = goveeLighting->SetupEffects(lighting.sEffects);
                    }
                    if (SUCCEEDED(hRes))
                    {
                        hRes = goveeLighting->SetupGoveeStripDevice(lpGoveeStripDevice);
                    }
                    lightingDevice = std::move(goveeLighting);
                }
                break;

                default:
                    hRes = E_NOTIMPL;
                    break;
                }
                if (FAILED(hRes))
                {
                    return hRes;
                }

                hRes = lightingDevice->SetupDeviceInfo(strPanelName.c_str());
                if (SUCCEEDED(hRes))
                {
                    hRes = TranslateToHresult([&]()
                    {
                        sState.vecLighting.push_back(std::move(lightingDevice));
                    });
                }
                if (FAILED(hRes))
                {
                    return hRes;
                }

                nLightingIndex += 1;
            }
        }

        return S_OK;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (...)
    {
        return E_UNEXPECTED;
    }
}

static VOID Finalize() noexcept
{
    if (cConfigDialogThread.joinable())
    {
        HANDLE hThread;
        HRESULT hRes;

        SetEvent(hConfigDialogCancel);
        hThread = cConfigDialogThread.native_handle();

        while (MsgWaitForMultipleObjects(1, &hThread, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
        {
            MSG sMessage{};

            while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
            {
                if (sMessage.message != WM_QUIT && sMessage.message != CStreamerMainWindow::CONFIGURATION_FINISHED)
                {
                    TranslateMessage(&sMessage);
                    DispatchMessageW(&sMessage);
                }
            }
        }
        hRes = TranslateToHresult([]()
        {
            cConfigDialogThread.join();
        });
        if (FAILED(hRes))
        {
            ErrorMessageBoxW(cWebWindow.GetHwnd(), L"Unable to finish the configuration file chooser.", L"Audio Light Streamer", hRes);
            return;
        }
        CloseHandle(hConfigDialogCancel);
        hConfigDialogCancel = nullptr;
    }
    cTickThread.Stop();
    cDashboardHost.Stop();
    if (cWebAudioSource)
    {
        cWebAudioSource->Stop();
    }
    cWebWindow.Finalize();
    cWebAudioSource.reset();
    vecEffectPreviews.clear();
    cActiveState.reset();
    ClearAppConfig(cActiveConfig);
    cAudioProcessors.Clear();
}

static VOID TimerTick() noexcept
{
    for (const std::shared_ptr<CBaseAudioProcessor> &audioProc : cAudioProcessors.All())
    {
        audioProc->TimerTick();
    }

    CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);

    if (cActiveState)
    {
        for (const std::unique_ptr<CBaseLighting> &lighting : cActiveState->vecLighting)
        {
            lighting->TimerTick();
        }
    }
    for (const std::unique_ptr<CEffectPreview> &effectPreview : vecEffectPreviews)
    {
        effectPreview->TimerTick();
    }
}

static VOID OnAudioData(_In_ const float *lpfPCM, _In_ UINT32 ulSamplesCount, _In_ UINT64 ullDevicePosition,
                        _In_ UINT64 ullCaptureQpcPosition)
{
    CAudioAnalyzer::Frame_t sFrame;
    LARGE_INTEGER qpcCallback;

    cAudioAnalyzer.Analyze(lpfPCM, ulSamplesCount, sFrame);
    qpcCallback = {};
    ::QueryPerformanceCounter(&qpcCallback);
    sFrame.ullCaptureDevicePosition = ullDevicePosition;
    sFrame.ullCaptureQpcPosition = ullCaptureQpcPosition;
    sFrame.ullCallbackQpcPosition = static_cast<UINT64>(qpcCallback.QuadPart);
    cVisualizationSnapshot.TryPublish(sFrame);

    for (const std::shared_ptr<CBaseAudioProcessor> &audioProc : cAudioProcessors.All())
    {
        audioProc->Process(sFrame);
    }

    cEffectBuilder.Process(sFrame, GetCurrentTimeMs());

    {
        CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);

        if (cActiveState)
        {
            for (const std::unique_ptr<CBaseLighting> &lighting : cActiveState->vecLighting)
            {
                lighting->Process(sFrame);
            }
            for (const std::unique_ptr<CEffectPreview> &effectPreview : vecEffectPreviews)
            {
                effectPreview->Process(sFrame, GetCurrentTimeMs());
            }
        }
    }
}

static HRESULT CreateSpectrumColorAudioProcessor()
{
    std::shared_ptr<CSpectrumColorAudioProcessor> spectrumColorAudioProc;
    CSpectrumColorAudioProcessor::Config sSpectrumColorProcConfig;
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        spectrumColorAudioProc = std::make_shared<CSpectrumColorAudioProcessor>();
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create spectrum color audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    sSpectrumColorProcConfig = CSpectrumColorAudioProcessor::GetDefaultConfig();
    sSpectrumColorProcConfig.ulSampleRate = ulProcessingSampleRate;
    spectrumColorAudioProc->Initialize(sSpectrumColorProcConfig);

    return cAudioProcessors.Add(spectrumColorAudioProc);
}

static HRESULT CreateBandSpectrumAudioProcessor()
{
    std::shared_ptr<CBandSpectrumAudioProcessor> bandSpectrumAudioProc;
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        bandSpectrumAudioProc = std::make_shared<CBandSpectrumAudioProcessor>();
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create band spectrum audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    return cAudioProcessors.Add(bandSpectrumAudioProc);
}

static HRESULT CreateTrebleStrobeAudioProcessor()
{
    std::shared_ptr<CTrebleStrobeAudioProcessor> trebleStrobeAudioProc;
    CTrebleStrobeAudioProcessor::Config sTrebleStrobeProcConfig;
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        trebleStrobeAudioProc = std::make_shared<CTrebleStrobeAudioProcessor>();
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create treble strobe audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    sTrebleStrobeProcConfig = CTrebleStrobeAudioProcessor::GetDefaultConfig();
    hRes = trebleStrobeAudioProc->Initialize(sTrebleStrobeProcConfig, ulProcessingSampleRate);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize treble strobe audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    return cAudioProcessors.Add(trebleStrobeAudioProc);
}

static HRESULT LoadConfiguration(_In_z_ LPCWSTR szPathW, _Out_opt_ std::string *lpstrError) noexcept
{
    CConfig cCandidateConfig;
    std::unique_ptr<ConfiguredRuntime_t> cCandidate;
    std::unique_ptr<ConfiguredRuntime_t> cPrevious;
    std::vector<std::unique_ptr<CLightingEffectDirector>> vecDirectors;
    std::wstring strPublishedPathW;
    const LPCSTR *lpszEffectIds;
    SIZE_T nEffectCount;
    SIZE_T nPreview = 0;
    HRESULT hRes;

    // Prepare the replacement completely before taking the current configuration offline.
    hRes = ReadAppConfig(szPathW, cCandidateConfig, lpstrError);
    if (FAILED(hRes))
    {
        return hRes;
    }
    hRes = TranslateToHresult([&]()
    {
        strPublishedPathW = szPathW;
        cCandidate = std::make_unique<ConfiguredRuntime_t>();
        vecDirectors.reserve(vecEffectPreviews.size());
    });
    if (SUCCEEDED(hRes))
    {
        hRes = PrepareDevices(cCandidateConfig, *cCandidate);
    }
    lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    for (SIZE_T nEffect = 0; SUCCEEDED(hRes) && nEffect < nEffectCount; nEffect++)
    {
        std::unique_ptr<CLightingEffectDirector> cDirector;

        hRes = vecEffectPreviews[nPreview++]->PrepareConfiguration(cAudioProcessors, cCandidateConfig, static_cast<ULONGLONG>(nEffect + 1),
                                                                   cDirector);
        if (SUCCEEDED(hRes))
        {
            hRes = TranslateToHresult([&]()
            {
                vecDirectors.push_back(std::move(cDirector));
            });
        }
    }
    if (FAILED(hRes))
    {
        ClearAppConfig(cCandidateConfig);
        if (lpstrError)
        {
            (void)TranslateToHresult([&]()
            {
                *lpstrError = "Unable to prepare configuration.";
            });
        }
        else
        {
            ErrorMessageBoxW(nullptr, L"Unable to prepare configuration.", L"Audio Light Streamer", hRes);
        }
        return hRes;
    }

    // Remove the active group from the audio and timer paths while its replacement starts.
    {
        CReaderWriterMutex::CAutoExclusiveLock lock(cConfiguredLock);

        cPrevious.swap(cActiveState);
    }
    if (SUCCEEDED(hRes))
    {
        for (const std::unique_ptr<CAudioLightNodeDevice> &node : cCandidate->vecNodes)
        {
            hRes = node->Init();
            if (FAILED(hRes))
            {
                break;
            }
        }
    }
    if (FAILED(hRes))
    {
        // Restore the previous configuration if any replacement node fails to start.
        {
            CReaderWriterMutex::CAutoExclusiveLock lock(cConfiguredLock);

            cActiveState.swap(cPrevious);
        }
        ClearAppConfig(cCandidateConfig);
        if (lpstrError)
        {
            (void)TranslateToHresult([&]()
            {
                *lpstrError = "Unable to activate configuration.";
            });
        }
        else
        {
            ErrorMessageBoxW(nullptr, L"Unable to activate configuration.", L"Audio Light Streamer", hRes);
        }
        return hRes;
    }

    // Publish the devices, previews, path, and generation as one consistent state.
    {
        CReaderWriterMutex::CAutoExclusiveLock lock(cConfiguredLock);

        for (SIZE_T n = 0; n < vecDirectors.size(); n++)
        {
            vecEffectPreviews[n]->ApplyConfiguration(std::move(vecDirectors[n]));
        }
        cActiveState.swap(cCandidate);
        cActiveConfig.m_vecDevices.swap(cCandidateConfig.m_vecDevices);
        strDashboardPathW.swap(strPublishedPathW);
        ullDashboardGeneration++;
    }
    ClearAppConfig(cCandidateConfig);
    return S_OK;
}

static std::string DashboardUtf8(_In_z_ LPCWSTR szTextW)
{
    int nLength;

    if (!szTextW || !*szTextW)
    {
        return {};
    }
    nLength = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, szTextW, -1, nullptr, 0, nullptr, nullptr);

    if (nLength <= 1)
    {
        return {};
    }
    std::string strText(static_cast<SIZE_T>(nLength), '\0');

    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, szTextW, -1, strText.data(), nLength, nullptr, nullptr))
    {
        return {};
    }
    strText.pop_back();
    return strText;
}

static std::string DashboardDeviceState()
{
    nlohmann::json jDevices = nlohmann::json::array();
    BOOL bTrebleParameterized = FALSE;
    BOOL bTrebleFound = FALSE;
    CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);
    auto InspectTreble = [&](_In_ const CConfig::EffectSelection &sEffects)
    {
        for (const CConfig::EffectStack &vecStack : sEffects.vecStacks)
        {
            for (const CConfig::EffectReference &sEffect : vecStack)
            {
                if (!bTrebleFound && sEffect.strId == "treble-strobe")
                {
                    bTrebleFound = TRUE;
                    bTrebleParameterized = nlohmann::json::parse(sEffect.strParametersJson).contains("color") ? TRUE : FALSE;
                }
            }
        }
    };
    for (const CConfig::Device &sDevice : cActiveConfig.m_vecDevices)
    {
        for (const CConfig::Lighting &sLighting : sDevice.vecLighting)
        {
            InspectTreble(sLighting.sEffects);
            for (const CConfig::DmxFixture &sFixture : sLighting.vecDmxFixtures)
            {
                InspectTreble(sFixture.sEffects);
            }
        }
    }
    if (cActiveState)
    {
        for (SIZE_T n = 0; n < cActiveState->vecLighting.size(); n++)
        {
            CBaseLighting *lpLighting = cActiveState->vecLighting[n].get();
            WCHAR szStatusW[128]{};

            lpLighting->GetDeviceStatus(szStatusW, _countof(szStatusW));
            jDevices.push_back({ { "index", n },
                                 { "name", DashboardUtf8(lpLighting->GetDeviceName()) },
                                 { "type", lpLighting->GetType() },
                                 { "status", DashboardUtf8(szStatusW) },
                                 { "manual", lpLighting->SupportsManualColorActions() != FALSE } });
        }
    }
    return nlohmann::json({ { "generation", std::to_string(ullDashboardGeneration) },
                            { "configPath", DashboardUtf8(strDashboardPathW.c_str()) },
                            { "trebleParameterized", bTrebleParameterized != FALSE },
                            { "devices", std::move(jDevices) } })
        .dump();
}

static HRESULT DashboardManualAction(_In_ const std::string &strGeneration, _In_ const std::vector<SIZE_T> &vecTargets,
                                     _In_ const std::string &strAction, _In_ BYTE uRed, _In_ BYTE uGreen, _In_ BYTE uBlue) noexcept
{
    HRESULT hResult = S_OK;
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);

        if (!cActiveState || strGeneration != std::to_string(ullDashboardGeneration) || vecTargets.empty())
        {
            throw E_INVALIDARG;
        }
        std::vector<BOOL> vecSeen(cActiveState->vecLighting.size(), FALSE);

        for (SIZE_T nTarget : vecTargets)
        {
            if (nTarget >= cActiveState->vecLighting.size() || vecSeen[nTarget] ||
                !cActiveState->vecLighting[nTarget]->SupportsManualColorActions())
            {
                throw E_INVALIDARG;
            }
            vecSeen[nTarget] = TRUE;
        }
        ManualColorAction_t sAction{};

        if (strAction == "color")
        {
            sAction.eType = ManualColorActionType_t::SetFixedPaletteColor;
            sAction.uRed = uRed;
            sAction.uGreen = uGreen;
            sAction.uBlue = uBlue;
        }
        else if (strAction == "brighter")
        {
            sAction.eType = ManualColorActionType_t::IncreaseBrightness;
        }
        else if (strAction == "darker")
        {
            sAction.eType = ManualColorActionType_t::DecreaseBrightness;
        }
        else if (strAction == "automatic")
        {
            sAction.eType = ManualColorActionType_t::ReturnToAutomaticMode;
        }
        else
        {
            throw E_INVALIDARG;
        }
        for (SIZE_T nTarget : vecTargets)
        {
            HRESULT hrAction;

            hrAction = cActiveState->vecLighting[nTarget]->OnManualColorAction(sAction);

            if (FAILED(hrAction) && SUCCEEDED(hResult))
            {
                hResult = hrAction;
            }
        }
    });
    return FAILED(hRes) ? hRes : hResult;
}

static HRESULT InitializeDashboard(_In_ HINSTANCE hInstance, _In_ HWND hParent) noexcept
{
    HRESULT hResult = E_UNEXPECTED;
    HRESULT hRes;

    // Callback wrappers may allocate while the dashboard is being registered.
    hRes = TranslateToHresult([&]()
    {
        hResult = InitializeDashboardImpl(hInstance, hParent);
    });
    return FAILED(hRes) ? hRes : hResult;
}

static HRESULT InitializeDashboardImpl(_In_ HINSTANCE hInstance, _In_ HWND hParent)
{
    CAudioSourceController *lpAudioSource = cWebAudioSource.get();
    HRESULT hRes;

    if (!lpAudioSource)
    {
        return E_UNEXPECTED;
    }

    auto fnReportError = [](_In_ HRESULT hr)
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize the dashboard. Check that WebView2 is installed.", L"Audio Light Streamer", hr);
    };
    auto fnCreateMetadata = []()
    {
        return CreateEffectBuilderMetadata().dump();
    };
    auto fnValidateDraft = [](_In_ const std::string &strText, _Inout_ std::string &strReason) -> bool
    {
        try
        {
            CConfig::EffectSelection sSelection;

            return SUCCEEDED(ValidateEffectBuilderDraft(nlohmann::json::parse(strText), sSelection, strReason));
        }
        catch (...)
        {
            strReason = "Invalid lighting JSON.";
            return false;
        }
    };
    hRes = cDashboardHost.Start(hParent, hInstance, cVisualizationSnapshot, fnReportError, lpAudioSource, fnCreateMetadata,
                                fnValidateDraft);
    if (FAILED(hRes))
    {
        return hRes;
    }

    auto fnBeginPreview = [lpAudioSource]()
    {
        return cEffectBuilder.BeginEmbedded(cAudioProcessors, *lpAudioSource);
    };
    auto fnConfigurePreview = [](_In_ const std::string &strJson, _In_ SIZE_T nSelected, _In_ BOOL bPlaylist,
                                    _Inout_ std::string &strReason)
    {
        return cEffectBuilder.ConfigureEmbedded(strJson, nSelected, bPlaylist, strReason);
    };
    auto fnReadPreview = [](_Inout_updates_bytes_(72) BYTE *lpColors, _Inout_ std::string &strLabel, _Out_ BOOL &bActive,
                            _Out_ BOOL &bTemporary)
    {
        return cEffectBuilder.GetEmbeddedPreview(lpColors, strLabel, bActive, bTemporary);
    };
    auto fnEndPreview = []()
    {
        cEffectBuilder.EndEmbedded();
    };

    cDashboardHost.SetPreviewCallbacks(fnBeginPreview, fnConfigurePreview, fnReadPreview, fnEndPreview);

    auto fnConfigureSmallPreviews = [](_In_ const std::string &strJson)
    {
        return cEffectBuilder.ConfigureSmallPreviews(strJson);
    };
    auto fnReadSmallPreviews = []()
    {
        return cEffectBuilder.GetSmallPreviews();
    };

    cDashboardHost.SetSmallPreviewCallbacks(fnConfigureSmallPreviews, fnReadSmallPreviews);

    auto fnEffectNames = []()
    {
        std::vector<std::string> vecNames;

        vecNames.reserve(cAudioProcessors.All().size() + vecEffectPreviews.size());
        for (const std::shared_ptr<CBaseAudioProcessor> &processor : cAudioProcessors.All())
        {
            vecNames.emplace_back(processor->GetType());
        }
        for (const std::unique_ptr<CEffectPreview> &cPreview : vecEffectPreviews)
        {
            vecNames.emplace_back(cPreview->GetEffectId());
        }
        return vecNames;
    };
    auto fnEffectFrames = [](_Inout_updates_bytes_(nCapacity * 72) BYTE *lpColors, _Inout_updates_(nCapacity) BYTE *lpValid,
                                _In_ SIZE_T nCapacity) -> SIZE_T
    {
        CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);
        SIZE_T nCount = 0;

        for (const std::shared_ptr<CBaseAudioProcessor> &processor : cAudioProcessors.All())
        {
            if (nCount >= nCapacity)
            {
                break;
            }
            lpValid[nCount] = processor->GetVisualization(lpColors + nCount * 72) ? 1 : 0;
            nCount++;
        }
        for (const std::unique_ptr<CEffectPreview> &preview : vecEffectPreviews)
        {
            if (nCount >= nCapacity)
            {
                break;
            }
            lpValid[nCount] = preview->GetVisualization(lpColors + nCount * 72) ? 1 : 0;
            nCount++;
        }
        return nCount;
    };
    cDashboardHost.SetEffectCallbacks(fnEffectNames, fnEffectFrames);

    cDashboardHost.SetProcessorDetailsCallback([](_Inout_updates_(48) float *lpfValues, _Out_writes_(2) UINT32 *lpValid,
                                                  _Inout_ UINT64 &ullSample)
    {
        CSpectrumColorAudioProcessor *lpSpectrum;
        CTrebleStrobeAudioProcessor *lpTreble;

        lpSpectrum = dynamic_cast<CSpectrumColorAudioProcessor *>(cAudioProcessors.FindByType("SpectrumColor"));
        lpTreble = dynamic_cast<CTrebleStrobeAudioProcessor *>(cAudioProcessors.FindByType("TrebleStrobe"));

        lpValid[0] = lpSpectrum && lpSpectrum->GetDiagnostics(lpfValues) ? 1U : 0U;
        lpValid[1] = lpTreble && lpTreble->GetDiagnostics(lpfValues + 24, ullSample) ? 1U : 0U;
    });

    cDashboardHost.SetDeviceFramesCallback([](_Inout_updates_bytes_(nCapacity * 72) BYTE *lpColors,
                                              _Inout_updates_(nCapacity) BYTE *lpValid, _In_ SIZE_T nCapacity) -> SIZE_T
    {
        CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);
        SIZE_T nCount;

        if (!cActiveState)
        {
            return 0;
        }
        nCount = (std::min)(nCapacity, cActiveState->vecLighting.size());

        for (SIZE_T n = 0; n < nCount; n++)
        {
            lpValid[n] = cActiveState->vecLighting[n]->GetVisualization(lpColors + n * 72) ? 1 : 0;
        }
        return nCount;
    });

    auto fnChooseConfiguration = [hParent]() -> std::string
    {
        if (cConfigDialogThread.joinable())
        {
            return "The configuration file chooser is already open.";
        }
        hConfigDialogCancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!hConfigDialogCancel)
        {
            return "Unable to open the configuration file chooser.";
        }
        try
        {
            cConfigDialogThread = std::thread([hParent]()
            {
                try
                {
                    hrConfigDialog = SelectConfigFile(STREAMER_GUID, hParent, strConfigDialogPathW, FALSE, hConfigDialogCancel);
                }
                catch (...)
                {
                    hrConfigDialog = E_FAIL;
                }
                PostMessageW(hParent, CStreamerMainWindow::CONFIGURATION_FINISHED, 0, 0);
            });
        }
        catch (...)
        {
            CloseHandle(hConfigDialogCancel);
            hConfigDialogCancel = nullptr;
            return "Unable to open the configuration file chooser.";
        }
        return {};
    };

    cDashboardHost.SetDashboardCallbacks(DashboardDeviceState, DashboardManualAction, fnChooseConfiguration);

    return S_OK;
}

static VOID ConfigurationDialogFinished() noexcept
{
    std::string strError;
    HRESULT hRes;

    if (!cConfigDialogThread.joinable())
    {
        return;
    }
    hRes = TranslateToHresult([]()
    {
        cConfigDialogThread.join();
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(cWebWindow.GetHwnd(), L"Unable to finish the configuration file chooser.", L"Audio Light Streamer", hRes);
        return;
    }
    CloseHandle(hConfigDialogCancel);
    hConfigDialogCancel = nullptr;
    if (!bCloseAfterConfigDialog && SUCCEEDED(hrConfigDialog))
    {
        if (FAILED(LoadConfiguration(strConfigDialogPathW.c_str(), &strError)) && strError.empty())
        {
            hRes = TranslateToHresult([&]()
            {
                strError = "Unable to load configuration.";
            });
        }
    }
    else if (!bCloseAfterConfigDialog && hrConfigDialog != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        hRes = TranslateToHresult([&]()
        {
            strError = "Unable to open the configuration file chooser.";
        });
    }
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(cWebWindow.GetHwnd(), L"Unable to report the configuration error.", L"Audio Light Streamer", hRes);
    }
    strConfigDialogPathW.clear();
    cDashboardHost.ConfigurationFinished(strError);
    if (bCloseAfterConfigDialog)
    {
        bCloseAfterConfigDialog = FALSE;
        PostMessageW(cWebWindow.GetHwnd(), WM_CLOSE, 0, 0);
    }
}

static HRESULT CreateEffectPreviews() noexcept
{
    const LPCSTR *lpszEffectIds;
    SIZE_T nEffectCount;
    HRESULT hRes;

    lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    hRes = TranslateToHresult([&]()
    {
        vecEffectPreviews.reserve(nEffectCount);
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    for (SIZE_T nEffect = 0; nEffect < nEffectCount; nEffect++)
    {
        std::unique_ptr<CEffectPreview> cEffectPreview;

        hRes = TranslateToHresult([&]()
        {
            cEffectPreview = std::make_unique<CEffectPreview>(lpszEffectIds[nEffect]);
        });
        if (FAILED(hRes))
        {
            return hRes;
        }

        hRes = cEffectPreview->Initialize(cAudioProcessors, cActiveConfig, static_cast<ULONGLONG>(nEffect + 1));
        if (FAILED(hRes))
        {
            return hRes;
        }

        hRes = TranslateToHresult([&]()
        {
            vecEffectPreviews.push_back(std::move(cEffectPreview));
        });
        if (FAILED(hRes))
        {
            return hRes;
        }
    }
    return S_OK;
}
