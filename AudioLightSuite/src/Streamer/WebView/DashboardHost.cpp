#include "DashboardHost.h"
#include "Audio\AudioSourceController.h"
#include "VisualizationBridge.h"
#include "ThirdParty\nlohmann_json\json.hpp"
#include "Utils\Exception2HR.h"
#include "resource.h"
#include <wrl.h>
#include <wrl/implements.h>
#include <algorithm>
#include <string>

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;
using json = nlohmann::json;

// -----------------------------------------------------------------------------

static json ParseClipboardLighting(_In_ const std::string &strText)
{
    json jLighting = json::parse(strText, nullptr, false);

    // A copied fragment contains object members without the surrounding braces.
    if (jLighting.is_discarded())
    {
        jLighting = json::parse("{" + strText + "}", nullptr, false);
    }
    if (jLighting.is_object() && !jLighting.contains("type"))
    {
        jLighting["type"] = "auto";
    }
    return jLighting;
}

// -----------------------------------------------------------------------------

class CDashboardCommandHost final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDispatch>
{
public:
    explicit CDashboardCommandHost(_In_ std::function<HRESULT(BSTR, BSTR *)> cCommand) : m_cCommand(std::move(cCommand))
    {
    }

    HRESULT STDMETHODCALLTYPE GetTypeInfoCount(_Out_ UINT *lpCount) override
    {
        if (!lpCount)
        {
            return E_POINTER;
        }
        *lpCount = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetTypeInfo(UINT, LCID, ITypeInfo **) override
    {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE GetIDsOfNames(REFIID riid, LPOLESTR *lpszNames, UINT cNames, LCID, DISPID *lpIds) override
    {
        if (riid != IID_NULL)
        {
            return DISP_E_UNKNOWNINTERFACE;
        }
        if (!lpszNames || !lpIds || cNames != 1 || !lpszNames[0])
        {
            return DISP_E_UNKNOWNNAME;
        }
        if (_wcsicmp(lpszNames[0], L"getEffectList") == 0)
        {
            *lpIds = 1;
        }
        else if (_wcsicmp(lpszNames[0], L"request") == 0)
        {
            *lpIds = 2;
        }
        else
        {
            return DISP_E_UNKNOWNNAME;
        }
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Invoke(DISPID id, REFIID riid, LCID, WORD wFlags, DISPPARAMS *lpParams, VARIANT *lpResult, EXCEPINFO *,
                                     UINT *) override
    {
        BSTR bstrResult = nullptr;
        HRESULT hRes;

        if (riid != IID_NULL)
        {
            return DISP_E_UNKNOWNINTERFACE;
        }
        if ((id != 1 && id != 2) || !(wFlags & DISPATCH_METHOD))
        {
            return DISP_E_MEMBERNOTFOUND;
        }
        if (!lpParams || !lpResult || (id == 1 && lpParams->cArgs != 0) || (id == 2 && lpParams->cArgs != 1))
        {
            return DISP_E_BADPARAMCOUNT;
        }
        if (id == 2 && (!lpParams->rgvarg || lpParams->rgvarg[0].vt != VT_BSTR || !lpParams->rgvarg[0].bstrVal))
        {
            return DISP_E_TYPEMISMATCH;
        }
        VariantInit(lpResult);
        hRes = m_cCommand(id == 1 ? nullptr : lpParams->rgvarg[0].bstrVal, &bstrResult);

        if (SUCCEEDED(hRes))
        {
            lpResult->vt = VT_BSTR;
            lpResult->bstrVal = bstrResult;
        }
        return hRes;
    }

private:
    std::function<HRESULT(BSTR, BSTR *)> m_cCommand;
};

// -----------------------------------------------------------------------------

struct CDashboardHost::State : std::enable_shared_from_this<CDashboardHost::State> {
    HWND hParent{ nullptr };
    HINSTANCE hInstance{ nullptr };
    CAudioVisualizationSnapshot *lpSnapshot{ nullptr };
    CAudioSourceController *lpSource{ nullptr };
    std::vector<CAudioSourceController::Source> vecPublishedSources;
    UINT32 ulSourceGeneration{ 0 };
    ErrorCallback cOnError;
    EffectMetadataCallback cEffectMetadata;
    EffectValidationCallback cValidateEffect;
    PreviewBeginCallback cPreviewBegin;
    PreviewConfigureCallback cPreviewConfigure;
    PreviewReadCallback cPreviewRead;
    PreviewEndCallback cPreviewEnd;
    SmallPreviewConfigureCallback cSmallPreviewConfigure;
    SmallPreviewReadCallback cSmallPreviewRead;
    EffectNamesCallback cEffectNames;
    EffectFramesCallback cEffectFrames;
    DeviceFramesCallback cDeviceFrames;
    ProcessorDetailsCallback cProcessorDetails;
    DeviceStateCallback cDeviceState;
    ManualActionCallback cManualAction;
    SelectConfigurationCallback cSelectConfig;
    BOOL bPreviewActive{ FALSE };
    std::string strPreviewLabel;
    ComPtr<ICoreWebView2Environment> spEnvironment;
    ComPtr<ICoreWebView2Controller> spController;
    ComPtr<ICoreWebView2> spWebView;
    ComPtr<IDispatch> spCommandHost;
    CVisualizationBridge cBridge;
    BOOL bNavigationStarted{ FALSE };
    BOOL bFrameServed{ FALSE };
    BOOL bClientReady{ FALSE };
    BOOL bSourcesSent{ FALSE };
    BOOL bMetadataSent{ FALSE };
    BOOL bCloseApproved{ FALSE };
    BOOL bPageReady{ FALSE };
    std::string strPendingError;
#ifdef _DEBUG
    BOOL bBuilderMounted{ FALSE };
    BOOL bTestHostMethod{ FALSE };
    BOOL bDeviceStateSent{ FALSE };
    BOOL bGraphicsAvailable{ FALSE };
    BOOL bFrameOffered{ FALSE };
    BOOL bVisualizationError{ FALSE };
    std::string strVisualizationError;
    BOOL bTestTitleSet{ FALSE };
#endif

    VOID Error(_In_ HRESULT hRes) noexcept
    {
        if (spWebView)
        {
            try
            {
                if (SUCCEEDED(Send({ { "kind", "dashboard-error" },
                                     { "error", "The dashboard could not complete the requested operation." } })))
                {
                    return;
                }
            }
            catch (...)
            {
            }
        }
        if (cOnError)
        {
            (void)TranslateToHresult([&]()
            {
                cOnError(hRes);
            });
        }
    }

    VOID Resize() noexcept
    {
        RECT sRect{};

        if (spController && hParent && GetClientRect(hParent, &sRect))
        {
            spController->put_Bounds(sRect);
        }
    }

    HRESULT Send(_In_ const json &jMessage)
    {
        std::string strUtf8 = jMessage.dump();
        int nLength;

        nLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strUtf8.data(), static_cast<int>(strUtf8.size()), nullptr, 0);
        if (!nLength)
        {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        std::wstring strJsonW(static_cast<SIZE_T>(nLength), L'\0');

        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strUtf8.data(), static_cast<int>(strUtf8.size()), strJsonW.data(), nLength))
        {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        return spWebView->PostWebMessageAsJson(strJsonW.c_str());
    }

    HRESULT CopyText(_In_ const std::string &strText) noexcept
    {
        int nLength;
        int nConverted;
        HGLOBAL hMemory;
        WCHAR *szTextW;
        BOOL bCopied;

        nLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strText.data(), static_cast<int>(strText.size()), nullptr, 0);

        if (!nLength)
        {
            return HRESULT_FROM_WIN32(GetLastError());
        }
        hMemory = GlobalAlloc(GMEM_MOVEABLE, (static_cast<SIZE_T>(nLength) + 1) * sizeof(WCHAR));

        if (!hMemory)
        {
            return E_OUTOFMEMORY;
        }
        szTextW = static_cast<WCHAR *>(GlobalLock(hMemory));

        if (!szTextW)
        {
            GlobalFree(hMemory);
            return E_FAIL;
        }
        nConverted = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strText.data(), static_cast<int>(strText.size()), szTextW,
                                        nLength);

        szTextW[nLength] = L'\0';
        GlobalUnlock(hMemory);
        if (!nConverted || !OpenClipboard(hParent))
        {
            GlobalFree(hMemory);
            return E_FAIL;
        }
        bCopied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, hMemory);

        CloseClipboard();
        if (!bCopied)
        {
            GlobalFree(hMemory);
            return E_FAIL;
        }
        return S_OK;
    }

    HRESULT ReadText(_Out_ std::string &strText)
    {
        HANDLE hMemory;
        SIZE_T nBytes;
        const WCHAR *szTextW;
        std::wstring strCopyW;
        HRESULT hRes = E_INVALIDARG;
        int nLength;

        if (!OpenClipboard(hParent))
        {
            return E_FAIL;
        }
        hMemory = GetClipboardData(CF_UNICODETEXT);
        nBytes = hMemory ? GlobalSize(hMemory) : 0;
        szTextW = hMemory ? static_cast<const WCHAR *>(GlobalLock(hMemory)) : nullptr;
        try
        {
            if (szTextW && nBytes >= sizeof(WCHAR) && nBytes <= 1024 * 1024 * sizeof(WCHAR))
            {
                SIZE_T nLength;

                nLength = wcsnlen_s(szTextW, nBytes / sizeof(WCHAR));
                if (nLength < nBytes / sizeof(WCHAR))
                {
                    strCopyW.assign(szTextW, nLength);
                    hRes = S_OK;
                }
            }
        }
        catch (...)
        {
            if (szTextW)
            {
                GlobalUnlock(hMemory);
            }
            CloseClipboard();
            throw;
        }
        if (szTextW)
        {
            GlobalUnlock(hMemory);
        }
        CloseClipboard();
        if (FAILED(hRes) || strCopyW.empty())
        {
            return E_INVALIDARG;
        }
        nLength = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, strCopyW.data(), static_cast<int>(strCopyW.size()), nullptr, 0,
                                     nullptr, nullptr);

        if (!nLength)
        {
            return E_INVALIDARG;
        }
        strText.resize(nLength);
        return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, strCopyW.data(), static_cast<int>(strCopyW.size()), strText.data(),
                                   nLength, nullptr, nullptr)
                   ? S_OK
                   : E_INVALIDARG;
    }

    VOID SendSources()
    {
        CAudioSourceController::Source sSelected;
        CAudioSourceController::Status eStatus{};
        std::vector<CAudioSourceController::Source> vecSources;
        json jSources = json::array();

        if (!lpSource || FAILED(lpSource->GetSnapshot(vecSources, sSelected, eStatus)))
        {
            return;
        }
        if (sSelected.eKind != CAudioSourceController::Kind::None &&
            std::none_of(vecSources.begin(), vecSources.end(), [&](_In_ const auto &sItem)
        {
            return CAudioSourceController::Equal(sItem, sSelected) != FALSE;
        }))
        {
            vecSources.insert(vecSources.begin(), sSelected);
        }
        if (vecSources.size() > 4096)
        {
            vecSources.resize(4096);
        }
        for (SIZE_T n = 0; n < vecSources.size(); n++)
        {
            const std::wstring &strNameW = vecSources[n].strNameW;
            int nLength;

            nLength = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, strNameW.data(), static_cast<int>(strNameW.size()), nullptr, 0,
                                          nullptr, nullptr);
            std::string strName(static_cast<SIZE_T>((std::max)(nLength, 0)), '\0');

            if (nLength)
            {
                WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, strNameW.data(), static_cast<int>(strNameW.size()), strName.data(),
                                    nLength, nullptr, nullptr);
            }
            jSources.push_back(
                { { "index", n }, { "name", strName }, { "selected", CAudioSourceController::Equal(vecSources[n], sSelected) != FALSE } });
        }
        vecPublishedSources = std::move(vecSources);
        ulSourceGeneration++;
        json jMessage = { { "kind", "audio-sources" },
                          { "generation", ulSourceGeneration },
                          { "status", static_cast<int>(eStatus) },
                          { "sources", std::move(jSources) } };

        bSourcesSent = SUCCEEDED(Send(jMessage));
    }

    VOID Message(_In_ ICoreWebView2WebMessageReceivedEventArgs *lpArgs) noexcept
    {
        LPWSTR szMessageW = nullptr;
        LPWSTR szSourceW = nullptr;
        BOOL bTrusted;

        // Accept commands only from the dashboard document before parsing their contents.
        if (FAILED(lpArgs->get_Source(&szSourceW)) || !szSourceW)
        {
            CoTaskMemFree(szSourceW);
            return;
        }
        bTrusted = wcscmp(szSourceW, L"about:blank") == 0;

        CoTaskMemFree(szSourceW);
        if (!bTrusted)
        {
            return;
        }
        try
        {
            if (FAILED(lpArgs->get_WebMessageAsJson(&szMessageW)) || !szMessageW)
            {
                return;
            }
            std::wstring strMessageW(szMessageW);

            CoTaskMemFree(szMessageW);
            szMessageW = nullptr;
            if (strMessageW.length() > 1024 * 1024)
            {
                return;
            }
            json jMessage = json::parse(strMessageW.begin(), strMessageW.end());

            if (!jMessage.is_object() || !jMessage.contains("command") || !jMessage["command"].is_string())
            {
                return;
            }
            std::string strCommand = jMessage["command"].get<std::string>();
            HRESULT hRes = S_OK;

            if (strCommand == "visualization-ready" && jMessage.value("version", 0) == 8)
            {
                hRes = cBridge.Initialize(spEnvironment.Get(), spWebView.Get());
                bClientReady = SUCCEEDED(hRes);
            }
            else if (strCommand == "visualization-next" && jMessage.contains("acknowledge") && jMessage["acknowledge"].is_boolean())
            {
                CVisualizationBridge::PreviewFrame sPreview;
                CVisualizationBridge::PreviewFrame *lpPreview = nullptr;
                CVisualizationBridge::EffectsFrame sEffects;
                CVisualizationBridge::EffectsFrame *lpEffects = nullptr;
                CVisualizationBridge::DevicesFrame sDevices;
                CVisualizationBridge::DevicesFrame *lpDevices = nullptr;

                if (bPreviewActive && cPreviewRead)
                {
                    std::string strLabel;

                    sPreview.bAvailable = cPreviewRead(sPreview.auColors, strLabel, sPreview.bAudioActive, sPreview.bTemporary);
                    lpPreview = &sPreview;
                    if (cSmallPreviewRead)
                    {
                        std::string strSmall = cSmallPreviewRead();

                        if (!strSmall.empty())
                        {
                            Send({ { "kind", "builder-small-previews" }, { "frames", json::parse(strSmall) } });
                        }
                    }
                    if (strLabel != strPreviewLabel)
                    {
                        strPreviewLabel = strLabel;
                        Send({ { "kind", "builder-preview-label" }, { "label", strLabel } });
                    }
                }
                if (cEffectFrames)
                {
                    sEffects.ulCount = static_cast<UINT32>((std::min)(
                        cEffectFrames(&sEffects.auColors[0][0], sEffects.auValid, CVisualizationBridge::MAX_EFFECT_PREVIEWS),
                        CVisualizationBridge::MAX_EFFECT_PREVIEWS));
                    lpEffects = &sEffects;
                    if (cProcessorDetails)
                    {
                        cProcessorDetails(&sEffects.afProcessorDetails[0][0], sEffects.auProcessorValid, sEffects.ullTrebleSample);
                    }
                }
                if (cDeviceFrames)
                {
                    sDevices.ulCount = static_cast<UINT32>((std::min)(
                        cDeviceFrames(&sDevices.auColors[0][0], sDevices.auValid, CVisualizationBridge::MAX_DEVICE_PREVIEWS),
                        CVisualizationBridge::MAX_DEVICE_PREVIEWS));
                    lpDevices = &sDevices;
                }
                hRes =
                    cBridge.RequestFrame(*lpSnapshot, jMessage["acknowledge"].get<bool>() ? TRUE : FALSE, lpPreview, lpEffects, lpDevices);
#ifdef _DEBUG
                bFrameOffered = SUCCEEDED(hRes);
#endif
            }
            else if (strCommand == "visualization-consumed")
            {
                bFrameServed = TRUE;
            }
            else if (strCommand == "window-close-confirmed")
            {
                bCloseApproved = TRUE;
                PostMessageW(hParent, WM_CLOSE, 0, 0);
            }
            else if (strCommand == "audio-sources")
            {
                SendSources();
            }
            else if (strCommand == "device-state" && cDeviceState)
            {
                bPageReady = TRUE;
                json jState = json::parse(cDeviceState());

                if (jState.is_object())
                {
                    hRes = Send({ { "kind", "device-state" }, { "state", std::move(jState) } });
#ifdef _DEBUG
                    bDeviceStateSent = SUCCEEDED(hRes);
#endif
                }
                if (!strPendingError.empty())
                {
                    Send({ { "kind", "dashboard-error" }, { "error", strPendingError } });
                    strPendingError.clear();
                }
            }
            else if (strCommand == "builder-preview" && bPreviewActive && cPreviewConfigure && jMessage.contains("lighting") &&
                     jMessage["lighting"].is_object() && jMessage.contains("selected") && jMessage["selected"].is_number_unsigned())
            {
                std::string strReason;
                HRESULT hrPreview;

                hrPreview = cPreviewConfigure(jMessage["lighting"].dump(), jMessage["selected"].get<SIZE_T>(),
                                              jMessage.value("playlist", false) ? TRUE : FALSE, strReason);
                if (FAILED(hrPreview))
                {
                    if (strReason.empty())
                    {
                        strReason = "Unable to configure the effect preview.";
                    }
                    Send({ { "kind", "builder-error" }, { "error", strReason } });
                }
            }
            else if (strCommand == "builder-close" && bPreviewActive)
            {
                if (cPreviewEnd)
                {
                    cPreviewEnd();
                }
                bPreviewActive = FALSE;
                strPreviewLabel.clear();
            }
            else if (strCommand == "builder-small-previews" && bPreviewActive && cSmallPreviewConfigure && jMessage.contains("items") &&
                     jMessage["items"].is_array())
            {
                (void)cSmallPreviewConfigure(jMessage["items"].dump());
            }
#ifdef _DEBUG
            else if (strCommand == "test-builder-mounted")
            {
                bBuilderMounted = TRUE;
            }
            else if (strCommand == "test-host-method")
            {
                bTestHostMethod = TRUE;
            }
            else if (strCommand == "graphics-status" && jMessage.contains("available") && jMessage["available"].is_boolean())
            {
                bGraphicsAvailable = jMessage["available"].get<bool>() ? TRUE : FALSE;
            }
            else if (strCommand == "visualization-error")
            {
                bVisualizationError = TRUE;
                strVisualizationError = jMessage.value("error", std::string{});
            }
#endif
#ifdef _DEBUG
            if (!bTestTitleSet && bFrameServed && bSourcesSent && bDeviceStateSent && bGraphicsAvailable)
            {
                WCHAR szTestW[2]{};

                if (GetEnvironmentVariableW(L"AUDIOLIGHT_WEB_WINDOW", szTestW, _countof(szTestW)) == 1 && szTestW[0] == L'1')
                {
                    SetWindowTextW(hParent, L"Audio Light Streamer - Dashboard Test Ready");
                    bTestTitleSet = TRUE;
                }
            }
#endif
            if (FAILED(hRes))
            {
                Error(hRes);
            }
        }
        catch (...)
        {
            if (szMessageW)
            {
                CoTaskMemFree(szMessageW);
            }
        }
    }

    HRESULT LoadDocument() noexcept
    {
        return TranslateToHresult([&]()
        {
            HRSRC hResource;
            HGLOBAL hData;
            const char *lpData;
            DWORD dwLength;
            int nLength;
            SIZE_T nHead;
            HRESULT hRes;

            hResource = FindResourceW(hInstance, MAKEINTRESOURCEW(IDR_STREAMER_FRONTEND), RT_RCDATA);
            if (!hResource)
            {
                throw HRESULT_FROM_WIN32(GetLastError());
            }
            hData = LoadResource(hInstance, hResource);
            lpData = static_cast<const char *>(LockResource(hData));
            dwLength = SizeofResource(hInstance, hResource);

            if (!lpData || !dwLength || dwLength > 2 * 1024 * 1024)
            {
                throw E_FAIL;
            }
            nLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, lpData, dwLength, nullptr, 0);

            if (!nLength)
            {
                throw HRESULT_FROM_WIN32(GetLastError());
            }
            std::wstring strDocument(static_cast<SIZE_T>(nLength), L'\0');

            if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, lpData, dwLength, strDocument.data(), nLength))
            {
                throw HRESULT_FROM_WIN32(GetLastError());
            }
            nHead = strDocument.find(L"<head>");

            if (nHead == std::wstring::npos)
            {
                throw E_FAIL;
            }
            strDocument.insert(nHead + 6, L"<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
                                          L"script-src 'unsafe-inline'; style-src 'unsafe-inline'; img-src data:; font-src data:\">");
            hRes = spWebView->NavigateToString(strDocument.c_str());

            if (FAILED(hRes))
            {
                throw hRes;
            }
        });
    }

    VOID ControllerReady(_In_ HRESULT hRes, _In_opt_ ICoreWebView2Controller *lpController) noexcept
    {
        if (FAILED(hRes) || !lpController)
        {
            Error(FAILED(hRes) ? hRes : E_FAIL);
            return;
        }
        spController = lpController;
        hRes = lpController->get_CoreWebView2(&spWebView);
        if (FAILED(hRes) || !spWebView)
        {
            Error(FAILED(hRes) ? hRes : E_FAIL);
            return;
        }
        ComPtr<ICoreWebView2Settings> spSettings;

        hRes = spWebView->get_Settings(&spSettings);
        if (SUCCEEDED(hRes) && spSettings)
        {
            hRes = spSettings->put_AreHostObjectsAllowed(TRUE);
            spSettings->put_AreDefaultContextMenusEnabled(FALSE);
            if (SUCCEEDED(hRes))
            {
#ifdef _DEBUG
                hRes = spSettings->put_AreDevToolsEnabled(TRUE);
#else
                hRes = spSettings->put_AreDevToolsEnabled(FALSE);
#endif
            }
        }
        else if (SUCCEEDED(hRes))
        {
            hRes = E_UNEXPECTED;
        }
        if (FAILED(hRes))
        {
            Error(hRes);
            return;
        }
        std::weak_ptr<State> wpState = shared_from_this();

        spCommandHost = Microsoft::WRL::Make<CDashboardCommandHost>([wpState](_In_opt_ BSTR bstrRequest, _Out_ BSTR *lpResult) -> HRESULT
        {
            std::shared_ptr<State> spState = wpState.lock();

            if (!spState || !lpResult || (!bstrRequest && !spState->cEffectNames))
            {
                return E_UNEXPECTED;
            }
            return TranslateToHresult([&]()
            {
                json jResult;

                if (!bstrRequest)
                {
                    std::vector<std::string> vecNames = spState->cEffectNames();

                    if (vecNames.size() > CVisualizationBridge::MAX_EFFECT_PREVIEWS)
                    {
                        vecNames.resize(CVisualizationBridge::MAX_EFFECT_PREVIEWS);
                    }
                    jResult = std::move(vecNames);
                }
                else
                {
                    UINT uLength;

                    // Bound the host request before parsing its JSON payload.
                    uLength = SysStringLen(bstrRequest);
                    if (uLength > 1024 * 1024)
                    {
                        throw E_INVALIDARG;
                    }
                    json jCommand = json::parse(bstrRequest, bstrRequest + uLength);

                    if (!jCommand.is_object() || !jCommand.contains("command") || !jCommand["command"].is_string())
                    {
                        throw E_INVALIDARG;
                    }
                    std::string strCommand = jCommand["command"].get<std::string>();

                    jResult = { { "ok", false }, { "error", "Unable to complete the requested operation." } };
                    if (strCommand == "select-configuration" && spState->cSelectConfig)
                    {
                        std::string strError = spState->cSelectConfig();

                        jResult = { { "ok", strError.empty() }, { "error", strError } };
                    }
                    else if (strCommand == "effect-metadata" && spState->cEffectMetadata)
                    {
                        json jMetadata = json::parse(spState->cEffectMetadata());

                        if (jMetadata.is_object())
                        {
                            jResult = { { "ok", true }, { "value", std::move(jMetadata) } };
                        }
                    }
                    else if (strCommand == "builder-metadata" && spState->cEffectMetadata && spState->cPreviewBegin &&
                             !spState->bPreviewActive)
                    {
                        json jMetadata = json::parse(spState->cEffectMetadata());

                        if (jMetadata.is_object() && SUCCEEDED(spState->cPreviewBegin()))
                        {
                            spState->bPreviewActive = TRUE;
                            spState->bMetadataSent = TRUE;
                            jResult = { { "ok", true }, { "value", std::move(jMetadata) } };
                        }
                        else
                        {
                            jResult["error"] = "Unable to start the effect preview.";
                        }
                    }
                    else if (strCommand == "builder-copy" && spState->cValidateEffect && jCommand.contains("jsonText") &&
                             jCommand["jsonText"].is_string())
                    {
                        std::string strReason;
                        std::string strText = jCommand["jsonText"].get<std::string>();
                        BOOL bValid, bCopied;

                        bValid = FALSE;
                        if (strText.size() <= 1024 * 1024)
                        {
                            json jLighting = ParseClipboardLighting(strText);

                            bValid = jLighting.is_object() && spState->cValidateEffect(jLighting.dump(), strReason);
                        }
                        bCopied = bValid && SUCCEEDED(spState->CopyText(strText));
                        jResult = { { "ok", bCopied != FALSE },
                                    { "error", strReason.empty() ? "Unable to write to the clipboard." : strReason } };
                    }
                    else if (strCommand == "builder-paste" && spState->cValidateEffect)
                    {
                        std::string strText, strReason;
                        HRESULT hrRead;

                        hrRead = spState->ReadText(strText);
                        json jLighting = SUCCEEDED(hrRead) ? ParseClipboardLighting(strText) : json();

                        if (jLighting.is_object() && spState->cValidateEffect(jLighting.dump(), strReason))
                        {
                            jResult = { { "ok", true }, { "value", std::move(jLighting) } };
                        }
                        else
                        {
                            jResult["error"] = strReason.empty() ? "The clipboard does not contain a valid lighting object." : strReason;
                        }
                    }
                    else if (strCommand == "select-audio-source" && spState->lpSource && jCommand.contains("generation") &&
                             jCommand["generation"].is_number_unsigned() && jCommand.contains("index") &&
                             jCommand["index"].is_number_integer())
                    {
                        UINT64 ullGeneration;
                        INT64 iIndex;
                        HRESULT hrSelect = E_INVALIDARG;

                        ullGeneration = jCommand["generation"].get<UINT64>();
                        iIndex = jCommand["index"].get<INT64>();
                        if (ullGeneration == spState->ulSourceGeneration && iIndex == -1)
                        {
                            hrSelect = spState->lpSource->Select({});
                        }
                        else if (ullGeneration == spState->ulSourceGeneration && iIndex >= 0 &&
                                 static_cast<UINT64>(iIndex) < spState->vecPublishedSources.size())
                        {
                            std::vector<CAudioSourceController::Source> vecCurrent;
                            CAudioSourceController::Source sSelected;
                            CAudioSourceController::Status eStatus{};
                            HRESULT hrSnapshot;

                            hrSnapshot = spState->lpSource->GetSnapshot(vecCurrent, sSelected, eStatus);
                            const CAudioSourceController::Source &sRequested = spState->vecPublishedSources[static_cast<SIZE_T>(iIndex)];

                            // Recheck the published choice against the current source snapshot.
                            if (SUCCEEDED(hrSnapshot) && std::any_of(vecCurrent.begin(), vecCurrent.end(), [&](_In_ const auto &sItem)
                            {
                                return CAudioSourceController::Equal(sItem, sRequested) != FALSE;
                            }))
                            {
                                hrSelect = spState->lpSource->Select(sRequested);
                            }
                        }
                        spState->SendSources();
                        jResult = { { "ok", SUCCEEDED(hrSelect) }, { "error", "Unable to select the audio source." } };
                    }
                    else if (strCommand == "manual-action" && spState->cManualAction && jCommand.contains("generation") &&
                             jCommand["generation"].is_string() && jCommand.contains("targets") && jCommand["targets"].is_array() &&
                             jCommand["targets"].size() <= 256 && jCommand.contains("action") && jCommand["action"].is_string())
                    {
                        std::string strGeneration = jCommand["generation"].get<std::string>();
                        std::string strAction = jCommand["action"].get<std::string>();
                        std::vector<SIZE_T> vecTargets;
                        BYTE auColor[3]{};
                        BOOL bValid =
                            !strGeneration.empty() && strGeneration.size() <= 20 &&
                            (strAction == "color" || strAction == "brighter" || strAction == "darker" || strAction == "automatic");

                        for (const json &jTarget : jCommand["targets"])
                        {
                            if (!jTarget.is_number_unsigned() || jTarget.get<UINT64>() > 4095)
                            {
                                bValid = FALSE;
                                break;
                            }
                            vecTargets.push_back(jTarget.get<SIZE_T>());
                        }
                        if (strAction == "color")
                        {
                            if (!jCommand.contains("color") || !jCommand["color"].is_array() || jCommand["color"].size() != 3)
                            {
                                bValid = FALSE;
                            }
                            else
                            {
                                for (SIZE_T n = 0; n < 3; n++)
                                {
                                    if (!jCommand["color"][n].is_number_unsigned() || jCommand["color"][n].get<UINT64>() > 255)
                                    {
                                        bValid = FALSE;
                                        break;
                                    }
                                    auColor[n] = jCommand["color"][n].get<BYTE>();
                                }
                            }
                        }
                        HRESULT hrAction =
                            bValid ? spState->cManualAction(strGeneration, vecTargets, strAction, auColor[0], auColor[1], auColor[2])
                                   : E_INVALIDARG;

                        jResult = { { "ok", SUCCEEDED(hrAction) },
                                    { "error", "Unable to apply the manual lighting action. Refresh the device list and try again." } };
                    }
                }
                std::string strJson = jResult.dump();
                int nLength =
                    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strJson.data(), static_cast<int>(strJson.size()), nullptr, 0);

                if (!nLength)
                {
                    throw E_FAIL;
                }
                BSTR bstrJson = SysAllocStringLen(nullptr, nLength);

                if (!bstrJson)
                {
                    throw E_OUTOFMEMORY;
                }
                if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, strJson.data(), static_cast<int>(strJson.size()), bstrJson,
                                         nLength))
                {
                    SysFreeString(bstrJson);
                    throw E_FAIL;
                }
                *lpResult = bstrJson;
            });
        });
        if (!spCommandHost)
        {
            Error(E_OUTOFMEMORY);
            return;
        }
        VARIANT sHost{};

        sHost.vt = VT_DISPATCH;
        sHost.pdispVal = spCommandHost.Get();
        hRes = spWebView->AddHostObjectToScript(L"dashboard", &sHost);
        if (FAILED(hRes))
        {
            Error(hRes);
            return;
        }
        EventRegistrationToken sToken{};

        hRes = spWebView->add_WebMessageReceived(
            Callback<ICoreWebView2WebMessageReceivedEventHandler>([wpState](_In_ ICoreWebView2 *,
                                                                            _In_ ICoreWebView2WebMessageReceivedEventArgs *lpArgs)
                -> HRESULT
        {
            if (std::shared_ptr<State> spState = wpState.lock())
            {
                spState->Message(lpArgs);
            }
            return S_OK;
        }).Get(),
            &sToken);
        if (SUCCEEDED(hRes))
        {
            hRes = spWebView->add_NavigationStarting(
                Callback<ICoreWebView2NavigationStartingEventHandler>([wpState](_In_ ICoreWebView2 *,
                                                                                _In_ ICoreWebView2NavigationStartingEventArgs *lpArgs)
                    -> HRESULT
            {
                std::shared_ptr<State> spState = wpState.lock();
                LPWSTR szUriW = nullptr;
                BOOL bAllow = FALSE;

                if (spState && SUCCEEDED(lpArgs->get_Uri(&szUriW)) && szUriW && !spState->bNavigationStarted &&
                    wcsncmp(szUriW, L"data:text/html", 14) == 0)
                {
                    spState->bNavigationStarted = TRUE;
                    bAllow = TRUE;
                }
                CoTaskMemFree(szUriW);
                lpArgs->put_Cancel(!bAllow);
                return S_OK;
            }).Get(),
                &sToken);
        }
        if (SUCCEEDED(hRes))
        {
            hRes = spWebView->add_NewWindowRequested(
                Callback<ICoreWebView2NewWindowRequestedEventHandler>([](_In_ ICoreWebView2 *,
                                                                         _In_ ICoreWebView2NewWindowRequestedEventArgs *lpArgs) -> HRESULT
            {
                return lpArgs->put_Handled(TRUE);
            }).Get(),
                &sToken);
        }
        Resize();
        if (SUCCEEDED(hRes))
        {
            hRes = LoadDocument();
        }
        if (FAILED(hRes))
        {
            Error(hRes);
        }
    }
};

// -----------------------------------------------------------------------------

CDashboardHost::~CDashboardHost() noexcept
{
    Stop();
}

HRESULT CDashboardHost::Start(_In_ HWND hParent, _In_ HINSTANCE hInstance, _Inout_ CAudioVisualizationSnapshot &cSnapshot,
                              _In_ ErrorCallback cOnError, _In_opt_ CAudioSourceController *lpSource,
                              _In_ EffectMetadataCallback cEffectMetadata, _In_ EffectValidationCallback cValidateEffect) noexcept
{
    HRESULT hRes;
    std::weak_ptr<State> wpState;
    WCHAR szLocalAppDataW[MAX_PATH]{};
    std::wstring strDataFolderW;

    Stop();
    if (!hParent || !hInstance)
    {
        return E_INVALIDARG;
    }
    hRes = TranslateToHresult([&]()
    {
        m_spState = std::make_shared<State>();
        m_spState->hParent = hParent;
        m_spState->hInstance = hInstance;
        m_spState->lpSnapshot = &cSnapshot;
        m_spState->lpSource = lpSource;
        m_spState->cEffectMetadata = std::move(cEffectMetadata);
        m_spState->cValidateEffect = std::move(cValidateEffect);
        m_spState->cOnError = std::move(cOnError);
    });
    if (FAILED(hRes))
    {
        return hRes;
    }
    wpState = m_spState;
    hRes = TranslateToHresult([&]()
    {
        DWORD dwLength;

        dwLength = GetEnvironmentVariableW(L"LOCALAPPDATA", szLocalAppDataW, _countof(szLocalAppDataW));
        if (dwLength && dwLength < _countof(szLocalAppDataW))
        {
            strDataFolderW = std::wstring(szLocalAppDataW) + L"\\AudioLightSuite\\WebView2";
        }
    });
    if (FAILED(hRes))
    {
        Stop();
        return hRes;
    }
    hRes = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, strDataFolderW.empty() ? nullptr : strDataFolderW.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([wpState](_In_ HRESULT hResult,
                                                                                       _In_opt_ ICoreWebView2Environment *lpEnvironment)
            -> HRESULT
    {
        std::shared_ptr<State> spState = wpState.lock();

        if (!spState)
        {
            return S_OK;
        }
        if (FAILED(hResult) || !lpEnvironment)
        {
            spState->Error(FAILED(hResult) ? hResult : E_FAIL);
            return S_OK;
        }
        spState->spEnvironment = lpEnvironment;
        hResult = lpEnvironment->CreateCoreWebView2Controller(
            spState->hParent,
            Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>([wpState](_In_ HRESULT hResult,
                                                                                          _In_opt_ ICoreWebView2Controller *lpController)
                -> HRESULT
        {
            if (std::shared_ptr<State> spState = wpState.lock())
            {
                spState->ControllerReady(hResult, lpController);
            }
            return S_OK;
        }).Get());
        if (FAILED(hResult))
        {
            spState->Error(hResult);
        }
        return S_OK;
    }).Get());
    if (FAILED(hRes))
    {
        Stop();
    }
    return hRes;
}

VOID CDashboardHost::ReportError(_In_ const std::string &strError) noexcept
{
    if (!m_spState || strError.empty())
    {
        return;
    }
    try
    {
        if (m_spState->bPageReady)
        {
            m_spState->Send({ { "kind", "dashboard-error" }, { "error", strError } });
        }
        else
        {
            m_spState->strPendingError = strError;
        }
    }
    catch (...)
    {
    }
}

VOID CDashboardHost::ConfigurationFinished(_In_ const std::string &strError) noexcept
{
    if (m_spState && m_spState->spWebView)
    {
        try
        {
            m_spState->Send({ { "kind", "configuration-finished" }, { "error", strError } });
        }
        catch (...)
        {
        }
    }
}

BOOL CDashboardHost::RequestClose() noexcept
{
    if (!m_spState || !m_spState->spWebView || !m_spState->bPageReady || m_spState->bCloseApproved)
    {
        return TRUE;
    }
    try
    {
        return FAILED(m_spState->Send({ { "kind", "window-close-requested" } })) ? TRUE : FALSE;
    }
    catch (...)
    {
        return TRUE;
    }
}

VOID CDashboardHost::Resize() noexcept
{
    if (m_spState)
    {
        m_spState->Resize();
    }
}

VOID CDashboardHost::SetPreviewCallbacks(_In_ PreviewBeginCallback cBegin, _In_ PreviewConfigureCallback cConfigure,
                                         _In_ PreviewReadCallback cRead, _In_ PreviewEndCallback cEnd) noexcept
{
    if (m_spState)
    {
        m_spState->cPreviewBegin = std::move(cBegin);
        m_spState->cPreviewConfigure = std::move(cConfigure);
        m_spState->cPreviewRead = std::move(cRead);
        m_spState->cPreviewEnd = std::move(cEnd);
    }
}

VOID CDashboardHost::SetSmallPreviewCallbacks(_In_ SmallPreviewConfigureCallback cConfigure, _In_ SmallPreviewReadCallback cRead) noexcept
{
    if (m_spState)
    {
        m_spState->cSmallPreviewConfigure = std::move(cConfigure);
        m_spState->cSmallPreviewRead = std::move(cRead);
    }
}

VOID CDashboardHost::SetEffectCallbacks(_In_ EffectNamesCallback cNames, _In_ EffectFramesCallback cFrames) noexcept
{
    if (m_spState)
    {
        m_spState->cEffectNames = std::move(cNames);
        m_spState->cEffectFrames = std::move(cFrames);
    }
}

VOID CDashboardHost::SetDeviceFramesCallback(_In_ DeviceFramesCallback cFrames) noexcept
{
    if (m_spState)
    {
        m_spState->cDeviceFrames = std::move(cFrames);
    }
}

VOID CDashboardHost::SetProcessorDetailsCallback(_In_ ProcessorDetailsCallback cDetails) noexcept
{
    if (m_spState)
    {
        m_spState->cProcessorDetails = std::move(cDetails);
    }
}

VOID CDashboardHost::SetDashboardCallbacks(_In_ DeviceStateCallback cDevices, _In_ ManualActionCallback cManual,
                                           _In_ SelectConfigurationCallback cSelectConfig) noexcept
{
    if (m_spState)
    {
        m_spState->cDeviceState = std::move(cDevices);
        m_spState->cManualAction = std::move(cManual);
        m_spState->cSelectConfig = std::move(cSelectConfig);
    }
}

BOOL CDashboardHost::HasVisualizationFrame() const noexcept
{
    return m_spState && m_spState->bFrameServed;
}

BOOL CDashboardHost::HasVisualizationClient() const noexcept
{
    return m_spState && m_spState->bClientReady;
}

BOOL CDashboardHost::HasAudioSources() const noexcept
{
    return m_spState && m_spState->bSourcesSent;
}

#ifdef _DEBUG
HRESULT CDashboardHost::ExecuteTestScript(_In_z_ LPCWSTR szScriptW) noexcept
{
    return (m_spState && m_spState->spWebView) ? m_spState->spWebView->ExecuteScript(szScriptW, nullptr) : E_UNEXPECTED;
}

BOOL CDashboardHost::HasBuilderMetadata() const noexcept
{
    return m_spState && m_spState->bMetadataSent;
}

BOOL CDashboardHost::HasBuilderMounted() const noexcept
{
    return m_spState && m_spState->bBuilderMounted;
}

BOOL CDashboardHost::HasTestHostMethod() const noexcept
{
    return m_spState && m_spState->bTestHostMethod;
}

BOOL CDashboardHost::HasDeviceState() const noexcept
{
    return m_spState && m_spState->bDeviceStateSent;
}

BOOL CDashboardHost::HasGraphics() const noexcept
{
    return m_spState && m_spState->bGraphicsAvailable;
}

BOOL CDashboardHost::HasOfferedFrame() const noexcept
{
    return m_spState && m_spState->bFrameOffered;
}

BOOL CDashboardHost::HasVisualizationError() const noexcept
{
    return m_spState && m_spState->bVisualizationError;
}

LPCSTR CDashboardHost::GetVisualizationError() const noexcept
{
    return m_spState ? m_spState->strVisualizationError.c_str() : "";
}
#endif

VOID CDashboardHost::Stop() noexcept
{
    if (m_spState)
    {
        if (m_spState->bPreviewActive && m_spState->cPreviewEnd)
        {
            m_spState->cPreviewEnd();
            m_spState->bPreviewActive = FALSE;
        }
        m_spState->cBridge.Finalize();
        if (m_spState->spController)
        {
            m_spState->spController->Close();
        }
        m_spState.reset();
    }
}
