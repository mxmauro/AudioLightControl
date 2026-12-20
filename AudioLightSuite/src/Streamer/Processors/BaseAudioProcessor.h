#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "Audio\AudioAnalysis.h"
#include "..\Effects\AudioEffectOutput.h"
#include <memory>
#include <vector>

// -----------------------------------------------------------------------------

// Provide the shared audio-frame and visualization interface for processors.
class CBaseAudioProcessor : public IAudioEffectOutput
{
protected:
    CBaseAudioProcessor() noexcept = default;
    CBaseAudioProcessor(_In_ const CBaseAudioProcessor &) = delete;
    CBaseAudioProcessor(_Inout_ CBaseAudioProcessor &&) = delete;

public:
    ~CBaseAudioProcessor() noexcept = default;

    CBaseAudioProcessor &operator=(_In_ const CBaseAudioProcessor &) = delete;
    CBaseAudioProcessor &operator=(_Inout_ CBaseAudioProcessor &&) = delete;

    virtual LPCSTR GetType() const noexcept = 0;

    virtual VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept = 0;

    virtual VOID TimerTick() noexcept;

    virtual BOOL GetVisualization(_Out_writes_bytes_(72) BYTE *lpColors) const noexcept
    {
        UNREFERENCED_PARAMETER(lpColors);
        return FALSE;
    }
};

// -----------------------------------------------------------------------------

class CAudioProcessors
{
public:
    CAudioProcessors() noexcept = default;
    CAudioProcessors(_In_ const CAudioProcessors &) = delete;
    CAudioProcessors(_Inout_ CAudioProcessors &&) = delete;
    ~CAudioProcessors() noexcept = default;

    CAudioProcessors &operator=(_In_ const CAudioProcessors &) = delete;
    CAudioProcessors &operator=(_Inout_ CAudioProcessors &&) = delete;

    HRESULT Add(_In_ const std::shared_ptr<CBaseAudioProcessor> &cAudioProcessor) noexcept;
    CBaseAudioProcessor *FindByType(_In_z_ LPCSTR szTypeA) const noexcept;

    const std::vector<std::shared_ptr<CBaseAudioProcessor>> &All() const noexcept
    {
        return m_vecAll;
    }

    VOID Clear() noexcept;

private:
    std::vector<std::shared_ptr<CBaseAudioProcessor>> m_vecAll;
};
