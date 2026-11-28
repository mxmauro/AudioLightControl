#define _CRT_SECURE_NO_WARNINGS
#include "AppConfig.h"
#include "Audio\AudioAnalysis.h"
#include "CommandLine.h"
#include "Devices\AudioLightNodeDevice.h"
#include "Devices\GoveeStripDevice.h"
#include "Lighting\BaseLighting.h"
#include "Lighting\DmxLighting.h"
#include "Lighting\GoveeStripLighting.h"
#include "Lighting\Rgb5050Lighting.h"
#include "Lighting\SharedManualColorControl.h"
#include "Lighting\Ws281xLighting.h"
#include "Engine.h"
#include "EffectPreviewWindow.h"
#include "FourPaneShell.h"
#include "Monitors\AudioAnalysisMonitor.h"
#include "Monitors\BaseMonitor.h"
#include "AudioCapture.h"
#include "Processors\BaseAudioProcessor.h"
#include "Processors\BandSpectrum.h"
#include "Processors\SpectrumColor.h"
#include "Processors\TrebleStrobe.h"
#include "TUI\TUiFrameWindow.h"
#include "TUI\TUiWindowManager.h"
#include "Utils\Exception2HR.h"
#include "Utils\MessageBoxUtils.h"
#include "Utils\Timer.h"
#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include "resource.h"

// -----------------------------------------------------------------------------

typedef struct PanelGrid_s {
    INT iTotalCols, iTotalRows;
    INT iMaxRowHeight;
    INT iCurrentX;
    INT iCurrentY;
} PanelGrid_t;

// -----------------------------------------------------------------------------

static CFourPaneShell cShell;
static CAudioCapture cAudioCapture;
static CAudioAnalyzer cAudioAnalyzer;
static CAudioProcessors cAudioProcessors;
static CMonitorList vecMonitors;
static CLightingList vecLighting;
static std::vector<std::unique_ptr<CAudioLightNodeDevice>> vecAudioLightNodeDevices;
static std::vector<std::unique_ptr<CGoveeStripDevice>> vecGoveeStripDevices;
static std::unique_ptr<CSharedManualColorControlWindow> cSharedManualColorControlWindow;
static std::vector<std::unique_ptr<CEffectPreviewWindow>> vecEffectPreviews;
static CThread cTickThread;

// -----------------------------------------------------------------------------

static HRESULT Initialize(_In_ HINSTANCE hInstance) noexcept;
static VOID Finalize() noexcept;

static VOID TimerTick() noexcept;

static VOID OnAudioData(_In_ const float *lpfPCM, _In_ UINT32 ulSamplesCount, _In_ UINT64 ullDevicePosition,
                        _In_ UINT64 ullCaptureQpcPosition);
static VOID OnErrorCallback(_In_ HRESULT hRes);

static HRESULT CreateSpectrumColorAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateBandSpectrumAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateTrebleStrobeAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateAudioAnalysisMonitor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateSharedManualColorControlWindow(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateEffectPreviews(_Inout_ PanelGrid_t &sPanelGrid) noexcept;

static HRESULT LoadWindowPosition(_In_ CBaseAudioProcessor *lpAudioProc, _In_ CTUiWindow *lpAttachedWindow,
                                  _Inout_ PanelGrid_t &sPanelGrid, _Out_ INT &iX, _Out_ INT &iY);
static HRESULT LoadWindowPosition(_In_ CBaseMonitor *lpMonitor, _In_ CTUiWindow *lpAttachedWindow,
                                  _Inout_ PanelGrid_t &sPanelGrid, _Out_ INT &iX, _Out_ INT &iY);
static HRESULT LoadWindowPosition(_In_ CBaseLighting *lpLighting, _In_ CTUiWindow *lpAttachedWindow,
                                  _Inout_ PanelGrid_t &sPanelGrid, _Out_ INT &iX, _Out_ INT &iY);
static HRESULT LoadWindowPositionCommon(_In_ HRESULT hRes, _In_ CTUiWindow *lpWnd, _Inout_ PanelGrid_t &sPanelGrid, _Inout_ INT &iX,
                                        _Inout_ INT &iY);
static BOOL IsBuiltInAudioProcessorEffect(_In_z_ LPCSTR szEffectId) noexcept;
static VOID CalculateDevicesPaneTerminalSize(_In_ const CConfig &sConfig, _Out_ INT &iColumns, _Out_ INT &iRows) noexcept;

// -----------------------------------------------------------------------------

HRESULT RunEngine(_In_ HINSTANCE hInstance) noexcept
{
    HRESULT hRes;

    hRes = Initialize(hInstance);
    if (SUCCEEDED(hRes))
    {
        do
        {
            hRes = cShell.ProcessMessages(TRUE);
        }
        while (hRes == S_FALSE);
        Finalize();
    }
    return hRes;
}

// -----------------------------------------------------------------------------

static HRESULT Initialize(_In_ HINSTANCE hInstance) noexcept
{
    WCHAR szErrMsgBufW[512];
    CAudioCapture::Config sAudioCaptureConfig;
    CSpectrumColorAudioProcessor cSpectrumColorPreview;
    CBandSpectrumAudioProcessor cBandSpectrumPreview;
    CTrebleStrobeAudioProcessor cTrebleStrobePreview;
    CAudioAnalysisMonitor cAudioAnalysisPreview;
    const LPCSTR *lpszEffectIds;
    SIZE_T nEffectCount;
    INT iEffectsColumns;
    INT iEffectsRows;
    INT iDevicesColumns;
    INT iDevicesRows;
    INT iX, iY;
    PanelGrid_t sEffectsPanelGrid{};
    PanelGrid_t sAudioPanelGrid{};
    PanelGrid_t sDevicePanelGrid{};
    PanelGrid_t sColorPanelGrid{};
    const CmdLimeParameters &sCmdLineParams = GetCmdLimeParameters();
    HRESULT hRes;

    // Initialize audio capture engine settings from the selected command-line source.
    sAudioCaptureConfig = {};
    sAudioCaptureConfig.dwPid = sCmdLineParams.dwPid;
    sAudioCaptureConfig.bInputCapture = (sCmdLineParams.eAudioSource == CmdLineAudioSource_Input) ? TRUE : FALSE;
    sAudioCaptureConfig.szInputDeviceNameW = sCmdLineParams.strInputDeviceNameW.empty() ? nullptr
        : sCmdLineParams.strInputDeviceNameW.c_str();
    sAudioCaptureConfig.OnAudioDataCallback = OnAudioData;
    sAudioCaptureConfig.OnErrorCallback = OnErrorCallback;
    hRes = cAudioCapture.Initialize(sAudioCaptureConfig);
    if (FAILED(hRes))
    {
        if (sAudioCaptureConfig.bInputCapture != FALSE)
        {
            if (hRes == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) && sAudioCaptureConfig.szInputDeviceNameW)
            {
                swprintf_s(szErrMsgBufW, 512, L"Unable to find audio input device \"%s\".", sAudioCaptureConfig.szInputDeviceNameW);
                MessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", MB_OK | MB_ICONERROR);
            }
            else if (hRes == HRESULT_FROM_WIN32(ERROR_DUP_NAME))
            {
                swprintf_s(szErrMsgBufW, 512, L"More than one audio input device matches \"%s\".",
                           sAudioCaptureConfig.szInputDeviceNameW);
                MessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", MB_OK | MB_ICONERROR);
            }
            else
            {
                ErrorMessageBoxW(nullptr, L"Unable to initialize audio input capture.", L"Audio Light Streamer", hRes);
            }
        }
        else if (sAudioCaptureConfig.dwPid != 0)
        {
            ErrorMessageBoxW(nullptr, L"Unable to initialize audio capture. Make sure the specified process ID is correct and running.",
                             L"Audio Light Streamer", hRes);
        }
        else
        {
            ErrorMessageBoxW(nullptr, L"Unable to initialize audio capture.", L"Audio Light Streamer", hRes);
        }
        return hRes;
    }

    // Keep audio analysis frequency scaling aligned with the negotiated capture format.
    hRes = cAudioAnalyzer.Initialize((float)cAudioCapture.GetSampleRate());
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize audio analyzer.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    // Release the time-sensitive audio resources before terminal windows are destroyed.
    cShell.OnDestroy([]() -> VOID
    {
        cTickThread.Stop();
        cAudioCapture.Finalize();
    });

    // Four independently scrolling terminal panes are hosted by the native master window.
    lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    iEffectsColumns = (std::max)(cSpectrumColorPreview.GetDefaultWidth(), cBandSpectrumPreview.GetDefaultWidth());
    iEffectsColumns = (std::max)(iEffectsColumns, cTrebleStrobePreview.GetDefaultWidth());
    iEffectsColumns = (std::max)(iEffectsColumns, CEffectPreviewWindow::GetFrameWidth());
    iEffectsRows = cSpectrumColorPreview.GetDefaultHeight() + cBandSpectrumPreview.GetDefaultHeight() +
                   cTrebleStrobePreview.GetDefaultHeight();
    for (SIZE_T nEffect = 0; nEffect < nEffectCount; nEffect++)
    {
        if (IsBuiltInAudioProcessorEffect(lpszEffectIds[nEffect]) == FALSE)
        {
            iEffectsRows += CEffectPreviewWindow::GetFrameHeight(lpszEffectIds[nEffect]);
        }
    }
    cShell.ConfigureEffectsTerminal(iEffectsColumns, iEffectsRows);
    cShell.ConfigureAudioTerminal(cAudioAnalysisPreview.GetDefaultWidth(), cAudioAnalysisPreview.GetDefaultHeight());
    cShell.ConfigureColorTerminal(CSharedManualColorControlWindow::GetFrameWidth(),
                                  CSharedManualColorControlWindow::GetFrameHeight());
    CalculateDevicesPaneTerminalSize(GetAppConfig(), iDevicesColumns, iDevicesRows);
    cShell.ConfigureDevicesTerminal(iDevicesColumns, iDevicesRows);
    hRes = cShell.Initialize(hInstance, L"Auto Light Streamer",
                             (HICON)::LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_MAINICON), IMAGE_ICON, 256, 256, LR_DEFAULTCOLOR),
                             (HICON)::LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_MAINICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create main window.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    // Create the built-in audio producers and their diagnostic panels.
    hRes = CreateSpectrumColorAudioProcessor(sEffectsPanelGrid);
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = CreateBandSpectrumAudioProcessor(sEffectsPanelGrid);
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = CreateTrebleStrobeAudioProcessor(sEffectsPanelGrid);
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = CreateAudioAnalysisMonitor(sAudioPanelGrid);
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = CreateEffectPreviews(sEffectsPanelGrid);
    if (FAILED(hRes))
    {
        return hRes;
    }

    // Instantiate all lighting panels before starting a shared AudioLight Node connection.
    for (const CConfig::Device &dev : GetAppConfig().m_vecDevices)
    {
        CAudioLightNodeDevice *lpNodeDevice = nullptr;
        CGoveeStripDevice *lpGoveeStripDevice = nullptr;
        BOOL bGovee = dev.vecLighting[0].eType == CConfig::DeviceType::GoveeStrip ? TRUE : FALSE;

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
                ErrorMessageBoxW(nullptr, L"Unable to create Govee Strip communication.", L"Audio Light Streamer", hRes);
                return hRes;
            }
            lpGoveeStripDevice = goveeStripDevice.get();
            try
            {
                vecGoveeStripDevices.push_back(std::move(goveeStripDevice));
            }
            catch (const std::bad_alloc &)
            {
                return E_OUTOFMEMORY;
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
                                                  static_cast<BYTE>(dev.vecLighting.size()));
            }
            if (FAILED(hRes))
            {
                ErrorMessageBoxW(nullptr, L"Unable to create AudioLight Node communication.", L"Audio Light Streamer", hRes);
                return hRes;
            }
            lpNodeDevice = nodeDevice.get();
            try
            {
                vecAudioLightNodeDevices.push_back(std::move(nodeDevice));
            }
            catch (const std::bad_alloc &)
            {
                return E_OUTOFMEMORY;
            }
        }

        for (SIZE_T nLightingIndex = 0; nLightingIndex < dev.vecLighting.size(); nLightingIndex++)
        {
            const CConfig::Lighting &lighting = dev.vecLighting[nLightingIndex];
            std::unique_ptr<CBaseLighting> lightingDevice;
            std::unique_ptr<CTUiFrameWindow> frameWindow;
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
                            hRes = wsLighting->SetupStripLength(lighting.nStripLength);
                        }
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
                ErrorMessageBoxW(nullptr, L"Unable to initialize lighting output.", L"Audio Light Streamer", hRes);
                return hRes;
            }
            hRes = lightingDevice->SetupDeviceInfo(strPanelName.c_str());
            if (SUCCEEDED(hRes))
            {
                hRes = TranslateToHresult([&]()
                {
                    frameWindow = std::make_unique<CTUiFrameWindow>(lightingDevice.get());
                });
            }
            if (SUCCEEDED(hRes))
            {
                hRes = LoadWindowPosition(lightingDevice.get(), frameWindow.get(), sDevicePanelGrid, iX, iY);
            }
            if (SUCCEEDED(hRes))
            {
                hRes = TranslateToHresult([&]()
                {
                    vecLighting.push_back(std::move(lightingDevice));
                });
            }
            if (SUCCEEDED(hRes))
            {
                hRes = cShell.DevicesPane().AttachWindow(frameWindow.get(), iX, iY);
                if (SUCCEEDED(hRes))
                {
                    frameWindow.release();
                }
            }
            if (FAILED(hRes))
            {
                ErrorMessageBoxW(nullptr, L"Unable to attach lighting output.", L"Audio Light Streamer", hRes);
                return hRes;
            }
        }
        if (lpNodeDevice)
        {
            hRes = lpNodeDevice->Init();
            if (FAILED(hRes))
            {
                ErrorMessageBoxW(nullptr, L"Unable to start AudioLight Node communication.", L"Audio Light Streamer", hRes);
                return hRes;
            }
        }
    }

#if 0
    // Superseded single-output construction retained temporarily for reference.
    for (const auto &dev : GetAppConfig().m_vecDevices)
    {
        std::unique_ptr<CBaseIotDevice> iotDevice;
        std::unique_ptr<CTUiFrameWindow> frameWindow;

        switch (dev.eType)
        {
            case CConfig::DeviceType::Rgb5050:
                {
                    std::unique_ptr<CRgb5050IotDevice> rgbDevice;

                    hRes = TranslateToHresult([&]()
                    {
                        rgbDevice = std::make_unique<CRgb5050IotDevice>(cAudioProcessors);
                    });
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to create device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = rgbDevice->SetupEffects(dev.vecEffects);
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup effects for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = rgbDevice->SetupCommInfo(dev.strHost.c_str(), dev.strUserName.c_str(), dev.aPrivateKey);
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup communication parameters for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    iotDevice = std::move(rgbDevice);
                }
                break;

            case CConfig::DeviceType::Dmx:
                {
                    std::unique_ptr<CDmxIotDevice> dmxDevice;

                    hRes = TranslateToHresult([&]()
                    {
                        dmxDevice = std::make_unique<CDmxIotDevice>(cAudioProcessors);
                    });
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to create device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = dmxDevice->SetupFixtures(dev.vecDmxFixtures);
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup fixtures for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = dmxDevice->SetupCommInfo(dev.strHost.c_str(), dev.strUserName.c_str(), dev.aPrivateKey);
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup communication parameters for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    iotDevice = std::move(dmxDevice);
                }
                break;

            case CConfig::DeviceType::GoveeStrip:
                {
                    std::unique_ptr<CGoveeStripIotDevice> goveeDevice;

                    hRes = TranslateToHresult([&]()
                    {
                        goveeDevice = std::make_unique<CGoveeStripIotDevice>(cAudioProcessors);
                    });
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to create device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = goveeDevice->SetupSupportsRazer(dev.bSupportsRazer);
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup Razer support for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = goveeDevice->SetupEffects(dev.vecEffects);
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup effects for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    hRes = goveeDevice->SetupCommInfo(dev.strHost.c_str());
                    if (FAILED(hRes))
                    {
                        swprintf_s(szErrMsgBufW, 512, L"Unable to setup communication parameters for device \"%s\".", dev.strName.c_str());
                        ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                        return hRes;
                    }

                    if (dev.bSupportsRazer != FALSE)
                    {
                        hRes = goveeDevice->SetupStripLength(dev.nStripLength);
                        if (FAILED(hRes))
                        {
                            swprintf_s(szErrMsgBufW, 512, L"Unable to setup strip length for device \"%s\".", dev.strName.c_str());
                            ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
                            return hRes;
                        }
                    }

                    iotDevice = std::move(goveeDevice);
                }
                break;

            default:
                ErrorMessageBoxW(nullptr, L"Unsupported IoT device type.", L"Audio Light Streamer", E_NOTIMPL);
                return E_NOTIMPL;
        }

        // Apply identity before attaching the device panel.
        hRes = iotDevice->SetupDeviceInfo(dev.strName.c_str());
        if (FAILED(hRes))
        {
            swprintf_s(szErrMsgBufW, 512, L"Unable to setup device information for device \"%s\".", dev.strName.c_str());
            ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
            return hRes;
        }

        // Attach the device panel before starting its worker so status is visible from the first connection attempt.
        hRes = TranslateToHresult([&]()
        {
            frameWindow = std::make_unique<CTUiFrameWindow>(iotDevice.get());
        });
        if (FAILED(hRes))
        {
            ErrorMessageBoxW(nullptr, L"Unable to create frame window for IoT device.", L"Audio Light Streamer", hRes);
            return hRes;
        }

        hRes = LoadWindowPosition(iotDevice.get(), frameWindow.get(), sPanelGrid, iX, iY);
        if (FAILED(hRes))
        {
            swprintf_s(szErrMsgBufW, 512, L"Unable to load window position for device \"%s\".", dev.strName.c_str());
            ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
            return hRes;
        }

        hRes = cWndMgr.AttachWindow(frameWindow.get(), iX, iY);
        if (FAILED(hRes))
        {
            swprintf_s(szErrMsgBufW, 512, L"Unable to setup terminal console for device \"%s\".", dev.strName.c_str());
            ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
            return hRes;
        }
        frameWindow.release();

        hRes = iotDevice->InitComm();
        if (FAILED(hRes))
        {
            swprintf_s(szErrMsgBufW, 512, L"Unable to initialize communication channel for device \"%s\".", dev.strName.c_str());
            ErrorMessageBoxW(nullptr, szErrMsgBufW, L"Audio Light Streamer", hRes);
            return hRes;
        }

        hRes = TranslateToHresult([&]()
        {
            vecIotDevices.push_back(std::move(iotDevice));
        });
        if (FAILED(hRes))
        {
            ErrorMessageBoxW(nullptr, L"Unable to add IoT device to list.", L"Audio Light Streamer", hRes);
            return hRes;
        }
    }

#endif

    // Add the shared manual-color panel after its target devices have been registered.
    hRes = CreateSharedManualColorControlWindow(sColorPanelGrid);
    if (FAILED(hRes))
    {
        return hRes;
    }

    // Render every panel once before asynchronous audio and timer updates begin.
    for (const auto &audioProc : cAudioProcessors.All())
    {
        audioProc->FirstRender();
    }
    for (const auto &monitor : vecMonitors)
    {
        monitor->FirstRender();
    }
    for (const auto &lighting : vecLighting)
    {
        lighting->FirstRender();
    }
    if (cSharedManualColorControlWindow)
    {
        cSharedManualColorControlWindow->FirstRender();
    }

    // Drive time-based fades and panel refreshes independently from audio callbacks.
    hRes = cTickThread.Start([](_In_ CThread &thread) -> DWORD
    {
        while (thread.CheckForAbort(10) == HRESULT_FROM_WIN32(ERROR_TIMEOUT))
        {
            TimerTick();
        }
        return 0;
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to start tick timer.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cAudioCapture.StartCapture();
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to start audio capture.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    cShell.Show();
    return hRes;
}

static VOID Finalize() noexcept
{
    cTickThread.Stop();
    cAudioCapture.Finalize();
    cShell.Finalize();
    vecEffectPreviews.clear();
    cSharedManualColorControlWindow.reset();
    for (const std::unique_ptr<CAudioLightNodeDevice> &nodeDevice : vecAudioLightNodeDevices)
    {
        nodeDevice->Deinit();
    }
    vecLighting.clear();
    vecAudioLightNodeDevices.clear();
    vecGoveeStripDevices.clear();
    vecMonitors.clear();
    cAudioProcessors.Clear();
}

static VOID TimerTick() noexcept
{
    for (const auto &audioProc : cAudioProcessors.All())
    {
        audioProc->TimerTick();
    }

    for (const auto &monitor : vecMonitors)
    {
        monitor->TimerTick();
    }

    for (const auto &lighting : vecLighting)
    {
        lighting->TimerTick();
    }

    for (const auto &effectPreview : vecEffectPreviews)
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

    for (const auto &audioProc : cAudioProcessors.All())
    {
        audioProc->Process(sFrame);
    }

    for (const auto &monitor : vecMonitors)
    {
        monitor->Process(sFrame);
    }

    for (const auto &lighting : vecLighting)
    {
        lighting->Process(sFrame);
    }

    for (const auto &effectPreview : vecEffectPreviews)
    {
        effectPreview->Process(sFrame, GetCurrentTimeMs());
    }
}

static VOID OnErrorCallback(_In_ HRESULT hRes)
{
    ErrorMessageBoxW(cShell.GetHwnd(), L"An error occurred while capturing audio.", L"Audio Light Streamer", hRes);
    cShell.RequestShutdown(hRes);
}

static HRESULT CreateSpectrumColorAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid)
{
    std::shared_ptr<CSpectrumColorAudioProcessor> spectrumColorAudioProc;
    std::unique_ptr<CTUiFrameWindow> frameWindow;
    CSpectrumColorAudioProcessor::Config sSpectrumColorProcConfig;
    INT iX, iY;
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
    sSpectrumColorProcConfig.ulSampleRate = cAudioCapture.GetSampleRate();
    spectrumColorAudioProc->Initialize(sSpectrumColorProcConfig);

    hRes = TranslateToHresult([&]()
    {
        frameWindow = std::make_unique<CTUiFrameWindow>(spectrumColorAudioProc.get());
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create frame window for spectrum color audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = LoadWindowPosition(spectrumColorAudioProc.get(), frameWindow.get(), sPanelGrid, iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to load window position for spectrum color audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cAudioProcessors.Add(spectrumColorAudioProc);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to add spectrum color audio processor to list.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cShell.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to setup terminal console for spectrum color audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }
    frameWindow.release();

    return S_OK;
}

static HRESULT CreateBandSpectrumAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid)
{
    std::shared_ptr<CBandSpectrumAudioProcessor> bandSpectrumAudioProc;
    std::unique_ptr<CTUiFrameWindow> frameWindow;
    INT iX, iY;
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

    hRes = TranslateToHresult([&]()
    {
        frameWindow = std::make_unique<CTUiFrameWindow>(bandSpectrumAudioProc.get());
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create frame window for band spectrum audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = LoadWindowPosition(bandSpectrumAudioProc.get(), frameWindow.get(), sPanelGrid, iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to load window position for band spectrum audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cAudioProcessors.Add(bandSpectrumAudioProc);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to add band spectrum audio processor to list.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cShell.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to setup terminal console for band spectrum audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }
    frameWindow.release();

    return S_OK;
}

static HRESULT CreateTrebleStrobeAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid)
{
    std::shared_ptr<CTrebleStrobeAudioProcessor> trebleStrobeAudioProc;
    std::unique_ptr<CTUiFrameWindow> frameWindow;
    CTrebleStrobeAudioProcessor::Config sTrebleStrobeProcConfig;
    INT iX, iY;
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
    hRes = trebleStrobeAudioProc->Initialize(sTrebleStrobeProcConfig, cAudioCapture.GetSampleRate());
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize treble strobe audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        frameWindow = std::make_unique<CTUiFrameWindow>(trebleStrobeAudioProc.get());
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create frame window for treble strobe audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = LoadWindowPosition(trebleStrobeAudioProc.get(), frameWindow.get(), sPanelGrid, iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to load window position for treble strobe audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cAudioProcessors.Add(trebleStrobeAudioProc);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to add treble strobe audio processor to list.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cShell.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to setup terminal console for treble strobe audio processor.", L"Audio Light Streamer", hRes);
        return hRes;
    }
    frameWindow.release();

    return S_OK;
}

static HRESULT CreateAudioAnalysisMonitor(_Inout_ PanelGrid_t &sPanelGrid)
{
    std::unique_ptr<CAudioAnalysisMonitor> cAudioAnalysisMonitor;
    std::unique_ptr<CTUiFrameWindow> frameWindow;
    INT iX, iY;
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        cAudioAnalysisMonitor = std::make_unique<CAudioAnalysisMonitor>();
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create audio analysis monitor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cAudioAnalysisMonitor->Initialize(cAudioAnalyzer.GetFftMagnitudeCount(), cAudioAnalyzer.GetFftMagnitudeFullScale(),
                                             (float)cAudioCapture.GetSampleRate(), cAudioAnalyzer.GetSpectralHopDurationSec());
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize audio analysis monitor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        frameWindow = std::make_unique<CTUiFrameWindow>(cAudioAnalysisMonitor.get());
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create frame window for audio analysis monitor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = LoadWindowPosition(cAudioAnalysisMonitor.get(), frameWindow.get(), sPanelGrid, iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to load window position for audio analysis monitor.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        vecMonitors.push_back(std::move(cAudioAnalysisMonitor));
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to add audio analysis monitor to list.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cShell.AudioPane().AttachWindow(frameWindow.get(), iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to setup terminal console for audio analysis monitor.", L"Audio Light Streamer", hRes);
        return hRes;
    }
    frameWindow.release();

    return S_OK;
}

static HRESULT CreateSharedManualColorControlWindow(_Inout_ PanelGrid_t &sPanelGrid)
{
    std::vector<CBaseLighting *> vecSupportedDevices;
    std::unique_ptr<CTUiFrameWindow> frameWindow;
    INT iX, iY;
    HRESULT hRes;

    hRes = TranslateToHresult([&]()
    {
        // Collect the raw panel targets before constructing the shared manual-color controller.
        for (const auto &lighting : vecLighting)
        {
            if (lighting && lighting->SupportsManualColorActions() != FALSE)
            {
                vecSupportedDevices.push_back(lighting.get());
            }
        }
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to enumerate devices for shared manual color control.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        cSharedManualColorControlWindow = std::make_unique<CSharedManualColorControlWindow>(vecSupportedDevices);
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create shared manual color control window.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        frameWindow = std::make_unique<CTUiFrameWindow>(cSharedManualColorControlWindow.get());
    });
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create frame window for shared manual color control.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = LoadWindowPositionCommon(S_OK, frameWindow.get(), sPanelGrid, iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to load window position for shared manual color control.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cShell.ColorPane().AttachWindow(frameWindow.get(), iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to setup terminal console for shared manual color control.", L"Audio Light Streamer", hRes);
        return hRes;
    }
    frameWindow.release();

    return S_OK;
}

static HRESULT CreateEffectPreviews(_Inout_ PanelGrid_t &sPanelGrid) noexcept
{
    const LPCSTR *lpszEffectIds;
    SIZE_T nEffectCount;
    INT iX, iY;

    lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    try
    {
        vecEffectPreviews.reserve(nEffectCount);
        for (SIZE_T nEffect = 0; nEffect < nEffectCount; nEffect++)
        {
            std::unique_ptr<CEffectPreviewWindow> cEffectPreview = std::make_unique<CEffectPreviewWindow>(lpszEffectIds[nEffect]);
            std::unique_ptr<CTUiFrameWindow> frameWindow;
            HRESULT hRes;

            if (IsBuiltInAudioProcessorEffect(lpszEffectIds[nEffect]) != FALSE)
            {
                continue;
            }
            hRes = cEffectPreview->Initialize(cAudioProcessors, GetAppConfig(), static_cast<ULONGLONG>(nEffect + 1));

            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                frameWindow = std::make_unique<CTUiFrameWindow>(cEffectPreview.get());
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = LoadWindowPositionCommon(S_OK, frameWindow.get(), sPanelGrid, iX, iY);
            if (SUCCEEDED(hRes))
            {
                hRes = cShell.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
            }
            if (FAILED(hRes))
            {
                return hRes;
            }
            frameWindow.release();
            vecEffectPreviews.push_back(std::move(cEffectPreview));
        }
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    return S_OK;
}

static HRESULT LoadWindowPosition(_In_ CBaseAudioProcessor *lpAudioProc, _In_ CTUiWindow *lpAttachedWindow,
                                  _Inout_ PanelGrid_t &sPanelGrid, _Out_ INT &iX, _Out_ INT &iY)
{
    UNREFERENCED_PARAMETER(lpAudioProc);
    return LoadWindowPositionCommon(S_OK, lpAttachedWindow, sPanelGrid, iX, iY);
}

static HRESULT LoadWindowPosition(_In_ CBaseMonitor *lpMonitor, _In_ CTUiWindow *lpAttachedWindow, _Inout_ PanelGrid_t &sPanelGrid,
                                  _Out_ INT &iX, _Out_ INT &iY)
{
    UNREFERENCED_PARAMETER(lpMonitor);
    return LoadWindowPositionCommon(S_OK, lpAttachedWindow, sPanelGrid, iX, iY);
}

static HRESULT LoadWindowPosition(_In_ CBaseLighting *lpLighting, _In_ CTUiWindow *lpAttachedWindow, _Inout_ PanelGrid_t &sPanelGrid,
                                  _Out_ INT &iX, _Out_ INT &iY)
{
    UNREFERENCED_PARAMETER(lpLighting);
    return LoadWindowPositionCommon(S_OK, lpAttachedWindow, sPanelGrid, iX, iY);
}

static HRESULT LoadWindowPositionCommon(_In_ HRESULT hRes, _In_ CTUiWindow *lpWnd, _Inout_ PanelGrid_t &sPanelGrid, _Inout_ INT &iX,
                                        _Inout_ INT &iY)
{
    UNREFERENCED_PARAMETER(hRes);

    iX = 0;
    iY = sPanelGrid.iCurrentY;
    sPanelGrid.iCurrentY += lpWnd->GetHeight();
    return S_OK;
}

static BOOL IsBuiltInAudioProcessorEffect(_In_z_ LPCSTR szEffectId) noexcept
{
    if (!szEffectId)
    {
        return FALSE;
    }
    return (strcmp(szEffectId, "spectrum-color") == 0 || strcmp(szEffectId, "band-spectrum") == 0 ||
            strcmp(szEffectId, "treble-strobe") == 0) ? TRUE : FALSE;
}

static VOID CalculateDevicesPaneTerminalSize(_In_ const CConfig &sConfig, _Out_ INT &iColumns, _Out_ INT &iRows) noexcept
{
    static constexpr INT DEVICE_FRAME_WIDTH = 44;
    static constexpr INT DEVICE_FRAME_HEIGHT = 5;
    static constexpr INT DMX_FRAME_BASE_HEIGHT = 5;

    iColumns = 1;
    iRows = 1;
    for (const CConfig::Device &sDevice : sConfig.m_vecDevices)
    {
        for (const CConfig::Lighting &sLighting : sDevice.vecLighting)
        {
            INT iFrameHeight = DEVICE_FRAME_HEIGHT;

            if (sLighting.eType == CConfig::DeviceType::Dmx)
            {
                iFrameHeight = static_cast<INT>((std::max)(SIZE_T(1), sLighting.vecDmxFixtures.size()) * 2 + DMX_FRAME_BASE_HEIGHT);
            }
            iColumns = (std::max)(iColumns, DEVICE_FRAME_WIDTH);
            iRows += iFrameHeight;
        }
    }
    if (iRows > 1)
    {
        iRows--;
    }
}
