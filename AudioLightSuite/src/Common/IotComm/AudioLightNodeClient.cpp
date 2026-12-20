#include "AudioLightNodeClient.h"
#include "..\Utils\Exception2HR.h"
#pragma warning(disable : 26819)
#include "..\ThirdParty\nlohmann_json\json.hpp"
#pragma warning(default : 26819)
#include <regex>

// -----------------------------------------------------------------------------

static __forceinline USHORT readUint16BE(_In_reads_bytes_(2) const BYTE *p);
static __forceinline VOID writeUint16BE(_Out_writes_bytes_(2) LPBYTE p, _In_ USHORT v);
static BOOL IsValidUtf8String(_In_ const std::string &str) noexcept;
static BOOL IsValidDmxFixtureChannelMapping(_In_ USHORT nMapping) noexcept;

// -----------------------------------------------------------------------------

HRESULT CAudioLightNodeClient::Connect(_In_z_ LPCWSTR szHostNameW, _In_z_ LPCSTR szUserNameA,
                                       _In_ const BYTE aRawPrivateKey[CECDsaKeyPair::RAW_PRIVATE_KEY_BYTES], _In_opt_ DWORD dwTimeoutMs,
                                       _In_opt_ HANDLE hAbortEvent,
                                       _In_opt_ CIotCommClient::VerifyDeviceFingerprintCallback_t cVerifyDeviceFingerprintCallback) noexcept
{
    return m_cClient.Connect(szHostNameW, szUserNameA, aRawPrivateKey, dwTimeoutMs, hAbortEvent,
                             std::move(cVerifyDeviceFingerprintCallback), CheckCompatibility);
}

HRESULT CAudioLightNodeClient::CheckCompatibility(_Inout_ CHttpClient &cHttpClient, _In_z_ LPCWSTR szHostNameW,
                                                  _In_opt_ HANDLE hAbortEvent) noexcept
{
    HRESULT hRes = S_OK;
    HRESULT hrParse;

    hrParse = TranslateToHresult([&]()
    {
        std::wstring strUrl = L"http://";

        strUrl += szHostNameW;
        strUrl += L"/version";
        CHttpClient::RequestParams_t sRequest{};

        sRequest.szUrlW = strUrl.c_str();
        sRequest.szMethodW = L"GET";
        sRequest.hAbortEvent = hAbortEvent;
        hRes = cHttpClient.DoRequest(sRequest);
        if (FAILED(hRes))
        {
            return;
        }
        if (cHttpClient.GetStatusCode() < 200 || cHttpClient.GetStatusCode() >= 300)
        {
            hRes = CIotCommClient::IOTCOMM_E_UNEXPECTED_SERVER_RESPONSE;
            return;
        }
        CHttpClient::CResponseBody cBody;

        hRes = cHttpClient.GetResponseBody(cBody);
        if (FAILED(hRes))
        {
            return;
        }
        nlohmann::json j = nlohmann::json::parse(cBody->begin(), cBody->end(), nullptr, false);

        if (!j.is_object() || !j.contains("project") || j["project"] != "AudioLightNode" || !j.contains("version") ||
            !j["version"].is_string())
        {
            hRes = CIotCommClient::IOTCOMM_E_UNEXPECTED_SERVER_RESPONSE;
            return;
        }
        const std::string strVersion = j["version"].get<std::string>();
        const std::regex pattern(R"(^(?:v)?(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?)"
                                 R"((?:\+[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?$)");
        std::smatch match;

        if (!std::regex_match(strVersion, match, pattern) || match[1].length() > 9 || match[2].length() > 9 || match[3].length() > 9)
        {
            hRes = CIotCommClient::IOTCOMM_E_UNEXPECTED_SERVER_RESPONSE;
            return;
        }
        const std::string prerelease = match[4].str();
        SIZE_T start = 0;

        while (start < prerelease.size())
        {
            SIZE_T end;
            bool numeric = true;

            end = prerelease.find('.', start);
            if (end == std::string::npos)
            {
                end = prerelease.size();
            }
            for (SIZE_T i = start; i < end; ++i)
            {
                numeric = numeric && prerelease[i] >= '0' && prerelease[i] <= '9';
            }
            if (numeric && end - start > 1 && prerelease[start] == '0')
            {
                hRes = CIotCommClient::IOTCOMM_E_UNEXPECTED_SERVER_RESPONSE;
                return;
            }
            start = end + 1;
        }
        unsigned long major = std::stoul(match[1].str());
        unsigned long minor = std::stoul(match[2].str());
        unsigned long patch = std::stoul(match[3].str());
        if (major == 0 && (minor < 2 || (minor == 2 && patch == 0 && !prerelease.empty())))
        {
            hRes = HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH);
        }
    });
    return FAILED(hrParse) ? hrParse : hRes;
}

HRESULT CAudioLightNodeClient::SendColorCommand(_In_ USHORT nCmd, _In_ BYTE byTarget, _In_reads_(nValues) const USHORT *lpValues,
                                                _In_ SIZE_T nValues, _In_ BOOL bReliable)
{
    BYTE aPayload[1 + 7 * sizeof(USHORT)];
    SIZE_T nPayloadLen;

    if ((byTarget > 1 && byTarget != 0xFF) || nValues > 7)
    {
        return E_INVALIDARG;
    }
    aPayload[0] = byTarget;
    for (SIZE_T i = 0; i < nValues; ++i)
    {
        writeUint16BE(aPayload + 1 + i * sizeof(USHORT), lpValues[i]);
    }
    nPayloadLen = 1 + nValues * sizeof(USHORT);

    return bReliable ? m_cClient.SendCommand(nCmd, aPayload, nPayloadLen) : m_cClient.SendUdpCommand(nCmd, aPayload, nPayloadLen);
}

HRESULT CAudioLightNodeClient::SetColorCommand(_In_ BYTE byTarget, _In_ const SetColorCommand_t &sColor, _In_ BOOL bReliable)
{
    const USHORT aValues[] = { sColor.uRed, sColor.uGreen, sColor.uBlue };

    return SendColorCommand(CMD_SET_COLOR, byTarget, aValues, _countof(aValues), bReliable);
}

HRESULT CAudioLightNodeClient::FadeToColorCommand(_In_ BYTE byTarget, _In_ const FadeToColorCommand_t &sColor, _In_ BOOL bReliable)
{
    const USHORT aValues[] = { sColor.uRed, sColor.uGreen, sColor.uBlue, sColor.uFadeMs };

    return SendColorCommand(CMD_FADE_TO_COLOR, byTarget, aValues, _countof(aValues), bReliable);
}

HRESULT CAudioLightNodeClient::SetAndFadeToColorCommand(_In_ BYTE byTarget, _In_ const SetAndFadeToColorCommand_t &sColor,
                                                        _In_ BOOL bReliable)
{
    const USHORT aValues[] = { sColor.uRedStart, sColor.uGreenStart, sColor.uBlueStart, sColor.uRedEnd,
                               sColor.uGreenEnd, sColor.uBlueEnd,    sColor.uFadeMs };

    return SendColorCommand(CMD_SET_AND_FADE_TO_COLOR, byTarget, aValues, _countof(aValues), bReliable);
}

CAudioLightNodeClient::CCommandResult CAudioLightNodeClient::SetHostNameCommand(_In_z_ LPCSTR szHostNameA)
{
    SIZE_T nHostNameLen;
    std::vector<BYTE> vecPayload;
    std::vector<BYTE> vecReply;
    HRESULT hRes;

    if (!szHostNameA)
    {
        return CCommandResult(E_INVALIDARG);
    }
    nHostNameLen = strlen(szHostNameA);
    if (nHostNameLen < 1 || nHostNameLen > 64)
    {
        return CCommandResult(E_INVALIDARG);
    }

    // Create payload
    hRes = TranslateToHresult([&]()
    {
        vecPayload.insert(vecPayload.end(), szHostNameA, szHostNameA + nHostNameLen);
        vecPayload.push_back(0x00);
    });
    if (FAILED(hRes))
    {
        return CCommandResult(hRes);
    }

    // Run command
    hRes = m_cClient.SendCommandAndWaitReply(CMD_SET_MDNS_HOSTNAME, vecPayload.data(), vecPayload.size(), vecReply);
    if (FAILED(hRes))
    {
        return CCommandResult(hRes);
    }

    // Done
    return CIotCommClient::BuildCommandResultFromStandardReply(vecReply);
}

CAudioLightNodeClient::CInputConfigCommandResult CAudioLightNodeClient::GetInputConfigCommand()
{
    std::vector<BYTE> vecReply;
    HRESULT hRes;

    hRes = m_cClient.SendCommandAndWaitReply(CMD_GET_INPUT_CONFIG, nullptr, 0, vecReply);
    if (FAILED(hRes))
    {
        return CInputConfigCommandResult(hRes);
    }

    return BuildInputConfigCommandResult(vecReply);
}

CAudioLightNodeClient::CCommandResult CAudioLightNodeClient::SetInputConfigCommand(_In_ const InputConfig_t &sConfig)
{
    std::vector<BYTE> vecPayload;
    std::vector<BYTE> vecReply;
    HRESULT hRes;

    hRes = BuildInputConfigPayload(sConfig, vecPayload);
    if (FAILED(hRes))
    {
        return CCommandResult(hRes);
    }

    hRes = m_cClient.SendCommandAndWaitReply(CMD_SET_INPUT_CONFIG, vecPayload.data(), vecPayload.size(), vecReply);
    return FAILED(hRes) ? CCommandResult(hRes) : CIotCommClient::BuildCommandResultFromStandardReply(vecReply);
}

CAudioLightNodeClient::CLightingConfigCommandResult CAudioLightNodeClient::GetLightingConfigCommand(_In_opt_ HANDLE hAbortEvent)
{
    std::vector<BYTE> vecReply;
    HRESULT hRes;

    hRes = m_cClient.SendCommandAndWaitReply(CMD_GET_LIGHTING_CONFIG, nullptr, 0, vecReply, hAbortEvent);
    if (FAILED(hRes))
    {
        return CLightingConfigCommandResult(hRes);
    }

    return BuildLightingConfigCommandResult(vecReply);
}

CAudioLightNodeClient::CCommandResult CAudioLightNodeClient::SetLightingConfigCommand(_In_ const LightingConfig_t &sConfig)
{
    std::vector<BYTE> vecPayload;
    std::vector<BYTE> vecReply;
    HRESULT hRes;

    hRes = BuildLightingConfigPayload(sConfig, vecPayload);
    if (FAILED(hRes))
    {
        return CCommandResult(hRes);
    }

    hRes = m_cClient.SendCommandAndWaitReply(CMD_SET_LIGHTING_CONFIG, vecPayload.data(), vecPayload.size(), vecReply);
    return FAILED(hRes) ? CCommandResult(hRes) : CIotCommClient::BuildCommandResultFromStandardReply(vecReply);
}

HRESULT CAudioLightNodeClient::SetRawDmxChannelDataCommand(_In_ BYTE byTarget, _In_ USHORT nStartChannel,
                                                           _In_reads_bytes_(nDataLen) LPCVOID lpData, _In_ SIZE_T nDataLen)
{
    std::vector<BYTE> vecPayload;
    HRESULT hRes;

    hRes = BuildRawDmxChannelDataPayload(byTarget, nStartChannel, lpData, nDataLen, vecPayload);

    return FAILED(hRes) ? hRes : m_cClient.SendCommand(CMD_SET_RAW_DMX_CHANNEL_DATA, vecPayload.data(), vecPayload.size());
}

HRESULT CAudioLightNodeClient::SetRawDmxChannelDataUdpCommand(_In_ BYTE byTarget, _In_ USHORT nStartChannel,
                                                              _In_reads_bytes_(nDataLen) LPCVOID lpData, _In_ SIZE_T nDataLen)
{
    std::vector<BYTE> vecPayload;
    HRESULT hRes;

    hRes = BuildRawDmxChannelDataPayload(byTarget, nStartChannel, lpData, nDataLen, vecPayload);

    return FAILED(hRes) ? hRes : m_cClient.SendUdpCommand(CMD_SET_RAW_DMX_CHANNEL_DATA, vecPayload.data(), vecPayload.size());
}

HRESULT CAudioLightNodeClient::SetRawWs281xRgbDataCommand(_In_ BYTE byTarget, _In_ USHORT nFirstLed, _In_ USHORT nLedCount,
                                                          _In_reads_bytes_(nRgbDataLen) LPCVOID lpRgbData, _In_ SIZE_T nRgbDataLen)
{
    std::vector<BYTE> vecPayload;
    HRESULT hRes;

    hRes = BuildRawWs281xRgbDataPayload(byTarget, nFirstLed, nLedCount, lpRgbData, nRgbDataLen, vecPayload);

    return FAILED(hRes) ? hRes : m_cClient.SendCommand(CMD_SET_RAW_WS281X_RGB_DATA, vecPayload.data(), vecPayload.size());
}

HRESULT CAudioLightNodeClient::SetRawWs281xRgbDataUdpCommand(_In_ BYTE byTarget, _In_ USHORT nFirstLed, _In_ USHORT nLedCount,
                                                             _In_reads_bytes_(nRgbDataLen) LPCVOID lpRgbData, _In_ SIZE_T nRgbDataLen)
{
    std::vector<BYTE> vecPayload;
    HRESULT hRes;

    hRes = BuildRawWs281xRgbDataPayload(byTarget, nFirstLed, nLedCount, lpRgbData, nRgbDataLen, vecPayload);

    return FAILED(hRes) ? hRes : m_cClient.SendUdpCommand(CMD_SET_RAW_WS281X_RGB_DATA, vecPayload.data(), vecPayload.size());
}

CAudioLightNodeClient::CInputConfigCommandResult CAudioLightNodeClient::BuildInputConfigCommandResult(_In_ const std::vector<BYTE> &reply)
{
    CInputConfigCommandResult cResult(S_OK);

    if (reply.size() != 3 || reply[0] != 1 || ((reply[1] > 127) && reply[1] != 0xFF) || ((reply[2] > 127) && reply[2] != 0xFF))
    {
        return CInputConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
    }

    cResult.m_sConfig.nVersion = reply[0];
    cResult.m_sConfig.nResetButtonGpioPin = reply[1];
    cResult.m_sConfig.nIrReceiverGpioPin = reply[2];
    return cResult;
}

CAudioLightNodeClient::CLightingConfigCommandResult
CAudioLightNodeClient::BuildLightingConfigCommandResult(_In_ const std::vector<BYTE> &reply)
{
    static constexpr USHORT DMX_UNIVERSE_SIZE = 128;
    static constexpr SIZE_T DMX_MAX_FIXTURES = 16;
    static constexpr SIZE_T DMX_FIXTURE_MAX_TYPE_LEN = 32;
    static constexpr SIZE_T DMX_FIXTURE_MAX_CHANNELS_COUNT = 32;
    CLightingConfigCommandResult cResult(S_OK);
    SIZE_T nOffset = 2;
    SIZE_T nOutputCount;
    HRESULT hRes;

    if (reply.size() < 2 || reply[0] != 1 || reply[1] > 2)
    {
        return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
    }

    nOutputCount = reply[1];
    cResult.m_sConfig.nVersion = reply[0];
    hRes = TranslateToHresult([&]()
    {
        cResult.m_sConfig.vecOutputs.reserve(nOutputCount);
    });
    if (FAILED(hRes))
    {
        return CLightingConfigCommandResult(hRes);
    }
    for (SIZE_T i = 0; i < nOutputCount; i++)
    {
        LightingOutput_t sOutput;

        if (nOffset >= reply.size())
        {
            return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
        }
        sOutput.eType = static_cast<LightingType_t>(reply[nOffset++]);
        switch (sOutput.eType)
        {
        case LightingTypeRgb5050:
            if (reply.size() - nOffset < 4)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            sOutput.nRedGpioPin = reply[nOffset++];
            sOutput.nGreenGpioPin = reply[nOffset++];
            sOutput.nBlueGpioPin = reply[nOffset++];
            if (reply[nOffset] > 1)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            sOutput.bActiveLow = reply[nOffset++] ? TRUE : FALSE;
            if (sOutput.nRedGpioPin > 127 || sOutput.nGreenGpioPin > 127 || sOutput.nBlueGpioPin > 127 ||
                sOutput.nRedGpioPin == sOutput.nGreenGpioPin || sOutput.nRedGpioPin == sOutput.nBlueGpioPin ||
                sOutput.nGreenGpioPin == sOutput.nBlueGpioPin)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            break;

        case LightingTypeWs281x:
            if (reply.size() - nOffset < 4)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            sOutput.nDataGpioPin = reply[nOffset++];
            sOutput.nMirrorDataGpioPin = reply[nOffset++];
            sOutput.nLedCount = readUint16BE(reply.data() + nOffset);
            nOffset += sizeof(USHORT);
            if (sOutput.nDataGpioPin > 127 || ((sOutput.nMirrorDataGpioPin > 127) && sOutput.nMirrorDataGpioPin != 0xFF) ||
                sOutput.nMirrorDataGpioPin == sOutput.nDataGpioPin || sOutput.nLedCount == 0 || sOutput.nLedCount > 300)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            break;

        case LightingTypeDmx:
            if (reply.size() - nOffset < 4)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            sOutput.nUniverseSize = readUint16BE(reply.data() + nOffset);
            nOffset += sizeof(USHORT);
            sOutput.nTxGpioPin = reply[nOffset++];
            if (sOutput.nUniverseSize != DMX_UNIVERSE_SIZE || sOutput.nTxGpioPin > 127 || reply[nOffset] > DMX_MAX_FIXTURES)
            {
                return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
            }
            {
                BYTE aUsedChannels[(DMX_UNIVERSE_SIZE + 8) / 8] = {};
                SIZE_T nFixtureCount;

                nFixtureCount = reply[nOffset++];
                hRes = TranslateToHresult([&]()
                {
                    sOutput.vecFixtures.reserve(nFixtureCount);
                });

                if (FAILED(hRes))
                {
                    return CLightingConfigCommandResult(hRes);
                }
                for (SIZE_T j = 0; j < nFixtureCount; j++)
                {
                    LightingDmxFixture_t sFixture;
                    SIZE_T nTypeLen, nChannelCount;

                    for (nTypeLen = 0; (nOffset + nTypeLen) < reply.size() && reply[nOffset + nTypeLen] != 0; nTypeLen++)
                    {
                    }
                    if ((nOffset + nTypeLen) >= reply.size() || nTypeLen == 0 || nTypeLen > DMX_FIXTURE_MAX_TYPE_LEN)
                    {
                        return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
                    }
                    hRes = TranslateToHresult([&]()
                    {
                        sFixture.strFixtureType.assign(reinterpret_cast<const char *>(reply.data() + nOffset), nTypeLen);
                    });
                    if (FAILED(hRes))
                    {
                        return CLightingConfigCommandResult(hRes);
                    }
                    if (!IsValidUtf8String(sFixture.strFixtureType))
                    {
                        return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
                    }
                    nOffset += nTypeLen + 1;
                    if (reply.size() - nOffset < 3)
                    {
                        return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
                    }
                    sFixture.nStartChannel = readUint16BE(reply.data() + nOffset);
                    nOffset += sizeof(USHORT);
                    nChannelCount = reply[nOffset++];
                    if (nChannelCount == 0 || nChannelCount > DMX_FIXTURE_MAX_CHANNELS_COUNT || sFixture.nStartChannel == 0 ||
                        sFixture.nStartChannel > DMX_UNIVERSE_SIZE - nChannelCount + 1 ||
                        reply.size() - nOffset < nChannelCount * sizeof(USHORT))
                    {
                        return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
                    }
                    hRes = TranslateToHresult([&]()
                    {
                        sFixture.vecColoringEntries.reserve(nChannelCount);
                    });
                    if (FAILED(hRes))
                    {
                        return CLightingConfigCommandResult(hRes);
                    }
                    for (SIZE_T k = 0; k < nChannelCount; k++)
                    {
                        USHORT nMapping, nChannel;

                        nMapping = readUint16BE(reply.data() + nOffset);
                        nChannel = static_cast<USHORT>(sFixture.nStartChannel + k - 1);
                        if ((!IsValidDmxFixtureChannelMapping(nMapping)) || (aUsedChannels[nChannel >> 3] & (1U << (nChannel & 7))) != 0)
                        {
                            return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
                        }
                        aUsedChannels[nChannel >> 3] |= 1U << (nChannel & 7);
                        hRes = TranslateToHresult([&]()
                        {
                            sFixture.vecColoringEntries.push_back(nMapping);
                        });
                        if (FAILED(hRes))
                        {
                            return CLightingConfigCommandResult(hRes);
                        }
                        nOffset += sizeof(USHORT);
                    }
                    hRes = TranslateToHresult([&]()
                    {
                        sOutput.vecFixtures.push_back(std::move(sFixture));
                    });
                    if (FAILED(hRes))
                    {
                        return CLightingConfigCommandResult(hRes);
                    }
                }
            }
            break;

        default:
            return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
        }
        hRes = TranslateToHresult([&]()
        {
            cResult.m_sConfig.vecOutputs.push_back(std::move(sOutput));
        });
        if (FAILED(hRes))
        {
            return CLightingConfigCommandResult(hRes);
        }
    }

    if (nOffset != reply.size())
    {
        return CLightingConfigCommandResult(E_INVALID_PROTOCOL_FORMAT);
    }
    return cResult;
}

HRESULT CAudioLightNodeClient::BuildInputConfigPayload(_In_ const InputConfig_t &sConfig, _Out_ std::vector<BYTE> &payload) noexcept
{
    if (sConfig.nVersion != 1 || ((sConfig.nResetButtonGpioPin > 127) && sConfig.nResetButtonGpioPin != 0xFF) ||
        ((sConfig.nIrReceiverGpioPin > 127) && sConfig.nIrReceiverGpioPin != 0xFF))
    {
        return E_INVALIDARG;
    }

    return TranslateToHresult([&]()
    {
        payload = { sConfig.nVersion, sConfig.nResetButtonGpioPin, sConfig.nIrReceiverGpioPin };
    });
}

HRESULT CAudioLightNodeClient::BuildLightingConfigPayload(_In_ const LightingConfig_t &sConfig, _Out_ std::vector<BYTE> &payload) noexcept
{
    static constexpr USHORT DMX_UNIVERSE_SIZE = 128;
    static constexpr SIZE_T DMX_MAX_FIXTURES = 16;
    static constexpr SIZE_T DMX_FIXTURE_MAX_TYPE_LEN = 32;
    static constexpr SIZE_T DMX_FIXTURE_MAX_CHANNELS_COUNT = 32;
    HRESULT hRes;

    if (sConfig.nVersion != 1 || sConfig.vecOutputs.size() > 2)
    {
        return E_INVALIDARG;
    }

    payload.clear();
    hRes = TranslateToHresult([&]()
    {
        payload.push_back(sConfig.nVersion);
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    hRes = TranslateToHresult([&]()
    {
        payload.push_back(static_cast<BYTE>(sConfig.vecOutputs.size()));
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    for (const LightingOutput_t &sOutput : sConfig.vecOutputs)
    {
        hRes = TranslateToHresult([&]()
        {
            payload.push_back(static_cast<BYTE>(sOutput.eType));
        });
        if (FAILED(hRes))
        {
            return hRes;
        }
        switch (sOutput.eType)
        {
        case LightingTypeRgb5050:
            if (sOutput.nRedGpioPin > 127 || sOutput.nGreenGpioPin > 127 || sOutput.nBlueGpioPin > 127 ||
                sOutput.nRedGpioPin == sOutput.nGreenGpioPin || sOutput.nRedGpioPin == sOutput.nBlueGpioPin ||
                sOutput.nGreenGpioPin == sOutput.nBlueGpioPin)
            {
                return E_INVALIDARG;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.nRedGpioPin);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.nGreenGpioPin);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.nBlueGpioPin);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.bActiveLow ? 1 : 0);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            break;

        case LightingTypeWs281x:
            if (sOutput.nDataGpioPin > 127 || ((sOutput.nMirrorDataGpioPin > 127) && sOutput.nMirrorDataGpioPin != 0xFF) ||
                sOutput.nMirrorDataGpioPin == sOutput.nDataGpioPin || sOutput.nLedCount == 0 || sOutput.nLedCount > 300)
            {
                return E_INVALIDARG;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.nDataGpioPin);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.nMirrorDataGpioPin);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.resize(payload.size() + sizeof(USHORT));
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            writeUint16BE(payload.data() + payload.size() - sizeof(USHORT), sOutput.nLedCount);
            break;

        case LightingTypeDmx:
            if (sOutput.nUniverseSize != DMX_UNIVERSE_SIZE || sOutput.nTxGpioPin > 127 || sOutput.vecFixtures.size() > DMX_MAX_FIXTURES)
            {
                return E_INVALIDARG;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.resize(payload.size() + sizeof(USHORT));
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            writeUint16BE(payload.data() + payload.size() - sizeof(USHORT), sOutput.nUniverseSize);
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(sOutput.nTxGpioPin);
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            hRes = TranslateToHresult([&]()
            {
                payload.push_back(static_cast<BYTE>(sOutput.vecFixtures.size()));
            });
            if (FAILED(hRes))
            {
                return hRes;
            }
            {
                BYTE aUsedChannels[(DMX_UNIVERSE_SIZE + 8) / 8] = {};

                for (const LightingDmxFixture_t &sFixture : sOutput.vecFixtures)
                {
                    if (sFixture.strFixtureType.empty() || sFixture.strFixtureType.size() > DMX_FIXTURE_MAX_TYPE_LEN ||
                        sFixture.strFixtureType.find('\0') != std::string::npos || sFixture.vecColoringEntries.empty() ||
                        sFixture.vecColoringEntries.size() > DMX_FIXTURE_MAX_CHANNELS_COUNT || sFixture.nStartChannel == 0 ||
                        sFixture.nStartChannel > DMX_UNIVERSE_SIZE - sFixture.vecColoringEntries.size() + 1 ||
                        !IsValidUtf8String(sFixture.strFixtureType))
                    {
                        return E_INVALIDARG;
                    }
                    hRes = TranslateToHresult([&]()
                    {
                        payload.insert(payload.end(), sFixture.strFixtureType.begin(), sFixture.strFixtureType.end());
                    });
                    if (FAILED(hRes))
                    {
                        return hRes;
                    }
                    hRes = TranslateToHresult([&]()
                    {
                        payload.push_back(0);
                    });
                    if (FAILED(hRes))
                    {
                        return hRes;
                    }
                    hRes = TranslateToHresult([&]()
                    {
                        payload.resize(payload.size() + sizeof(USHORT));
                    });
                    if (FAILED(hRes))
                    {
                        return hRes;
                    }
                    writeUint16BE(payload.data() + payload.size() - sizeof(USHORT), sFixture.nStartChannel);
                    hRes = TranslateToHresult([&]()
                    {
                        payload.push_back(static_cast<BYTE>(sFixture.vecColoringEntries.size()));
                    });
                    if (FAILED(hRes))
                    {
                        return hRes;
                    }
                    for (SIZE_T i = 0; i < sFixture.vecColoringEntries.size(); i++)
                    {
                        USHORT nMapping, nChannel;

                        nMapping = sFixture.vecColoringEntries[i];
                        nChannel = static_cast<USHORT>(sFixture.nStartChannel + i);
                        if ((!IsValidDmxFixtureChannelMapping(nMapping)) || (aUsedChannels[nChannel >> 3] & (1U << (nChannel & 7))) != 0)
                        {
                            return E_INVALIDARG;
                        }
                        aUsedChannels[nChannel >> 3] |= 1U << (nChannel & 7);
                        hRes = TranslateToHresult([&]()
                        {
                            payload.resize(payload.size() + sizeof(USHORT));
                        });
                        if (FAILED(hRes))
                        {
                            return hRes;
                        }
                        writeUint16BE(payload.data() + payload.size() - sizeof(USHORT), nMapping);
                    }
                }
            }
            break;

        default:
            return E_INVALIDARG;
        }
    }

    return (payload.size() <= MAX_MSG_SIZE) ? S_OK : HRESULT_FROM_WIN32(ERROR_BUFFER_OVERFLOW);
}

HRESULT CAudioLightNodeClient::BuildRawDmxChannelDataPayload(_In_ BYTE byTarget, _In_ USHORT nStartChannel,
                                                             _In_reads_bytes_(nDataLen) LPCVOID lpData, _In_ SIZE_T nDataLen,
                                                             _Out_ std::vector<BYTE> &payload) noexcept
{
    HRESULT hRes;

    if ((byTarget > 1 && byTarget != 0xFF) || (!lpData) || nDataLen == 0 || nDataLen > 128 || nStartChannel == 0 || nStartChannel > 128 ||
        nDataLen > 129 - nStartChannel)
    {
        return E_INVALIDARG;
    }

    hRes = TranslateToHresult([&]()
    {
        payload.resize(1 + (sizeof(USHORT) * 2) + nDataLen);
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    payload[0] = byTarget;
    writeUint16BE(payload.data() + 1, nStartChannel);
    writeUint16BE(payload.data() + 1 + sizeof(USHORT), static_cast<USHORT>(nDataLen));
    memcpy(payload.data() + 1 + (sizeof(USHORT) * 2), lpData, nDataLen);
    return S_OK;
}

HRESULT CAudioLightNodeClient::BuildRawWs281xRgbDataPayload(_In_ BYTE byTarget, _In_ USHORT nFirstLed, _In_ USHORT nLedCount,
                                                            _In_reads_bytes_(nRgbDataLen) LPCVOID lpRgbData, _In_ SIZE_T nRgbDataLen,
                                                            _Out_ std::vector<BYTE> &payload) noexcept
{
    HRESULT hRes;

    if ((byTarget > 1 && byTarget != 0xFF) || (!lpRgbData) || nFirstLed == 0 || nLedCount == 0 || nLedCount > 300 ||
        nRgbDataLen != static_cast<SIZE_T>(nLedCount) * 3)
    {
        return E_INVALIDARG;
    }

    hRes = TranslateToHresult([&]()
    {
        payload.resize(1 + (sizeof(USHORT) * 2) + nRgbDataLen);
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    payload[0] = byTarget;
    writeUint16BE(payload.data() + 1, nFirstLed);
    writeUint16BE(payload.data() + 1 + sizeof(USHORT), nLedCount);
    memcpy(payload.data() + 1 + (sizeof(USHORT) * 2), lpRgbData, nRgbDataLen);
    return S_OK;
}

// -----------------------------------------------------------------------------

static __forceinline USHORT readUint16BE(_In_reads_bytes_(2) const BYTE *p)
{
    return ((USHORT)p[0] << 8) | (USHORT)p[1];
}

static __forceinline VOID writeUint16BE(_Out_writes_bytes_(2) LPBYTE p, _In_ USHORT v)
{
    p[0] = (BYTE)((v >> 8) & 0xFF);
    p[1] = (BYTE)(v & 0xFF);
}

static BOOL IsValidUtf8String(_In_ const std::string &str) noexcept
{
    if (str.empty() || str.size() > static_cast<SIZE_T>(INT_MAX))
    {
        return FALSE;
    }

    return (::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, str.data(), static_cast<int>(str.size()), nullptr, 0) > 0) ? TRUE : FALSE;
}

static BOOL IsValidDmxFixtureChannelMapping(_In_ USHORT nMapping) noexcept
{
    return (nMapping <= 0x00FF || (nMapping >= CAudioLightNodeClient::DmxFixtureChannelMappingDimmer &&
                                   nMapping <= CAudioLightNodeClient::DmxFixtureChannelMappingStrobe))
               ? TRUE
               : FALSE;
}
