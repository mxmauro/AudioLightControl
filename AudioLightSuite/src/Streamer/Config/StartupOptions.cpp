#include "StartupOptions.h"
#include "Utils\Exception2HR.h"
#include "Utils\MessageBoxUtils.h"
#include <utility>

static StartupOptions sStartupOptions;
static HRESULT GetParameter(_Inout_z_ LPCWSTR &szCmdLineW, _Out_ std::wstring &strArgW);

HRESULT ParseCommandLine(_In_z_ LPCWSTR szCmdLineW, _Out_opt_ LPCSTR *lpszError)
{
    std::wstring strArgW;
    HRESULT hr;

    if (lpszError)
    {
        *lpszError = nullptr;
    }
    sStartupOptions.strConfigPathW.clear();
    while (*szCmdLineW == L' ' || *szCmdLineW == L'\t')
    {
        ++szCmdLineW;
    }
    // Accept one configuration path and retain a useful error for the dashboard.
    while (*szCmdLineW)
    {
        if (wcsncmp(szCmdLineW, L"--config", 8) != 0 || (szCmdLineW[8] != L'=' && szCmdLineW[8] != L' ' && szCmdLineW[8] != 0))
        {
            if (lpszError)
            {
                *lpszError = "Unknown command line parameter.";
            }
            return E_INVALIDARG;
        }
        if (!sStartupOptions.strConfigPathW.empty())
        {
            if (lpszError)
            {
                *lpszError = "The --config parameter was specified more than once.";
            }
            return E_INVALIDARG;
        }
        szCmdLineW += 8;
        hr = GetParameter(szCmdLineW, strArgW);

        if (FAILED(hr) || strArgW.empty())
        {
            if (lpszError)
            {
                *lpszError = "The --config parameter is invalid or missing a value.";
            }
            return FAILED(hr) ? hr : E_INVALIDARG;
        }
        sStartupOptions.strConfigPathW = std::move(strArgW);
    }
    return S_OK;
}

const StartupOptions &GetStartupOptions()
{
    return sStartupOptions;
}

static HRESULT GetParameter(_Inout_z_ LPCWSTR &szCmdLineW, _Out_ std::wstring &strArgW)
{
    HRESULT hRes;

    strArgW.clear();

    hRes = TranslateToHresult([&]()
    {
        if (*szCmdLineW == L'=')
        {
            szCmdLineW++;
            if (*szCmdLineW == L'=')
            {
                szCmdLineW++;
            }
        }
        else if (*szCmdLineW == L' ')
        {
            while (*szCmdLineW == L' ')
            {
                szCmdLineW++;
            }
        }
        else if (*szCmdLineW == 0)
        {
            return;
        }
        else
        {
            throw (HRESULT)E_INVALIDARG;
        }

        // Preserve spaces and escaped quotes inside a quoted configuration path.
        if (*szCmdLineW == L'"')
        {
            szCmdLineW++;
            while (*szCmdLineW != 0)
            {
                if ((*szCmdLineW == L'"' || *szCmdLineW == L'\\') && szCmdLineW[1] == L'"')
                {
                    strArgW += L'"';
                    szCmdLineW += 2;
                }
                else if (*szCmdLineW == L'"')
                {
                    szCmdLineW++;
                    break;
                }
                else
                {
                    strArgW += *szCmdLineW;
                    szCmdLineW++;
                }
            }

            if (*szCmdLineW != 0 && *szCmdLineW != L' ')
            {
                throw (HRESULT)E_INVALIDARG;
            }
        }
        else
        {
            while (*szCmdLineW != 0 && *szCmdLineW != L' ')
            {
                strArgW += *szCmdLineW;
                szCmdLineW++;
            }
        }
    });
    if (FAILED(hRes))
    {
        return hRes;
    }

    while (*szCmdLineW == L' ')
    {
        szCmdLineW++;
    }

    return S_OK;
}
