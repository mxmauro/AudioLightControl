#include "StartupOptions.h"
#include "Utils\Exception2HR.h"
#include "Utils\MessageBoxUtils.h"
#include <utility>

static StartupOptions sStartupOptions;
static HRESULT GetParameter(_Inout_z_ LPCWSTR &szCmdLineW, _Out_ std::wstring &strArgW);

HRESULT ParseCommandLine(_In_z_ LPCWSTR szCmdLineW)
{
    std::wstring strArgW;
    sStartupOptions.strConfigPathW.clear();
    while (*szCmdLineW == L' ' || *szCmdLineW == L'\t')
    {
        ++szCmdLineW;
    }
    while (*szCmdLineW)
    {
        if (wcsncmp(szCmdLineW, L"--config", 8) != 0 || (szCmdLineW[8] != L'=' && szCmdLineW[8] != L' ' && szCmdLineW[8] != 0))
        {
            MessageBoxW(nullptr, L"Error: Unknown command line parameter specified.", L"Audio Light Streamer", MB_OK | MB_ICONERROR);
            return E_INVALIDARG;
        }
        if (!sStartupOptions.strConfigPathW.empty())
        {
            MessageBoxW(nullptr, L"Error: --config parameter specified multiple times.", L"Audio Light Streamer", MB_OK | MB_ICONERROR);
            return E_INVALIDARG;
        }
        szCmdLineW += 8;
        HRESULT hr = GetParameter(szCmdLineW, strArgW);
        if (FAILED(hr) || strArgW.empty())
        {
            MessageBoxW(nullptr, L"Error: Invalid or missing value for --config parameter.", L"Audio Light Streamer", MB_OK | MB_ICONERROR);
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
