#pragma once

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "Audio\AudioAnalysis.h"

// -----------------------------------------------------------------------------

// Expose the optional lighting channels produced by an audio-driven effect.
class IAudioEffectOutput
{
public:
    typedef struct _RGB {
        USHORT uRed{ 0 };
        USHORT uGreen{ 0 };
        USHORT uBlue{ 0 };
    } RGB, *LPRGB;

    virtual ~IAudioEffectOutput() noexcept = default;

    virtual VOID Process(_In_ const CAudioAnalyzer::Frame_t &sFrame) noexcept = 0;

    virtual BOOL HasRGBColor() const noexcept
    {
        return FALSE;
    }

    virtual RGB GetRGBColor() const noexcept
    {
        return {};
    }

    virtual BOOL HasRGBStripColors() const noexcept
    {
        return FALSE;
    }

    virtual VOID GetRGBStripColors(_Out_writes_(nColorCount) LPRGB lpsColors, _In_ SIZE_T nColorCount) const noexcept
    {
        UNREFERENCED_PARAMETER(lpsColors);
        UNREFERENCED_PARAMETER(nColorCount);
    }

    virtual BOOL HasWhiteColor() const noexcept
    {
        return FALSE;
    }

    virtual USHORT GetWhiteColor() const noexcept
    {
        return 0;
    }

    virtual BOOL HasUVColor() const noexcept
    {
        return FALSE;
    }

    virtual USHORT GetUVColor() const noexcept
    {
        return 0;
    }

    virtual BOOL HasDimmer() const noexcept
    {
        return FALSE;
    }

    virtual USHORT GetDimmer() const noexcept
    {
        return 0;
    }

    virtual BOOL HasPan() const noexcept
    {
        return FALSE;
    }

    virtual SHORT GetPan() const noexcept
    {
        return 0;
    }

    virtual BOOL HasTilt() const noexcept
    {
        return FALSE;
    }

    virtual SHORT GetTilt() const noexcept
    {
        return 0;
    }

    virtual BOOL HasStrobe() const noexcept
    {
        return FALSE;
    }

    virtual BOOL GetStrobe() const noexcept
    {
        return FALSE;
    }
};
