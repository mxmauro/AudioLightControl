#pragma once

#include "AudioSnapshot.h"
#include <objbase.h>
#include <WebView2.h>
#include <wrl.h>

// -----------------------------------------------------------------------------

// Owned and called by the WebView UI thread. A frame is immutable until the
// script acknowledges it in the next request.
class CVisualizationBridge
{
public:
    typedef struct PreviewFrame_s {
        BYTE auColors[72]{};
        BOOL bAvailable{ FALSE };
        BOOL bAudioActive{ FALSE };
        BOOL bTemporary{ FALSE };
    } PreviewFrame;

    static constexpr SIZE_T MAX_EFFECT_PREVIEWS = 64;
    typedef struct EffectsFrame_s {
        UINT32 ulCount{ 0 };
        BYTE auValid[MAX_EFFECT_PREVIEWS]{};
        BYTE auColors[MAX_EFFECT_PREVIEWS][72]{};
        float afProcessorDetails[2][24]{};
        UINT32 auProcessorValid[2]{};
        UINT64 ullTrebleSample{ 0 };
    } EffectsFrame;
    static constexpr SIZE_T MAX_DEVICE_PREVIEWS = 256;
    typedef struct DevicesFrame_s {
        UINT32 ulCount{ 0 };
        BYTE auValid[MAX_DEVICE_PREVIEWS]{};
        BYTE auColors[MAX_DEVICE_PREVIEWS][72]{};
    } DevicesFrame;

    HRESULT Initialize(_In_ ICoreWebView2Environment *lpEnvironment, _In_ ICoreWebView2 *lpWebView) noexcept;
    HRESULT RequestFrame(_In_ CAudioVisualizationSnapshot &cSnapshot, _In_ BOOL bAcknowledge,
                         _In_opt_ const PreviewFrame *lpPreview = nullptr, _In_opt_ const EffectsFrame *lpEffects = nullptr,
                         _In_opt_ const DevicesFrame *lpDevices = nullptr) noexcept;
    VOID Finalize() noexcept;

private:
    typedef struct WireFrame_s {
        UINT32 ulVersion;
        UINT32 ulFftCount;
        UINT32 ulFlags;
        UINT32 ulReserved;
        UINT64 ullSequence;
        UINT64 ullEndSampleIndex;
        float fPeak;
        float fRms;
        float fBpm;
        float fReserved;
        float afBands[CAudioAnalyzer::BAND_COUNT];
        float afFftRaw[CAudioVisualizationSnapshot::MAX_FFT_BINS];
        float afFftNormalized[CAudioVisualizationSnapshot::MAX_FFT_BINS];
        BYTE auPreview[72];
        UINT32 ulEffectsCount;
        BYTE auEffectsValid[MAX_EFFECT_PREVIEWS];
        BYTE auEffectsColors[MAX_EFFECT_PREVIEWS][72];
        UINT32 ulHistoryCount;
        UINT32 ulHistoryBins;
        float fFftFullScale;
        ULONGLONG aHistorySampleEnds[CAudioVisualizationSnapshot::HISTORY_BATCH];
        float afHistory[CAudioVisualizationSnapshot::HISTORY_BATCH][CAudioVisualizationSnapshot::MAX_FFT_BINS];
        UINT32 ulDevicesCount;
        BYTE auDevicesValid[MAX_DEVICE_PREVIEWS];
        BYTE auDevicesColors[MAX_DEVICE_PREVIEWS][72];
        float afDiagnostics[8];
        float afProcessorDetails[2][24];
        UINT32 auProcessorValid[2];
        UINT64 ullTrebleSample;
    } WireFrame;

    Microsoft::WRL::ComPtr<ICoreWebView2> m_spWebView;
    Microsoft::WRL::ComPtr<ICoreWebView2SharedBuffer> m_spBuffer;
    WireFrame *m_lpFrame{ nullptr };
    UINT64 m_ullLastSequence{ 0 };
    ULONGLONG m_ullHistorySequence{ 0 };
    BOOL m_bAwaitingAcknowledgement{ FALSE };
    CAudioVisualizationSnapshot::Snapshot m_sSnapshot{};
    CAudioVisualizationSnapshot::HistoryBatch m_sHistory{};
};
