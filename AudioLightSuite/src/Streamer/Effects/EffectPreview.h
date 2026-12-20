#pragma once

#include "..\Config\AppConfig.h"
#include "LightingEffects.h"
#include "Utils\RwMutex.h"
#include <atomic>
#include <memory>
#include <string>

// -----------------------------------------------------------------------------

// Keep an effect preview available to audio, idle-tick, and dashboard readers.
class CEffectPreview
{
public:
    explicit CEffectPreview(_In_ LPCSTR szEffectId);
    CEffectPreview(_In_ const CEffectPreview &) = delete;
    CEffectPreview(_Inout_ CEffectPreview &&) = delete;
    ~CEffectPreview() noexcept = default;

    CEffectPreview &operator=(_In_ const CEffectPreview &) = delete;
    CEffectPreview &operator=(_Inout_ CEffectPreview &&) = delete;

    HRESULT Initialize(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig, _In_ ULONGLONG ullSeed) noexcept;
    HRESULT PrepareConfiguration(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig, _In_ ULONGLONG ullSeed,
                                 _Out_ std::unique_ptr<CLightingEffectDirector> &cDirector) const noexcept;
    VOID ApplyConfiguration(_In_ std::unique_ptr<CLightingEffectDirector> cDirector) noexcept;
    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;
    VOID TimerTick() noexcept;
    BOOL GetVisualization(_Out_writes_bytes_(72) BYTE *lpColors) noexcept;
    LPCSTR GetEffectId() const noexcept
    {
        return m_strEffectId.c_str();
    }

private:
    static BOOL FindConfiguredReference(_In_ const CConfig &sConfig, _In_ const std::string &strEffectId,
                                        _Out_ CConfig::EffectReference &sReference);
    static BOOL FindConfiguredReference(_In_ const CConfig::EffectSelection &sSelection, _In_ const std::string &strEffectId,
                                        _Out_ CConfig::EffectReference &sReference);
    VOID ProcessNoLock(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;

    std::string m_strEffectId;
    std::unique_ptr<CLightingEffectDirector> m_cEffectDirector;
    CRwMutex m_cEffectRwMutex;
    std::atomic<ULONGLONG> m_ullLastAudioMs{ 0 };
    ULONGLONG m_ullLastIdleMs{ 0 };
};
