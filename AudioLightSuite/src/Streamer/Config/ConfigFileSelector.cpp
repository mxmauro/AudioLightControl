#include "ConfigFileSelector.h"
#include "Utils\ComStart.h"
#include "Utils\MessageBoxUtils.h"
#include "Utils\Exception2HR.h"
#include <algorithm>
#include <combaseapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <wrl/implements.h>

// -----------------------------------------------------------------------------

static BOOL CenterDialogOnOwner(_In_ HWND hDialog, _In_opt_ HWND hOwner) noexcept;
static VOID CALLBACK CenterDialogTimer(_In_ HWND hDialog, _In_ UINT uMessage, _In_ UINT_PTR uTimerId, _In_ DWORD dwTime) noexcept;
static VOID CALLBACK CancelDialogTimer(_In_ HWND hDialog, _In_ UINT uMessage, _In_ UINT_PTR uTimerId, _In_ DWORD dwTime) noexcept;

// -----------------------------------------------------------------------------

class CFileDialogEvents final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IFileDialogEvents>
{
public:
    explicit CFileDialogEvents(_In_opt_ HWND hOwner, _In_opt_ HANDLE hCancel) noexcept : m_hOwner(hOwner), m_hCancel(hCancel)
    {
    }

    HRESULT STDMETHODCALLTYPE OnFileOk(_In_ IFileDialog *) override;
    HRESULT STDMETHODCALLTYPE OnFolderChanging(_In_ IFileDialog *, _In_ IShellItem *) override;
    HRESULT STDMETHODCALLTYPE OnFolderChange(_In_opt_ IFileDialog *lpDialog) override;
    HRESULT STDMETHODCALLTYPE OnSelectionChange(_In_ IFileDialog *) override;
    HRESULT STDMETHODCALLTYPE OnShareViolation(_In_ IFileDialog *, _In_ IShellItem *,
                                               _Out_ FDE_SHAREVIOLATION_RESPONSE *lpResponse) override;
    HRESULT STDMETHODCALLTYPE OnTypeChange(_In_ IFileDialog *) override;
    HRESULT STDMETHODCALLTYPE OnOverwrite(_In_ IFileDialog *, _In_ IShellItem *, _Out_ FDE_OVERWRITE_RESPONSE *lpResponse) override;

    VOID CheckCancellation() noexcept;
    VOID StopCancellationTimer() noexcept;

private:
    HWND m_hOwner{ nullptr };
    HWND m_hDialog{ nullptr };
    HANDLE m_hCancel{ nullptr };
    IFileDialog *m_lpDialog{ nullptr };
    BOOL m_bCentered{ FALSE };
};

// -----------------------------------------------------------------------------

HRESULT SelectConfigFile(_In_ REFGUID guidClient, _In_opt_ HWND hOwner, _Out_ std::wstring &strPathW, _In_ BOOL bShowErrors,
                         _In_opt_ HANDLE hCancel)
{
    CComStart cComStart(COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    static const COMDLG_FILTERSPEC aFileTypes[] = { { L"Audio Light configuration (*.conf.json)", L"*.conf.json" } };
    Microsoft::WRL::ComPtr<IFileOpenDialog> cDialog;
    Microsoft::WRL::ComPtr<CFileDialogEvents> cDialogEvents;
    Microsoft::WRL::ComPtr<IShellItem> cItem;
    PWSTR szPathW = nullptr;
    DWORD dwCookie = 0;
    BOOL bAdvised = FALSE;
    HRESULT hRes;

    strPathW.clear();
    if (!cComStart.Succeeded())
    {
        if (bShowErrors)
        {
            ErrorMessageBoxW(nullptr, L"Unable to initialize COM.", L"Audio Light Streamer", cComStart.HResult());
        }
        return cComStart.HResult();
    }

    // Set the client GUID before configuring the dialog so Windows restores its own persisted state.
    hRes = ::CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&cDialog));
    if (SUCCEEDED(hRes))
    {
        hRes = cDialog->SetClientGuid(guidClient);
    }
    if (SUCCEEDED(hRes))
    {
        cDialogEvents = Microsoft::WRL::Make<CFileDialogEvents>(hOwner, hCancel);
        hRes = cDialogEvents ? cDialog->Advise(cDialogEvents.Get(), &dwCookie) : E_OUTOFMEMORY;
        bAdvised = SUCCEEDED(hRes) ? TRUE : FALSE;
    }
    if (SUCCEEDED(hRes))
    {
        hRes = cDialog->SetFileTypes(_countof(aFileTypes), aFileTypes);
        if (SUCCEEDED(hRes))
        {
            hRes = cDialog->SetOptions(FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
            if (SUCCEEDED(hRes))
            {
                if (!hCancel || WaitForSingleObject(hCancel, 0) != WAIT_OBJECT_0)
                {
                    hRes = cDialog->Show(hOwner);
                    if (SUCCEEDED(hRes))
                    {
                        hRes = cDialog->GetResult(&cItem);
                        if (SUCCEEDED(hRes))
                        {
                            hRes = cItem->GetDisplayName(SIGDN_FILESYSPATH, &szPathW);
                            if (SUCCEEDED(hRes))
                            {
                                hRes = TranslateToHresult([&]()
                                {
                                    strPathW = szPathW;
                                });
                            }
                        }
                    }
                }
                else
                {
                    hRes = HRESULT_FROM_WIN32(ERROR_CANCELLED);
                }
            }
        }
    }

    // Release the event subscription before releasing the dialog and COM apartment.
    if (bAdvised != FALSE)
    {
        cDialogEvents->StopCancellationTimer();
        cDialog->Unadvise(dwCookie);
    }

    ::CoTaskMemFree(szPathW);

    if (FAILED(hRes))
    {
        if (bShowErrors && hRes != HRESULT_FROM_WIN32(ERROR_CANCELLED))
        {
            ErrorMessageBoxW(nullptr, L"Unable to select the application configuration file.", L"Audio Light Streamer", hRes);
        }
        return hRes;
    }
    return S_OK;
}

// -----------------------------------------------------------------------------

HRESULT CFileDialogEvents::OnFileOk(_In_ IFileDialog *)
{
    return S_OK;
}

HRESULT CFileDialogEvents::OnFolderChanging(_In_ IFileDialog *, _In_ IShellItem *)
{
    return S_OK;
}

HRESULT CFileDialogEvents::OnFolderChange(_In_opt_ IFileDialog *lpDialog)
{
    Microsoft::WRL::ComPtr<IOleWindow> cWindow;
    HWND hDialog = nullptr;

    // Defer positioning until Windows has restored the dialog's persisted size.
    if (m_bCentered != FALSE || !lpDialog || FAILED(lpDialog->QueryInterface(IID_PPV_ARGS(&cWindow))) ||
        FAILED(cWindow->GetWindow(&hDialog)) || !hDialog)
    {
        return S_OK;
    }

    // Poll cancellation on the dialog thread so Close runs in its COM apartment.
    if (m_hCancel)
    {
        m_hDialog = hDialog;
        m_lpDialog = lpDialog;
        if (!SetTimer(hDialog, reinterpret_cast<UINT_PTR>(this) + 1, 50, CancelDialogTimer))
        {
            m_lpDialog->Close(E_FAIL);
            return S_OK;
        }
        CheckCancellation();
    }

    if (::SetTimer(hDialog, reinterpret_cast<UINT_PTR>(this), 50, CenterDialogTimer) != 0 ||
        CenterDialogOnOwner(hDialog, m_hOwner) != FALSE)
    {
        m_bCentered = TRUE;
    }

    // Done
    return S_OK;
}

HRESULT CFileDialogEvents::OnSelectionChange(_In_ IFileDialog *)
{
    return S_OK;
}

HRESULT CFileDialogEvents::OnShareViolation(_In_ IFileDialog *, _In_ IShellItem *, _Out_ FDE_SHAREVIOLATION_RESPONSE *lpResponse)
{
    *lpResponse = FDESVR_DEFAULT;
    return S_OK;
}

HRESULT CFileDialogEvents::OnTypeChange(_In_ IFileDialog *)
{
    return S_OK;
}

HRESULT CFileDialogEvents::OnOverwrite(_In_ IFileDialog *, _In_ IShellItem *, _Out_ FDE_OVERWRITE_RESPONSE *lpResponse)
{
    *lpResponse = FDEOR_DEFAULT;
    return S_OK;
}

VOID CFileDialogEvents::CheckCancellation() noexcept
{
    if (m_hCancel && m_lpDialog && WaitForSingleObject(m_hCancel, 0) == WAIT_OBJECT_0)
    {
        m_lpDialog->Close(HRESULT_FROM_WIN32(ERROR_CANCELLED));
    }
}

VOID CFileDialogEvents::StopCancellationTimer() noexcept
{
    if (m_hDialog)
    {
        KillTimer(m_hDialog, reinterpret_cast<UINT_PTR>(this) + 1);
        m_hDialog = nullptr;
        m_lpDialog = nullptr;
    }
}

// -----------------------------------------------------------------------------

static VOID CALLBACK CancelDialogTimer(_In_ HWND hDialog, _In_ UINT uMessage, _In_ UINT_PTR uTimerId, _In_ DWORD dwTime) noexcept
{
    UNREFERENCED_PARAMETER(hDialog);
    UNREFERENCED_PARAMETER(uMessage);
    UNREFERENCED_PARAMETER(dwTime);

    reinterpret_cast<CFileDialogEvents *>(uTimerId - 1)->CheckCancellation();
}

static VOID CALLBACK CenterDialogTimer(_In_ HWND hDialog, _In_ UINT uMessage, _In_ UINT_PTR uTimerId, _In_ DWORD dwTime) noexcept
{
    UNREFERENCED_PARAMETER(uMessage);
    UNREFERENCED_PARAMETER(dwTime);

    ::KillTimer(hDialog, uTimerId);
    CenterDialogOnOwner(hDialog, ::GetWindow(hDialog, GW_OWNER));
}

static BOOL CenterDialogOnOwner(_In_ HWND hDialog, _In_opt_ HWND hOwner) noexcept
{
    RECT rcDialog{};
    RECT rcOwner{};
    MONITORINFO sMonitor{};
    HMONITOR hMonitor;
    LONG iWidth, iHeight, iX, iY;

    if (::GetWindowRect(hDialog, &rcDialog) == FALSE || rcDialog.right <= rcDialog.left || rcDialog.bottom <= rcDialog.top)
    {
        return FALSE;
    }

    sMonitor.cbSize = sizeof(sMonitor);
    hMonitor = ::MonitorFromWindow(hOwner ? hOwner : hDialog, MONITOR_DEFAULTTONEAREST);
    if (hMonitor && ::GetMonitorInfoW(hMonitor, &sMonitor) != FALSE)
    {
        iWidth = rcDialog.right - rcDialog.left;
        iHeight = rcDialog.bottom - rcDialog.top;
        if (!hOwner || ::GetWindowRect(hOwner, &rcOwner) == FALSE || rcOwner.right <= rcOwner.left || rcOwner.bottom <= rcOwner.top)
        {
            rcOwner = sMonitor.rcWork;
        }
        iX = rcOwner.left + (rcOwner.right - rcOwner.left - iWidth) / 2;
        iY = rcOwner.top + (rcOwner.bottom - rcOwner.top - iHeight) / 2;
        iX = (std::max)(sMonitor.rcWork.left, (std::min)(iX, sMonitor.rcWork.right - iWidth));
        iY = (std::max)(sMonitor.rcWork.top, (std::min)(iY, sMonitor.rcWork.bottom - iHeight));
        return ::SetWindowPos(hDialog, nullptr, iX, iY, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    return FALSE;
}
