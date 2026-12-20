#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "Audio\AudioAnalysis.h"
#include "Utils\ReaderWriterLock.h"

class CAudioProcessors;
class CAudioSourceController;
class CLightingEffectDirector;

// Audio processing only touches the preview director under m_cPreviewLock.
class CEffectBuilder
{
public:
    CEffectBuilder() noexcept;
    ~CEffectBuilder() noexcept;
    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;
    HRESULT BeginEmbedded(_In_ const CAudioProcessors &cProcessors, _Inout_ CAudioSourceController &cAudioSource) noexcept;
    HRESULT ConfigureEmbedded(_In_ const std::string &strJson, _In_ SIZE_T nSelected, _In_ BOOL bPlaylist,
                              _Out_ std::string &strReason) noexcept;
    BOOL GetEmbeddedPreview(_Out_writes_bytes_(72) BYTE *lpColors, _Out_ std::string &strLabel, _Out_ BOOL &bAudioActive,
                            _Out_ BOOL &bTemporary) noexcept;
    VOID EndEmbedded() noexcept;
    HRESULT ConfigureSmallPreviews(_In_ const std::string &strJson) noexcept;
    std::string GetSmallPreviews() noexcept;

private:
    struct TemporaryAudio;
    struct SmallPreview;
    VOID ProcessTemporary(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;
    CReaderWriterMutex m_cPreviewLock;
    std::unique_ptr<CLightingEffectDirector> m_cDirector;
    std::vector<std::unique_ptr<SmallPreview>> m_vecSmallPreviews;
    ULONGLONG m_ullLastAudioMs{ 0 };
    ULONGLONG m_ullLastEmbeddedTickMs{ 0 };
    SIZE_T m_nPreviewSelected{ 0 };
    BOOL m_bPreviewPlaylist{ FALSE };
    const CAudioProcessors *m_lpProcessors{ nullptr };
    std::atomic<BOOL> m_bUseTemporary{ FALSE };
    std::unique_ptr<TemporaryAudio> m_cEmbeddedTemporary;
    CAudioSourceController *m_lpEmbeddedSource{ nullptr };
    BOOL m_bEmbedded{ FALSE };
};
