#pragma once

#include "AudioSnapshot.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

class CAudioSourceController;

// Bridge dashboard requests and notifications to the native runtime callbacks.
class CDashboardHost
{
public:
    typedef std::function<void(HRESULT)> ErrorCallback;
    typedef std::function<std::string()> EffectMetadataCallback;
    typedef std::function<bool(const std::string &, std::string &)> EffectValidationCallback;
    typedef std::function<HRESULT()> PreviewBeginCallback;
    typedef std::function<HRESULT(const std::string &, SIZE_T, BOOL, std::string &)> PreviewConfigureCallback;
    typedef std::function<BOOL(BYTE *, std::string &, BOOL &, BOOL &)> PreviewReadCallback;
    typedef std::function<void()> PreviewEndCallback;
    typedef std::function<HRESULT(const std::string &)> SmallPreviewConfigureCallback;
    typedef std::function<std::string()> SmallPreviewReadCallback;
    typedef std::function<std::vector<std::string>()> EffectNamesCallback;
    typedef std::function<SIZE_T(BYTE *, BYTE *, SIZE_T)> EffectFramesCallback;
    typedef std::function<SIZE_T(BYTE *, BYTE *, SIZE_T)> DeviceFramesCallback;
    typedef std::function<void(float *, UINT32 *, UINT64 &)> ProcessorDetailsCallback;
    typedef std::function<std::string()> DeviceStateCallback;
    typedef std::function<HRESULT(const std::string &, const std::vector<SIZE_T> &, const std::string &, BYTE, BYTE, BYTE)>
        ManualActionCallback;
    typedef std::function<std::string()> SelectConfigurationCallback;

    CDashboardHost() noexcept = default;
    ~CDashboardHost() noexcept;
    CDashboardHost(const CDashboardHost &) = delete;
    CDashboardHost &operator=(const CDashboardHost &) = delete;

    HRESULT Start(_In_ HWND hParent, _In_ HINSTANCE hInstance, _Inout_ CAudioVisualizationSnapshot &cSnapshot, _In_ ErrorCallback cOnError,
                  _In_opt_ CAudioSourceController *lpSource = nullptr, _In_ EffectMetadataCallback cEffectMetadata = {},
                  _In_ EffectValidationCallback cValidateEffect = {}) noexcept;
    VOID Resize() noexcept;
    BOOL RequestClose() noexcept;
    VOID ReportError(_In_ const std::string &strError) noexcept;
    VOID ConfigurationFinished(_In_ const std::string &strError) noexcept;
    VOID SetPreviewCallbacks(_In_ PreviewBeginCallback cBegin, _In_ PreviewConfigureCallback cConfigure, _In_ PreviewReadCallback cRead,
                             _In_ PreviewEndCallback cEnd) noexcept;
    VOID SetEffectCallbacks(_In_ EffectNamesCallback cNames, _In_ EffectFramesCallback cFrames) noexcept;
    VOID SetSmallPreviewCallbacks(_In_ SmallPreviewConfigureCallback cConfigure, _In_ SmallPreviewReadCallback cRead) noexcept;
    VOID SetDeviceFramesCallback(_In_ DeviceFramesCallback cFrames) noexcept;
    VOID SetProcessorDetailsCallback(_In_ ProcessorDetailsCallback cDetails) noexcept;
    VOID SetDashboardCallbacks(_In_ DeviceStateCallback cDevices, _In_ ManualActionCallback cManual,
                               _In_ SelectConfigurationCallback cSelectConfig) noexcept;
    BOOL HasVisualizationFrame() const noexcept;
    BOOL HasVisualizationClient() const noexcept;
    BOOL HasAudioSources() const noexcept;
#ifdef _DEBUG
    HRESULT ExecuteTestScript(_In_z_ LPCWSTR szScriptW) noexcept;
    BOOL HasBuilderMetadata() const noexcept;
    BOOL HasBuilderMounted() const noexcept;
    BOOL HasTestHostMethod() const noexcept;
    BOOL HasDeviceState() const noexcept;
    BOOL HasGraphics() const noexcept;
    BOOL HasOfferedFrame() const noexcept;
    BOOL HasVisualizationError() const noexcept;
    LPCSTR GetVisualizationError() const noexcept;
#endif
    VOID Stop() noexcept;

private:
    struct State;
    std::shared_ptr<State> m_spState;
};
