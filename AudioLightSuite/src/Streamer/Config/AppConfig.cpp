#include "AppConfig.h"
#include "Effects\LightingEffects.h"
#include "Crypto\Base64.h"
#include "IotComm\AudioLightNodeClient.h"
#pragma warning(disable : 26819)
#include "ThirdParty\nlohmann_json\json.hpp"
#pragma warning(default : 26819)
#include "Utils\MessageBoxUtils.h"
#include "Utils\WindowsHandle.h"
#include <windns.h>
#include <WS2tcpip.h>
#include <algorithm>
#include <cwctype>
#include <stdexcept>
#include <string>
#include <system_error>
#include <vector>

#pragma comment(lib, "Dnsapi.lib")
#pragma comment(lib, "Ws2_32.lib")

// -----------------------------------------------------------------------------

static VOID ReadWholeFile(_In_z_ LPCWSTR szFilePathW, _Out_ std::vector<char> &data);
static VOID Utf8ToWide(_In_reads_(nUtf8Len) LPCSTR szUtf8, _In_ SIZE_T nUtf8Len, _Out_ std::wstring &strOut);
static BOOL IsValidHostname(_In_z_ LPCWSTR szHostNameW);
static BOOL IsValidHostnameAndPort(_In_z_ LPCWSTR szHostNameAndPortW);
static VOID ParseEffects(_In_ const nlohmann::json &jValue, _In_ const nlohmann::json *lpRotation,
                         _Out_ CConfig::EffectSelection &sEffects);
static VOID ParseEffectReference(_In_ const nlohmann::json &jValue, _Out_ CConfig::EffectReference &sEffect);
static VOID ParseEffectStack(_In_ const nlohmann::json &jValue, _Out_ CConfig::EffectStack &vecEffects);
static VOID TrimWhitespace(_Inout_ std::wstring &strValue);
static BOOL IsCustomDmxFixtureType(_In_z_ LPCWSTR szFixtureTypeW);
static BOOL IsAutomaticDmxFixtureType(_In_z_ LPCWSTR szFixtureTypeW);
static VOID ParseDmxFixtureChannels(_In_ const nlohmann::json &jValue, _Out_ std::vector<USHORT> &vecChannelMappings);
static USHORT ParseDmxFixtureChannel(_In_ const std::string &strChannel);
[[noreturn]] static VOID ThrowConfigurationError(_In_z_ LPCSTR szReason);
[[noreturn]] static VOID ThrowDeviceConfigurationError(_In_ SIZE_T nDeviceIndex, _In_z_ LPCSTR szReason);
[[noreturn]] static VOID ThrowFixtureConfigurationError(_In_ SIZE_T nDeviceIndex, _In_ SIZE_T nFixtureIndex, _In_z_ LPCSTR szReason);
[[noreturn]] static VOID ThrowWin32Error(_In_ DWORD dwError, _In_z_ LPCSTR szAction);
static VOID ShowConfigurationError(_In_ const std::exception &exception) noexcept;

static VOID SetConfigurationError(_Out_opt_ std::string *lpstrError, _In_z_ LPCSTR szError) noexcept
{
    if (lpstrError)
    {
        try
        {
            *lpstrError = szError;
        }
        catch (...)
        {
        }
    }
}

// -----------------------------------------------------------------------------

HRESULT ParseLightingEffects(_In_ const nlohmann::json &jLighting, _Out_ CConfig::EffectSelection &sEffects,
                             _Out_ std::string &strReason) noexcept
{
    try
    {
        CConfig::EffectSelection sCandidate;

        if (!jLighting.is_object() || !jLighting.contains("effects"))
        {
            strReason = "A lighting object must contain effects.";
            return E_INVALIDARG;
        }
        ParseEffects(jLighting["effects"], jLighting.contains("rotation") ? &jLighting["rotation"] : nullptr, sCandidate);
        sEffects = std::move(sCandidate);
        strReason.clear();
        return S_OK;
    }
    catch (const std::bad_alloc &)
    {
        return E_OUTOFMEMORY;
    }
    catch (const std::exception &exception)
    {
        try
        {
            strReason = exception.what();
        }
        catch (...)
        {
            return E_OUTOFMEMORY;
        }
        return E_INVALIDARG;
    }
    catch (...)
    {
        return E_OUTOFMEMORY;
    }
}

HRESULT ReadAppConfig(_In_z_ LPCWSTR szFilePathW, _Inout_ CConfig &cConfig, _Out_opt_ std::string *lpstrError)
{
    CConfig cCandidate;
    std::vector<char> fileData;
    std::vector<BYTE> decodedPrivateKey;
    nlohmann::json j;
    HRESULT hRes = S_OK;

    if (!szFilePathW)
    {
        return E_INVALIDARG;
    }
    if (lpstrError)
    {
        lpstrError->clear();
    }

    try
    {
        ReadWholeFile(szFilePathW, fileData);

        // Decode UTF-8 JSON while accepting an optional UTF-8 BOM and rejecting UTF-16 input.
        if (fileData.size() >= 3 && static_cast<unsigned char>(fileData[0]) == 0xEF && static_cast<unsigned char>(fileData[1]) == 0xBB &&
            static_cast<unsigned char>(fileData[2]) == 0xBF)
        {
            j = nlohmann::json::parse(fileData.begin() + 3, fileData.end(), nullptr, true, true);
        }
        else if (fileData.size() >= 2 &&
                 ((static_cast<unsigned char>(fileData[0]) == 0xFF && static_cast<unsigned char>(fileData[1]) == 0xFE) ||
                  (static_cast<unsigned char>(fileData[0]) == 0xFE && static_cast<unsigned char>(fileData[1]) == 0xFF)))
        {
            ThrowConfigurationError("The configuration file is UTF-16. Save it as UTF-8.");
        }
        else
        {
            j = nlohmann::json::parse(fileData.begin(), fileData.end(), nullptr, true, true);
        }

        if (!(j.is_object() && j.contains("devices") && j["devices"].is_array() && !j["devices"].empty()))
        {
            ThrowConfigurationError("The root object must contain a non-empty \"devices\" array.");
        }

        // Build a separate candidate so invalid device settings cannot partially replace the active configuration.
        cCandidate.m_vecDevices.reserve(j["devices"].size());
        for (SIZE_T nDeviceIndex = 0; nDeviceIndex < j["devices"].size(); nDeviceIndex++)
        {
            const nlohmann::json &jDevice = j["devices"][nDeviceIndex];
            std::vector<const nlohmann::json *> vecLightingJson;
            CConfig::Device &device = cCandidate.m_vecDevices.emplace_back();
            std::string strName, strHost, strUserName, strPrivateKey;
            BOOL bGovee = FALSE;
            SIZE_T nDmxCount = 0;

            if (!(jDevice.is_object() && jDevice.contains("name") && jDevice["name"].is_string() && jDevice.contains("host") &&
                  jDevice["host"].is_string() && jDevice.contains("lighting")))
            {
                ThrowDeviceConfigurationError(nDeviceIndex, "must define string name and host fields plus lighting.");
            }
            if (jDevice["lighting"].is_object())
            {
                vecLightingJson.push_back(&jDevice["lighting"]);
            }
            else if (jDevice["lighting"].is_array() && !jDevice["lighting"].empty() && jDevice["lighting"].size() <= 2)
            {
                for (const nlohmann::json &jLighting : jDevice["lighting"])
                {
                    vecLightingJson.push_back(&jLighting);
                }
            }
            else
            {
                ThrowDeviceConfigurationError(nDeviceIndex, "lighting must be an object or an array containing one or two objects.");
            }

            strName = jDevice["name"].get<std::string>();
            strHost = jDevice["host"].get<std::string>();
            Utf8ToWide(strName.c_str(), strName.length(), device.strName);
            Utf8ToWide(strHost.c_str(), strHost.length(), device.strHost);
            if (device.strName.empty() || !IsValidHostnameAndPort(device.strHost.c_str()))
            {
                ThrowDeviceConfigurationError(nDeviceIndex, "has an empty name or invalid host name or port.");
            }

            for (SIZE_T nLightingIndex = 0; nLightingIndex < vecLightingJson.size(); nLightingIndex++)
            {
                const nlohmann::json &jLighting = *vecLightingJson[nLightingIndex];
                CConfig::Lighting lighting;
                std::string strType;

                if (!(jLighting.is_object() && jLighting.contains("type") && jLighting["type"].is_string()))
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "contains a lighting entry without a string type.");
                }
                strType = jLighting["type"].get<std::string>();
                if (jLighting.contains("effect"))
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "uses removed field \"effect\"; migrate it to \"effects\".");
                }
                if (strType == "rgb5050")
                {
                    if (!jLighting.contains("effects"))
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex, "with type \"rgb5050\" requires effects.");
                    }
                    ParseEffects(jLighting["effects"], jLighting.contains("rotation") ? &jLighting["rotation"] : nullptr,
                                 lighting.sEffects);
                    lighting.eType = CConfig::DeviceType::Rgb5050;
                }
                else if (strType == "ws281x")
                {
                    if (!jLighting.contains("effects"))
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex, "with type \"ws281x\" requires effects.");
                    }
                    ParseEffects(jLighting["effects"], jLighting.contains("rotation") ? &jLighting["rotation"] : nullptr,
                                 lighting.sEffects);
                    lighting.eType = CConfig::DeviceType::Ws281x;
                    lighting.bSupportsRazer = TRUE;
                }
                else if (strType == "dmx")
                {
                    if (!(jLighting.contains("fixtures") && jLighting["fixtures"].is_array() && !jLighting["fixtures"].empty()))
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex, "with type \"dmx\" requires a non-empty fixtures array.");
                    }
                    lighting.eType = CConfig::DeviceType::Dmx;
                    nDmxCount++;
                    for (SIZE_T nFixtureIndex = 0; nFixtureIndex < jLighting["fixtures"].size(); nFixtureIndex++)
                    {
                        const nlohmann::json &jFixture = jLighting["fixtures"][nFixtureIndex];
                        CConfig::DmxFixture fixture;
                        std::string strFixtureType;
                        UINT64 ullStartChannel;

                        if (!(jFixture.is_object() && jFixture.contains("type") && jFixture["type"].is_string() &&
                              jFixture.contains("effects")))
                        {
                            ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex, "must define string type and effects fields.");
                        }
                        strFixtureType = jFixture["type"].get<std::string>();
                        Utf8ToWide(strFixtureType.c_str(), strFixtureType.length(), fixture.strType);
                        TrimWhitespace(fixture.strType);
                        if (fixture.strType.empty())
                        {
                            ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex, "has an empty type.");
                        }
                        if (jFixture.contains("effect"))
                        {
                            ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex,
                                                           "uses removed field \"effect\"; migrate it to \"effects\".");
                        }
                        ParseEffects(jFixture["effects"], jFixture.contains("rotation") ? &jFixture["rotation"] : nullptr,
                                     fixture.sEffects);
                        fixture.bCustom = IsCustomDmxFixtureType(fixture.strType.c_str());
                        fixture.bAutomatic = IsAutomaticDmxFixtureType(fixture.strType.c_str());
                        if (fixture.bCustom != FALSE)
                        {
                            if (!(jFixture.contains("startChannel") && jFixture["startChannel"].is_number_unsigned() &&
                                  jFixture.contains("channels")))
                            {
                                ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex,
                                                               "with type \"custom\" requires unsigned startChannel and channels.");
                            }
                            ullStartChannel = jFixture["startChannel"].get<UINT64>();
                            if (ullStartChannel == 0 || ullStartChannel > 128)
                            {
                                ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex,
                                                               "has a startChannel outside the DMX range of 1 through 128.");
                            }
                            ParseDmxFixtureChannels(jFixture["channels"], fixture.vecChannelMappings);
                            if (ullStartChannel + fixture.vecChannelMappings.size() - 1 > 128)
                            {
                                ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex, "extends past DMX channel 128.");
                            }
                            fixture.nStartChannel = static_cast<USHORT>(ullStartChannel);
                        }
                        else if (jFixture.contains("startChannel") || jFixture.contains("channels"))
                        {
                            ThrowFixtureConfigurationError(nDeviceIndex, nFixtureIndex,
                                                           "must not define startChannel or channels unless its type is \"custom\".");
                        }
                        lighting.vecDmxFixtures.push_back(std::move(fixture));
                    }
                }
                else if (strType == "govee-strip")
                {
                    BOOL bSupportsRazer;

                    if (!(jLighting.contains("supportsRazer") && jLighting["supportsRazer"].is_boolean() && jLighting.contains("effects")))
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex,
                                                      "with type \"govee-strip\" requires boolean supportsRazer and effects.");
                    }
                    bSupportsRazer = jLighting["supportsRazer"].get<bool>() ? TRUE : FALSE;
                    if (bSupportsRazer != FALSE)
                    {
                        UINT64 ullStripLength;

                        if (!(jLighting.contains("stripLength") && jLighting["stripLength"].is_number_unsigned()))
                        {
                            ThrowDeviceConfigurationError(nDeviceIndex, "with supportsRazer set to true requires unsigned stripLength.");
                        }
                        ullStripLength = jLighting["stripLength"].get<UINT64>();
                        if (ullStripLength == 0 || ullStripLength > 255)
                        {
                            ThrowDeviceConfigurationError(nDeviceIndex, "has a Govee stripLength outside the range of 1 through 255.");
                        }
                        lighting.nStripLength = static_cast<USHORT>(ullStripLength);
                    }
                    else if (jLighting.contains("stripLength"))
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex, "must not define stripLength unless supportsRazer is true.");
                    }
                    ParseEffects(jLighting["effects"], jLighting.contains("rotation") ? &jLighting["rotation"] : nullptr,
                                 lighting.sEffects);
                    lighting.eType = CConfig::DeviceType::GoveeStrip;
                    lighting.bSupportsRazer = bSupportsRazer;
                    bGovee = TRUE;
                }
                else
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "has unsupported lighting type. Use rgb5050, dmx, ws281x, or govee-strip.");
                }
                device.vecLighting.push_back(std::move(lighting));
            }

            if ((bGovee != FALSE && device.vecLighting.size() != 1) || nDmxCount > 1)
            {
                ThrowDeviceConfigurationError(nDeviceIndex, "cannot mix Govee lighting or configure more than one DMX lighting output.");
            }
            if (bGovee != FALSE)
            {
                if (jDevice.contains("username") || jDevice.contains("privateKey") || jDevice.contains("fingerprint"))
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "must not define username, privateKey or fingerprint for a Govee strip.");
                }
            }
            else
            {
                if (!(jDevice.contains("username") && jDevice["username"].is_string() && jDevice.contains("privateKey") &&
                      jDevice["privateKey"].is_string()))
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "must define string username and privateKey fields.");
                }
                if (jDevice.contains("fingerprint"))
                {
                    if (!jDevice["fingerprint"].is_string())
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex, "fingerprint must be 64 hexadecimal characters.");
                    }
                    std::string strFingerprint = jDevice["fingerprint"].get<std::string>();

                    if (strFingerprint.size() != 64 || !std::all_of(strFingerprint.begin(), strFingerprint.end(), [](_In_ char ch)
                    {
                        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
                    }))
                    {
                        ThrowDeviceConfigurationError(nDeviceIndex, "fingerprint must be 64 hexadecimal characters.");
                    }
                    Utf8ToWide(strFingerprint.c_str(), strFingerprint.size(), device.strFingerprint);
                }
                strUserName = jDevice["username"].get<std::string>();
                strPrivateKey = jDevice["privateKey"].get<std::string>();
                if (strUserName.empty() || strUserName.length() > 255 ||
                    std::any_of(strUserName.begin(), strUserName.end(), [](_In_ char ch)
                {
                    return static_cast<unsigned char>(ch) > 127;
                }))
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "has an invalid username.");
                }
                hRes = Base64::Decode(strPrivateKey.c_str(), strPrivateKey.length(), FALSE, decodedPrivateKey);
                if (FAILED(hRes) || decodedPrivateKey.size() != CECDsaKeyPair::RAW_PRIVATE_KEY_BYTES)
                {
                    ThrowDeviceConfigurationError(nDeviceIndex, "has an invalid privateKey.");
                }
                device.strUserName = strUserName;
                memcpy(device.aPrivateKey, decodedPrivateKey.data(), sizeof(device.aPrivateKey));
                SecureZeroMemory(decodedPrivateKey.data(), decodedPrivateKey.size());
                decodedPrivateKey.clear();
            }
        }

        cConfig.m_vecDevices.swap(cCandidate.m_vecDevices);
        ClearAppConfig(cCandidate);
        return S_OK;
    }
    catch (const std::system_error &exception)
    {
        hRes = HRESULT_FROM_WIN32(static_cast<DWORD>(exception.code().value()));
        if (lpstrError)
        {
            SetConfigurationError(lpstrError, exception.what());
        }
        else
        {
            ShowConfigurationError(exception);
        }
    }
    catch (const std::bad_alloc &)
    {
        hRes = E_OUTOFMEMORY;
        if (lpstrError)
        {
            SetConfigurationError(lpstrError, "Not enough memory while reading the configuration.");
        }
        else
        {
            ErrorMessageBoxW(nullptr, L"Not enough memory while reading application configuration.", L"Audio Light Streamer", hRes);
        }
    }
    catch (const std::exception &exception)
    {
        hRes = E_INVALIDARG;
        if (lpstrError)
        {
            SetConfigurationError(lpstrError, exception.what());
        }
        else
        {
            ShowConfigurationError(exception);
        }
    }
    catch (...)
    {
        hRes = E_UNEXPECTED;
        if (lpstrError)
        {
            SetConfigurationError(lpstrError, "Unexpected error while reading the configuration.");
        }
        else
        {
            ErrorMessageBoxW(nullptr, L"Unexpected error while reading application configuration.", L"Audio Light Streamer", hRes);
        }
    }

    if (!decodedPrivateKey.empty())
    {
        SecureZeroMemory(decodedPrivateKey.data(), decodedPrivateKey.size());
    }
    ClearAppConfig(cCandidate);
    return hRes;
}

[[noreturn]] static VOID ThrowConfigurationError(_In_z_ LPCSTR szReason)
{
    throw std::invalid_argument(szReason);
}

[[noreturn]] static VOID ThrowDeviceConfigurationError(_In_ SIZE_T nDeviceIndex, _In_z_ LPCSTR szReason)
{
    throw std::invalid_argument("Device #" + std::to_string(nDeviceIndex + 1) + " " + szReason);
}

[[noreturn]] static VOID ThrowFixtureConfigurationError(_In_ SIZE_T nDeviceIndex, _In_ SIZE_T nFixtureIndex, _In_z_ LPCSTR szReason)
{
    throw std::invalid_argument("Device #" + std::to_string(nDeviceIndex + 1) + ", fixture #" + std::to_string(nFixtureIndex + 1) + " " +
                                szReason);
}

[[noreturn]] static VOID ThrowWin32Error(_In_ DWORD dwError, _In_z_ LPCSTR szAction)
{
    throw std::system_error(static_cast<int>(dwError), std::system_category(), szAction);
}

static VOID ShowConfigurationError(_In_ const std::exception &exception) noexcept
{
    WCHAR szReasonW[1024]{};
    WCHAR szMessageW[1200]{};

    if (::MultiByteToWideChar(CP_UTF8, 0, exception.what(), -1, szReasonW, _countof(szReasonW)) <= 0 ||
        swprintf_s(szMessageW, _countof(szMessageW), L"Unable to load application configuration.\n\n%s", szReasonW) < 0)
    {
        ::MessageBoxW(nullptr, L"Unable to load application configuration.", L"Audio Light Streamer", MB_OK | MB_ICONERROR);
        return;
    }

    ::MessageBoxW(nullptr, szMessageW, L"Audio Light Streamer", MB_OK | MB_ICONERROR);
}

VOID ClearAppConfig(_Inout_ CConfig &cConfig) noexcept
{
    for (CConfig::Device &device : cConfig.m_vecDevices)
    {
        SecureZeroMemory(device.aPrivateKey, sizeof(device.aPrivateKey));
    }
    cConfig.m_vecDevices.clear();
}

static VOID ReadWholeFile(_In_z_ LPCWSTR szFilePathW, _Out_ std::vector<char> &data)
{
    CWindowsHandle cFile;
    LARGE_INTEGER fileSize;
    DWORD dwBytesRead = 0;

    data.clear();

    cFile.Attach(::CreateFileW(szFilePathW, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (cFile == INVALID_HANDLE_VALUE)
    {
        ThrowWin32Error(::GetLastError(), "Unable to open the application configuration file");
    }

    if (!::GetFileSizeEx(cFile, &fileSize))
    {
        ThrowWin32Error(::GetLastError(), "Unable to read the application configuration file size");
    }
    if (fileSize.QuadPart < 0 || static_cast<ULONGLONG>(fileSize.QuadPart) > MAXDWORD)
    {
        ThrowWin32Error(ERROR_FILE_TOO_LARGE, "The application configuration file is too large");
    }

    data.resize(static_cast<size_t>(fileSize.QuadPart));

    if (!data.empty())
    {
        if (!::ReadFile(cFile, data.data(), static_cast<DWORD>(data.size()), &dwBytesRead, nullptr))
        {
            data.clear();
            ThrowWin32Error(::GetLastError(), "Unable to read the application configuration file");
        }
        if (dwBytesRead != data.size())
        {
            data.clear();
            ThrowWin32Error(ERROR_HANDLE_EOF, "The application configuration file ended unexpectedly");
        }
    }
}

static VOID Utf8ToWide(_In_reads_(nUtf8Len) LPCSTR szUtf8, _In_ SIZE_T nUtf8Len, _Out_ std::wstring &strOut)
{
    int nWideLen;

    strOut.clear();

    if (!szUtf8)
    {
        ThrowConfigurationError("A required configuration string is missing.");
    }
    if (nUtf8Len == 0)
    {
        return;
    }
    if (nUtf8Len > static_cast<SIZE_T>(INT_MAX))
    {
        ThrowConfigurationError("A configuration string is too long to decode as UTF-8.");
    }

    nWideLen = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, szUtf8, static_cast<int>(nUtf8Len), nullptr, 0);
    if (nWideLen <= 0)
    {
        ThrowWin32Error(::GetLastError(), "A configuration string is not valid UTF-8");
    }

    strOut.resize(static_cast<size_t>(nWideLen));

    if (::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, szUtf8, static_cast<int>(nUtf8Len), strOut.data(), nWideLen) != nWideLen)
    {
        strOut.clear();
        ThrowWin32Error(::GetLastError(), "A configuration string is not valid UTF-8");
    }
}

static BOOL IsValidHostname(_In_z_ LPCWSTR szHostNameW)
{
    union {
        IN_ADDR sAddr4;
        IN6_ADDR sAddr6;
    } u;

    return (szHostNameW[0] != 0 && wcslen(szHostNameW) <= 255 &&
            (::InetPtonW(AF_INET, szHostNameW, &u.sAddr4) == 1 || ::InetPtonW(AF_INET6, szHostNameW, &u.sAddr6) == 1 ||
             ::DnsValidateName_W(szHostNameW, DnsNameDomain) == ERROR_SUCCESS))
               ? TRUE
               : FALSE;
}

static BOOL IsValidHostnameAndPort(_In_z_ LPCWSTR szHostNameAndPortW)
{
    WCHAR szTempBufW[256];
    LPCWSTR sW;
    SIZE_T nLen;
    DWORD dwPort;

    if (*szHostNameAndPortW == L'[')
    {
        for (sW = szHostNameAndPortW + 1; *sW != 0 && *sW != L']'; sW++)
        {
        }
        if (*sW == 0)
        {
            return FALSE;
        }

        nLen = (SIZE_T)(sW - szHostNameAndPortW) - 1;
        if (nLen > 255)
        {
            return FALSE;
        }

        sW++;

        memcpy(szTempBufW, szHostNameAndPortW + 1, nLen * sizeof(WCHAR));
        szTempBufW[nLen] = 0;

        if (!IsValidHostname(szTempBufW))
        {
            return FALSE;
        }

        if (*sW == 0)
        {
            return TRUE;
        }
        if (*sW != L':')
        {
            return FALSE;
        }
        sW++;
    }
    else
    {
        sW = wcschr(szHostNameAndPortW, L':');
        if (!sW)
        {
            return IsValidHostname(szHostNameAndPortW);
        }

        nLen = (SIZE_T)(sW - szHostNameAndPortW);
        if (nLen > 255)
        {
            return FALSE;
        }

        memcpy(szTempBufW, szHostNameAndPortW, nLen * sizeof(WCHAR));
        szTempBufW[nLen] = 0;

        if (!IsValidHostname(szTempBufW))
        {
            return FALSE;
        }

        sW++;
    }

    if (*sW == 0)
    {
        return FALSE;
    }
    dwPort = 0;
    while (*sW != 0)
    {
        if (*sW < L'0' || *sW > L'9')
        {
            return FALSE;
        }
        dwPort = dwPort * 10 + (DWORD)(*sW - L'0');
        if (dwPort > 65535)
        {
            return FALSE;
        }
        sW++;
    }
    return TRUE;
}

static VOID ParseEffectReference(_In_ const nlohmann::json &jValue, _Out_ CConfig::EffectReference &sEffect)
{
    std::string strReason;

    sEffect = {};
    if (jValue.is_string())
    {
        sEffect.strId = jValue.get<std::string>();
    }
    else if (jValue.is_object() && jValue.contains("id") && jValue["id"].is_string())
    {
        if (jValue.size() > 2 || (jValue.contains("parameters") && !jValue["parameters"].is_object()))
        {
            ThrowConfigurationError("An effect object may contain only string id and object parameters fields.");
        }
        sEffect.strId = jValue["id"].get<std::string>();
        sEffect.strParametersJson = jValue.contains("parameters") ? jValue["parameters"].dump() : "{}";
    }
    else
    {
        ThrowConfigurationError("An effect must be a string or an object with an id.");
    }

    if (sEffect.strId.empty())
    {
        ThrowConfigurationError("An effect id must not be empty.");
    }
    if (sEffect.strParametersJson.empty())
    {
        sEffect.strParametersJson = "{}";
    }
    if (CLightingEffectDirector::IsKnownEffectId(sEffect.strId) == FALSE)
    {
        std::string strMessage = "Unknown effect id \"" + sEffect.strId + "\".";

        ThrowConfigurationError(strMessage.c_str());
    }
    if (FAILED(CLightingEffectDirector::ValidateEffectParameters(sEffect.strId, nlohmann::json::parse(sEffect.strParametersJson),
                                                                 strReason)))
    {
        std::string strMessage = "Invalid parameters for effect \"" + sEffect.strId + "\": " + strReason + ".";

        ThrowConfigurationError(strMessage.c_str());
    }
}

static VOID ParseEffectStack(_In_ const nlohmann::json &jValue, _Out_ CConfig::EffectStack &vecEffects)
{
    vecEffects.clear();
    if (jValue.is_string() || jValue.is_object())
    {
        CConfig::EffectReference sEffect;

        ParseEffectReference(jValue, sEffect);
        vecEffects.push_back(std::move(sEffect));
        return;
    }
    if (!jValue.is_array() || jValue.empty())
    {
        ThrowConfigurationError("An effect stack must be a non-empty string, object, or array.");
    }
    for (const nlohmann::json &jEffect : jValue)
    {
        CConfig::EffectReference sEffect;

        ParseEffectReference(jEffect, sEffect);
        vecEffects.push_back(std::move(sEffect));
    }
}

static VOID ParseEffects(_In_ const nlohmann::json &jValue, _In_ const nlohmann::json *lpRotation, _Out_ CConfig::EffectSelection &sEffects)
{
    BOOL bNestedPlaylist = FALSE;

    sEffects = {};
    if (jValue.is_string() || jValue.is_object())
    {
        CConfig::EffectStack vecStack;

        ParseEffectStack(jValue, vecStack);
        sEffects.vecStacks.push_back(std::move(vecStack));
    }
    else if (jValue.is_array() && !jValue.empty())
    {
        bNestedPlaylist = jValue[0].is_array() ? TRUE : FALSE;
        if (bNestedPlaylist == FALSE)
        {
            CConfig::EffectStack vecStack;

            ParseEffectStack(jValue, vecStack);
            sEffects.vecStacks.push_back(std::move(vecStack));
        }
        else
        {
            for (const nlohmann::json &jEntry : jValue)
            {
                CConfig::EffectStack vecStack;

                if (!jEntry.is_array())
                {
                    ThrowConfigurationError("effects cannot mix playlist stacks with effect references.");
                }
                ParseEffectStack(jEntry, vecStack);
                sEffects.vecStacks.push_back(std::move(vecStack));
            }
        }
    }
    else
    {
        ThrowConfigurationError("effects must be a string, object, non-empty stack, or non-empty playlist.");
    }

    if (!lpRotation)
    {
        if (bNestedPlaylist != FALSE && sEffects.vecStacks.size() > 1)
        {
            ThrowConfigurationError("A playlist with multiple stacks requires rotation.");
        }
        return;
    }
    if (!lpRotation->is_object())
    {
        ThrowConfigurationError("rotation must be an object.");
    }
    if (sEffects.vecStacks.size() <= 1)
    {
        return;
    }
    if (!(bNestedPlaylist != FALSE && sEffects.vecStacks.size() > 1 && lpRotation->contains("minDurationMs") &&
          lpRotation->contains("maxDurationMs") && (*lpRotation)["minDurationMs"].is_number_unsigned() &&
          (*lpRotation)["maxDurationMs"].is_number_unsigned()))
    {
        ThrowConfigurationError("A multi-stack playlist requires unsigned minDurationMs and maxDurationMs.");
    }
    if ((*lpRotation)["minDurationMs"].get<UINT64>() == 0 || (*lpRotation)["maxDurationMs"].get<UINT64>() == 0 ||
        (*lpRotation)["minDurationMs"].get<UINT64>() > (*lpRotation)["maxDurationMs"].get<UINT64>() ||
        (*lpRotation)["maxDurationMs"].get<UINT64>() > 0xFFFFFFFFULL)
    {
        ThrowConfigurationError("rotation durations must be positive uint32 milliseconds with maxDurationMs >= minDurationMs.");
    }
    sEffects.ulMinDurationMs = static_cast<UINT32>((*lpRotation)["minDurationMs"].get<UINT64>());
    sEffects.ulMaxDurationMs = static_cast<UINT32>((*lpRotation)["maxDurationMs"].get<UINT64>());
}

static VOID TrimWhitespace(_Inout_ std::wstring &strValue)
{
    SIZE_T nBegin = 0;
    SIZE_T nEnd;

    nEnd = strValue.length();
    while (nBegin < nEnd && iswspace(strValue[nBegin]))
    {
        nBegin++;
    }
    while (nEnd > nBegin && iswspace(strValue[nEnd - 1]))
    {
        nEnd--;
    }

    strValue = strValue.substr(nBegin, nEnd - nBegin);
}

static BOOL IsCustomDmxFixtureType(_In_z_ LPCWSTR szFixtureTypeW)
{
    return (::CompareStringOrdinal(szFixtureTypeW, -1, L"custom", -1, TRUE) == CSTR_EQUAL) ? TRUE : FALSE;
}

static BOOL IsAutomaticDmxFixtureType(_In_z_ LPCWSTR szFixtureTypeW)
{
    return (::CompareStringOrdinal(szFixtureTypeW, -1, L"auto", -1, TRUE) == CSTR_EQUAL ||
            ::CompareStringOrdinal(szFixtureTypeW, -1, L"automatic", -1, TRUE) == CSTR_EQUAL)
               ? TRUE
               : FALSE;
}

static VOID ParseDmxFixtureChannels(_In_ const nlohmann::json &jValue, _Out_ std::vector<USHORT> &vecChannelMappings)
{
    // Preserve DMX channel order while translating the JSON text representation to protocol entries.
    if (!jValue.is_array() || jValue.empty() || jValue.size() > 32)
    {
        ThrowConfigurationError("A custom fixture channels array must contain between 1 and 32 entries.");
    }

    vecChannelMappings.clear();
    vecChannelMappings.reserve(jValue.size());
    for (const nlohmann::json &jChannel : jValue)
    {
        if (!jChannel.is_string())
        {
            ThrowConfigurationError("Every custom fixture channel must be a string.");
        }

        vecChannelMappings.push_back(ParseDmxFixtureChannel(jChannel.get<std::string>()));
    }
}

static USHORT ParseDmxFixtureChannel(_In_ const std::string &strChannel)
{
    SIZE_T nBegin = 0;
    SIZE_T nEnd;
    std::string strToken;

    nEnd = strChannel.length();
    while (nBegin < nEnd && (strChannel[nBegin] == ' ' || (strChannel[nBegin] >= '\t' && strChannel[nBegin] <= '\r')))
    {
        nBegin++;
    }
    while (nEnd > nBegin && (strChannel[nEnd - 1] == ' ' || (strChannel[nEnd - 1] >= '\t' && strChannel[nEnd - 1] <= '\r')))
    {
        nEnd--;
    }
    if (nBegin == nEnd)
    {
        ThrowConfigurationError("A custom fixture channel name cannot be empty.");
    }

    // Dynamic names are ASCII case-insensitive; fixed values remain exactly two hexadecimal digits.
    strToken.assign(strChannel.data() + nBegin, nEnd - nBegin);
    for (char &ch : strToken)
    {
        if (ch >= 'A' && ch <= 'Z')
        {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }

    if (strToken == "dimmer" || strToken == "dimmer.coarse")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingDimmer;
    }
    if (strToken == "dimmer.fine")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingDimmerFine;
    }
    if (strToken == "color.red")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorRed;
    }
    if (strToken == "color.red16")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorRed16;
    }
    if (strToken == "color.green")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorGreen;
    }
    if (strToken == "color.green16")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorGreen16;
    }
    if (strToken == "color.blue")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorBlue;
    }
    if (strToken == "color.blue16")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorBlue16;
    }
    if (strToken == "color.white")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorWhite;
    }
    if (strToken == "color.white16")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorWhite16;
    }
    if (strToken == "color.uv")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorUV;
    }
    if (strToken == "color.uv16")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingColorUV16;
    }
    if (strToken == "pan" || strToken == "pan.coarse")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingPan;
    }
    if (strToken == "pan.fine")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingPanFine;
    }
    if (strToken == "tilt" || strToken == "tilt.coarse")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingTilt;
    }
    if (strToken == "tilt.fine")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingTiltFine;
    }
    if (strToken == "strobe")
    {
        return CAudioLightNodeClient::DmxFixtureChannelMappingStrobe;
    }

    if (strToken.length() == 2)
    {
        UINT nValue = 0;

        for (char ch : strToken)
        {
            UINT nDigit;

            if (ch >= '0' && ch <= '9')
            {
                nDigit = ch - '0';
            }
            else if (ch >= 'a' && ch <= 'f')
            {
                nDigit = ch - 'a' + 10;
            }
            else
            {
                ThrowConfigurationError("A fixed custom fixture channel value must use two hexadecimal digits.");
            }
            nValue = (nValue << 4) | nDigit;
        }
        return static_cast<USHORT>(nValue);
    }

    ThrowConfigurationError("A custom fixture channel name is not supported.");
}
