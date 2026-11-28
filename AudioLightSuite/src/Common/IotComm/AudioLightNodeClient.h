#pragma once

#include "IotCommClient.h"

// -----------------------------------------------------------------------------

class CAudioLightNodeClient
{
public:
    using CBaseCommandResult = CIotCommClient::CBaseCommandResult;
    using CCommandResult = CIotCommClient::CCommandResult;

    static constexpr USHORT CMD_SET_COLOR = 1;
    static constexpr USHORT CMD_FADE_TO_COLOR = 2;
    static constexpr USHORT CMD_SET_AND_FADE_TO_COLOR = 3;
    static constexpr USHORT CMD_SET_RAW_DMX_CHANNEL_DATA = 4;
    static constexpr USHORT CMD_SET_RAW_WS281X_RGB_DATA = 5;
    static constexpr USHORT CMD_SET_MDNS_HOSTNAME = 0x7000;
    static constexpr USHORT CMD_GET_INPUT_CONFIG = 0x7001;
    static constexpr USHORT CMD_SET_INPUT_CONFIG = 0x7002;
    static constexpr USHORT CMD_GET_LIGHTING_CONFIG = 0x7003;
    static constexpr USHORT CMD_SET_LIGHTING_CONFIG = 0x7004;

public:
    // Color components and durations use host byte order; the client serializes them for the wire.
    typedef struct SetColorCommand_s {
        USHORT uRed;
        USHORT uGreen;
        USHORT uBlue;
    } SetColorCommand_t;

    typedef struct FadeToColorCommand_s {
        USHORT uRed;
        USHORT uGreen;
        USHORT uBlue;
        USHORT uFadeMs;
    } FadeToColorCommand_t;

    typedef struct SetAndFadeToColorCommand_s {
        USHORT uRedStart;
        USHORT uGreenStart;
        USHORT uBlueStart;
        USHORT uRedEnd;
        USHORT uGreenEnd;
        USHORT uBlueEnd;
        USHORT uFadeMs;
    } SetAndFadeToColorCommand_t;

    typedef enum LightingType_e : BYTE {
        LightingTypeDmx = 1,
        LightingTypeRgb5050 = 2,
        LightingTypeWs281x = 3
    } LightingType_t;

    typedef enum DmxFixtureChannelMapping_e : USHORT {
        DmxFixtureChannelMappingDimmer = 0x0100,
        DmxFixtureChannelMappingDimmerFine = 0x0101,
        DmxFixtureChannelMappingColorRed = 0x0102,
        DmxFixtureChannelMappingColorRed16 = 0x0103,
        DmxFixtureChannelMappingColorGreen = 0x0104,
        DmxFixtureChannelMappingColorGreen16 = 0x0105,
        DmxFixtureChannelMappingColorBlue = 0x0106,
        DmxFixtureChannelMappingColorBlue16 = 0x0107,
        DmxFixtureChannelMappingColorWhite = 0x0108,
        DmxFixtureChannelMappingColorWhite16 = 0x0109,
        DmxFixtureChannelMappingColorUV = 0x010A,
        DmxFixtureChannelMappingColorUV16 = 0x010B,
        DmxFixtureChannelMappingPan = 0x010C,
        DmxFixtureChannelMappingPanFine = 0x010D,
        DmxFixtureChannelMappingTilt = 0x010E,
        DmxFixtureChannelMappingTiltFine = 0x010F,
        DmxFixtureChannelMappingStrobe = 0x0110,

        DmxFixtureChannelMappingDimmerCoarse = DmxFixtureChannelMappingDimmer,
        DmxFixtureChannelMappingPanCoarse = DmxFixtureChannelMappingPan,
        DmxFixtureChannelMappingTiltCoarse = DmxFixtureChannelMappingTilt
    } DmxFixtureChannelMapping_t;

    typedef struct InputConfig_s {
        BYTE nVersion{ 1 };
        BYTE nResetButtonGpioPin{ 0xFF };
        BYTE nIrReceiverGpioPin{ 0xFF };
    } InputConfig_t;

    typedef struct LightingDmxFixture_s {
        std::string strFixtureType;
        USHORT nStartChannel{ 0 };
        std::vector<USHORT> vecColoringEntries;
    } LightingDmxFixture_t;

    typedef struct LightingOutput_s {
        LightingType_t eType{ LightingTypeRgb5050 };
        BYTE nRedGpioPin{ 0 };
        BYTE nGreenGpioPin{ 0 };
        BYTE nBlueGpioPin{ 0 };
        BOOL bActiveLow{ FALSE };
        USHORT nUniverseSize{ 0 };
        BYTE nTxGpioPin{ 0 };
        std::vector<LightingDmxFixture_t> vecFixtures;
        BYTE nDataGpioPin{ 0 };
        BYTE nMirrorDataGpioPin{ 0xFF };
        USHORT nLedCount{ 0 };
    } LightingOutput_t;

    typedef struct LightingConfig_s {
        BYTE nVersion{ 1 };
        std::vector<LightingOutput_t> vecOutputs;
    } LightingConfig_t;

    class CInputConfigCommandResult : public CBaseCommandResult
    {
    public:
        CInputConfigCommandResult() = default;
        explicit CInputConfigCommandResult(_In_ HRESULT _hrInternalError) noexcept : CBaseCommandResult(_hrInternalError)
        {
        }
        CInputConfigCommandResult(_In_ const CInputConfigCommandResult &) = delete;
        CInputConfigCommandResult(_Inout_ CInputConfigCommandResult &&) noexcept = default;
        ~CInputConfigCommandResult() = default;

        CInputConfigCommandResult &operator=(_In_ const CInputConfigCommandResult &) = delete;
        CInputConfigCommandResult &operator=(_Inout_ CInputConfigCommandResult &&) noexcept = default;

        const InputConfig_t &Config() const noexcept
        {
            return m_sConfig;
        }

    private:
        InputConfig_t m_sConfig{};

        friend class CAudioLightNodeClient;
    };

public:
    class CLightingConfigCommandResult : public CBaseCommandResult
    {
    public:
        CLightingConfigCommandResult() = default;
        explicit CLightingConfigCommandResult(_In_ HRESULT _hrInternalError) noexcept : CBaseCommandResult(_hrInternalError)
        {
        }
        CLightingConfigCommandResult(_In_ const CLightingConfigCommandResult &) = delete;
        CLightingConfigCommandResult(_Inout_ CLightingConfigCommandResult &&) noexcept = default;
        ~CLightingConfigCommandResult() = default;

        CLightingConfigCommandResult &operator=(_In_ const CLightingConfigCommandResult &) = delete;
        CLightingConfigCommandResult &operator=(_Inout_ CLightingConfigCommandResult &&) noexcept = default;

        const LightingConfig_t &Config() const noexcept
        {
            return m_sConfig;
        }

    private:
        LightingConfig_t m_sConfig{};

        friend class CAudioLightNodeClient;
    };

public:
    CIotCommClient &Client() noexcept
    {
        return m_cClient;
    }

    const CIotCommClient &Client() const noexcept
    {
        return m_cClient;
    }

    HRESULT Connect(_In_z_ LPCWSTR szHostNameW, _In_z_ LPCSTR szUserNameA,
                    _In_ const BYTE aRawPrivateKey[CECDsaKeyPair::RAW_PRIVATE_KEY_BYTES],
                    _In_opt_ DWORD dwTimeoutMs = INFINITE, _In_opt_ HANDLE hAbortEvent = nullptr,
                    _In_opt_ CIotCommClient::VerifyDeviceFingerprintCallback_t cVerifyDeviceFingerprintCallback = nullptr) noexcept;
    CCommandResult SetHostNameCommand(_In_z_ LPCSTR szHostNameA);
    CInputConfigCommandResult GetInputConfigCommand();
    CCommandResult SetInputConfigCommand(_In_ const InputConfig_t &sConfig);
    CLightingConfigCommandResult GetLightingConfigCommand();
    CCommandResult SetLightingConfigCommand(_In_ const LightingConfig_t &sConfig);
    HRESULT SetColorCommand(_In_ BYTE byTarget, _In_ const SetColorCommand_t &sColor, _In_ BOOL bReliable);
    HRESULT FadeToColorCommand(_In_ BYTE byTarget, _In_ const FadeToColorCommand_t &sColor, _In_ BOOL bReliable);
    HRESULT SetAndFadeToColorCommand(_In_ BYTE byTarget, _In_ const SetAndFadeToColorCommand_t &sColor, _In_ BOOL bReliable);
    HRESULT SetRawDmxChannelDataCommand(_In_ BYTE byTarget, _In_ USHORT nStartChannel,
                                        _In_reads_bytes_(nDataLen) LPCVOID lpData, _In_ SIZE_T nDataLen);
    HRESULT SetRawDmxChannelDataUdpCommand(_In_ BYTE byTarget, _In_ USHORT nStartChannel,
                                           _In_reads_bytes_(nDataLen) LPCVOID lpData, _In_ SIZE_T nDataLen);
    HRESULT SetRawWs281xRgbDataCommand(_In_ BYTE byTarget, _In_ USHORT nFirstLed, _In_ USHORT nLedCount,
                                       _In_reads_bytes_(nRgbDataLen) LPCVOID lpRgbData, _In_ SIZE_T nRgbDataLen);
    HRESULT SetRawWs281xRgbDataUdpCommand(_In_ BYTE byTarget, _In_ USHORT nFirstLed, _In_ USHORT nLedCount,
                                          _In_reads_bytes_(nRgbDataLen) LPCVOID lpRgbData, _In_ SIZE_T nRgbDataLen);

private:
    HRESULT SendColorCommand(_In_ USHORT nCmd, _In_ BYTE byTarget, _In_reads_(nValues) const USHORT *lpValues,
                             _In_ SIZE_T nValues, _In_ BOOL bReliable);
    static HRESULT CheckCompatibility(_Inout_ CHttpClient &cHttpClient, _In_z_ LPCWSTR szHostNameW,
                                      _In_opt_ HANDLE hAbortEvent) noexcept;
    static constexpr SIZE_T MAX_MSG_SIZE = 2000;
    static CInputConfigCommandResult BuildInputConfigCommandResult(_In_ const std::vector<BYTE> &reply);
    static CLightingConfigCommandResult BuildLightingConfigCommandResult(_In_ const std::vector<BYTE> &reply);
    static HRESULT BuildInputConfigPayload(_In_ const InputConfig_t &sConfig, _Out_ std::vector<BYTE> &payload) noexcept;
    static HRESULT BuildLightingConfigPayload(_In_ const LightingConfig_t &sConfig, _Out_ std::vector<BYTE> &payload) noexcept;
    static HRESULT BuildRawDmxChannelDataPayload(_In_ BYTE byTarget, _In_ USHORT nStartChannel,
                                                 _In_reads_bytes_(nDataLen) LPCVOID lpData, _In_ SIZE_T nDataLen,
                                                 _Out_ std::vector<BYTE> &payload) noexcept;
    static HRESULT BuildRawWs281xRgbDataPayload(_In_ BYTE byTarget, _In_ USHORT nFirstLed, _In_ USHORT nLedCount,
                                                _In_reads_bytes_(nRgbDataLen) LPCVOID lpRgbData, _In_ SIZE_T nRgbDataLen,
                                                _Out_ std::vector<BYTE> &payload) noexcept;

private:
    CIotCommClient m_cClient;
};
