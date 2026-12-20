#pragma once

#include <sal.h>
#include <cstddef>
#include <cstdint>

// -----------------------------------------------------------------------------

// Streaming linear interpolation for the capture formats negotiated by CAudioCapture.
class CAudioResampler
{
public:
    void Reset() noexcept
    {
        m_ulPhase = 0;
        m_fPrevious = 0.0f;
        m_bHasPrevious = false;
    }

    std::size_t Process(_In_reads_(nCount) const float *lpfInput, _In_ std::size_t nCount, _In_ std::uint32_t ulInputRate,
                        _Out_writes_to_(nMaxOutputSize, return) float *lpfOutput, _In_ std::size_t nMaxOutputSize) noexcept
    {
        constexpr std::uint32_t ulOutputRate = 48000;
        std::size_t nProduced = 0;

        for (std::size_t nIndex = 0; nIndex < nCount && nProduced < nMaxOutputSize; nIndex++)
        {
            const float fSample = lpfInput[nIndex];

            if (!m_bHasPrevious)
            {
                m_fPrevious = fSample;
                m_bHasPrevious = true;
                continue;
            }
            // Carry phase and the previous sample across capture packet boundaries.
            while (m_ulPhase < ulOutputRate && nProduced < nMaxOutputSize)
            {
                const float fFraction = static_cast<float>(m_ulPhase) / static_cast<float>(ulOutputRate);

                lpfOutput[nProduced++] = m_fPrevious + (fSample - m_fPrevious) * fFraction;
                m_ulPhase += ulInputRate;
            }
            m_ulPhase -= ulOutputRate;
            m_fPrevious = fSample;
        }
        return nProduced;
    }

private:
    std::uint32_t m_ulPhase{ 0 };
    float m_fPrevious{ 0.0f };
    bool m_bHasPrevious{ false };
};
