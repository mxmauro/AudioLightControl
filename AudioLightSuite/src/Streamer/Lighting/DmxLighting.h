#pragma once

#include "..\Devices\AudioLightNodeDevice.h"
#include "BaseLighting.h"
#include "..\Config\AppConfig.h"
#include "..\Effects\LightingEffects.h"
#include "Utils\RwMutex.h"
#include <algorithm>
#include <vector>

// -----------------------------------------------------------------------------

// Map configured fixture effects to the node's DMX universe.
class CDmxLighting : public CBaseLighting, public IAudioLightNodeLighting
{
public:
    static constexpr SIZE_T DMX_UNIVERSE_SIZE = 128;

public:
    CDmxLighting(_In_ const CAudioProcessors &cAudioProcessors) noexcept;
    CDmxLighting(_In_ const CDmxLighting &) = delete;
    CDmxLighting(_Inout_ CDmxLighting &&) = delete;
    ~CDmxLighting() noexcept override = default;

    CDmxLighting &operator=(_In_ const CDmxLighting &) = delete;
    CDmxLighting &operator=(_Inout_ CDmxLighting &&) = delete;

    HRESULT SetupFixtures(_In_ const std::vector<CConfig::DmxFixture> &vecFixtures) noexcept;
    HRESULT SetupNodeDevice(_In_ CAudioLightNodeDevice *lpNodeDevice, _In_ BYTE byLightingSlot) noexcept;

    LPCSTR GetType() const noexcept final
    {
        return "DmxLighting";
    }

    VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept final;

private:
    typedef struct ResolvedFixture_s {
        USHORT nStartChannel{ 0 };
        std::vector<USHORT> vecChannelMappings;
        std::shared_ptr<CLightingEffectDirector> cEffectDirector;
        BOOL bHasRgbMapping{ FALSE };
        BOOL bHasWhiteMapping{ FALSE };
        BOOL bHasUVMapping{ FALSE };
        BOOL bHasDimmerMapping{ FALSE };
        BOOL bHasPanMapping{ FALSE };
        BOOL bHasTiltMapping{ FALSE };
        BOOL bHasStrobeMapping{ FALSE };
    } ResolvedFixture_t;

    typedef struct CurrentState_s {
        BYTE aUniverse[DMX_UNIVERSE_SIZE]{ 0 };
        BOOL bFixedIsActive{ FALSE };
        BYTE uManualRed{ 0 };
        BYTE uManualGreen{ 0 };
        BYTE uManualBlue{ 0 };
        BYTE uManualBrightness{ 255 };
    } CurrentState_t;

private:
    HRESULT ValidateNodeLightingConfiguration(_In_ const CAudioLightNodeClient::LightingOutput_t &sLighting,
                                              _Out_writes_z_(nReasonLen) LPWSTR szReasonW, _In_ SIZE_T nReasonLen) noexcept final;
    VOID OnNodeConnectionStateChanged(_In_ BOOL bConnected, _In_ HRESULT hRes) noexcept final;
    BOOL SupportsManualColorActions() const noexcept final
    {
        return TRUE;
    }
    HRESULT OnManualColorAction(_In_ const ManualColorAction_t &sAction) noexcept final;

    VOID WriteFixture(_In_ const ResolvedFixture_t &sFixture, _In_ BOOL bFixed, _In_ BYTE uRed, _In_ BYTE uGreen, _In_ BYTE uBlue) noexcept;

private:
    std::vector<CConfig::DmxFixture> m_vecConfigFixtures;
    CAudioLightNodeDevice *m_lpNodeDevice{ nullptr };
    BYTE m_byLightingSlot{ 0 };
    CNodeLightingSubscription m_cNodeSubscription;

    CRwMutex m_cResolvedFixturesRwMutex;
    std::vector<ResolvedFixture_t> m_vecResolvedFixtures;

    CRwMutex m_cCurrentStateRwMutex;
    CurrentState_t m_sCurrentState{};
};
