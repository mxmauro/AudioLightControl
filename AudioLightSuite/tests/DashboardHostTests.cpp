#include "WebView\DashboardHost.h"
#include "Audio\AudioSourceController.h"
#include "Config\ConfigFileSelector.h"
#include <atomic>
#include <objbase.h>
#include <cstdio>
#include <cstdlib>
#include <thread>

int wmain()
{
    HRESULT hRes;
    HWND hWindow;
    ULONGLONG ullDeadline;

    hRes = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hRes))
    {
        return 1;
    }
    hWindow = CreateWindowExW(0, L"STATIC", L"Dashboard test", WS_OVERLAPPEDWINDOW, 0, 0, 1280, 720, nullptr, nullptr,
                              GetModuleHandleW(nullptr), nullptr);

    if (!hWindow)
    {
        CoUninitialize();
        return 2;
    }
    CAudioVisualizationSnapshot cSnapshot;
    CAudioSourceController cSource([](_In_reads_(nCount) const float *, _In_ UINT32 nCount, _In_ UINT64, _In_ UINT64)
    {
    });

    hRes = cSource.Start();
    if (FAILED(hRes))
    {
        DestroyWindow(hWindow);
        CoUninitialize();
        return 4;
    }
    CAudioAnalyzer::Frame_t sFrame{};

    sFrame.fPeak = 0.5f;
    cSnapshot.TryPublish(sFrame);
    CDashboardHost cHost;
    HRESULT hFailure = S_OK;
    BOOL bPreviewConfigured = FALSE;
    BOOL bPreviewRead = FALSE;
    BOOL bEffectsRead = FALSE;
    BOOL bManualAction = FALSE;
    BOOL bConfigSelected = FALSE;

    {
        auto fnError = [&hFailure](_In_ HRESULT hError)
        {
            hFailure = hError;
        };
        auto fnMetadata = []()
        {
            return std::string("{\"scanner\":{\"speed\":{\"type\":\"number\",\"min\":1,\"max\":50,\"default\":1}}}");
        };

        // Exercise the real WebView host with deterministic metadata and callbacks.
        hRes = cHost.Start(hWindow, GetModuleHandleW(nullptr), cSnapshot, fnError, &cSource, fnMetadata);
    }
    {
        auto fnPreviewBegin = []()
        {
            return S_OK;
        };
        auto fnPreviewConfigure = [&bPreviewConfigured](_In_ const std::string &, _In_ SIZE_T, _In_ BOOL, _Inout_ std::string &)
        {
            bPreviewConfigured = TRUE;
            return S_OK;
        };
        auto fnPreviewRead = [&bPreviewRead](_Inout_updates_bytes_(72) BYTE *lpColors, _Inout_ std::string &strLabel, _Out_ BOOL &bAudio,
                                             _Out_ BOOL &bTemporary)
        {
            bPreviewRead = TRUE;
            lpColors[0] = 255;
            strLabel = "scanner";
            bAudio = FALSE;
            bTemporary = FALSE;
            return TRUE;
        };
        auto fnPreviewEnd = []()
        {
        };

        cHost.SetPreviewCallbacks(fnPreviewBegin, fnPreviewConfigure, fnPreviewRead, fnPreviewEnd);
    }
    {
        auto fnEffectNames = []()
        {
            return std::vector<std::string>{ "scanner" };
        };
        auto fnEffectFrames = [&bEffectsRead](_Inout_updates_bytes_(nCapacity * 72) BYTE *lpColors, _Inout_updates_(nCapacity) BYTE *lpValid,
                                             _In_ SIZE_T nCapacity)
        {
            if (!nCapacity)
            {
                return SIZE_T(0);
            }
            lpColors[0] = 128;
            lpValid[0] = 1;
            bEffectsRead = TRUE;
            return SIZE_T(1);
        };

        cHost.SetEffectCallbacks(fnEffectNames, fnEffectFrames);
    }
    {
        auto fnDeviceState = []()
        {
            return std::string(R"({"generation":"1","configPath":"config.json","devices":[)"
                               R"({"index":0,"name":"Lamp","type":"rgb5050","status":"Connected","manual":true}]})");
        };
        auto fnManualAction = [&bManualAction](_In_ const std::string &strGeneration, _In_ const std::vector<SIZE_T> &vecTargets,
                                               _In_ const std::string &strAction, _In_ BYTE uRed, _In_ BYTE uGreen, _In_ BYTE uBlue)
        {
            BOOL bValid;

            bValid = strGeneration == "1" && vecTargets.size() == 1 && vecTargets[0] == 0 &&
                     ((strAction == "color" && uRed == 255 && uGreen == 255 && uBlue == 255) || strAction == "automatic");
            bManualAction = bManualAction || bValid;
            return bValid ? S_OK : E_INVALIDARG;
        };
        auto fnSelectConfig = [&bConfigSelected, &cHost]()
        {
            bConfigSelected = TRUE;
            cHost.ConfigurationFinished({});
            return std::string();
        };

        cHost.SetDashboardCallbacks(fnDeviceState, fnManualAction, fnSelectConfig);
    }
    ullDeadline = GetTickCount64() + 20000;

    while (SUCCEEDED(hRes) && SUCCEEDED(hFailure) &&
           (!cHost.HasVisualizationFrame() || !cHost.HasAudioSources() || !cHost.HasDeviceState() || !cHost.HasGraphics()) &&
           GetTickCount64() < ullDeadline)
    {
        MSG sMessage;

        while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&sMessage);
            DispatchMessageW(&sMessage);
        }
        Sleep(10);
    }
    if (SUCCEEDED(hRes) && SUCCEEDED(hFailure) && cHost.HasVisualizationFrame() && cHost.HasAudioSources() && cHost.HasDeviceState() &&
        cHost.HasGraphics())
    {
        hRes = cHost.ExecuteTestScript(L"window.chrome.webview.hostObjects.dashboard.getEffectList().then(value => { "
                                       L"if (JSON.parse(value).includes('scanner')) "
                                       L"window.chrome.webview.postMessage({command:'test-host-method'}); "
                                       L"}).catch(error => "
                                       L"window.chrome.webview.postMessage({command:'visualization-error',error:String(error)})); "
                                       L"window.chrome.webview.hostObjects.dashboard.request("
                                       L"JSON.stringify({command:'manual-action',generation:'1',"
                                       L"targets:[0],action:'color',color:[255,255,255]})).then(value => { "
                                       L"if (!JSON.parse(value).ok) "
                                       L"window.chrome.webview.postMessage({command:'visualization-error',error:value}); "
                                       L"}).catch(error => "
                                       L"window.chrome.webview.postMessage({command:'visualization-error',error:String(error)})); "
                                       L"setTimeout(() => { if (document.querySelector('[role=alert]')) "
                                       L"window.chrome.webview.postMessage({command:'visualization-error',error:'Graphics failed'}); "
                                       L"document.querySelector('.manual-actions button').click(); "
                                       L"document.querySelector('.configuration-button').click(); }, 250)");
        while (SUCCEEDED(hRes) && SUCCEEDED(hFailure) && (!bManualAction || !bConfigSelected || !cHost.HasTestHostMethod()) &&
               GetTickCount64() < ullDeadline)
        {
            MSG sMessage;

            while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&sMessage);
                DispatchMessageW(&sMessage);
            }
            Sleep(10);
        }
    }
    if (SUCCEEDED(hRes) && SUCCEEDED(hFailure) && bManualAction && bConfigSelected)
    {
        hRes = cHost.ExecuteTestScript(L"document.querySelector('.builder-button').click()");
        while (SUCCEEDED(hRes) && SUCCEEDED(hFailure) && !cHost.HasBuilderMetadata() && GetTickCount64() < ullDeadline)
        {
            MSG sMessage;

            while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&sMessage);
                DispatchMessageW(&sMessage);
            }
            Sleep(10);
        }
    }
    if (cHost.HasBuilderMetadata())
    {
        hRes = cHost.ExecuteTestScript(L"setTimeout(() => { if (document.querySelector('[aria-label=\"Effect Builder\"]')) "
                                       L"window.chrome.webview.postMessage({command:'test-builder-mounted'}); }, 250)");
        while (SUCCEEDED(hRes) && SUCCEEDED(hFailure) && !cHost.HasBuilderMounted() && GetTickCount64() < ullDeadline)
        {
            MSG sMessage;

            while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&sMessage);
                DispatchMessageW(&sMessage);
            }
            Sleep(10);
        }
    }
    if (cHost.HasBuilderMounted())
    {
        hRes = cHost.ExecuteTestScript(L"document.querySelector('.editor > button').click(); "
                                       L"setTimeout(() => "
                                       L"window.chrome.webview.postMessage({command:'visualization-next',acknowledge:true}), 250)");
        while (SUCCEEDED(hRes) && SUCCEEDED(hFailure) && (!bPreviewConfigured || !bPreviewRead) && GetTickCount64() < ullDeadline)
        {
            MSG sMessage;

            while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&sMessage);
                DispatchMessageW(&sMessage);
            }
            Sleep(10);
        }
    }
    BOOL bSuccess = SUCCEEDED(hRes) && SUCCEEDED(hFailure) && !cHost.HasVisualizationError() && cHost.HasVisualizationFrame() &&
                    cHost.HasAudioSources() && cHost.HasBuilderMetadata() && cHost.HasBuilderMounted() && bPreviewConfigured &&
                    bPreviewRead && bEffectsRead && bManualAction && bConfigSelected && cHost.HasGraphics() && cHost.HasTestHostMethod();
    std::printf("Dashboard host frame: %s (client=%d start=0x%08lx error=0x%08lx)\n", bSuccess ? "received" : "missing",
                cHost.HasVisualizationClient(), hRes, hFailure);
    if (!bSuccess)
    {
        std::printf("frame=%d sources=%d metadata=%d mounted=%d configured=%d preview=%d effects=%d "
                    "manual=%d config=%d graphics=%d visualizationError=%d\n",
                    cHost.HasVisualizationFrame(), cHost.HasAudioSources(), cHost.HasBuilderMetadata(), cHost.HasBuilderMounted(),
                    bPreviewConfigured, bPreviewRead, bEffectsRead, bManualAction, bConfigSelected, cHost.HasGraphics(),
                    cHost.HasVisualizationError());
        std::printf("host method=%d visualization error=%s\n", cHost.HasTestHostMethod(), cHost.GetVisualizationError());
    }
    if (bSuccess)
    {
        static constexpr GUID sTestGuid = { 0x6aa3bfee, 0x9a6e, 0x4696, { 0xa4, 0x1d, 0x70, 0xa5, 0x9f, 0x78, 0x14, 0x28 } };
        HANDLE hCancel = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::atomic<bool> bDone{ false };
        HRESULT hrDialog = E_UNEXPECTED;
        std::wstring strPathW;

        if (!hCancel)
        {
            bSuccess = FALSE;
        }
        else
        {
            SetEvent(hCancel);
            hrDialog = SelectConfigFile(sTestGuid, hWindow, strPathW, FALSE, hCancel);
            if (hrDialog != HRESULT_FROM_WIN32(ERROR_CANCELLED) || !strPathW.empty())
            {
                bSuccess = FALSE;
            }
            ResetEvent(hCancel);
            std::thread cDialog([&]()
            {
                hrDialog = SelectConfigFile(sTestGuid, hWindow, strPathW, FALSE, hCancel);
                bDone.store(true);
            });
            ULONGLONG ullCancelAt = GetTickCount64() + 500;
            ULONGLONG ullDialogDeadline = GetTickCount64() + 15000;

            while (!bDone.load() && GetTickCount64() < ullDialogDeadline)
            {
                MSG sMessage{};

                while (PeekMessageW(&sMessage, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&sMessage);
                    DispatchMessageW(&sMessage);
                }
                if (GetTickCount64() >= ullCancelAt)
                {
                    SetEvent(hCancel);
                }
                Sleep(10);
            }
            if (!bDone.load())
            {
                std::fprintf(stderr, "Configuration dialog did not cancel.\n");
                std::exit(5);
            }
            cDialog.join();
            CloseHandle(hCancel);
            bSuccess = bSuccess && hrDialog == HRESULT_FROM_WIN32(ERROR_CANCELLED) && strPathW.empty();
            std::printf("Configuration dialog cancellation: %s\n", bSuccess ? "passed" : "failed");
        }
    }
    cHost.Stop();
    cSource.Stop();
    DestroyWindow(hWindow);
    CoUninitialize();
    return bSuccess ? 0 : 3;
}
