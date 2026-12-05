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
#include "Lighting\SharedManualColorControl.h"
#include "Lighting\Ws281xLighting.h"
#include "StreamerRuntime.h"
#include "Effects\EffectPreviewWindow.h"
#include "StreamerWindowLayout.h"
#include "Monitors\AudioAnalysisMonitor.h"
#include "Monitors\BaseMonitor.h"
#include "Audio\AudioCapture.h"
#include "Audio\AudioSourcePanel.h"
#include "Processors\BaseAudioProcessor.h"
#include "Processors\BandSpectrum.h"
#include "Processors\SpectrumColor.h"
#include "Processors\TrebleStrobe.h"
#include "TUI\TUiFrameWindow.h"
#include "TUI\TUiWindowManager.h"
#include "Utils\ComStart.h"
#include "Utils\Exception2HR.h"
#include "Utils\MessageBoxUtils.h"
#include "Utils\ReaderWriterLock.h"
#include "Utils\Timer.h"
#include "Utils\WinsockStart.h"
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

typedef struct ConfiguredRuntime_s {
    CLightingList vecLighting;
    std::vector<std::unique_ptr<CAudioLightNodeDevice>> vecNodes;
    std::vector<std::unique_ptr<CGoveeStripDevice>> vecGovee;
    std::vector<std::unique_ptr<CTUiFrameWindow>> vecFrames;
    std::unique_ptr<CSharedManualColorControlWindow> cManual;
    std::unique_ptr<CTUiFrameWindow> cManualFrame;
    INT iContentHeight{ 1 };

    ~ConfiguredRuntime_s() noexcept
    {
        cManualFrame.reset();
        cManual.reset();
        vecFrames.clear();
        for (const std::unique_ptr<CAudioLightNodeDevice> &node : vecNodes)
        {
            node->Deinit();
        }
        vecLighting.clear();
        vecNodes.clear();
        vecGovee.clear();
    }
} ConfiguredRuntime_t;

class CConfigPanel final : public CTUiWindow
{
public:
    INT GetDefaultWidth() const noexcept final
    {
        return 44;
    }

    INT GetDefaultHeight() const noexcept final
    {
        return 2;
    }

    HRESULT OnPostAttachEvent() noexcept final
    {
        m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[1;1H\x1b[97m[ Select configuration... ]\x1b[0m");
        TimerTick();
        return S_OK;
    }

    VOID OnMouseEvent(_Inout_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept final
    {
        if (sEvent.nType == CTUiWindowManager::MouseEventType_t::LeftButtonDown && HitTest(sEvent.iCol, sEvent.iRow))
        {
            m_bSelectRequested = TRUE;
        }
    }

    BOOL TakeRequest() noexcept
    {
        BOOL bRequested = m_bSelectRequested;
        m_bSelectRequested = FALSE;
        return bRequested;
    }

    VOID SetPath(_In_ std::wstring strPathW) noexcept
    {
        CReaderWriterMutex::CAutoExclusiveLock lock(m_cTextLock);

        m_strPathW.swap(strPathW);
        m_nOffset = 0;
        m_bForward = TRUE;
        m_bTextDirty = TRUE;
        m_ullNextScrollMs = GetCurrentTimeMs() + SCROLL_PAUSE_MS;
    }

    VOID TimerTick() noexcept
    {
        WCHAR szTextW[TEXT_WIDTH + 1]{};
        ULONGLONG ullNow;
        SIZE_T nLength, nCount, nMaxOffset;
        BOOL bRender = FALSE;

        if (!m_lpTerminalControl || !m_regionH)
        {
            return;
        }
        ullNow = GetCurrentTimeMs();
        {
            CReaderWriterMutex::CAutoExclusiveLock lock(m_cTextLock);

            nLength = m_strPathW.length();
            if (nLength > TEXT_WIDTH && m_bTextDirty == FALSE && ullNow >= m_ullNextScrollMs)
            {
                nMaxOffset = nLength - TEXT_WIDTH;
                if (IsSurrogateBoundary(m_strPathW, nMaxOffset) != FALSE)
                {
                    nMaxOffset++;
                }
                if (m_bForward != FALSE)
                {
                    m_nOffset++;
                    if (IsSurrogateBoundary(m_strPathW, m_nOffset) != FALSE)
                    {
                        m_nOffset++;
                    }
                    if (m_nOffset >= nMaxOffset)
                    {
                        m_nOffset = nMaxOffset;
                        m_bForward = FALSE;
                    }
                }
                else
                {
                    m_nOffset--;
                    if (IsSurrogateBoundary(m_strPathW, m_nOffset) != FALSE)
                    {
                        m_nOffset--;
                    }
                    if (m_nOffset == 0)
                    {
                        m_bForward = TRUE;
                    }
                }
                m_ullNextScrollMs = ullNow + ((m_nOffset == 0 || m_nOffset == nMaxOffset) ? SCROLL_PAUSE_MS : SCROLL_STEP_MS);
                m_bTextDirty = TRUE;
            }
            if (m_bTextDirty != FALSE)
            {
                if (m_strPathW.empty())
                {
                    wcsncpy_s(szTextW, L"No configuration loaded", _TRUNCATE);
                }
                else
                {
                    nCount = (std::min)(TEXT_WIDTH, nLength - m_nOffset);
                    if (IsSurrogateBoundary(m_strPathW, m_nOffset + nCount) != FALSE)
                    {
                        nCount--;
                    }
                    wmemcpy_s(szTextW, _countof(szTextW), m_strPathW.c_str() + m_nOffset, nCount);
                }
                m_bTextDirty = FALSE;
                bRender = TRUE;
            }
        }
        if (bRender != FALSE)
        {
            m_lpTerminalControl->PrintRegion(GetClientRegionHandle(), L"\x1b[2;1H%-44.44ls", szTextW);
        }
    }

private:
    static BOOL IsSurrogateBoundary(_In_ const std::wstring &strTextW, _In_ SIZE_T nOffset) noexcept
    {
        return (nOffset > 0 && nOffset < strTextW.length() && strTextW[nOffset - 1] >= 0xD800 &&
                strTextW[nOffset - 1] <= 0xDBFF && strTextW[nOffset] >= 0xDC00 && strTextW[nOffset] <= 0xDFFF)
                   ? TRUE
                   : FALSE;
    }

    static constexpr SIZE_T TEXT_WIDTH = 44;
    static constexpr ULONGLONG SCROLL_STEP_MS = 200;
    static constexpr ULONGLONG SCROLL_PAUSE_MS = 1000;
    BOOL m_bSelectRequested{ FALSE };
    CReaderWriterMutex m_cTextLock;
    std::wstring m_strPathW;
    SIZE_T m_nOffset{ 0 };
    BOOL m_bForward{ TRUE };
    BOOL m_bTextDirty{ TRUE };
    ULONGLONG m_ullNextScrollMs{ 0 };
};

// -----------------------------------------------------------------------------

static CTUiWindowManager cWndMgr;
static CStreamerWindowLayout cWindowLayout;
static constexpr ULONG ulProcessingSampleRate = 48000;
static std::unique_ptr<CAudioSourcePanel> cAudioSourcePanel;
static CAudioAnalyzer cAudioAnalyzer;
static CAudioProcessors cAudioProcessors;
static CMonitorList vecMonitors;
static std::unique_ptr<ConfiguredRuntime_t> cActiveState;
static CReaderWriterMutex cConfiguredLock;
static CConfigPanel cConfigPanel;
static CConfig cActiveConfig;
static constexpr GUID STREAMER_GUID = { 0x8d93b6c8, 0xc642, 0x4d5e, { 0x8e, 0x9a, 0xfd, 0x78, 0x02, 0x88, 0xb6, 0x76 } };
static std::vector<std::unique_ptr<CEffectPreviewWindow>> vecEffectPreviews;
static CThread cTickThread;

// -----------------------------------------------------------------------------

static HRESULT Initialize(_In_ HINSTANCE hInstance) noexcept;
static VOID Finalize() noexcept;

static VOID TimerTick() noexcept;

static VOID OnAudioData(_In_ const float *lpfPCM, _In_ UINT32 ulSamplesCount, _In_ UINT64 ullDevicePosition,
                        _In_ UINT64 ullCaptureQpcPosition);

static HRESULT CreateSpectrumColorAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateBandSpectrumAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateTrebleStrobeAudioProcessor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT CreateAudioAnalysisMonitor(_Inout_ PanelGrid_t &sPanelGrid);
static HRESULT PrepareDevices(_In_ const CConfig &sConfig, _Inout_ ConfiguredRuntime_t &sState) noexcept;
static HRESULT PrepareManualControl(_Inout_ ConfiguredRuntime_t &sState) noexcept;
static HRESULT LoadConfiguration(_In_z_ LPCWSTR szPathW) noexcept;
static HRESULT CreateEffectPreviews(_Inout_ PanelGrid_t &sPanelGrid) noexcept;

static HRESULT LoadWindowPosition(_In_ CBaseAudioProcessor *lpAudioProc, _In_ CTUiWindow *lpAttachedWindow, _Inout_ PanelGrid_t &sPanelGrid,
                                  _Out_ INT &iX, _Out_ INT &iY);
static HRESULT LoadWindowPosition(_In_ CBaseMonitor *lpMonitor, _In_ CTUiWindow *lpAttachedWindow, _Inout_ PanelGrid_t &sPanelGrid,
                                  _Out_ INT &iX, _Out_ INT &iY);
static HRESULT LoadWindowPosition(_In_ CBaseLighting *lpLighting, _In_ CTUiWindow *lpAttachedWindow, _Inout_ PanelGrid_t &sPanelGrid,
                                  _Out_ INT &iX, _Out_ INT &iY);
static HRESULT LoadWindowPositionCommon(_In_ HRESULT hRes, _In_ CTUiWindow *lpWnd, _Inout_ PanelGrid_t &sPanelGrid, _Out_ INT &iX,
                                        _Out_ INT &iY);
static VOID CalculateDevicesPaneTerminalSize(_In_ const CConfig &sConfig, _Out_ INT &iColumns, _Out_ INT &iRows) noexcept;

// -----------------------------------------------------------------------------

HRESULT RunStreamerRuntime(_In_ HINSTANCE hInstance) noexcept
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

    hRes = Initialize(hInstance);
    if (SUCCEEDED(hRes))
    {
        if (!GetStartupOptions().strConfigPathW.empty())
        {
            LoadConfiguration(GetStartupOptions().strConfigPathW.c_str());
        }
        do
        {
            hRes = cWndMgr.ProcessMessages(TRUE);
            if (hRes == S_FALSE && cConfigPanel.TakeRequest() != FALSE)
            {
                std::wstring strPathW;

                if (SUCCEEDED(SelectConfigFile(STREAMER_GUID, cWndMgr.GetHwnd(), strPathW)))
                {
                    LoadConfiguration(strPathW.c_str());
                }
            }
        } while (hRes == S_FALSE);
    }
    Finalize();
    return hRes;
}

// -----------------------------------------------------------------------------

static HRESULT Initialize(_In_ HINSTANCE hInstance) noexcept
{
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
    INT iTerminalColumns;
    INT iTerminalRows;
    PanelGrid_t sEffectsPanelGrid{};
    PanelGrid_t sAudioPanelGrid{};
    CTUiWindowManager::InitParams_t sWindowParams{};
    HRESULT hRes;

    // The capture path converts every source to the continuous processing rate.
    hRes = cAudioAnalyzer.Initialize(static_cast<float>(ulProcessingSampleRate));
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to initialize audio analyzer.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    // Release the time-sensitive audio resources before terminal windows are destroyed.
    cWndMgr.OnDestroy([]() -> VOID
    {
        cTickThread.Stop();
        if (cAudioSourcePanel)
        {
            cAudioSourcePanel->Stop();
        }
    });

    // Size the shared terminal and create the application layout.
    lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    iEffectsColumns = (std::max)(cSpectrumColorPreview.GetDefaultWidth(), cBandSpectrumPreview.GetDefaultWidth());
    iEffectsColumns = (std::max)(iEffectsColumns, cTrebleStrobePreview.GetDefaultWidth());
    iEffectsColumns = (std::max)(iEffectsColumns, CEffectPreviewWindow::GetFrameWidth());
    iEffectsRows = cSpectrumColorPreview.GetDefaultHeight() + cBandSpectrumPreview.GetDefaultHeight() +
                   cTrebleStrobePreview.GetDefaultHeight();
    for (SIZE_T nEffect = 0; nEffect < nEffectCount; nEffect++)
    {
        iEffectsRows += CEffectPreviewWindow::GetFrameHeight(lpszEffectIds[nEffect]);
    }

    cWindowLayout.ConfigureEffectsTerminal(iEffectsColumns, iEffectsRows);
    cWindowLayout.ConfigureAudioTerminal(cAudioAnalysisPreview.GetDefaultWidth(), cAudioAnalysisPreview.GetDefaultHeight());
    cWindowLayout.ConfigureColorTerminal(CSharedManualColorControlWindow::GetFrameWidth(),
                                         CSharedManualColorControlWindow::GetFrameHeight());
    CalculateDevicesPaneTerminalSize(cActiveConfig, iDevicesColumns, iDevicesRows);
    cWindowLayout.ConfigureDevicesTerminal(iDevicesColumns, iDevicesRows);
    cWindowLayout.GetTerminalSize(iTerminalColumns, iTerminalRows);

    sWindowParams.hInstance = hInstance;
    sWindowParams.szCaptionW = L"Auto Light Streamer";
    sWindowParams.hIcon = (HICON)::LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_MAINICON), IMAGE_ICON, 256, 256, LR_DEFAULTCOLOR);
    sWindowParams.hSmallIcon = (HICON)::LoadImageW(hInstance, MAKEINTRESOURCEW(IDI_MAINICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    sWindowParams.iCols = iTerminalColumns;
    sWindowParams.iRows = iTerminalRows;
    sWindowParams.bFixedSize = TRUE;
    hRes = cWndMgr.Initialize(sWindowParams);
    if (SUCCEEDED(hRes))
    {
        hRes = cWindowLayout.Initialize(cWndMgr);
    }
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create main window.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    hRes = cWindowLayout.ConfigPane().AttachWindow(&cConfigPanel, 0, 0);
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        cAudioSourcePanel = std::make_unique<CAudioSourcePanel>(OnAudioData);
    });
    if (SUCCEEDED(hRes))
    {
        std::unique_ptr<CTUiFrameWindow> frame;

        hRes = TranslateToHresult([&]()
        {
            frame = std::make_unique<CTUiFrameWindow>(cAudioSourcePanel.get());
        });
        if (SUCCEEDED(hRes))
        {
            hRes = cWindowLayout.SourcePane().AttachWindow(frame.get(), 0, 0);
            if (SUCCEEDED(hRes))
            {
                frame.release();
            }
        }
    }
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to create audio source panel.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    cWindowLayout.OnSourceWheel([](_In_ const CTUiWindowManager::MouseEvent_t &event)
    {
        if (cAudioSourcePanel)
        {
            cAudioSourcePanel->OnWheel(event);
        }
    });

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

    // Add the shared manual-color panel after its target devices have been registered.
    hRes = TranslateToHresult([&]()
    {
        cActiveState = std::make_unique<ConfiguredRuntime_t>();
    });
    if (SUCCEEDED(hRes))
    {
        hRes = PrepareManualControl(*cActiveState);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = cWindowLayout.ColorPane().AttachWindow(cActiveState->cManualFrame.get(), 0, 0);
    }
    if (FAILED(hRes))
    {
        return hRes;
    }

    // Render every panel once before asynchronous audio and timer updates begin.
    for (const std::shared_ptr<CBaseAudioProcessor> &audioProc : cAudioProcessors.All())
    {
        audioProc->FirstRender();
    }
    for (const std::unique_ptr<CBaseMonitor> &monitor : vecMonitors)
    {
        monitor->FirstRender();
    }
    for (const std::unique_ptr<CBaseLighting> &lighting : cActiveState->vecLighting)
    {
        lighting->FirstRender();
    }
    if (cActiveState->cManual)
    {
        cActiveState->cManual->FirstRender();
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

    hRes = cAudioSourcePanel->Start();
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to start audio source discovery.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    cWndMgr.Show();
    return hRes;
}

static HRESULT PrepareDevices(_In_ const CConfig &sConfig, _Inout_ ConfiguredRuntime_t &sState) noexcept
{
    PanelGrid_t sDevicePanelGrid{};
    INT iX, iY;
    HRESULT hRes;

    try
    {
        // Instantiate all lighting panels before starting a shared AudioLight Node connection.
        for (const CConfig::Device &dev : sConfig.m_vecDevices)
        {
            CAudioLightNodeDevice *lpNodeDevice = nullptr;
            CGoveeStripDevice *lpGoveeStripDevice = nullptr;
            BOOL bGovee = (dev.vecLighting[0].eType == CConfig::DeviceType::GoveeStrip) ? TRUE : FALSE;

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
                    hRes = nodeDevice->SetupCommInfo(dev.strHost.c_str(), dev.strUserName.c_str(), dev.aPrivateKey, dev.strFingerprint.c_str(),
                                                     static_cast<BYTE>(dev.vecLighting.size()));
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
                        sState.vecLighting.push_back(std::move(lightingDevice));
                    });
                }
                if (SUCCEEDED(hRes))
                {
                    hRes = TranslateToHresult([&]()
                    {
                        sState.vecFrames.push_back(std::move(frameWindow));
                    });
                }
                if (FAILED(hRes))
                {
                    return hRes;
                }

                nLightingIndex += 1;
            }
        }

        sState.iContentHeight = (std::max)(1, sDevicePanelGrid.iCurrentY);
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
    cTickThread.Stop();
    if (cAudioSourcePanel)
    {
        cAudioSourcePanel->Stop();
    }
    cWindowLayout.Finalize();
    cWndMgr.Finalize();
    cAudioSourcePanel.reset();
    vecEffectPreviews.clear();
    cActiveState.reset();
    ClearAppConfig(cActiveConfig);
    vecMonitors.clear();
    cAudioProcessors.Clear();
}

static VOID TimerTick() noexcept
{
    cConfigPanel.TimerTick();
    if (cAudioSourcePanel)
    {
        cAudioSourcePanel->TimerTick();
    }
    for (const std::shared_ptr<CBaseAudioProcessor> &audioProc : cAudioProcessors.All())
    {
        audioProc->TimerTick();
    }

    for (const std::unique_ptr<CBaseMonitor> &monitor : vecMonitors)
    {
        monitor->TimerTick();
    }

    {
        CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);

        if (cActiveState)
        {
            for (const std::unique_ptr<CBaseLighting> &lighting : cActiveState->vecLighting)
            {
                lighting->TimerTick();
            }
            for (const std::unique_ptr<CEffectPreviewWindow> &effectPreview : vecEffectPreviews)
            {
                effectPreview->TimerTick();
            }
        }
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

    for (const std::shared_ptr<CBaseAudioProcessor> &audioProc : cAudioProcessors.All())
    {
        audioProc->Process(sFrame);
    }

    for (const std::unique_ptr<CBaseMonitor> &monitor : vecMonitors)
    {
        monitor->Process(sFrame);
    }

    {
        CReaderWriterMutex::CAutoSharedLock lock(cConfiguredLock);

        if (cActiveState)
        {
            for (const std::unique_ptr<CBaseLighting> &lighting : cActiveState->vecLighting)
            {
                lighting->Process(sFrame);
            }
            for (const std::unique_ptr<CEffectPreviewWindow> &effectPreview : vecEffectPreviews)
            {
                effectPreview->Process(sFrame, GetCurrentTimeMs());
            }
        }
    }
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
    sSpectrumColorProcConfig.ulSampleRate = ulProcessingSampleRate;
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

    hRes = cWindowLayout.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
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

    hRes = cWindowLayout.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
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
    hRes = trebleStrobeAudioProc->Initialize(sTrebleStrobeProcConfig, ulProcessingSampleRate);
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

    hRes = cWindowLayout.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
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
                                             static_cast<float>(ulProcessingSampleRate), cAudioAnalyzer.GetSpectralHopDurationSec());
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

    hRes = cWindowLayout.AudioPane().AttachWindow(frameWindow.get(), iX, iY);
    if (FAILED(hRes))
    {
        ErrorMessageBoxW(nullptr, L"Unable to setup terminal console for audio analysis monitor.", L"Audio Light Streamer", hRes);
        return hRes;
    }
    frameWindow.release();

    return S_OK;
}

static HRESULT PrepareManualControl(_Inout_ ConfiguredRuntime_t &sState) noexcept
{
    std::vector<CBaseLighting *> vecSupportedDevices;

    return TranslateToHresult([&]()
    {
        for (const std::unique_ptr<CBaseLighting> &lighting : sState.vecLighting)
        {
            if (lighting && lighting->SupportsManualColorActions() != FALSE)
            {
                vecSupportedDevices.push_back(lighting.get());
            }
        }
        sState.cManual = std::make_unique<CSharedManualColorControlWindow>(vecSupportedDevices);
        sState.cManualFrame = std::make_unique<CTUiFrameWindow>(sState.cManual.get());
    });
}

static VOID DetachConfiguredWindows(_Inout_ ConfiguredRuntime_t &sState) noexcept
{
    if (sState.cManualFrame && sState.cManualFrame->IsAttached())
    {
        cWndMgr.DetachWindow(sState.cManualFrame.get());
    }
    for (const std::unique_ptr<CTUiFrameWindow> &frame : sState.vecFrames)
    {
        if (frame->IsAttached())
        {
            cWndMgr.DetachWindow(frame.get());
        }
    }
}

static HRESULT AttachConfiguredWindows(_Inout_ ConfiguredRuntime_t &sState) noexcept
{
    INT iY = 0;
    HRESULT hRes;

    hRes = cWindowLayout.DevicesPane().SetContentHeight(sState.iContentHeight);
    for (const std::unique_ptr<CTUiFrameWindow> &frame : sState.vecFrames)
    {
        if (FAILED(hRes))
        {
            break;
        }
        hRes = cWindowLayout.DevicesPane().AttachWindow(frame.get(), 0, iY);
        iY += frame->GetHeight();
    }
    if (SUCCEEDED(hRes))
    {
        hRes = cWindowLayout.ColorPane().AttachWindow(sState.cManualFrame.get(), 0, 0);
    }
    if (SUCCEEDED(hRes))
    {
        for (const std::unique_ptr<CBaseLighting> &lighting : sState.vecLighting)
        {
            lighting->FirstRender();
        }
        sState.cManual->FirstRender();
    }
    return hRes;
}

static HRESULT LoadConfiguration(_In_z_ LPCWSTR szPathW) noexcept
{
    CConfig cCandidateConfig;
    std::unique_ptr<ConfiguredRuntime_t> cCandidate;
    std::unique_ptr<ConfiguredRuntime_t> cPrevious;
    std::vector<std::unique_ptr<CLightingEffectDirector>> vecDirectors;
    std::wstring strPathW;
    const LPCSTR *lpszEffectIds;
    SIZE_T nEffectCount;
    SIZE_T nPreview = 0;
    HRESULT hRes;

    hRes = ReadAppConfig(szPathW, cCandidateConfig);
    if (FAILED(hRes))
    {
        return hRes;
    }
    hRes = TranslateToHresult([&]()
    {
        strPathW = szPathW;
        cCandidate = std::make_unique<ConfiguredRuntime_t>();
        vecDirectors.reserve(vecEffectPreviews.size());
    });
    if (SUCCEEDED(hRes))
    {
        hRes = PrepareDevices(cCandidateConfig, *cCandidate);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = PrepareManualControl(*cCandidate);
    }
    lpszEffectIds = CLightingEffectDirector::GetKnownEffectIds(nEffectCount);
    for (SIZE_T nEffect = 0; SUCCEEDED(hRes) && nEffect < nEffectCount; nEffect++)
    {
        std::unique_ptr<CLightingEffectDirector> cDirector;

        hRes = vecEffectPreviews[nPreview++]->PrepareConfiguration(cAudioProcessors, cCandidateConfig,
                                                                    static_cast<ULONGLONG>(nEffect + 1), cDirector);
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
        ErrorMessageBoxW(nullptr, L"Unable to prepare configuration.", L"Audio Light Streamer", hRes);
        return hRes;
    }

    // Remove the active group from the audio and timer paths before detaching its windows.
    {
        CReaderWriterMutex::CAutoExclusiveLock lock(cConfiguredLock);
        cPrevious.swap(cActiveState);
    }
    DetachConfiguredWindows(*cPrevious);
    hRes = AttachConfiguredWindows(*cCandidate);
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
        DetachConfiguredWindows(*cCandidate);
        HRESULT hRestore = AttachConfiguredWindows(*cPrevious);

        {
            CReaderWriterMutex::CAutoExclusiveLock lock(cConfiguredLock);
            cActiveState.swap(cPrevious);
        }
        ClearAppConfig(cCandidateConfig);
        ErrorMessageBoxW(nullptr, L"Unable to activate configuration.", L"Audio Light Streamer",
                         FAILED(hRestore) ? hRestore : hRes);
        return hRes;
    }

    {
        CReaderWriterMutex::CAutoExclusiveLock lock(cConfiguredLock);
        for (SIZE_T n = 0; n < vecDirectors.size(); n++)
        {
            vecEffectPreviews[n]->ApplyConfiguration(std::move(vecDirectors[n]));
        }
        cActiveState.swap(cCandidate);
        cActiveConfig.m_vecDevices.swap(cCandidateConfig.m_vecDevices);
    }
    ClearAppConfig(cCandidateConfig);
    cConfigPanel.SetPath(std::move(strPathW));
    return S_OK;
}

static HRESULT CreateEffectPreviews(_Inout_ PanelGrid_t &sPanelGrid) noexcept
{
    const LPCSTR *lpszEffectIds;
    SIZE_T nEffectCount;
    INT iX, iY;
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
        std::unique_ptr<CEffectPreviewWindow> cEffectPreview;
        std::unique_ptr<CTUiFrameWindow> frameWindow;

        hRes = TranslateToHresult([&]()
        {
            cEffectPreview = std::make_unique<CEffectPreviewWindow>(lpszEffectIds[nEffect]);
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
            frameWindow = std::make_unique<CTUiFrameWindow>(cEffectPreview.get());
        });
        if (FAILED(hRes))
        {
            return hRes;
        }

        hRes = LoadWindowPositionCommon(S_OK, frameWindow.get(), sPanelGrid, iX, iY);
        if (SUCCEEDED(hRes))
        {
            hRes = cWindowLayout.EffectsPane().AttachWindow(frameWindow.get(), iX, iY);
        }
        if (FAILED(hRes))
        {
            return hRes;
        }

        frameWindow.release();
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

static HRESULT LoadWindowPosition(_In_ CBaseAudioProcessor *lpAudioProc, _In_ CTUiWindow *lpAttachedWindow, _Inout_ PanelGrid_t &sPanelGrid,
                                  _Out_ INT &iX, _Out_ INT &iY)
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

static HRESULT LoadWindowPositionCommon(_In_ HRESULT hRes, _In_ CTUiWindow *lpWnd, _Inout_ PanelGrid_t &sPanelGrid, _Out_ INT &iX,
                                        _Out_ INT &iY)
{
    UNREFERENCED_PARAMETER(hRes);

    iX = 0;
    iY = sPanelGrid.iCurrentY;
    sPanelGrid.iCurrentY += lpWnd->GetHeight();
    return S_OK;
}

static VOID CalculateDevicesPaneTerminalSize(_In_ const CConfig &sConfig, _Out_ INT &iColumns, _Out_ INT &iRows) noexcept
{
    static constexpr INT DEVICE_FRAME_WIDTH = 44;
    static constexpr INT DEVICE_FRAME_HEIGHT = 5;
    static constexpr INT DMX_FRAME_BASE_HEIGHT = 5;

    iColumns = DEVICE_FRAME_WIDTH;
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
