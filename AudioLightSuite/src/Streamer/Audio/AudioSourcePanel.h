#pragma once

#include "AudioCapture.h"
#include "TUI\TUiWindow.h"
#include <atomic>
#include <mutex>
#include <utility>

// -----------------------------------------------------------------------------

class CAudioSourcePanel : public CTUiWindow
{
public:
    typedef enum class Kind_e {
        None,
        Loopback,
        Process,
        Input
    } Kind;

    typedef enum class Status_e {
        None,
        Switching,
        Active,
        Unavailable,
        Failed
    } Status;

    typedef struct Source_s {
        Kind eKind{ Kind::None };
        DWORD dwPid{ 0 };
        ULONGLONG ullCreationTime{ 0 };
        std::wstring strIdW;
        std::wstring strNameW;
    } Source;

public:
    explicit CAudioSourcePanel(_In_ CAudioCapture::AudioDataCallback cCallback);
    ~CAudioSourcePanel() noexcept;

    HRESULT Start() noexcept;
    VOID Stop() noexcept;

    HRESULT Select(_In_ const Source &sSource) noexcept;
    HRESULT GetSnapshot(_Out_ std::vector<Source> &vecSources, _Out_ Source &sSelected, _Out_ Status &eStatus) noexcept;

    VOID TimerTick() noexcept;

    VOID OnMouseEvent(_Inout_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept override;
    VOID OnWheel(_In_ const CTUiWindowManager::MouseEvent_t &sEvent) noexcept;

    HRESULT OnPostAttachEvent() noexcept override;
    VOID OnPreDetachEvent() noexcept override;

    INT GetDefaultWidth() const noexcept override;
    INT GetDefaultHeight() const noexcept override;

private:
    static BOOL Equal(_In_ const Source &sLeft, _In_ const Source &sRight) noexcept;
    VOID DiscoveryThread(_Inout_ CThread &cThread) noexcept;
    VOID CaptureThread(_Inout_ CThread &cThread) noexcept;
    VOID SetStatus(_In_ ULONGLONG uGeneration, _In_ Status eStatus) noexcept;
    VOID Scroll(_In_ INT iDelta) noexcept;

private:
    CAudioCapture::AudioDataCallback m_cCallback;
    CAudioCapture m_cCapture;
    CThread m_cDiscoveryThread;
    CThread m_cCaptureThread;
    CThread m_cSilenceThread;
    HANDLE m_hDiscoveryWake{ nullptr };
    HANDLE m_hSwitchWake{ nullptr };
    std::mutex m_cMutex;
    std::vector<Source> m_vecSources;
    std::vector<Source> m_vecDisplayedSources;
    Source m_sSelected;
    Status m_eStatus{ Status::None };
    ULONGLONG m_uGeneration{ 0 };
    INT m_iOffset{ 0 };
    INT m_iDisplayedOffset{ 0 };
    INT m_iWheelRemainder{ 0 };
    ULONGLONG m_ullRenderedHash{ 0 };
    BOOL m_bHasRendered{ FALSE };
    std::atomic<HRESULT> m_hCaptureError{ S_OK };
    std::mutex m_cAudioMutex;
    std::atomic<BOOL> m_bSilence{ TRUE };
};
