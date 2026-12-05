#pragma once

#include "..\Config\AppConfig.h"
#include "LightingEffects.h"
#include "TUI\TUiWindow.h"
#include "Utils\RwMutex.h"
#include <atomic>
#include <memory>
#include <string>
#include <vector>

// -----------------------------------------------------------------------------

class CEffectPreviewWindow : public CTUiWindow
{
public:
    explicit CEffectPreviewWindow(_In_ LPCSTR szEffectId);
    CEffectPreviewWindow(_In_ const CEffectPreviewWindow &) = delete;
    CEffectPreviewWindow(_Inout_ CEffectPreviewWindow &&) = delete;
    ~CEffectPreviewWindow() noexcept = default;

    CEffectPreviewWindow &operator=(_In_ const CEffectPreviewWindow &) = delete;
    CEffectPreviewWindow &operator=(_Inout_ CEffectPreviewWindow &&) = delete;

    HRESULT Initialize(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig, _In_ ULONGLONG ullSeed) noexcept;
    HRESULT PrepareConfiguration(_In_ const CAudioProcessors &cAudioProcessors, _In_ const CConfig &sConfig, _In_ ULONGLONG ullSeed,
                                 _Out_ std::unique_ptr<CLightingEffectDirector> &cDirector) const noexcept;
    VOID ApplyConfiguration(_In_ std::unique_ptr<CLightingEffectDirector> cDirector) noexcept;
    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;
    VOID TimerTick() noexcept;
    HRESULT OnPostAttachEvent() noexcept final;

    INT GetDefaultWidth() const noexcept final;
    INT GetDefaultHeight() const noexcept final;

    static INT GetFrameWidth() noexcept;
    static INT GetFrameHeight(_In_z_ LPCSTR szEffectId) noexcept;

private:
    typedef enum class DecisionType_e {
        DominantBand,
        OnsetEdge,
        OnsetLevel,
        Tempo,
        Energy,
        Random,
        Time,
    } DecisionType_t;

private:
    static DecisionType_t GetDecisionType(_In_z_ LPCSTR szEffectId) noexcept;
    static INT GetOutputRow(_In_ DecisionType_t eDecisionType) noexcept;
    static BOOL FindConfiguredReference(_In_ const CConfig &sConfig, _In_ const std::string &strEffectId,
                                        _Out_ CConfig::EffectReference &sReference);
    static BOOL FindConfiguredReference(_In_ const CConfig::EffectSelection &sSelection, _In_ const std::string &strEffectId,
                                        _Out_ CConfig::EffectReference &sReference);
    VOID ProcessNoLock(_In_ const CAudioAnalyzer::Frame_t &sFrame, _In_ ULONGLONG ullNow) noexcept;
    VOID Render() noexcept;

private:
    static constexpr INT CARD_BODY_WIDTH = 42;
    static constexpr INT OUTPUT_LABEL_WIDTH = 7;
    static constexpr INT OUTPUT_STRIP_WIDTH = CARD_BODY_WIDTH - OUTPUT_LABEL_WIDTH - 1;

    std::string m_strEffectId;
    std::unique_ptr<CLightingEffectDirector> m_cEffectDirector;
    CRwMutex m_cEffectRwMutex;
    std::vector<CBaseAudioProcessor::RGB> m_vecColors;
    DecisionType_t m_eDecisionType{ DecisionType_t::Time };
    float m_fLowEnergy{ 0.0f };
    float m_fMidEnergy{ 0.0f };
    float m_fHighEnergy{ 0.0f };
    float m_fEnergy{ 0.0f };
    float m_fOnset{ 0.0f };
    float m_fBpm{ 0.0f };
    float m_fBpmConfidence{ 0.0f };
    float m_fDetectedBpm{ 0.0f };
    float m_fDetectedBpmConfidence{ 0.0f };
    BOOL m_bBpmReady{ FALSE };
    BOOL m_bTriggered{ FALSE };
    BOOL m_bPreviousOnset{ FALSE };
    std::atomic<ULONGLONG> m_ullLastAudioMs{ 0 };
};
