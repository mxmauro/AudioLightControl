#pragma once

#include "AudioCapture.h"
#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

// Discover capture sources and serialize source changes on the capture thread.
class CAudioSourceController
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

    explicit CAudioSourceController(_In_ CAudioCapture::AudioDataCallback cCallback);
    ~CAudioSourceController() noexcept;

    HRESULT Start() noexcept;
    VOID Stop() noexcept;
    HRESULT Select(_In_ const Source &sSource) noexcept;
    HRESULT GetSnapshot(_Out_ std::vector<Source> &vecSources, _Out_ Source &sSelected, _Out_ Status &eStatus) noexcept;
    BOOL IsCaptureActive() noexcept;
    Status GetCaptureStatus() noexcept;
    static BOOL Equal(_In_ const Source &sLeft, _In_ const Source &sRight) noexcept;

protected:
    std::mutex m_cMutex{};
    std::vector<Source> m_vecSources;
    Source m_sSelected;
    Status m_eStatus{ Status::None };

private:
    VOID DiscoveryThread(_Inout_ CThread &cThread) noexcept;
    VOID CaptureThread(_Inout_ CThread &cThread) noexcept;
    VOID SetStatus(_In_ ULONGLONG uGeneration, _In_ Status eStatus) noexcept;
    CAudioCapture::AudioDataCallback m_cCallback;
    CAudioCapture m_cCapture;
    CThread m_cDiscoveryThread;
    CThread m_cCaptureThread;
    CThread m_cSilenceThread;
    HANDLE m_hDiscoveryWake{ nullptr };
    HANDLE m_hSwitchWake{ nullptr };
    ULONGLONG m_uGeneration{ 0 };
    std::atomic<HRESULT> m_hCaptureError{ S_OK };
    std::mutex m_cAudioMutex{};
    std::atomic<BOOL> m_bSilence{ TRUE };
};
