#pragma once

#include "BaseLighting.h"
#include "Utils\PersistantSettings.h"
#include <vector>

// -----------------------------------------------------------------------------

class CSharedManualColorControlWindow : public CTUiWindow, public CPersistantSettings
{
public:
    typedef struct DeviceEntry_s {
        CBaseLighting *lpDevice{ nullptr };
        BOOL bChecked{ TRUE };
    } DeviceEntry_t;

public:
    explicit CSharedManualColorControlWindow(_In_ const std::vector<CBaseLighting *> &vecDevices);
    CSharedManualColorControlWindow(_In_ const CSharedManualColorControlWindow &) = delete;
    CSharedManualColorControlWindow(_Inout_ CSharedManualColorControlWindow &&) = delete;
    ~CSharedManualColorControlWindow() noexcept = default;

    CSharedManualColorControlWindow &operator=(_In_ const CSharedManualColorControlWindow &) = delete;
    CSharedManualColorControlWindow &operator=(_Inout_ CSharedManualColorControlWindow &&) = delete;

    ULONGLONG GetID() const noexcept final;

    VOID FirstRender() noexcept;

    static INT GetFrameWidth() noexcept;
    static INT GetFrameHeight() noexcept;
    INT GetDefaultWidth() const noexcept final;
    INT GetDefaultHeight() const noexcept final;

    HRESULT OnPostAttachEvent() noexcept final;
    VOID OnMouseEvent(_In_ CTUiWindowManager::MouseEvent_t &sEvent) noexcept final;

private:
    VOID RenderPalette() noexcept;
    VOID RenderDeviceList() noexcept;
    VOID RenderDeviceLine(_In_ INT iDeviceIndex, _In_ INT iRow) noexcept;
    VOID RenderDeviceScrollButton(_In_ INT iRow, _In_ BOOL bUp, _In_ BOOL bEnabled) noexcept;
    VOID BroadcastAction(_In_ const ManualColorAction_t &sAction) noexcept;
    BOOL HasDeviceListOverflow() const noexcept;
    INT GetLastDeviceOffset() const noexcept;
    static INT GetPaletteLeftColumn() noexcept;
    static INT GetControlLeftColumn() noexcept;

private:
    std::vector<DeviceEntry_t> m_vecDevices;
    INT m_iDeviceOffset{ 0 };
};
