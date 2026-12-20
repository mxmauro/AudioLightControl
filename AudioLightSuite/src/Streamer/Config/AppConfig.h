#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <vector>
#include "ThirdParty\nlohmann_json\json.hpp"
#include "Crypto\P256.h"

// -----------------------------------------------------------------------------

class CConfig
{
public:
    typedef enum class DeviceType_e {
        Rgb5050 = 0,
        Dmx,
        Ws281x,
        GoveeStrip,
    } DeviceType;

    typedef struct EffectReference_s {
        std::string strId;
        std::string strParametersJson;
    } EffectReference;

    typedef std::vector<EffectReference> EffectStack;

    typedef struct EffectSelection_s {
        std::vector<EffectStack> vecStacks;
        UINT32 ulMinDurationMs{ 0 };
        UINT32 ulMaxDurationMs{ 0 };
    } EffectSelection;

    typedef struct DmxFixture_s {
        std::wstring strType;
        BOOL bCustom{ FALSE };
        BOOL bAutomatic{ FALSE };
        USHORT nStartChannel{ 0 };
        std::vector<USHORT> vecChannelMappings;
        EffectSelection sEffects;
    } DmxFixture;

    typedef struct Lighting_s {
        DeviceType eType{ DeviceType::Rgb5050 };
        EffectSelection sEffects;
        std::vector<DmxFixture> vecDmxFixtures;
        BOOL bSupportsRazer{ FALSE };
        USHORT nStripLength{ 0 };
    } Lighting;

    typedef struct Device_s {
        std::wstring strName;
        std::wstring strHost;
        std::string strUserName;
        std::wstring strFingerprint;
        BYTE aPrivateKey[CECDsaKeyPair::RAW_PRIVATE_KEY_BYTES]{};
        std::vector<Lighting> vecLighting;
    } Device;

public:
    std::vector<Device> m_vecDevices;
};

// -----------------------------------------------------------------------------

// On failure, cConfig is unchanged. Clear it with ClearAppConfig when no longer needed.
HRESULT ReadAppConfig(_In_z_ LPCWSTR szFilePathW, _Inout_ CConfig &cConfig, _Out_opt_ std::string *lpstrError = nullptr);

VOID ClearAppConfig(_Inout_ CConfig &cConfig) noexcept;

// Validates the same effect and rotation syntax used by configuration loading.
HRESULT ParseLightingEffects(_In_ const nlohmann::json &jLighting, _Out_ CConfig::EffectSelection &sEffects,
                             _Out_ std::string &strReason) noexcept;
