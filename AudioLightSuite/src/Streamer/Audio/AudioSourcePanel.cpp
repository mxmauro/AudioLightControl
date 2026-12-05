#include "AudioSourcePanel.h"
#include "TUI\TUiFrameWindow.h"
#include "Utils\ComStart.h"
#include "Utils\Exception2HR.h"
#include "Utils\FNV.h"
#include "Utils\WindowsHandle.h"
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <tlhelp32.h>
#include <algorithm>
#include <new>

// -----------------------------------------------------------------------------

using Source = CAudioSourcePanel::Source;
using Kind = CAudioSourcePanel::Kind;

// -----------------------------------------------------------------------------

class CSessionNotification final : public IAudioSessionNotification
{
public:
    explicit CSessionNotification(_In_ HANDLE hWake) noexcept;
    ~CSessionNotification();

    HRESULT STDMETHODCALLTYPE QueryInterface(_In_ REFIID riid, _COM_Outptr_ void **ppv) noexcept override;
    ULONG STDMETHODCALLTYPE AddRef() noexcept override;
    ULONG STDMETHODCALLTYPE Release() noexcept override;
    HRESULT STDMETHODCALLTYPE OnSessionCreated(_In_ IAudioSessionControl *lpSession) noexcept override;
    VOID TakePending(_Inout_ std::vector<CComPtr<IAudioSessionControl>> &vecSessions);

private:
    LONG m_lRefs{ 1 };
    HANDLE m_hWake{ nullptr };
    std::mutex m_cMutex;
    std::vector<CComPtr<IAudioSessionControl>> m_vecPending;
};

// -----------------------------------------------------------------------------

typedef struct Session_s {
    std::wstring strIdW;
    CComPtr<IAudioSessionControl> cControl;
} Session;

typedef struct Registration_s {
    std::wstring strIdW;
    CComPtr<IAudioSessionManager2> cManager;
    CComPtr<IAudioSessionNotification> cNotification;
    CSessionNotification *lpCallback{ nullptr };
    std::vector<Session> vecSessions;
} Registration;

// -----------------------------------------------------------------------------

static ULONGLONG HashSource(_In_ const Source &sSource, _In_ ULONGLONG ullHash) noexcept;
static HRESULT RememberSession(_Inout_ Registration &sRegistration, _In_opt_ IAudioSessionControl *lpControl) noexcept;
static ULONGLONG ProcessCreationTime(_In_ HANDLE hProcess) noexcept;
static std::vector<PROCESSENTRY32W> ProcessSnapshot();
static Source ProcessSource(_In_ DWORD dwPid, _In_ const std::vector<PROCESSENTRY32W> &vecProcesses);

// -----------------------------------------------------------------------------

CAudioSourcePanel::CAudioSourcePanel(_In_ CAudioCapture::AudioDataCallback cCallback) : m_cCallback(std::move(cCallback))
{
}

CAudioSourcePanel::~CAudioSourcePanel() noexcept
{
    Stop();
}

HRESULT CAudioSourcePanel::Start() noexcept
{
    HRESULT hRes;

    Stop();

    hRes = TranslateToHresult([&]()
    {
        std::lock_guard<std::mutex> cLock(m_cMutex);
        m_vecSources = { { Kind::Loopback, 0, 0, L"", L"Global loopback" } };
        m_sSelected = {};
        m_eStatus = Status::None;
        m_uGeneration = 0;
        m_iOffset = 0;
        m_iDisplayedOffset = 0;
        m_vecDisplayedSources.clear();
        m_bHasRendered = FALSE;
    });
    if (FAILED(hRes))
    {
        return hRes;
    }

    m_hDiscoveryWake = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_hDiscoveryWake)
    {
        return HRESULT_FROM_WIN32(::GetLastError());
    }
    m_hSwitchWake = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!m_hSwitchWake)
    {
        hRes = HRESULT_FROM_WIN32(::GetLastError());
        Stop();
        return hRes;
    }

    hRes = m_cDiscoveryThread.Start([this](_In_ CThread &cThread)
    {
        DiscoveryThread(cThread);
    });
    if (SUCCEEDED(hRes))
    {
        hRes = m_cCaptureThread.Start([this](_In_ CThread &cThread)
        {
            CaptureThread(cThread);
        });
    }
    if (SUCCEEDED(hRes))
    {
        hRes = m_cSilenceThread.Start([this](_In_ CThread &cThread)
        {
            const float lpfSamples[480]{};
            CWindowsHandle hTimer;
            LARGE_INTEGER sDue{};
            BOOL bTimerReady;
            HANDLE ahHandles[2];

            hTimer.Attach(::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
            if (!static_cast<HANDLE>(hTimer))
            {
                hTimer.Attach(::CreateWaitableTimerW(nullptr, FALSE, nullptr));
            }
            sDue.QuadPart = -100000;
            bTimerReady = static_cast<HANDLE>(hTimer) && ::SetWaitableTimer(hTimer, &sDue, 10, nullptr, nullptr, FALSE);
            ahHandles[0] = cThread.GetExitEvent();
            ahHandles[1] = hTimer;
            for (;;)
            {
                DWORD dwWait = (bTimerReady != FALSE) ? ::WaitForMultipleObjects(2, ahHandles, FALSE, INFINITE)
                                                      : ::WaitForSingleObject(cThread.GetExitEvent(), 10);
                if ((bTimerReady != FALSE && dwWait != WAIT_OBJECT_0 + 1) || (bTimerReady == FALSE && dwWait != WAIT_TIMEOUT))
                {
                    break;
                }
                if (m_bSilence.load())
                {
                    std::lock_guard<std::mutex> cLock(m_cAudioMutex);
                    if (m_bSilence.load())
                    {
                        m_cCallback(lpfSamples, _countof(lpfSamples), 0, 0);
                    }
                }
            }
            if (bTimerReady != FALSE)
            {
                ::CancelWaitableTimer(hTimer);
            }
        });
    }
    if (FAILED(hRes))
    {
        Stop();
    }
    return hRes;
}

VOID CAudioSourcePanel::Stop() noexcept
{
    if (m_cCaptureThread.GetExitEvent())
    {
        ::SetEvent(m_cCaptureThread.GetExitEvent());
    }
    if (m_hSwitchWake)
    {
        ::SetEvent(m_hSwitchWake);
    }
    m_cCaptureThread.Stop();
    m_cSilenceThread.Stop();
    m_cDiscoveryThread.Stop();
    m_cCapture.Finalize();
    if (m_hDiscoveryWake)
    {
        ::CloseHandle(m_hDiscoveryWake);
        m_hDiscoveryWake = nullptr;
    }
    if (m_hSwitchWake)
    {
        ::CloseHandle(m_hSwitchWake);
        m_hSwitchWake = nullptr;
    }
}

HRESULT CAudioSourcePanel::Select(_In_ const Source &sSource) noexcept
{
    return TranslateToHresult([&]()
    {
        std::lock_guard<std::mutex> cLock(m_cMutex);

        m_sSelected = sSource;
        m_eStatus = (sSource.eKind == Kind::None) ? Status::None : Status::Switching;
        ++m_uGeneration;
        if (m_hSwitchWake)
        {
            ::SetEvent(m_hSwitchWake);
        }
    });
}

HRESULT CAudioSourcePanel::GetSnapshot(_Out_ std::vector<Source> &vecSources, _Out_ Source &sSelected, _Out_ Status &eStatus) noexcept
{
    return TranslateToHresult([&]()
    {
        std::lock_guard<std::mutex> cLock(m_cMutex);

        vecSources = m_vecSources;
        sSelected = m_sSelected;
        eStatus = m_eStatus;
    });
}

VOID CAudioSourcePanel::TimerTick() noexcept
{
    std::vector<Source> vecSources;
    Source sSelected;
    Status eStatus;
    INT iOffset;
    INT iWidth;
    INT iHeight;
    ULONGLONG ullHash;
    SIZE_T nCount;
    HRESULT hRes;

    if (!IsAttached())
    {
        return;
    }

    {
        std::lock_guard<std::mutex> cLock(m_cMutex);

        hRes = TranslateToHresult([&]()
        {
            vecSources = m_vecSources;
            sSelected = m_sSelected;
        });
        if (FAILED(hRes))
        {
            return;
        }
        eStatus = m_eStatus;
        if (sSelected.eKind != Kind::None && std::none_of(vecSources.begin(), vecSources.end(), [&](_In_ const Source &sItem)
                                                          {
                                                              return Equal(sItem, sSelected) != FALSE;
                                                          }))
        {
            hRes = TranslateToHresult([&]()
            {
                vecSources.push_back(sSelected);
            });
            if (FAILED(hRes))
            {
                return;
            }
        }
        m_iOffset = (std::clamp)(m_iOffset, 0, (std::max)(0, static_cast<INT>(vecSources.size()) - GetClientHeight()));
        iOffset = m_iOffset;
    }

    iWidth = GetClientWidth();
    iHeight = GetClientHeight();
    ullHash = HashSource(sSelected, 0xCBF29CE484222325ULL);
    ullHash = Hash::Fnv1A64(&eStatus, sizeof(eStatus), ullHash);
    ullHash = Hash::Fnv1A64(&iOffset, sizeof(iOffset), ullHash);
    ullHash = Hash::Fnv1A64(&iWidth, sizeof(iWidth), ullHash);
    ullHash = Hash::Fnv1A64(&iHeight, sizeof(iHeight), ullHash);
    nCount = vecSources.size();
    ullHash = Hash::Fnv1A64(&nCount, sizeof(nCount), ullHash);
    for (const Source &sSource : vecSources)
    {
        ullHash = HashSource(sSource, ullHash);
    }

    {
        std::lock_guard<std::mutex> cLock(m_cMutex);

        if (m_bHasRendered && m_ullRenderedHash == ullHash)
        {
            return;
        }
        hRes = TranslateToHresult([&]()
        {
            m_vecDisplayedSources = vecSources;
        });
        if (FAILED(hRes))
        {
            return;
        }
        m_iDisplayedOffset = iOffset;
        m_ullRenderedHash = ullHash;
        m_bHasRendered = TRUE;
    }

    Terminal()->FillRegion(RegionHandle(), 0, 0, GetClientWidth(), GetClientHeight(), L' ', RGB(220, 220, 220), RGB(0, 0, 0), 0);
    for (INT iRow = 0; iRow < GetClientHeight() && iRow + iOffset < static_cast<INT>(vecSources.size()); iRow++)
    {
        const Source &sSource = vecSources[static_cast<SIZE_T>(iRow + iOffset)];
        BOOL bSelectedRow = Equal(sSource, sSelected);
        std::wstring strLabelW;
        LPCWSTR szStateW = L"";
        std::wstring strLineW;
        INT iScrollColumn = vecSources.size() > static_cast<SIZE_T>(GetClientHeight()) ? 1 : 0;
        SIZE_T nMaxLabel;

        if (bSelectedRow != FALSE)
        {
            switch (eStatus)
            {
            case Status::Switching:
                szStateW = L" [switching]";
                break;
            case Status::Unavailable:
                szStateW = L" [unavailable]";
                break;
            case Status::Failed:
                szStateW = L" [failed]";
                break;
            }
        }

        nMaxLabel = static_cast<SIZE_T>((std::max)(0, GetClientWidth() - iScrollColumn - 2 - static_cast<INT>(wcslen(szStateW))));

        hRes = TranslateToHresult([&]()
        {
            strLabelW = sSource.strNameW;
            for (wchar_t &wch : strLabelW)
            {
                if (wch < 32 || wch == 127)
                {
                    wch = L' ';
                }
            }
            if (strLabelW.size() > nMaxLabel)
            {
                strLabelW.resize(nMaxLabel);
            }

            strLineW = (bSelectedRow != FALSE) ? L"> " : L"  ";
            strLineW += strLabelW;
            strLineW += szStateW;
        });
        if (FAILED(hRes))
        {
            return;
        }
        Terminal()->PrintRegion(RegionHandle(), L"\x1b[%d;1H%.*ls", iRow + 1, GetClientWidth(), strLineW.c_str());
    }
    if (iOffset > 0)
    {
        Terminal()->PrintRegion(RegionHandle(), L"\x1b[1;%dH^", GetClientWidth());
    }
    if (iOffset + GetClientHeight() < static_cast<INT>(vecSources.size()))
    {
        Terminal()->PrintRegion(RegionHandle(), L"\x1b[%d;%dHv", GetClientHeight(), GetClientWidth());
    }

}

VOID CAudioSourcePanel::OnMouseEvent(_Inout_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept
{
    Source sSource;
    BOOL bFound;
    INT iCol, iRow;
    HRESULT hRes;

    if (sEvent.nType != CTUiWindowManager::MouseEventType_t::LeftButtonDown || !HitTest(sEvent.iCol, sEvent.iRow, &iCol, &iRow))
    {
        return;
    }

    if (iCol == GetClientWidth() - 1)
    {
        if (iRow == 0)
        {
            Scroll(-1);
            return;
        }
        if (iRow == GetClientHeight() - 1)
        {
            Scroll(1);
            return;
        }
    }

    bFound = FALSE;
    {
        std::lock_guard<std::mutex> cLock(m_cMutex);
        SIZE_T nIndex;

        nIndex = static_cast<SIZE_T>(iRow + m_iDisplayedOffset);
        if (nIndex < m_vecDisplayedSources.size())
        {
            hRes = TranslateToHresult([&]()
            {
                sSource = m_vecDisplayedSources[nIndex];
            });
            if (FAILED(hRes))
            {
                return;
            }
            bFound = TRUE;
        }
    }
    if (bFound)
    {
        Select(sSource);
    }
}

VOID CAudioSourcePanel::OnWheel(_In_ const CTUiWindowManager::MouseEvent_t &sEvent) noexcept
{
    INT iSteps;

    if (!HitTest(sEvent.iCol, sEvent.iRow))
    {
        return;
    }

    m_iWheelRemainder += sEvent.iWheelDelta;
    iSteps = m_iWheelRemainder / WHEEL_DELTA;
    m_iWheelRemainder %= WHEEL_DELTA;
    Scroll(-3 * iSteps);
}

HRESULT CAudioSourcePanel::OnPostAttachEvent() noexcept
{
    CTUiFrameWindow *lpFrame;

    {
        std::lock_guard<std::mutex> cLock(m_cMutex);

        m_bHasRendered = FALSE;
    }

    lpFrame = dynamic_cast<CTUiFrameWindow *>(ParentWindow());
    return lpFrame ? lpFrame->SetCaption(L"Audio Source") : S_OK;
}

VOID CAudioSourcePanel::OnPreDetachEvent() noexcept
{
    std::lock_guard<std::mutex> cLock(m_cMutex);

    m_bHasRendered = FALSE;
}

INT CAudioSourcePanel::GetDefaultWidth() const noexcept
{
    return 44;
}

INT CAudioSourcePanel::GetDefaultHeight() const noexcept
{
    return 12;
}

BOOL CAudioSourcePanel::Equal(_In_ const Source &sLeft, _In_ const Source &sRight) noexcept
{
    if (sLeft.eKind != sRight.eKind)
    {
        return FALSE;
    }
    if (sLeft.eKind == Kind::Process)
    {
        return sLeft.dwPid == sRight.dwPid && sLeft.ullCreationTime == sRight.ullCreationTime;
    }
    if (sLeft.eKind == Kind::Input)
    {
        return sLeft.strIdW == sRight.strIdW;
    }
    return TRUE;
}

VOID CAudioSourcePanel::DiscoveryThread(_Inout_ CThread &cThread) noexcept
{
    CComStart cComStart;
    std::vector<Registration> vecRegistrations;
    CComPtr<IMMDeviceEnumerator> cEnumerator;
    HRESULT hRes;

    if (!cComStart.Succeeded())
    {
        return;
    }

    hRes = cEnumerator.CoCreateInstance(__uuidof(MMDeviceEnumerator));
    if (FAILED(hRes))
    {
        return;
    }
    while (::WaitForSingleObject(cThread.GetExitEvent(), 0) != WAIT_OBJECT_0)
    {
        std::vector<Source> vecSources;
        std::vector<std::wstring> vecEndpointIds;
        std::vector<PROCESSENTRY32W> vecProcesses;
        CComPtr<IMMDeviceCollection> cEndpoints;
        std::vector<CAudioCapture::InputDevice> vecInputs;
        UINT nCount = 0;
        HANDLE ahHandles[] = { cThread.GetExitEvent(), m_hDiscoveryWake };

        hRes = TranslateToHresult([&]()
        {
            vecSources.push_back({ Kind::Loopback, 0, 0, L"", L"Global loopback" });
            vecProcesses = ProcessSnapshot();
        });
        if (FAILED(hRes))
        {
            goto cleanup;
        }
        hRes = cEnumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &cEndpoints);
        if (SUCCEEDED(hRes))
        {
            hRes = cEndpoints->GetCount(&nCount);
        }
        for (UINT iIndex = 0; SUCCEEDED(hRes) && iIndex < nCount; iIndex++)
        {
            CComPtr<IMMDevice> cEndpoint;
            LPWSTR szIdW = nullptr;
            std::wstring strEndpointIdW;
            std::vector<Registration>::iterator itRegistration;
            CComPtr<IAudioSessionEnumerator> cSessions;
            int iSessionCount = 0;
            std::vector<CComPtr<IAudioSessionControl>> vecPending;

            if (FAILED(cEndpoints->Item(iIndex, &cEndpoint)) || FAILED(cEndpoint->GetId(&szIdW)))
            {
                continue;
            }
            hRes = TranslateToHresult([&]()
            {
                strEndpointIdW = szIdW;
                vecEndpointIds.push_back(strEndpointIdW);
            });
            ::CoTaskMemFree(szIdW);
            if (FAILED(hRes))
            {
                goto cleanup;
            }
            itRegistration = std::find_if(vecRegistrations.begin(), vecRegistrations.end(),
                                          [&](_In_ const Registration &sRegistration)
                                          {
                                              return sRegistration.strIdW == strEndpointIdW;
                                          });
            if (itRegistration == vecRegistrations.end())
            {
                Registration sRegistration;
                CComPtr<IAudioSessionEnumerator> cInitial;
                int iInitialCount = 0;

                hRes = TranslateToHresult([&]()
                {
                    sRegistration.strIdW = strEndpointIdW;
                });
                if (FAILED(hRes))
                {
                    goto cleanup;
                }
                if (FAILED(cEndpoint->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void **)&sRegistration.cManager)))
                {
                    continue;
                }
                if (FAILED(sRegistration.cManager->GetSessionEnumerator(&cInitial)) || FAILED(cInitial->GetCount(&iInitialCount)))
                {
                    continue;
                }
                sRegistration.lpCallback = new (std::nothrow) CSessionNotification(m_hDiscoveryWake);
                sRegistration.cNotification.Attach(sRegistration.lpCallback);
                if ((!sRegistration.cNotification) ||
                    FAILED(sRegistration.cManager->RegisterSessionNotification(sRegistration.cNotification)))
                {
                    continue;
                }
                hRes = TranslateToHresult([&]()
                {
                    vecRegistrations.push_back(sRegistration);
                });
                if (FAILED(hRes))
                {
                    sRegistration.cManager->UnregisterSessionNotification(sRegistration.cNotification);
                    goto cleanup;
                }
                itRegistration = vecRegistrations.end() - 1;
            }
            if (FAILED(itRegistration->cManager->GetSessionEnumerator(&cSessions)) || FAILED(cSessions->GetCount(&iSessionCount)))
            {
                continue;
            }

            for (int iSession = 0; iSession < iSessionCount; iSession++)
            {
                CComPtr<IAudioSessionControl> cSession;

                if (SUCCEEDED(cSessions->GetSession(iSession, &cSession)))
                {
                    if (FAILED(RememberSession(*itRegistration, cSession)))
                    {
                        goto cleanup;
                    }
                }

            }
            itRegistration->lpCallback->TakePending(vecPending);
            for (const CComPtr<IAudioSessionControl> &cSession : vecPending)
            {
                if (FAILED(RememberSession(*itRegistration, cSession)))
                {
                    goto cleanup;
                }
            }

            for (auto itSession = itRegistration->vecSessions.begin(); itSession != itRegistration->vecSessions.end();)
            {
                CComPtr<IAudioSessionControl2> cSession2;
                AudioSessionState eState{};
                DWORD dwPid = 0;
                CComPtr<IAudioSessionControl> cSession;
                Source sSource;

                if (FAILED(itSession->cControl->GetState(&eState)) || eState == AudioSessionStateExpired)
                {
                    itSession = itRegistration->vecSessions.erase(itSession);
                    continue;
                }
                cSession = itSession->cControl;
                ++itSession;

                if (eState != AudioSessionStateActive || FAILED(cSession->QueryInterface(&cSession2)) ||
                    FAILED(cSession2->GetProcessId(&dwPid)) || !dwPid || dwPid == ::GetCurrentProcessId())
                {
                    continue;
                }

                hRes = TranslateToHresult([&]()
                {
                    sSource = ProcessSource(dwPid, vecProcesses);
                });
                if (FAILED(hRes))
                {
                    goto cleanup;
                }

                if (sSource.dwPid == ::GetCurrentProcessId())
                {
                    continue;
                }

                if (std::none_of(vecSources.begin(), vecSources.end(),
                                 [&](_In_ const Source &sItem)
                                 {
                                     return Equal(sItem, sSource) != FALSE;
                                 }))
                {
                    hRes = TranslateToHresult([&]()
                    {
                        vecSources.push_back(std::move(sSource));
                    });
                    if (FAILED(hRes))
                    {
                        goto cleanup;
                    }
                }
            }
        }

        if (SUCCEEDED(hRes))
        {
            for (auto itRegistration = vecRegistrations.begin(); itRegistration != vecRegistrations.end();)
            {
                if (std::find(vecEndpointIds.begin(), vecEndpointIds.end(), itRegistration->strIdW) == vecEndpointIds.end())
                {
                    itRegistration->cManager->UnregisterSessionNotification(itRegistration->cNotification);
                    itRegistration = vecRegistrations.erase(itRegistration);
                }
                else
                {
                    ++itRegistration;
                }
            }
        }

        std::sort(vecSources.begin() + 1, vecSources.end(),
                  [](_In_ const Source &sLeft, _In_ const Source &sRight)
                  {
                      if (sLeft.strNameW != sRight.strNameW)
                      {
                          return sLeft.strNameW < sRight.strNameW;
                      }
                      if (sLeft.dwPid != sRight.dwPid)
                      {
                          return sLeft.dwPid < sRight.dwPid;
                      }
                      return sLeft.ullCreationTime < sRight.ullCreationTime;
                  });

        if (SUCCEEDED(CAudioCapture::GetInputAudioDevices(vecInputs)))
        {
            UINT uInputNumber = 0;

            std::sort(vecInputs.begin(), vecInputs.end(),
                      [](_In_ const CAudioCapture::InputDevice &sLeft, _In_ const CAudioCapture::InputDevice &sRight)
                      {
                          return sLeft.strIdW < sRight.strIdW;
                      });
            for (const CAudioCapture::InputDevice &sInput : vecInputs)
            {
                hRes = TranslateToHresult([&]()
                {
                    vecSources.push_back(
                        { Kind::Input, 0, 0, sInput.strIdW, L"Input " + std::to_wstring(++uInputNumber) + L": " + sInput.strNameW });
                });
                if (FAILED(hRes))
                {
                    goto cleanup;
                }
            }
        }
        else
        {
            std::lock_guard<std::mutex> cLock(m_cMutex);

            for (const Source &sSource : m_vecSources)
            {
                if (sSource.eKind == Kind::Input)
                {
                    hRes = TranslateToHresult([&]()
                    {
                        vecSources.push_back(sSource);
                    });
                    if (FAILED(hRes))
                    {
                        goto cleanup;
                    }
                }
            }
        }
        {
            std::lock_guard<std::mutex> cLock(m_cMutex);

            m_vecSources.swap(vecSources);
        }
        if (::WaitForMultipleObjects(2, ahHandles, FALSE, 1000) == WAIT_OBJECT_0)
        {
            break;
        }
    }

cleanup:
    for (Registration &sRegistration : vecRegistrations)
    {
        sRegistration.cManager->UnregisterSessionNotification(sRegistration.cNotification);
    }
}

VOID CAudioSourcePanel::CaptureThread(_Inout_ CThread &cThread) noexcept
{
    CComStart cComStart;
    CWindowsHandle hProcess;
    ULONGLONG ullGeneration = 0;
    Source sCurrent;
    BOOL bActive = FALSE;
    BOOL bUnavailable = FALSE;
    HRESULT hRes;

    if (!cComStart.Succeeded())
    {
        return;
    }

    while (::WaitForSingleObject(cThread.GetExitEvent(), 0) != WAIT_OBJECT_0)
    {
        Source sSelected;
        ULONGLONG ullRequested;
        BOOL bPresent = FALSE;
        BOOL bProcessExited = FALSE;
        BOOL bShouldStart = FALSE;
        HANDLE ahHandles[] = { cThread.GetExitEvent(), m_hSwitchWake };

        {
            std::lock_guard<std::mutex> cLock(m_cMutex);

            hRes = TranslateToHresult([&]()
            {
                sSelected = m_sSelected;
            });
            ullRequested = m_uGeneration;
            if (::WaitForSingleObject(cThread.GetExitEvent(), 0) == WAIT_OBJECT_0)
            {
                break;
            }
            ::ResetEvent(m_hSwitchWake);

            bPresent = std::any_of(m_vecSources.begin(), m_vecSources.end(),
                                   [&](_In_ const Source &sItem)
                                   {
                                       return Equal(sItem, sSelected) != FALSE;
                                   })
                           ? TRUE
                           : FALSE;
        }
        if (FAILED(hRes))
        {
            SetStatus(ullGeneration, Status::Failed);
            break;
        }

        if (ullRequested == ullGeneration && sCurrent.eKind == Kind::Process && !static_cast<HANDLE>(hProcess))
        {
            hProcess.Attach(::OpenProcess(SYNCHRONIZE, FALSE, sCurrent.dwPid));
            bProcessExited = !static_cast<HANDLE>(hProcess) && ::GetLastError() == ERROR_INVALID_PARAMETER;
        }

        if (ullRequested != ullGeneration)
        {
            BOOL bProcessUsable = TRUE;

            m_bSilence.store(TRUE);
            m_cCapture.Finalize();
            bActive = FALSE;
            hProcess.Close();
            sCurrent = std::move(sSelected);
            ullGeneration = ullRequested;
            bUnavailable = FALSE;
            if (sCurrent.eKind == Kind::Process)
            {
                DWORD dwOpenError;
                ULONGLONG ullActualCreation;

                hProcess.Attach(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, sCurrent.dwPid));
                dwOpenError = static_cast<HANDLE>(hProcess) ? ERROR_SUCCESS : ::GetLastError();
                ullActualCreation = static_cast<HANDLE>(hProcess) ? ProcessCreationTime(hProcess) : 0;
                if (!static_cast<HANDLE>(hProcess) || !sCurrent.ullCreationTime || ullActualCreation != sCurrent.ullCreationTime)
                {
                    BOOL bExited = dwOpenError == ERROR_INVALID_PARAMETER ||
                                   (sCurrent.ullCreationTime && ullActualCreation && ullActualCreation != sCurrent.ullCreationTime);

                    hProcess.Close();
                    if (bExited)
                    {
                        std::lock_guard<std::mutex> cLock(m_cMutex);
                        if (m_uGeneration == ullGeneration)
                        {
                            m_sSelected = {};
                            m_eStatus = Status::None;
                            ++m_uGeneration;
                        }
                    }
                    else
                    {
                        SetStatus(ullGeneration, Status::Failed);
                    }
                    if (bExited)
                    {
                        sCurrent.eKind = Kind::None;
                    }
                    else
                    {
                        hProcess.Attach(::OpenProcess(SYNCHRONIZE, FALSE, sCurrent.dwPid));
                        bProcessUsable = FALSE;
                    }
                }
            }
            if (sCurrent.eKind == Kind::Input && !bPresent)
            {
                bUnavailable = TRUE;
                SetStatus(ullGeneration, Status::Unavailable);
            }
            else if (sCurrent.eKind != Kind::None && bProcessUsable)
            {
                SetStatus(ullGeneration, Status::Switching);
            }
        }
        else if (sCurrent.eKind == Kind::Process &&
                 (bProcessExited || (static_cast<HANDLE>(hProcess) && ::WaitForSingleObject(hProcess, 0) == WAIT_OBJECT_0)))
        {
            m_bSilence.store(TRUE);
            m_cCapture.Finalize();
            bActive = FALSE;
            hProcess.Close();
            {
                std::lock_guard<std::mutex> cLock(m_cMutex);
                if (m_uGeneration == ullGeneration)
                {
                    m_sSelected = {};
                    m_eStatus = Status::None;
                    ++m_uGeneration;
                }
            }
            sCurrent = {};
        }
        else if (sCurrent.eKind == Kind::Input && !bPresent && !bUnavailable)
        {
            m_bSilence.store(TRUE);
            m_cCapture.Finalize();
            bActive = FALSE;
            bUnavailable = TRUE;
            SetStatus(ullGeneration, Status::Unavailable);
        }
        else if (sCurrent.eKind == Kind::Input && bPresent && bUnavailable)
        {
            bUnavailable = FALSE;
            SetStatus(ullGeneration, Status::Switching);
        }
        if (bActive && FAILED(m_hCaptureError.load()))
        {
            m_bSilence.store(TRUE);
            m_cCapture.Finalize();
            bActive = FALSE;
            SetStatus(ullGeneration, Status::Failed);
            m_hCaptureError.store(S_OK);
        }
        {
            std::lock_guard<std::mutex> cLock(m_cMutex);
            bShouldStart = m_uGeneration == ullGeneration && m_eStatus == Status::Switching && sCurrent.eKind != Kind::None &&
                           !bUnavailable && !bActive;
        }
        if (bShouldStart)
        {
            CAudioCapture::Config sConfig{};

            sConfig.dwPid = sCurrent.eKind == Kind::Process ? sCurrent.dwPid : 0;
            sConfig.bInputCapture = sCurrent.eKind == Kind::Input;
            sConfig.szInputEndpointIdW = sCurrent.eKind == Kind::Input ? sCurrent.strIdW.c_str() : nullptr;
            sConfig.hAbortEvent = m_hSwitchWake;
            hRes = TranslateToHresult([&]()
            {
                sConfig.OnAudioDataCallback = [this](_In_reads_(nCount) const float *lpfSamples, _In_ UINT32 nCount,
                                                     _In_ UINT64 ullPosition, _In_ UINT64 ullQpc)
                {
                    if (!m_bSilence.load())
                    {
                        std::lock_guard<std::mutex> cLock(m_cAudioMutex);
                        if (!m_bSilence.load())
                        {
                            m_cCallback(lpfSamples, nCount, ullPosition, ullQpc);
                        }
                    }
                };
                sConfig.OnErrorCallback = [this](_In_ HRESULT hCaptureRes)
                {
                    m_hCaptureError.store(hCaptureRes);
                };
            });
            if (FAILED(hRes))
            {
                SetStatus(ullGeneration, Status::Failed);
                break;
            }
            m_hCaptureError.store(S_OK);
            hRes = m_cCapture.Initialize(sConfig);
            if (SUCCEEDED(hRes))
            {
                BOOL bStillSelected;
                {
                    std::lock_guard<std::mutex> cLock(m_cMutex);
                    bStillSelected = (m_uGeneration == ullGeneration);
                }
                if (!bStillSelected)
                {
                    m_cCapture.Finalize();
                    continue;
                }
                hRes = m_cCapture.StartCapture();
                if (SUCCEEDED(hRes))
                {
                    m_bSilence.store(FALSE);
                }
            }
            if (SUCCEEDED(hRes))
            {
                bActive = TRUE;
                SetStatus(ullGeneration, Status::Active);
            }
            else
            {
                m_cCapture.Finalize();
                m_bSilence.store(TRUE);
                SetStatus(ullGeneration, Status::Failed);
            }
        }
        if (::WaitForMultipleObjects(2, ahHandles, FALSE, 10) == WAIT_OBJECT_0)
        {
            break;
        }
    }
    m_cCapture.Finalize();
    m_bSilence.store(TRUE);
}

VOID CAudioSourcePanel::SetStatus(_In_ ULONGLONG uGeneration, _In_ Status eStatus) noexcept
{
    std::lock_guard<std::mutex> cLock(m_cMutex);

    if (m_uGeneration == uGeneration)
    {
        m_eStatus = eStatus;
    }
}

VOID CAudioSourcePanel::Scroll(_In_ INT iDelta) noexcept
{
    std::lock_guard<std::mutex> cLock(m_cMutex);
    INT iCount;

    iCount = static_cast<INT>(m_vecSources.size());
    if (m_sSelected.eKind != Kind::None && std::none_of(m_vecSources.begin(), m_vecSources.end(),
                                                        [&](_In_ const Source &sItem)
                                                        {
                                                            return Equal(sItem, m_sSelected) != FALSE;
                                                        }))
    {
        iCount++;
    }
    m_iOffset = (std::clamp)(m_iOffset + iDelta, 0, (std::max)(0, iCount - GetClientHeight()));
}

// -----------------------------------------------------------------------------

CSessionNotification::CSessionNotification(_In_ HANDLE hWake) noexcept
{
    ::DuplicateHandle(::GetCurrentProcess(), hWake, ::GetCurrentProcess(), &m_hWake, 0, FALSE, DUPLICATE_SAME_ACCESS);
}

CSessionNotification::~CSessionNotification()
{
    if (m_hWake)
    {
        ::CloseHandle(m_hWake);
    }
}

HRESULT STDMETHODCALLTYPE CSessionNotification::QueryInterface(_In_ REFIID riid, _COM_Outptr_ void **ppv) noexcept
{
    if (!ppv)
    {
        return E_POINTER;
    }
    *ppv = nullptr;
    if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioSessionNotification))
    {
        *ppv = static_cast<IAudioSessionNotification *>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE CSessionNotification::AddRef() noexcept
{
    return static_cast<ULONG>(::InterlockedIncrement(&m_lRefs));
}

ULONG STDMETHODCALLTYPE CSessionNotification::Release() noexcept
{
    ULONG ulRefs = static_cast<ULONG>(::InterlockedDecrement(&m_lRefs));
    if (!ulRefs)
    {
        delete this;
    }
    return ulRefs;
}

HRESULT STDMETHODCALLTYPE CSessionNotification::OnSessionCreated(_In_ IAudioSessionControl *lpSession) noexcept
{
    TranslateToHresult([&]()
    {
        std::lock_guard<std::mutex> cLock(m_cMutex);
        m_vecPending.push_back(lpSession);
    });
    if (m_hWake)
    {
        ::SetEvent(m_hWake);
    }
    return S_OK;
}

VOID CSessionNotification::TakePending(_Inout_ std::vector<CComPtr<IAudioSessionControl>> &vecSessions)
{
    std::lock_guard<std::mutex> cLock(m_cMutex);
    vecSessions.swap(m_vecPending);
}

// -----------------------------------------------------------------------------

static ULONGLONG HashSource(_In_ const Source &sSource, _In_ ULONGLONG ullHash) noexcept
{
    SIZE_T nLength;

    ullHash = Hash::Fnv1A64(&sSource.eKind, sizeof(sSource.eKind), ullHash);
    ullHash = Hash::Fnv1A64(&sSource.dwPid, sizeof(sSource.dwPid), ullHash);
    ullHash = Hash::Fnv1A64(&sSource.ullCreationTime, sizeof(sSource.ullCreationTime), ullHash);
    nLength = sSource.strIdW.size();
    ullHash = Hash::Fnv1A64(&nLength, sizeof(nLength), ullHash);
    ullHash = Hash::Fnv1A64(sSource.strIdW.data(), nLength * sizeof(wchar_t), ullHash);
    nLength = sSource.strNameW.size();
    ullHash = Hash::Fnv1A64(&nLength, sizeof(nLength), ullHash);
    return Hash::Fnv1A64(sSource.strNameW.data(), nLength * sizeof(wchar_t), ullHash);
}

static HRESULT RememberSession(_Inout_ Registration &sRegistration, _In_opt_ IAudioSessionControl *lpControl) noexcept
{
    CComPtr<IAudioSessionControl2> cControl2;
    LPWSTR szIdW = nullptr;
    std::wstring strSessionIdW;
    HRESULT hRes;

    if (!lpControl || FAILED(lpControl->QueryInterface(&cControl2)) || FAILED(cControl2->GetSessionInstanceIdentifier(&szIdW)) || !szIdW)
    {
        return S_OK;
    }
    hRes = TranslateToHresult([&]()
    {
        strSessionIdW = szIdW;
    });
    ::CoTaskMemFree(szIdW);
    if (FAILED(hRes))
    {
        return hRes;
    }
    if (std::none_of(sRegistration.vecSessions.begin(), sRegistration.vecSessions.end(),
                     [&](_In_ const Session &sItem)
                     {
                         return sItem.strIdW == strSessionIdW;
                     }))
    {
        return TranslateToHresult([&]()
        {
            sRegistration.vecSessions.push_back({ std::move(strSessionIdW), lpControl });
        });
    }
    return S_OK;
}

static ULONGLONG ProcessCreationTime(_In_ HANDLE hProcess) noexcept
{
    FILETIME sCreation{}, sExit{}, sKernel{}, sUser{};

    if (!::GetProcessTimes(hProcess, &sCreation, &sExit, &sKernel, &sUser))
    {
        return 0;
    }
    return (static_cast<ULONGLONG>(sCreation.dwHighDateTime) << 32) | sCreation.dwLowDateTime;
}

static std::vector<PROCESSENTRY32W> ProcessSnapshot()
{
    std::vector<PROCESSENTRY32W> vecProcesses;
    CWindowsHandle hSnapshot(::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W sEntry{};

    if (static_cast<HANDLE>(hSnapshot) == INVALID_HANDLE_VALUE)
    {
        return vecProcesses;
    }
    sEntry.dwSize = sizeof(sEntry);
    if (::Process32FirstW(hSnapshot, &sEntry))
    {
        do
        {
            vecProcesses.push_back(sEntry);
        } while (::Process32NextW(hSnapshot, &sEntry));
    }
    return vecProcesses;
}

static Source ProcessSource(_In_ DWORD dwPid, _In_ const std::vector<PROCESSENTRY32W> &vecProcesses)
{
    Source sSource;
    CWindowsHandle hProcess;
    auto fnFindPid = [&](_In_ DWORD dwId)
    {
        return std::find_if(vecProcesses.begin(), vecProcesses.end(),
                            [dwId](_In_ const PROCESSENTRY32W &sProcess)
                            {
                                return sProcess.th32ProcessID == dwId;
                            });
    };
    auto itCurrent = fnFindPid(dwPid);
    CWindowsHandle hInitialProcess(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, dwPid));
    ULONGLONG ullChildCreation = static_cast<HANDLE>(hInitialProcess) ? ProcessCreationTime(hInitialProcess) : 0;

    sSource.eKind = Kind::Process;
    sSource.dwPid = dwPid;
    if (itCurrent != vecProcesses.end())
    {
        std::wstring strNameW = itCurrent->szExeFile;

        sSource.strNameW = strNameW;
        for (SIZE_T iIndex = 0; iIndex < vecProcesses.size() && itCurrent != vecProcesses.end(); iIndex++)
        {
            DWORD dwParent = itCurrent->th32ParentProcessID;
            CWindowsHandle hParentProcess;
            ULONGLONG ullParentCreation;

            if (dwParent <= 4 || dwParent == itCurrent->th32ProcessID)
            {
                break;
            }
            itCurrent = fnFindPid(dwParent);
            if (itCurrent == vecProcesses.end())
            {
                break;
            }
            hParentProcess.Attach(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, dwParent));
            ullParentCreation = static_cast<HANDLE>(hParentProcess) ? ProcessCreationTime(hParentProcess) : 0;
            if (!ullChildCreation || !ullParentCreation || ullParentCreation > ullChildCreation)
            {
                break;
            }
            ullChildCreation = ullParentCreation;
            if (_wcsicmp(itCurrent->szExeFile, strNameW.c_str()) == 0)
            {
                sSource.dwPid = itCurrent->th32ProcessID;
            }
        }
    }
    if (sSource.strNameW.empty())
    {
        sSource.strNameW = L"Process";
    }
    sSource.strNameW += L" (" + std::to_wstring(sSource.dwPid) + L")";

    hProcess.Attach(::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, sSource.dwPid));
    if (static_cast<HANDLE>(hProcess))
    {
        sSource.ullCreationTime = ProcessCreationTime(hProcess);
    }
    return sSource;
}
