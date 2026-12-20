#include "AudioCapture.h"
#include "Utils\MathHelpers.h"
#include "Utils\Exception2HR.h"
#include "Utils\Timer.h"
#include "Utils\ComStart.h"
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <audioclientactivationparams.h>
#include <new>
#include <algorithm>

#pragma comment(lib, "mmdevapi.lib")

#define MILLISECONDS_TO_100NANOSECONDS(durationMs) ((durationMs) * 1000 * 10)

// -----------------------------------------------------------------------------

static const REFERENCE_TIME hnsRequestedBufferDuration = MILLISECONDS_TO_100NANOSECONDS(100); // 100ms
static const DWORD adwCaptureSampleRates[] = { 48000, 44100, 32000, 24000, 22050 };

// -----------------------------------------------------------------------------

static HRESULT ActivateInputAudioEndpointById(_In_z_ LPCWSTR szEndpointIdW, _Out_ IAudioClient **lplpAudioClient) noexcept;
static HRESULT ActivateDefaultOutputMixerAudioEndpoint(_Out_ IAudioClient **lplpAudioClient) noexcept;
static HRESULT ActivateProcessOutputMixerAudioEndpoint(_In_ DWORD dwPid, _In_opt_ HANDLE hAbortEvent,
                                                       _Out_ IAudioClient **lplpAudioClient) noexcept;
static HRESULT GetActiveInputAudioEndpoints(_Out_ CComPtr<IMMDeviceEnumerator> &devNum,
                                            _Out_ CComPtr<IMMDeviceCollection> &inputDevices) noexcept;
static HRESULT GetAudioEndpointFriendlyName(_In_ IMMDevice *lpDevice, _Out_ std::wstring &strFriendlyNameW) noexcept;
static HRESULT GetAudioEndpointId(_In_ IMMDevice *lpDevice, _Out_ std::wstring &strIdW) noexcept;

// -----------------------------------------------------------------------------

class CCActivateAudioInterfaceAsyncCallback : public IActivateAudioInterfaceCompletionHandler
{
public:
    CCActivateAudioInterfaceAsyncCallback() noexcept = default;
    CCActivateAudioInterfaceAsyncCallback(_In_ const CCActivateAudioInterfaceAsyncCallback &) = delete;
    CCActivateAudioInterfaceAsyncCallback(_Inout_ CCActivateAudioInterfaceAsyncCallback &&) = delete;
    ~CCActivateAudioInterfaceAsyncCallback() noexcept;

    CCActivateAudioInterfaceAsyncCallback &operator=(_In_ const CCActivateAudioInterfaceAsyncCallback &) = delete;
    CCActivateAudioInterfaceAsyncCallback &operator=(_Inout_ CCActivateAudioInterfaceAsyncCallback &&) = delete;

    HRESULT Init() noexcept;

    HRESULT Wait(_In_opt_ HANDLE hAbortEvent) noexcept;

    IAudioClient *GetAudioClient() const noexcept;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(_In_ const IID &riid, _Out_ void **ppvObject) noexcept;
    ULONG STDMETHODCALLTYPE AddRef() noexcept;
    ULONG STDMETHODCALLTYPE Release() noexcept;

    // IActivateAudioInterfaceCompletionHandler
    HRESULT STDMETHODCALLTYPE ActivateCompleted(_In_ IActivateAudioInterfaceAsyncOperation *lpActivateOperation) noexcept;

protected:
    HANDLE m_hCompletedEvent{ nullptr };
    HRESULT m_hrActivate{ E_FAIL };
    IAudioClient *m_lpAudioClient{ nullptr };
    LONG m_lRefs{ 1 };
};

// -----------------------------------------------------------------------------

CAudioCapture::~CAudioCapture() noexcept
{
    // Reset any prior endpoint before constructing a new capture pipeline.
    Finalize();
}

HRESULT CAudioCapture::Initialize(_In_ Config &cConfig) noexcept
{
    WAVEFORMATEX *lpClosestMatch = nullptr;
    BOOL bProcessLoopback;
    BOOL bFormatSelected = FALSE;
    HRESULT hRes;

    bProcessLoopback = (cConfig.bInputCapture == FALSE && cConfig.dwPid != 0);
    Finalize();

    if (!(cConfig.OnAudioDataCallback && cConfig.OnErrorCallback))
    {
        return E_INVALIDARG;
    }

    hRes = TranslateToHresult([&]()
    {
        m_OnAudioDataCallback = cConfig.OnAudioDataCallback;
        m_OnErrorCallback = cConfig.OnErrorCallback;
    });
    if (FAILED(hRes))
    {
        Finalize();
        return hRes;
    }

    // Select the requested input, default output mix, or process loopback endpoint.
    if (cConfig.bInputCapture != FALSE)
    {
        hRes = ActivateInputAudioEndpointById(cConfig.szInputEndpointIdW, &m_cAudioClient);
    }
    else if (cConfig.dwPid == 0)
    {
        hRes = ActivateDefaultOutputMixerAudioEndpoint(&m_cAudioClient);
    }
    else
    {
        hRes = ActivateProcessOutputMixerAudioEndpoint(cConfig.dwPid, cConfig.hAbortEvent, &m_cAudioClient);
    }
    if (FAILED(hRes))
    {
        goto done;
    }

    // Prefer the highest sample rate, then stereo and 32-bit float, 24-bit PCM, or 16-bit PCM.
    for (DWORD dwSampleRate : adwCaptureSampleRates)
    {
        for (ULONG i = 0; i < 6; i++)
        {
            memset(&m_sWaveFormatExt, 0, sizeof(m_sWaveFormatExt));
            m_sWaveFormatExt.Format.nSamplesPerSec = dwSampleRate;
            m_sWaveFormatExt.Format.wBitsPerSample = 32 - 8 * (i % 3);
            m_sWaveFormatExt.Format.nChannels = (i < 3) ? 2 : 1;
            m_sWaveFormatExt.Format.nBlockAlign = (m_sWaveFormatExt.Format.wBitsPerSample >> 3) * m_sWaveFormatExt.Format.nChannels;
            m_sWaveFormatExt.Format.nAvgBytesPerSec = m_sWaveFormatExt.Format.nSamplesPerSec * m_sWaveFormatExt.Format.nBlockAlign;
            m_sWaveFormatExt.Samples.wValidBitsPerSample = m_sWaveFormatExt.Format.wBitsPerSample;
            if (m_sWaveFormatExt.Format.wBitsPerSample == 32)
            {
                m_sWaveFormatExt.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
                m_sWaveFormatExt.Format.cbSize = sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX);
                m_sWaveFormatExt.dwChannelMask =
                    m_sWaveFormatExt.Format.nChannels == 1 ? SPEAKER_FRONT_CENTER : SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
                memcpy(&m_sWaveFormatExt.SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, sizeof(GUID));
            }
            else
            {
                m_sWaveFormatExt.Format.wFormatTag = WAVE_FORMAT_PCM;
            }

            if (bProcessLoopback)
            {
                // The process-loopback virtual client does not implement IsFormatSupported.
                hRes = m_cAudioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, hnsRequestedBufferDuration, 0,
                                                  &m_sWaveFormatExt.Format, nullptr);
                if (SUCCEEDED(hRes))
                {
                    bFormatSelected = TRUE;
                    break;
                }
                if (hRes != AUDCLNT_E_UNSUPPORTED_FORMAT)
                {
                    goto done;
                }
                m_cAudioClient.Release();
                hRes = ActivateProcessOutputMixerAudioEndpoint(cConfig.dwPid, cConfig.hAbortEvent, &m_cAudioClient);
                if (FAILED(hRes))
                {
                    goto done;
                }
            }
            else
            {
                hRes = m_cAudioClient->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &m_sWaveFormatExt.Format, &lpClosestMatch);
                ::CoTaskMemFree(lpClosestMatch);
                lpClosestMatch = nullptr;
                if (hRes == S_OK)
                {
                    bFormatSelected = TRUE;
                    break;
                }
                if (FAILED(hRes) && hRes != AUDCLNT_E_UNSUPPORTED_FORMAT)
                {
                    goto done;
                }
            }
        }
        if (bFormatSelected)
        {
            break;
        }
    }
    if (!bFormatSelected)
    {
        hRes = AUDCLNT_E_UNSUPPORTED_FORMAT;
        goto done;
    }
    if (!bProcessLoopback)
    {
        hRes = m_cAudioClient->Initialize(AUDCLNT_SHAREMODE_SHARED, (cConfig.bInputCapture != FALSE) ? 0 : AUDCLNT_STREAMFLAGS_LOOPBACK,
                                          hnsRequestedBufferDuration, 0, &m_sWaveFormatExt.Format, nullptr);
    }
    if (FAILED(hRes))
    {
        goto done;
    }

    // Reserve one normalized sample buffer for the capture thread.
    hRes = TranslateToHresult([&]()
    {
        m_vecFramesBuffer.resize((size_t)ulMaxChunkFrames);
        m_vecResampledBuffer.resize((static_cast<size_t>(ulMaxChunkFrames) * 48000 + m_sWaveFormatExt.Format.nSamplesPerSec - 1) /
                                        m_sWaveFormatExt.Format.nSamplesPerSec +
                                    1);
    });
    if (FAILED(hRes))
    {
        goto done;
    }

    hRes = m_cAudioClient->GetService(__uuidof(IAudioCaptureClient), (void **)&m_cAudioCaptureClient);
    if (FAILED(hRes))
    {
        goto done;
    }

    // Start the worker only after the endpoint and buffer are ready.
    hRes = m_cThread.Start([this](_In_ CThread &)
    {
        ThreadProc();
    });

done:
    if (FAILED(hRes))
    {
        Finalize();
    }
    return hRes;
}

VOID CAudioCapture::Finalize() noexcept
{
    if (m_cThread.GetExitEvent())
    {
        ::SetEvent(m_cThread.GetExitEvent());
    }
    StopCapture();
    m_cThread.Stop();
    if (m_cAudioClient)
    {
        m_cAudioClient->Stop();
    }
    m_cAudioClient.Release();
    m_cAudioCaptureClient.Release();
    m_vecFramesBuffer.clear();
    m_vecResampledBuffer.clear();
    m_cResampler.Reset();
    memset(&m_sWaveFormatExt, 0, sizeof(m_sWaveFormatExt));
    m_OnAudioDataCallback = nullptr;
    m_OnErrorCallback = nullptr;
}

HRESULT CAudioCapture::StartCapture() noexcept
{
    return (m_cAudioClient) ? m_cAudioClient->Start() : E_NOT_VALID_STATE;
}

VOID CAudioCapture::StopCapture() noexcept
{
    if (m_cAudioClient)
    {
        m_cAudioClient->Stop();
    }
}

VOID CAudioCapture::ThreadProc() noexcept
{
    CComStart cComStart;
    LPBYTE lpData;
    UINT32 ulFramesCount, ulPacketLength;
    UINT64 ullDevicePosition, ullCaptureQpcPosition;
    DWORD dwFlags;
    HRESULT hRes;

    if (!cComStart.Succeeded())
    {
        (void)TranslateToHresult([&]()
        {
            m_OnErrorCallback(cComStart.HResult());
        });
        return;
    }

    hRes = S_OK;
    while (::WaitForSingleObject(m_cThread.GetExitEvent(), 0) != WAIT_OBJECT_0)
    {
        ulPacketLength = 0;
        hRes = m_cAudioCaptureClient->GetNextPacketSize(&ulPacketLength);
        if (FAILED(hRes))
        {
            break;
        }
        if (ulPacketLength == 0)
        {
            if (::WaitForSingleObject(m_cThread.GetExitEvent(), 5) == WAIT_OBJECT_0)
            {
                hRes = S_OK;
                break;
            }
            continue;
        }

        while (ulPacketLength != 0 && ::WaitForSingleObject(m_cThread.GetExitEvent(), 0) != WAIT_OBJECT_0)
        {
            lpData = nullptr;
            ulFramesCount = 0;
            dwFlags = 0;
            ullDevicePosition = 0;
            ullCaptureQpcPosition = 0;

            hRes = m_cAudioCaptureClient->GetBuffer(&lpData, &ulFramesCount, &dwFlags, &ullDevicePosition, &ullCaptureQpcPosition);
            if (FAILED(hRes))
            {
                break;
            }

            if (ulFramesCount > 0)
            {
                UINT32 ulOffset;

                hRes = TranslateToHresult([&]()
                {
                    if (m_vecFramesBuffer.size() < ulFramesCount)
                    {
                        m_vecFramesBuffer.resize(ulFramesCount);
                    }
                });
                if (FAILED(hRes))
                {
                    m_cAudioCaptureClient->ReleaseBuffer(0);
                    break;
                }
                if ((dwFlags & AUDCLNT_BUFFERFLAGS_SILENT) == 0)
                {
                    ConvertFrameData(lpData, ulFramesCount);
                }
                else
                {
                    memset(m_vecFramesBuffer.data(), 0, sizeof(float) * static_cast<SIZE_T>(ulFramesCount));
                }
                hRes = m_cAudioCaptureClient->ReleaseBuffer(ulFramesCount);
                if (FAILED(hRes))
                {
                    break;
                }

                ulOffset = 0;
                while (ulOffset < ulFramesCount)
                {
                    UINT32 ulChunk;

                    ulChunk = (std::min)(ulMaxChunkFrames, ulFramesCount - ulOffset);
                    hRes = DeliverFrameData(m_vecFramesBuffer.data() + ulOffset, ulChunk, ullDevicePosition + ulOffset,
                                            ullCaptureQpcPosition);
                    if (FAILED(hRes))
                    {
                        break;
                    }
                    ulOffset += ulChunk;
                }
                if (FAILED(hRes))
                {
                    break;
                }
            }

            ulPacketLength = 0;
            hRes = m_cAudioCaptureClient->GetNextPacketSize(&ulPacketLength);
            if (FAILED(hRes))
            {
                break;
            }
        }
        if (FAILED(hRes))
        {
            break;
        }
    }

    if (FAILED(hRes))
    {
        (void)TranslateToHresult([&]()
        {
            m_OnErrorCallback(hRes);
        });
    }
}

HRESULT CAudioCapture::DeliverFrameData(_In_reads_(ulFramesCount) const float *lpfFrames, _In_ UINT32 ulFramesCount,
                                        _In_ UINT64 ullDevicePosition, _In_ UINT64 ullCaptureQpcPosition) noexcept
{
    constexpr UINT32 ulOutputRate = 48000;
    const UINT32 ulInputRate = m_sWaveFormatExt.Format.nSamplesPerSec;
    UINT32 ulOutputCount = 0;

    if (ulInputRate == ulOutputRate)
    {
        return TranslateToHresult([&]()
        {
            m_OnAudioDataCallback(lpfFrames, ulFramesCount, ullDevicePosition, ullCaptureQpcPosition);
        });
    }

    ulOutputCount = static_cast<UINT32>(m_cResampler.Process(lpfFrames, ulFramesCount, ulInputRate, m_vecResampledBuffer.data(),
                                                            m_vecResampledBuffer.size()));
    if (ulOutputCount != 0)
    {
        return TranslateToHresult([&]()
        {
            m_OnAudioDataCallback(m_vecResampledBuffer.data(), ulOutputCount, ullDevicePosition, ullCaptureQpcPosition);
        });
    }
    return S_OK;
}

VOID CAudioCapture::ConvertFrameData(_In_ LPBYTE lpData, _In_ UINT32 ulFramesCount) noexcept
{
    typedef union _SOURCE_SAMPLES_PTR {
        const float *lpf32;
        const BYTE *lpn24;
        const SHORT *lpn16;
    } SOURCE_SAMPLES_PTR;
    UINT32 i;
    INT32 iVal[2];
    float x, *lpfFramesBuffer;
    SOURCE_SAMPLES_PTR uSourceSamples;

    lpfFramesBuffer = m_vecFramesBuffer.data();

    switch (m_sWaveFormatExt.Format.wBitsPerSample)
    {
    case 32:
        uSourceSamples.lpf32 = (const float *)lpData;
        if (m_sWaveFormatExt.Format.nChannels == 1)
        {
            for (i = 0; i < ulFramesCount; i++)
            {
                x = uSourceSamples.lpf32[i];
                lpfFramesBuffer[i] = (x >= -MATH_EPSILON && x <= MATH_EPSILON) ? 0.0f : x;
            }
        }
        else
        {
            for (i = 0; i < ulFramesCount; i++, uSourceSamples.lpf32 += 2)
            {
                x = (uSourceSamples.lpf32[0] + uSourceSamples.lpf32[1]) * 0.5f;
                lpfFramesBuffer[i] = (x >= -MATH_EPSILON && x <= MATH_EPSILON) ? 0.0f : x;
            }
        }
        break;

    case 24:
        uSourceSamples.lpn24 = (const BYTE *)lpData;
        if (m_sWaveFormatExt.Format.nChannels == 1)
        {
            for (i = 0; i < ulFramesCount; i++, uSourceSamples.lpn24 += 3)
            {
                iVal[0] = (INT32)((UINT32)uSourceSamples.lpn24[0] | ((UINT32)uSourceSamples.lpn24[1] << 8) |
                                  ((UINT32)uSourceSamples.lpn24[2] << 16));
                if ((iVal[0] & 0x00800000) != 0)
                {
                    iVal[0] -= 0x01000000;
                }

                x = (float)iVal[0] / 8388608.0f;
                lpfFramesBuffer[i] = (x >= -MATH_EPSILON && x <= MATH_EPSILON) ? 0.0f : x;
            }
        }
        else
        {
            for (i = 0; i < ulFramesCount; i++, uSourceSamples.lpn24 += 6)
            {
                iVal[0] = (INT32)((UINT32)uSourceSamples.lpn24[0] | ((UINT32)uSourceSamples.lpn24[1] << 8) |
                                  ((UINT32)uSourceSamples.lpn24[2] << 16));
                if ((iVal[0] & 0x00800000) != 0)
                {
                    iVal[0] -= 0x01000000;
                }
                iVal[1] = (INT32)((UINT32)uSourceSamples.lpn24[3] | ((UINT32)uSourceSamples.lpn24[4] << 8) |
                                  ((UINT32)uSourceSamples.lpn24[5] << 16));
                if ((iVal[1] & 0x00800000) != 0)
                {
                    iVal[1] -= 0x01000000;
                }

                x = (float)(iVal[0] + iVal[1]) / 16777216.0f;
                lpfFramesBuffer[i] = (x >= -MATH_EPSILON && x <= MATH_EPSILON) ? 0.0f : x;
            }
        }
        break;

    case 16:
        uSourceSamples.lpn16 = (const SHORT *)lpData;
        if (m_sWaveFormatExt.Format.nChannels == 1)
        {
            for (i = 0; i < ulFramesCount; i++)
            {
                x = (float)(*uSourceSamples.lpn16++) / 32768.0f;
                lpfFramesBuffer[i] = (x >= -MATH_EPSILON && x <= MATH_EPSILON) ? 0.0f : x;
            }
        }
        else
        {
            for (i = 0; i < ulFramesCount; i++, uSourceSamples.lpn16 += 2)
            {
                x = ((float)uSourceSamples.lpn16[0] + (float)uSourceSamples.lpn16[1]) / 65536.0f;
                lpfFramesBuffer[i] = (x >= -MATH_EPSILON && x <= MATH_EPSILON) ? 0.0f : x;
            }
        }
        break;
    }
}

HRESULT CAudioCapture::GetInputAudioDevices(_Out_ std::vector<InputDevice> &vecDevices) noexcept
{
    CComPtr<IMMDeviceEnumerator> devNum;
    CComPtr<IMMDeviceCollection> inputDevices;
    std::vector<InputDevice> vecResult;
    UINT uDeviceCount = 0;
    HRESULT hRes;

    hRes = GetActiveInputAudioEndpoints(devNum, inputDevices);
    if (SUCCEEDED(hRes))
    {
        hRes = inputDevices->GetCount(&uDeviceCount);
    }
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = TranslateToHresult([&]()
    {
        vecResult.reserve(uDeviceCount);
        for (UINT u = 0; u < uDeviceCount; u++)
        {
            CComPtr<IMMDevice> device;
            InputDevice sDevice;
            HRESULT hRes;

            hRes = inputDevices->Item(u, &device);
            if (SUCCEEDED(hRes))
            {
                hRes = GetAudioEndpointId(device, sDevice.strIdW);
            }
            if (SUCCEEDED(hRes))
            {
                hRes = GetAudioEndpointFriendlyName(device, sDevice.strNameW);
            }
            if (FAILED(hRes))
            {
                throw hRes;
            }
            vecResult.push_back(std::move(sDevice));
        }
    });

    // Done
    if (SUCCEEDED(hRes))
    {
        vecDevices.swap(vecResult);
    }
    return hRes;
}

static HRESULT ActivateInputAudioEndpointById(_In_z_ LPCWSTR szEndpointIdW, _Out_ IAudioClient **lplpAudioClient) noexcept
{
    CComPtr<IMMDeviceEnumerator> devNum;
    CComPtr<IMMDevice> inputDevice;
    DWORD dwState = 0;
    HRESULT hRes;

    if (!szEndpointIdW || !*szEndpointIdW || !lplpAudioClient)
    {
        return E_INVALIDARG;
    }
    *lplpAudioClient = nullptr;

    hRes = devNum.CoCreateInstance(__uuidof(MMDeviceEnumerator));
    if (SUCCEEDED(hRes))
    {
        hRes = devNum->GetDevice(szEndpointIdW, &inputDevice);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = inputDevice->GetState(&dwState);
    }
    if (SUCCEEDED(hRes) && dwState != DEVICE_STATE_ACTIVE)
    {
        return HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_AVAILABLE);
    }
    if (SUCCEEDED(hRes))
    {
        hRes = inputDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)lplpAudioClient);
    }
    return hRes;
}

static HRESULT GetActiveInputAudioEndpoints(_Out_ CComPtr<IMMDeviceEnumerator> &devNum,
                                            _Out_ CComPtr<IMMDeviceCollection> &inputDevices) noexcept
{
    HRESULT hRes;

    devNum.Release();
    inputDevices.Release();

    hRes = devNum.CoCreateInstance(__uuidof(MMDeviceEnumerator));
    if (FAILED(hRes))
    {
        return hRes;
    }

    return devNum->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &inputDevices);
}

static HRESULT GetAudioEndpointFriendlyName(_In_ IMMDevice *lpDevice, _Out_ std::wstring &strFriendlyNameW) noexcept
{
    CComPtr<IPropertyStore> propertyStore;
    PROPVARIANT sFriendlyName;
    HRESULT hRes;

    if (!lpDevice)
    {
        return E_POINTER;
    }

    strFriendlyNameW.clear();
    PropVariantInit(&sFriendlyName);
    hRes = lpDevice->OpenPropertyStore(STGM_READ, &propertyStore);
    if (SUCCEEDED(hRes))
    {
        hRes = propertyStore->GetValue(PKEY_Device_FriendlyName, &sFriendlyName);
    }
    if (SUCCEEDED(hRes) && (sFriendlyName.vt != VT_LPWSTR || !sFriendlyName.pwszVal))
    {
        hRes = E_UNEXPECTED;
    }
    if (SUCCEEDED(hRes))
    {
        hRes = TranslateToHresult([&]()
        {
            strFriendlyNameW = sFriendlyName.pwszVal;
        });
    }
    PropVariantClear(&sFriendlyName);
    return hRes;
}

static HRESULT GetAudioEndpointId(_In_ IMMDevice *lpDevice, _Out_ std::wstring &strIdW) noexcept
{
    LPWSTR szIdW;
    HRESULT hRes;

    if (!lpDevice)
    {
        return E_POINTER;
    }

    strIdW.clear();
    szIdW = nullptr;
    hRes = lpDevice->GetId(&szIdW);
    if (SUCCEEDED(hRes))
    {
        hRes = TranslateToHresult([&]()
        {
            strIdW = szIdW;
        });
    }
    if (szIdW)
    {
        ::CoTaskMemFree(szIdW);
    }
    return hRes;
}

static HRESULT ActivateDefaultOutputMixerAudioEndpoint(_Out_ IAudioClient **lplpAudioClient) noexcept
{
    CComPtr<IMMDeviceEnumerator> devNum;
    CComPtr<IMMDevice> defaultAudioEpDevice;
    HRESULT hRes;

    hRes = devNum.CoCreateInstance(__uuidof(MMDeviceEnumerator));
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = devNum->GetDefaultAudioEndpoint(eRender, eMultimedia, &defaultAudioEpDevice);
    if (FAILED(hRes))
    {
        return hRes;
    }

    return defaultAudioEpDevice->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)lplpAudioClient);
}

static HRESULT ActivateProcessOutputMixerAudioEndpoint(_In_ DWORD dwPid, _In_opt_ HANDLE hAbortEvent,
                                                       _Out_ IAudioClient **lplpAudioClient) noexcept
{
    CComPtr<IActivateAudioInterfaceCompletionHandler> callback;
    CCActivateAudioInterfaceAsyncCallback *lpCallback;
    CComPtr<IActivateAudioInterfaceAsyncOperation> asyncOp;
    AUDIOCLIENT_ACTIVATION_PARAMS sParams;
    PROPVARIANT sParamsVt;
    HRESULT hRes;

    lpCallback = new (std::nothrow) CCActivateAudioInterfaceAsyncCallback();
    if (!lpCallback)
    {
        return E_OUTOFMEMORY;
    }
    callback.Attach(lpCallback);

    // Setup activation params
    memset(&sParams, 0, sizeof(sParams));
    sParams.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    sParams.ProcessLoopbackParams.TargetProcessId = dwPid;
    sParams.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;

    // Put AUDIOCLIENT_ACTIVATION_PARAMS into a PROPVARIANT blob (VT_BLOB).
    sParamsVt.vt = VT_BLOB;
    sParamsVt.blob.cbSize = sizeof(sParams);
    sParamsVt.blob.pBlobData = (LPBYTE)&sParams;

    // Activate asynchronously
    hRes = lpCallback->Init();
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &sParamsVt, callback, &asyncOp);
    if (FAILED(hRes))
    {
        return hRes;
    }

    hRes = lpCallback->Wait(hAbortEvent);
    if (FAILED(hRes))
    {
        return hRes;
    }

    *lplpAudioClient = lpCallback->GetAudioClient();
    (*lplpAudioClient)->AddRef();

    return S_OK;
}

// -----------------------------------------------------------------------------

CCActivateAudioInterfaceAsyncCallback::~CCActivateAudioInterfaceAsyncCallback() noexcept
{
    if (m_hCompletedEvent)
    {
        ::CloseHandle(m_hCompletedEvent);
    }
    if (m_lpAudioClient)
    {
        m_lpAudioClient->Release();
    }
}

HRESULT CCActivateAudioInterfaceAsyncCallback::Init() noexcept
{
    m_hCompletedEvent = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!m_hCompletedEvent)
    {
        return HRESULT_FROM_WIN32(::GetLastError());
    }
    return S_OK;
}

HRESULT CCActivateAudioInterfaceAsyncCallback::Wait(_In_opt_ HANDLE hAbortEvent) noexcept
{
    HANDLE handles[] = { m_hCompletedEvent, hAbortEvent };
    DWORD dwWait;

    dwWait = ::WaitForMultipleObjects(hAbortEvent ? 2 : 1, handles, FALSE, 15000);
    if (dwWait == WAIT_OBJECT_0)
    {
        return m_hrActivate;
    }
    if (dwWait == WAIT_OBJECT_0 + 1)
    {
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    }
    if (dwWait == WAIT_TIMEOUT)
    {
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    return HRESULT_FROM_WIN32(::GetLastError());
}

IAudioClient *CCActivateAudioInterfaceAsyncCallback::GetAudioClient() const noexcept
{
    return m_lpAudioClient;
}

HRESULT STDMETHODCALLTYPE CCActivateAudioInterfaceAsyncCallback::QueryInterface(_In_ const IID &riid, _Out_ void **ppvObject) noexcept
{
    if (!ppvObject)
    {
        return E_POINTER;
    }

    if (riid == __uuidof(IUnknown) || riid == __uuidof(IAgileObject) || riid == __uuidof(IActivateAudioInterfaceCompletionHandler))
    {
        *ppvObject = this;
        AddRef();
        return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE CCActivateAudioInterfaceAsyncCallback::AddRef() noexcept
{
    return static_cast<ULONG>(::InterlockedIncrement(&m_lRefs));
}

ULONG STDMETHODCALLTYPE CCActivateAudioInterfaceAsyncCallback::Release() noexcept
{
    ULONG uRefs;

    uRefs = static_cast<ULONG>(::InterlockedDecrement(&m_lRefs));
    if (!uRefs)
    {
        delete this;
    }
    return uRefs;
}

HRESULT STDMETHODCALLTYPE
CCActivateAudioInterfaceAsyncCallback::ActivateCompleted(_In_ IActivateAudioInterfaceAsyncOperation *lpActivateOperation) noexcept
{
    CComPtr<IUnknown> unk;
    HRESULT hRes;

    hRes = lpActivateOperation->GetActivateResult(&m_hrActivate, &unk);
    if (SUCCEEDED(hRes))
    {
        if (SUCCEEDED(m_hrActivate))
        {
            if (unk)
            {
                m_hrActivate = unk->QueryInterface(__uuidof(IAudioClient), (void **)&m_lpAudioClient);
            }
            else
            {
                m_hrActivate = E_NOINTERFACE;
            }
        }
    }
    else
    {
        m_hrActivate = hRes;
    }

    ::SetEvent(m_hCompletedEvent);
    return S_OK;
}
