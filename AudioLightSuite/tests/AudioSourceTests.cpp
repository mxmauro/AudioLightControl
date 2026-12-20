#include "..\src\Streamer\Audio\AudioSourceController.h"
#include "..\src\Streamer\WebView\AudioSnapshot.h"
#include <mmsystem.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>

#pragma comment(lib, "Winmm.lib")

using Source = CAudioSourceController::Source;
using Kind = CAudioSourceController::Kind;
using Status = CAudioSourceController::Status;

class CThrowingThreadRoutine
{
public:
    CThrowingThreadRoutine() = default;
    CThrowingThreadRoutine(_In_ const CThrowingThreadRoutine &)
    {
        throw std::bad_alloc();
    }

    void operator()(_In_ CThread &) const
    {
    }
};

static void Check(_In_ bool bCondition, _In_z_ const char *szMessage);
static bool WaitFor(_Inout_ CAudioSourceController &cPanel, _In_ Kind eKind, _In_ Status eStatus, _In_ DWORD dwTimeout);
static Status WaitForResult(_Inout_ CAudioSourceController &cPanel, _In_ Kind eKind, _In_ DWORD dwTimeout);

// -----------------------------------------------------------------------------

int wmain(_In_ int argc, _In_reads_(argc) wchar_t **)
{
    if (argc > 1)
    {
        Sleep(5000);
        return 0;
    }
    // A failed callback allocation must return an error before starting a worker.
    {
        CThread cThread;
        CThrowingThreadRoutine cRoutine;

        Check(cThread.Start(cRoutine) == E_OUTOFMEMORY, "thread callback allocation was not translated");
        Check(cThread.GetThreadHandle() == nullptr, "failed callback allocation started a thread");
    }

    // A worker cannot join itself; its owner must still be able to join it afterward.
    {
        CThread cThread;
        std::atomic<BOOL> bReturned{ FALSE };
        HANDLE hReady = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE hWorker;

        Check(hReady != nullptr, "unable to create thread test event");
        Check(SUCCEEDED(cThread.Start([&](_In_ CThread &cWorker)
        {
            WaitForSingleObject(hReady, INFINITE);
            cWorker.Stop();
            bReturned.store(TRUE);
        })), "unable to start self-stop test thread");
        hWorker = cThread.GetThreadHandle();
        SetEvent(hReady);
        Check(WaitForSingleObject(hWorker, 5000) == WAIT_OBJECT_0, "self-stop thread did not exit");
        Check(bReturned.load() != FALSE, "self-stop did not return after join failed");
        cThread.Stop();
        Check(cThread.GetThreadHandle() == nullptr, "owner could not join thread after self-stop");
        CloseHandle(hReady);
    }

    // Verify snapshots copy analyzer data and retain only bounded spectral history.
    {
        CAudioVisualizationSnapshot cSnapshot;
        CAudioVisualizationSnapshot::Snapshot sCopy{};
        CAudioAnalyzer::Frame_t sFrame{};
        float afRaw[] = { 0.25f, 0.5f };
        float afNormalized[] = { 0.75f, 1.0f };
        CAudioVisualizationSnapshot::HistoryBatch sHistory{};

        Check(!cSnapshot.TryCopy(sCopy), "empty visualization snapshot must not be readable");
        Check(SUCCEEDED(cSnapshot.InitializeHistory(2, 1.0f)), "history initialization failed");
        sFrame.bSpectralReady = TRUE;
        sFrame.ulFftMagnitudeCount = 2;
        sFrame.lpfFftMagnitudeRaw = afRaw;
        sFrame.lpfFftMagnitudeNorm = afNormalized;
        sFrame.fBandRmsNorm[0] = 0.4f;
        sFrame.ullEndSampleIndex = 480;
        Check(cSnapshot.TryPublish(sFrame), "visualization snapshot publish failed");
        afRaw[0] = 0;
        Check(cSnapshot.TryCopy(sCopy), "visualization snapshot copy failed");
        Check(sCopy.ullSequence == 1 && sCopy.ulFftCount == 2 && sCopy.aFftRaw[0] == 0.25f && sCopy.aFftNormalized[1] == 1.0f &&
                  sCopy.aBands[0] == 0.4f,
              "visualization snapshot did not copy analyzer data");
        Check(cSnapshot.TryReadHistory(0, sHistory) && sHistory.ulCount == 1 && sHistory.ulBins == 2 && sHistory.aSampleEnds[0] == 480 &&
                  sHistory.aMagnitudes[0][0] == 0.25f,
              "spectral history did not preserve the input frame");
        Check(cSnapshot.TryReadHistory(sHistory.ullLastSequence, sHistory) && sHistory.ulCount == 0,
              "spectral history returned an acknowledged frame twice");
        sFrame.lpfFftMagnitudeRaw = nullptr;
        Check(!cSnapshot.TryPublish(sFrame), "invalid spectral data accepted");
        Check(cSnapshot.TryCopy(sCopy) && sCopy.ullSequence == 1, "invalid frame changed visualization snapshot");
        sFrame.bSpectralReady = FALSE;
        Check(cSnapshot.TryPublish(sFrame), "non-spectral frame rejected");
        Check(cSnapshot.TryCopy(sCopy) && sCopy.ullSequence == 2 && sCopy.aFftRaw[0] == 0.25f, "latest spectrum was not retained");
        sFrame.bSpectralReady = TRUE;
        sFrame.lpfFftMagnitudeRaw = afRaw;
        for (UINT32 n = 0; n < 1030; n++)
        {
            sFrame.ullEndSampleIndex = 1000 + n;
            Check(cSnapshot.TryPublish(sFrame), "spectral history publish failed");
        }
        Check(cSnapshot.TryReadHistory(0, sHistory) && sHistory.ulCount == CAudioVisualizationSnapshot::HISTORY_BATCH &&
                  sHistory.aSampleEnds[0] == 1006 && sHistory.ullLastSequence == 15,
              "spectral history ring did not retain the newest bounded frames");
    }
    {
        std::atomic<int> nDepth{ 0 }, nOverlaps{ 0 }, nCalls{ 0 }, nInvalidSilence{ 0 };
        CAudioSourceController cPanel([&](_In_reads_(ulCount) const float *lpfSamples, _In_ UINT32 ulCount, _In_ UINT64 ullPosition,
                                          _In_ UINT64 ullQpc)
        {
            if (nDepth.fetch_add(1) != 0)
            {
                nOverlaps++;
            }
            if (ullPosition == 0 && ullQpc == 0)
            {
                if (ulCount != 480)
                {
                    nInvalidSilence++;
                }
                for (UINT32 i = 0; i < ulCount; i++)
                {
                    if (lpfSamples[i] != 0.0f)
                    {
                        nInvalidSilence++;
                        break;
                    }
                }
            }
            nCalls++;
            Sleep(1);
            nDepth--;
        });
        WAVEFORMATEX sFormat{};
        HWAVEOUT hOutput = nullptr;
        Source sMissing;
        Source sLoopback;
        Status eLoopbackResult;
        std::vector<Source> vecSources;
        Source sSelected;
        Status eSnapshotStatus;
        std::vector<Source>::iterator itInput;
        wchar_t szExecutableW[MAX_PATH]{};
        std::wstring strCommandW;
        STARTUPINFOW sStartup{};
        PROCESS_INFORMATION sChild{};
        FILETIME sCreation{}, sExitTime{}, sKernel{}, sUser{};
        ULONGLONG ullCreationTime;
        Source sProcess;
        Status eProcessResult;
        int nStoppedCalls;

        Check(SUCCEEDED(cPanel.Start()), "source controller start failed");
        Sleep(300);
        Check(nCalls.load() >= 10 && nInvalidSilence.load() == 0, "startup silence is missing or malformed");
        Check(WaitFor(cPanel, Kind::None, Status::None, 500), "startup unexpectedly selected a source");
        Check(cPanel.IsCaptureActive() == FALSE, "startup reported an active audio source");
        {
            std::atomic<int> nPreviewCalls{ 0 };
            CAudioSourceController cPreview([&](_In_reads_(ulCount) const float *, _In_ UINT32 ulCount, _In_ UINT64, _In_ UINT64)
            {
                if (ulCount)
                {
                    nPreviewCalls++;
                }
            });
            Source sPreviewLoopback{ Kind::Loopback, 0, 0, L"", L"Preview loopback" };

            Check(SUCCEEDED(cPreview.Start()) && SUCCEEDED(cPreview.Select(sPreviewLoopback)), "preview loopback request failed");
            Check(WaitForResult(cPreview, Kind::Loopback, 5000) != Status::None, "preview loopback did not settle");
            Check(WaitFor(cPanel, Kind::None, Status::None, 500), "preview loopback changed the main source");
            cPreview.Stop();
            int nPreviewStopped = nPreviewCalls.load();

            Sleep(50);
            Check(nPreviewCalls.load() == nPreviewStopped, "preview loopback callback survived shutdown");
        }

        sFormat.wFormatTag = WAVE_FORMAT_PCM;
        sFormat.nChannels = 1;
        sFormat.nSamplesPerSec = 48000;
        sFormat.wBitsPerSample = 16;
        sFormat.nBlockAlign = 2;
        sFormat.nAvgBytesPerSec = sFormat.nSamplesPerSec * sFormat.nBlockAlign;
        if (waveOutOpen(&hOutput, WAVE_MAPPER, &sFormat, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR)
        {
            std::vector<short> vecPcm(48000 * 6);
            WAVEHDR sHeader{};
            ULONGLONG ullDeadline;

            sHeader.lpData = reinterpret_cast<LPSTR>(vecPcm.data());
            sHeader.dwBufferLength = static_cast<DWORD>(vecPcm.size() * sizeof(short));
            Check(waveOutPrepareHeader(hOutput, &sHeader, sizeof(sHeader)) == MMSYSERR_NOERROR, "audio test buffer preparation failed");
            Check(waveOutWrite(hOutput, &sHeader, sizeof(sHeader)) == MMSYSERR_NOERROR, "audio test playback failed");
            ullDeadline = GetTickCount64() + 2500;
            while (GetTickCount64() < ullDeadline)
            {
                std::vector<Source> vecAvailable;
                Source sSelected;
                Status eStatus;

                Check(SUCCEEDED(cPanel.GetSnapshot(vecAvailable, sSelected, eStatus)), "session discovery snapshot failed");
                Check(std::none_of(vecAvailable.begin(), vecAvailable.end(),
                                   [](_In_ const Source &s)
                {
                    return s.eKind == Kind::Process && s.dwPid == GetCurrentProcessId();
                }),
                      "own playback session appeared in the source list");
                Sleep(50);
            }
            Check(waveOutReset(hOutput) == MMSYSERR_NOERROR, "audio test playback did not stop");
            Check(waveOutUnprepareHeader(hOutput, &sHeader, sizeof(sHeader)) == MMSYSERR_NOERROR, "audio test buffer release failed");
            Check(waveOutClose(hOutput) == MMSYSERR_NOERROR, "audio test output close failed");
            std::puts("Own playback session excluded");
        }
        else
        {
            std::puts("Session discovery: no playable output endpoint");
        }

        sMissing = { Kind::Input, 0, 0, L"not-an-endpoint", L"Missing input" };
        Check(SUCCEEDED(cPanel.Select(sMissing)), "input selection failed");
        Check(WaitFor(cPanel, Kind::Input, Status::Unavailable, 5000), "disconnected input was not retained as unavailable");
        Check(cPanel.IsCaptureActive() == FALSE, "unavailable input was reported as active");
        Check(SUCCEEDED(cPanel.Select(sMissing)), "input retry failed");
        Check(WaitFor(cPanel, Kind::Input, Status::Unavailable, 5000), "input retry changed unavailable state");
        sLoopback = { Kind::Loopback, 0, 0, L"", L"Global loopback" };
        Check(SUCCEEDED(cPanel.Select(sLoopback)), "loopback selection failed");
        eLoopbackResult = WaitForResult(cPanel, Kind::Loopback, 5000);
        Check(eLoopbackResult != Status::None, "loopback switch did not finish");
        std::printf("Global loopback: %s\n", eLoopbackResult == Status::Active ? "active" : "failed");
        Check(SUCCEEDED(cPanel.GetSnapshot(vecSources, sSelected, eSnapshotStatus)), "discovery snapshot failed");
        itInput = std::find_if(vecSources.begin(), vecSources.end(), [](_In_ const Source &sSource)
        {
            return sSource.eKind == Kind::Input;
        });
        if (itInput != vecSources.end())
        {
            Status eInputResult;

            Check(SUCCEEDED(cPanel.Select(*itInput)), "discovered input selection failed");
            eInputResult = WaitForResult(cPanel, Kind::Input, 5000);
            Check(eInputResult != Status::None, "input switch did not finish");
            std::printf("Input capture: %s\n", eInputResult == Status::Active ? "active" : "failed");
            if (eInputResult == Status::Failed)
            {
                HRESULT hCom;
                HRESULT hRes;
                CAudioCapture cProbe;
                CAudioCapture::Config sConfig{};

                hCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                sConfig.bInputCapture = TRUE;
                sConfig.szInputEndpointIdW = itInput->strIdW.c_str();
                sConfig.OnAudioDataCallback = [](_In_reads_(ulCount) const float *, _In_ UINT32 ulCount, _In_ UINT64, _In_ UINT64)
                {
                };
                sConfig.OnErrorCallback = [](_In_ HRESULT)
                {
                };
                hRes = cProbe.Initialize(sConfig);
                std::printf("Input initialization HRESULT: 0x%08lx\n", static_cast<unsigned long>(hRes));
                cProbe.Finalize();
                if (SUCCEEDED(hCom))
                {
                    CoUninitialize();
                }
            }
        }
        else
        {
            std::puts("Input capture: no input endpoint available");
        }
        for (int i = 0; i < 10; i++)
        {
            Check(SUCCEEDED(cPanel.Select(sLoopback)), "loopback selection failed");
            Sleep(20);
            Check(SUCCEEDED(cPanel.Select(sMissing)), "switch to input failed");
            Sleep(20);
        }
        Check(WaitFor(cPanel, Kind::Input, Status::Unavailable, 3000), "last switch did not settle");

        Check(GetModuleFileNameW(nullptr, szExecutableW, MAX_PATH) != 0, "test executable path unavailable");
        strCommandW = L"\"" + std::wstring(szExecutableW) + L"\" --child";
        sStartup.cb = sizeof(sStartup);
        Check(CreateProcessW(szExecutableW, strCommandW.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &sStartup,
                             &sChild) != FALSE,
              "could not launch process lifetime test");
        Check(GetProcessTimes(sChild.hProcess, &sCreation, &sExitTime, &sKernel, &sUser) != FALSE, "child creation time unavailable");
        ullCreationTime = (static_cast<ULONGLONG>(sCreation.dwHighDateTime) << 32) | sCreation.dwLowDateTime;
        sProcess = { Kind::Process, sChild.dwProcessId, ullCreationTime, L"", L"Test process" };
        Check(SUCCEEDED(cPanel.Select(sProcess)), "process selection failed");
        eProcessResult = WaitForResult(cPanel, Kind::Process, 4000);
        Check(eProcessResult != Status::None, "process switch did not finish");
        std::printf("Process capture: %s\n", eProcessResult == Status::Active ? "active" : "failed");
        Check(WaitForSingleObject(sChild.hProcess, 6000) == WAIT_OBJECT_0, "child did not exit");
        CloseHandle(sChild.hThread);
        CloseHandle(sChild.hProcess);
        Check(WaitFor(cPanel, Kind::None, Status::None, 18000), "selection was not cleared after process exit");
        cPanel.Stop();
        Check(cPanel.IsCaptureActive() == FALSE, "stopped capture was reported as active");
        nStoppedCalls = nCalls.load();
        Sleep(50);
        Check(nCalls.load() == nStoppedCalls, "audio callbacks continued after stop");
        Check(nOverlaps.load() == 0, "real and simulated callbacks overlapped");
        std::puts("Audio source controller tests passed");
        return 0;
    }
}

// -----------------------------------------------------------------------------

static void Check(_In_ bool bCondition, _In_z_ const char *szMessage)
{
    if (!bCondition)
    {
        std::fprintf(stderr, "%s\n", szMessage);
        std::exit(1);
    }
}

static bool WaitFor(_Inout_ CAudioSourceController &cPanel, _In_ Kind eKind, _In_ Status eStatus, _In_ DWORD dwTimeout)
{
    std::vector<Source> vecSources;
    Source sSelected;
    Status eCurrent;
    const ULONGLONG ullDeadline = GetTickCount64() + dwTimeout;

    while (GetTickCount64() < ullDeadline)
    {
        std::vector<Source> vecSources;
        Source sSelected;
        Status eCurrent;

        Check(SUCCEEDED(cPanel.GetSnapshot(vecSources, sSelected, eCurrent)), "snapshot failed");
        if (sSelected.eKind == eKind && eCurrent == eStatus)
        {
            return true;
        }
        Sleep(10);
    }
    if (SUCCEEDED(cPanel.GetSnapshot(vecSources, sSelected, eCurrent)))
    {
        std::fprintf(stderr, "state timeout: expected %d/%d, got %d/%d\n", static_cast<int>(eKind), static_cast<int>(eStatus),
                     static_cast<int>(sSelected.eKind), static_cast<int>(eCurrent));
    }
    return false;
}

static Status WaitForResult(_Inout_ CAudioSourceController &cPanel, _In_ Kind eKind, _In_ DWORD dwTimeout)
{
    std::vector<Source> vecSources;
    Source sSelected;
    Status eCurrent;
    const ULONGLONG ullDeadline = GetTickCount64() + dwTimeout;

    while (GetTickCount64() < ullDeadline)
    {
        std::vector<Source> vecSources;
        Source sSelected;
        Status eCurrent;

        Check(SUCCEEDED(cPanel.GetSnapshot(vecSources, sSelected, eCurrent)), "snapshot failed");
        if (sSelected.eKind == eKind && (eCurrent == Status::Active || eCurrent == Status::Failed))
        {
            return eCurrent;
        }
        Sleep(10);
    }
    if (SUCCEEDED(cPanel.GetSnapshot(vecSources, sSelected, eCurrent)))
    {
        std::fprintf(stderr, "switch timeout: selected kind=%d status=%d\n", static_cast<int>(sSelected.eKind), static_cast<int>(eCurrent));
    }
    return Status::None;
}
