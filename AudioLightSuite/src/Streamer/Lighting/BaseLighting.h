#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "..\Processors\BaseAudioProcessor.h"
#include "Utils\Mutex.h"
#include "Utils\RwMutex.h"
#include <memory>
#include <vector>

// -----------------------------------------------------------------------------

typedef enum class ManualColorActionType_e {
    SetFixedPaletteColor,
    IncreaseBrightness,
    DecreaseBrightness,
    ReturnToAutomaticMode,
} ManualColorActionType_t;

typedef struct ManualColorAction_s {
    ManualColorActionType_t eType{ ManualColorActionType_t::SetFixedPaletteColor };
    BYTE uRed{ 0 };
    BYTE uGreen{ 0 };
    BYTE uBlue{ 0 };
} ManualColorAction_t;

// -----------------------------------------------------------------------------

// Share device status, manual actions, and nonblocking dashboard previews across lighting outputs.
class CBaseLighting
{
protected:
    CBaseLighting(_In_ const CAudioProcessors &cAudioProcessors) noexcept;
    CBaseLighting(_In_ const CBaseLighting &) = delete;
    CBaseLighting(_Inout_ CBaseLighting &&) = delete;

public:
    virtual ~CBaseLighting() noexcept;

    CBaseLighting &operator=(_In_ const CBaseLighting &) = delete;
    CBaseLighting &operator=(_Inout_ CBaseLighting &&) = delete;

    HRESULT SetupDeviceInfo(_In_z_ LPCWSTR szDeviceNameW) noexcept;

    virtual LPCSTR GetType() const noexcept = 0;

    LPCWSTR GetDeviceName() const noexcept
    {
        return m_szDeviceNameW;
    };

    HRESULT GetDeviceStatus(_Out_writes_(nSize) LPWSTR szStatusW, _In_ SIZE_T nSize, _Out_opt_ INT *lpiColor = nullptr) noexcept;
    virtual BOOL GetVisualization(_Out_writes_bytes_(72) BYTE *lpColors) noexcept;

    virtual VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept = 0;

    virtual VOID TimerTick() noexcept;

    virtual BOOL SupportsManualColorActions() const noexcept;
    virtual HRESULT OnManualColorAction(_In_ const ManualColorAction_t &sAction) noexcept;

protected:
    VOID SetDeviceStatus(_In_z_ LPCWSTR szReasonW, _In_ INT iColor) noexcept;
    VOID PublishVisualization(_In_reads_(nColors) const CBaseAudioProcessor::RGB *lpColors, _In_ SIZE_T nColors) noexcept;

protected:
    const CAudioProcessors &m_cAudioProcessors;

    struct {
        CMutex cMutex;
        WCHAR szTextW[128]{ L"Disconnected" };
        INT iTextColor{ 0 };
    } m_sDeviceStatus = {};

    LPWSTR m_szDeviceNameW{ nullptr };

private:
    CRwMutex m_cVisualizationLock;
    BYTE m_auVisualization[72]{};
    BOOL m_bVisualizationAvailable{ FALSE };
};

typedef std::vector<std::unique_ptr<CBaseLighting>> CLightingList;
